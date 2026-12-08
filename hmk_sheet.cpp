#include "hmk_sheet.hpp"

#include "hmk_input.hpp"
#include "hmk_menu.hpp"

#include <cstdio>
#include <cstring>

namespace hmk::sheet
{

namespace
{

using menu::isOver;
using menu::Look;
using menu::scale;

// True when the row's setting differs between a and b.
bool rowChanged(const settings::Setting& setting, const void* a, const void* b)
{
    switch (setting.kind)
    {
        case settings::Kind::Toggle:
            return *settings::flag(a, setting) != *settings::flag(b, setting);
        case settings::Kind::Combo:
            return settings::word(a, setting)[0] != settings::word(b, setting)[0] ||
                   settings::word(a, setting)[1] != settings::word(b, setting)[1];
        default:
            return *settings::word(a, setting) != *settings::word(b, setting);
    }
}

// A row's default, as the hover card shows it.
void rowDefault(const Sheet& sheet, const settings::Setting& setting, char* out, int size)
{
    const void* s = sheet.schema->defaults;
    switch (setting.kind)
    {
        case settings::Kind::Number:
            wsprintfA(out, "%u", *settings::word(s, setting));
            break;
        case settings::Kind::Key:
            input::keyName(*settings::word(s, setting), out, size);
            break;
        case settings::Kind::Combo:
            input::comboName(settings::word(s, setting)[0],
                             settings::word(s, setting)[1],
                             out,
                             size);
            break;
        case settings::Kind::Toggle:
            lstrcpynA(out, *settings::flag(s, setting) ? "on" : "off", size);
            break;
    }
}

// The crown's hover card, worded for the player's role now.
const char* sharedTitle(const View& v)
{
    return v.hostOn ? "using host configuration" : "shared in co-op";
}
const char* sharedBody(const View& v)
{
    return v.hostOn    ? "this setting uses the host's value while you're in their lobby."
           : v.hosting ? "this setting applies to everyone in your lobby."
                       : "when you host, this setting applies to everyone in your lobby.";
}

// The crown is gold while the host's values are in force, blue while this machine's are the
// lobby's, and grey outside a lobby.
HfColour sharedColour(const View& v)
{
    return v.hostOn ? menu::kGold : v.hosting ? menu::kBlue : menu::kFaint;
}

// True when the host shares one of the settings, so the crown's legend has something to explain.
bool anyShared(const settings::Schema& schema)
{
    for (uint32_t i = 0; i < schema.count; i++)
        if ((schema.settings[i].flags & settings::kHostShared) != 0)
            return true;
    return false;
}

// As tall as its rows.
void measure(Sheet& sheet, const HmkPageIn& frame, HmkPageOut& out)
{
    const settings::Schema& schema = *sheet.schema;
    const HfDraw& d = *frame.draw;
    AcquireSRWLockShared(&sheet.lock);
    sheet.seen = sheet.published;
    ReleaseSRWLockShared(&sheet.lock);
    const float pad = scale(16.0f);
    const float rowH = scale(26.0f);
    const float headH = scale(26.0f);
    float noteH = 0.0f;
    if (sheet.seen.view.legacy)
        noteH = menu::wrap(d,
                           0,
                           0,
                           frame.width - 2.0f * pad,
                           sheet.legacyNote,
                           scale(12.0f),
                           HF_FACE_BODY,
                           0,
                           false) +
                scale(8.0f);
    uint32_t groups = 0;
    for (uint32_t i = 0; i < schema.count; i++)
        if (schema.settings[i].group != nullptr)
            groups++;
    out.height = static_cast<float>(groups) * headH + static_cast<float>(schema.count) * rowH +
                 scale(14.0f) + noteH + scale(22.0f) + scale(12.0f);
}

// Ends the typing into a number row. With `keep` the digits typed are its value, within its
// limits. Nothing typed leaves the value as it was.
void endEdit(Sheet& sheet, bool keep)
{
    if (sheet.editing < 0)
        return;
    const settings::Setting& setting = sheet.schema->settings[sheet.editing];
    if (keep && sheet.typed[0] != 0)
    {
        uint32_t value = 0;
        for (const char* c = sheet.typed; *c; c++)
            value = value * 10 + static_cast<uint32_t>(*c - '0');
        value = value < setting.min ? setting.min : value > setting.max ? setting.max : value;
        *settings::word(sheet.draft, setting) = value;
    }
    sheet.editing = -1;
}

// The digits typed into the number row, as the game's count box takes them. Enter keeps them and
// Esc, which also closes the menu, drops them.
void typeKeys(Sheet& sheet, const HfInput& in)
{
    if (sheet.editing < 0)
        return;
    uint32_t most = 1; // the digits the row's largest value has
    for (uint32_t m = sheet.schema->settings[sheet.editing].max; m >= 10; m /= 10)
        most++;
    for (uint32_t i = 0; i < in.key_count && i < 16 && sheet.editing >= 0; i++)
    {
        const uint32_t key = in.keys[i];
        const int digit = key >= '0' && key <= '9' ? static_cast<int>(key - '0')
                          : key >= VK_NUMPAD0 && key <= VK_NUMPAD9
                              ? static_cast<int>(key - VK_NUMPAD0)
                              : -1;
        const size_t length = strlen(sheet.typed);
        if (digit >= 0 && length < most)
        {
            sheet.typed[length] = static_cast<char>('0' + digit);
            sheet.typed[length + 1] = 0;
        }
        else if (key == VK_BACK && length > 0)
            sheet.typed[length - 1] = 0;
        else if (key == VK_RETURN)
            endEdit(sheet, true);
        else if (key == VK_ESCAPE)
            endEdit(sheet, false);
    }
}

void draw(Sheet& sheet, const HmkPageIn& frame, HmkPageOut& out)
{
    const settings::Schema& schema = *sheet.schema;
    const HfDraw& d = *frame.draw;
    const HfInput& in = *frame.input;
    const Published& v = sheet.seen;
    if (sheet.saved > 0.0f)
        sheet.saved -= frame.dt;
    const bool inGame = sheet.inMission.load();
    const bool dragging = (frame.flags & HMK_IN_DRAGGING) != 0;

    const float width = frame.width;
    const float pad = scale(16.0f);
    const float rowH = scale(26.0f);
    const float headH = scale(26.0f);
    const float ctlW = scale(92.0f);
    const float left = frame.left;
    const float right = left + width;
    const float ctlX = right - pad - ctlW;
    menu::clearBoxHit();
    menu::track(in);
    typeKeys(sheet, in);
    bool overEdit = false; // the mouse is on the number being typed into
    bool hit = false;      // the mouse is over a row this frame, so a press there doesn't drag

    const char* cardFirst = nullptr; // the hover card's first line and body, nullptr for none
    const char* cardBody = nullptr;
    char cardText[64];

    // the row waiting for a key takes any key but Esc (which closes the menu), a mouse button or a
    // lone modifier
    if (sheet.capture >= 0)
        for (uint32_t i = 0; i < in.key_count && i < 16; i++)
        {
            uint32_t key = in.keys[i];
            if (key == VK_ESCAPE || key == 0 || key > 254 || key == VK_LBUTTON ||
                key == VK_RBUTTON || key == VK_MBUTTON || key == VK_XBUTTON1 ||
                key == VK_XBUTTON2 || input::isModifier(key))
                continue;
            if (key == VK_ADD)
                key = VK_OEM_PLUS;
            if (key == VK_SUBTRACT)
                key = VK_OEM_MINUS;
            const settings::Setting& setting = schema.settings[sheet.capture];
            settings::word(sheet.draft, setting)[0] = key;
            if (setting.kind == settings::Kind::Combo)
                settings::word(sheet.draft, setting)[1] = input::modsDown();
            sheet.capture = -1;
            break;
        }
    const bool clicked = (in.pressed & HF_MOUSE_LEFT) != 0;
    float y = frame.top;
    for (uint32_t i = 0; i < schema.count; i++)
    {
        const settings::Setting& setting = schema.settings[i];
        const int row = static_cast<int>(i);
        if (setting.group != nullptr) // a header, the group's name on a line across the page
        {
            float hy = y + headH * 0.5f + scale(2.0f);
            float gx = left + pad + scale(18.0f);
            d.rect(left + pad,
                   hy,
                   left + pad + scale(10.0f),
                   hy + scale(1.0f),
                   HF_RGBA(90, 93, 98, 255),
                   0,
                   0.0f);
            float gw = d.text(gx,
                              hy,
                              setting.group,
                              scale(13.0f),
                              HF_FACE_TITLE,
                              HF_ALIGN_LEFT,
                              menu::kDim);
            d.rect(gx + gw + scale(8.0f), hy, right - pad, hy + scale(1.0f), menu::kLine, 0, 0.0f);
            y += headH;
        }
        const bool shared = (setting.flags & settings::kHostShared) != 0;
        const bool host = v.view.hostOn && shared; // the host's value while joined
        float y0 = y;
        float y1 = y + rowH;
        float cy = y + rowH * 0.5f;
        float by0 = cy - scale(10.0f);
        float by1 = cy + scale(10.0f);
        bool onRow = !dragging && isOver(in, left, y0, right, y1);
        if (onRow)
            hit = true;
        // the tip's card shows over the row up to its control, a gap short of it
        float nameX1 = ctlX - scale(6.0f);
        bool onName = onRow && in.x < nameX1;
        if (onName)
            d.rect(left + 1.0f, y0, nameX1, y1, menu::kHover, 0, 0.0f);
        char name[64];
        const bool edited = rowChanged(setting, sheet.draft, v.own); // not applied yet
        snprintf(name, sizeof name, edited ? "%s *" : "%s", setting.label);
        float label = d.text(left + scale(26.0f),
                             cy,
                             name,
                             scale(15.0f),
                             HF_FACE_BODY,
                             HF_ALIGN_LEFT,
                             host ? HF_RGBA(143, 146, 150, 255) : menu::kText);
        bool onCrown = false;
        if (shared)
        {
            float mx = left + scale(26.0f) + label + scale(14.0f);
            menu::sharedMark(d, mx, cy, sharedColour(v.view));
            onCrown = onRow && isOver(in,
                                      mx - scale(10.0f),
                                      cy - scale(9.0f),
                                      mx + scale(10.0f),
                                      cy + scale(9.0f));
        }
        if (onCrown)
        {
            cardFirst = sharedTitle(v.view);
            cardBody = sharedBody(v.view);
        }
        else if (onName)
        {
            lstrcpyA(cardText, "default ");
            rowDefault(sheet, setting, cardText + 8, static_cast<int>(sizeof cardText) - 8);
            cardFirst = cardText;
            cardBody = setting.tip;
        }
        if (inGame && (setting.flags & settings::kWaitsMission) != 0 && !host)
            d.text(ctlX - scale(8.0f),
                   cy,
                   "applied after the mission",
                   scale(11.0f),
                   HF_FACE_BODY,
                   HF_ALIGN_RIGHT,
                   menu::kFaint);
        char text[48];
        if (setting.kind == settings::Kind::Number)
        {
            uint32_t* value = settings::word(sheet.draft, setting);
            uint32_t lo = setting.min;
            uint32_t hi = setting.max;
            uint32_t shown = host ? *settings::word(v.host, setting) : *value;
            // wheel up over the row adds one
            if (onRow && !host && in.wheel != 0.0f)
            {
                sheet.wheelRest += in.wheel;
                for (; sheet.wheelRest >= 1.0f; sheet.wheelRest -= 1.0f)
                    if (*value < hi)
                        (*value)++;
                for (; sheet.wheelRest <= -1.0f; sheet.wheelRest += 1.0f)
                    if (*value > lo)
                        (*value)--;
            }
            if (menu::box(d,
                          in,
                          ctlX,
                          by0,
                          ctlX + scale(22.0f),
                          by1,
                          "-",
                          !host && *value > lo ? Look::Plain : Look::Off))
            {
                endEdit(sheet, true);
                if (*value > lo)
                    (*value)--;
            }
            if (menu::box(d,
                          in,
                          ctlX + scale(70.0f),
                          by0,
                          ctlX + ctlW,
                          by1,
                          "+",
                          !host && *value < hi ? Look::Plain : Look::Off))
            {
                endEdit(sheet, true);
                if (*value < hi)
                    (*value)++;
            }
            float nx0 = ctlX + scale(25.0f);
            float nx1 = ctlX + scale(67.0f);
            // the number's box gets an outline like a button's, and a click on it starts the typing
            bool hot = !host && isOver(in, nx0, by0, nx1, by1);
            bool held = false;
            const bool typing = sheet.editing == row;
            if (typing && hot)
                overEdit = true;
            if (!host && !dragging && menu::click(in, nx0, by0, nx1, by1, &held) && !typing)
            {
                endEdit(sheet, true);
                sheet.capture = -1;
                sheet.editing = row;
                sheet.typed[0] = 0;
            }
            HfColour line = hot ? menu::kHotLine : HF_RGBA(68, 71, 76, 255);
            if (typing)
                line = menu::kFocusLine;
            d.rect(nx0,
                   by0,
                   nx1,
                   by1,
                   held ? HF_RGBA(58, 61, 66, 255) : HF_RGBA(22, 23, 26, 255),
                   line,
                   typing ? 2.0f : 1.0f);
            if (typing)
                wsprintfA(text, "%s_", sheet.typed);
            else
                wsprintfA(text, "%u", shown);
            d.text((nx0 + nx1) * 0.5f,
                   cy,
                   text,
                   scale(13.0f),
                   HF_FACE_TITLE,
                   HF_ALIGN_CENTRE,
                   typing ? menu::kGold
                   : host ? HF_RGBA(108, 111, 116, 255)
                          : HF_RGBA(214, 214, 214, 255));
        }
        else if (setting.kind == settings::Kind::Toggle)
        {
            uint8_t* value = settings::flag(sheet.draft, setting);
            bool on = (host ? *settings::flag(v.host, setting) : *value) != 0;
            Look chosen = host ? Look::Host : Look::Chosen;
            Look other = host ? Look::Off : Look::Outline;
            if (menu::box(d, in, ctlX, by0, ctlX + scale(44.5f), by1, "off", on ? other : chosen) &&
                on)
            {
                *value = 0;
            }
            if (menu::box(d,
                          in,
                          ctlX + scale(47.5f),
                          by0,
                          ctlX + ctlW,
                          by1,
                          "on",
                          on ? chosen : other) &&
                !on)
            {
                *value = 1;
            }
        }
        else
        {
            const uint32_t* combo = settings::word(sheet.draft, setting);
            if (sheet.capture == row && setting.kind == settings::Kind::Combo)
            {
                // the modifiers held so far, like "ctrl + ..."
                uint32_t mods = input::modsDown();
                if (mods == 0)
                    lstrcpyA(text, "press a key");
                else
                    wsprintfA(text,
                              "%s%s%s...",
                              (mods & input::kCtrl) ? "ctrl + " : "",
                              (mods & input::kShift) ? "shift + " : "",
                              (mods & input::kAlt) ? "alt + " : "");
            }
            else if (sheet.capture == row)
                lstrcpyA(text, "press a key");
            else if (setting.kind == settings::Kind::Combo)
                input::comboName(combo[0], combo[1], text, sizeof text);
            else
                input::keyName(combo[0], text, sizeof text);
            if (menu::box(d,
                          in,
                          ctlX,
                          by0,
                          ctlX + ctlW,
                          by1,
                          text,
                          sheet.capture == row ? Look::Focus : Look::Plain))
            {
                endEdit(sheet, true);
                sheet.capture = sheet.capture == row ? -1 : row;
            }
        }
        y += rowH;
    }
    // a press anywhere but a box cancels the wait for a key, and one off the number ends the typing
    if (clicked && !menu::boxHit())
        sheet.capture = -1;
    if (clicked && !overEdit)
        endEdit(sheet, true);
    if (sheet.capture >= 0 || sheet.editing >= 0)
        out.flags |= HMK_OUT_CAPTURING;

    // the old file's note, then the legend and the buttons
    y += scale(14.0f);
    if (v.view.legacy)
        y = menu::wrap(d,
                       left + pad,
                       y,
                       width - 2.0f * pad,
                       sheet.legacyNote,
                       scale(12.0f),
                       HF_FACE_BODY,
                       menu::kNote,
                       true) +
            scale(8.0f);
    float fy0 = y;
    float fy1 = y + scale(22.0f);
    float fcy = y + scale(11.0f);
    if (anyShared(schema))
    {
        menu::sharedMark(d, left + pad + scale(7.0f), fcy, sharedColour(v.view));
        float legendW = d.text(left + pad + scale(18.0f),
                               fcy,
                               sharedTitle(v.view),
                               scale(12.0f),
                               HF_FACE_BODY,
                               HF_ALIGN_LEFT,
                               v.view.hostOn    ? HF_RGBA(185, 164, 99, 255)
                               : v.view.hosting ? HF_RGBA(112, 158, 204, 255)
                                                : menu::kDim);
        if (!dragging && isOver(in, left + pad, fy0, left + pad + scale(18.0f) + legendW, fy1))
        {
            cardFirst = sharedTitle(v.view);
            cardBody = sharedBody(v.view);
        }
    }
    bool changed = memcmp(sheet.draft, v.own, schema.size) != 0;
    // close
    float cx1 = right - pad;
    float cx0 = cx1 - scale(54.0f);
    // apply
    float ax1 = cx0 - scale(6.0f);
    float ax0 = ax1 - scale(58.0f);
    // defaults
    float dx1 = ax0 - scale(6.0f);
    float dx0 = dx1 - scale(70.0f);
    if (menu::box(d, in, cx0, fy0, cx1, fy1, "close", Look::Outline))
        out.flags |= HMK_OUT_CLOSE;
    if (menu::box(d,
                  in,
                  ax0,
                  fy0,
                  ax1,
                  fy1,
                  sheet.saved > 0.0f ? "saved" : "apply",
                  changed && !v.applyPending ? Look::Chosen : Look::Off))
    {
        AcquireSRWLockExclusive(&sheet.lock);
        memcpy(sheet.pending, sheet.draft, schema.size);
        sheet.applyPending = sheet.published.applyPending = true;
        ReleaseSRWLockExclusive(&sheet.lock);
        sheet.saved = 2.0f;
    }
    if (menu::box(d,
                  in,
                  dx0,
                  fy0,
                  dx1,
                  fy1,
                  "defaults",
                  memcmp(sheet.draft, schema.defaults, schema.size) != 0 ? Look::Outline
                                                                         : Look::Off))
        memcpy(sheet.draft, schema.defaults, schema.size);

    if (hit || menu::boxHit())
        out.flags |= HMK_OUT_ON_CONTROL;
    if (cardFirst != nullptr)
        menu::hoverCard(d, in, cardFirst, cardBody, false); // last, so it is over everything
}

} // namespace

void publish(Sheet& sheet, const void* own, const void* host, const View& view)
{
    AcquireSRWLockExclusive(&sheet.lock);
    memcpy(sheet.published.own, own, sheet.schema->size);
    memcpy(sheet.published.host, host, sheet.schema->size);
    sheet.published.view = view;
    sheet.published.view.legacy = view.legacy && sheet.legacyNote != nullptr;
    sheet.published.applyPending = sheet.applyPending;
    ReleaseSRWLockExclusive(&sheet.lock);
}

bool take(Sheet& sheet, void* draft)
{
    bool taken = false;
    AcquireSRWLockExclusive(&sheet.lock);
    if (sheet.applyPending)
    {
        memcpy(draft, sheet.pending, sheet.schema->size);
        sheet.applyPending = false;
        taken = true;
    }
    ReleaseSRWLockExclusive(&sheet.lock);
    return taken;
}

void shown(Sheet& sheet, bool now)
{
    sheet.capture = -1;
    sheet.editing = -1;
    if (!now)
        return;
    AcquireSRWLockShared(&sheet.lock);
    memcpy(sheet.draft, sheet.published.own, sheet.schema->size);
    ReleaseSRWLockShared(&sheet.lock);
    sheet.saved = 0.0f;
}

void frame(Sheet& sheet, const HmkPageIn* in, HmkPageOut* out)
{
    // a host of a newer kit hands larger structs, and only version 1's fields are used
    if (in == nullptr || out == nullptr || in->size < HMK_PAGE_IN_BYTES_1 ||
        out->size < HMK_PAGE_OUT_BYTES_1)
        return;
    menu::setScale(in->scale);
    if ((in->flags & HMK_IN_MEASURE) != 0)
        measure(sheet, *in, *out);
    else
        draw(sheet, *in, *out);
}

} // namespace hmk::sheet
