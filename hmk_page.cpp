#include "hmk_page.hpp"

#include "hmk.hpp"
#include "hmk_input.hpp"
#include "hmk_menu.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace hmk::page
{

namespace
{

using menu::isOver;
using menu::Look;
using menu::scale;

// ---- between the frame and a page ----
//
// The frame is the dim over the game, the box, the title with the version, and the dragging. A
// page is what the box holds. The frame knows a page only by a PageCall, and everything the two
// say to each other is in PageIn and PageOut.

enum class Pass : uint32_t
{
    Open,    // the screen opened, before its first frame
    Measure, // once a frame, before the frame draws its box
    Draw,    // once a frame, after Measure
};

struct PageIn
{
    Pass pass;
    const HfDraw* draw; // nullptr in Open
    const HfInput* input;
    float dt;
    // In Draw, the page's left and top edge and its width. In Measure only the width is set, and
    // `top` is how far under the box's top the page starts.
    float left;
    float top;
    float width;
    bool dragging; // the frame is being dragged, so nothing is under the mouse
    // Closes the screen. The page calls it at the press, which keeps screen_show ahead of the draw
    // calls that follow the close box. It sets PageOut::close as well.
    void (*close)();
};

struct PageOut
{
    float bottom;   // from Measure, the y under the page's last line, counted from PageIn::top
    bool onControl; // from Draw, the mouse is over a row or a box, so a press there drags nothing
    bool capturing; // from Draw, a row waits for a key, so the hotkey must not close the screen
    bool close;     // from Draw, close was pressed
};

using PageCall = void (*)(const PageIn& frame, PageOut& out);

// ---- state ----

// Set by add at init, before the screen exists, and only read after.
Spec spec;
HfScreen screen; // HellForge copies only its name, so it stays
int screenId;    // add_screen's id, 0 when there is no page
const char* frameTitle;
PageCall framePage;

// Written by one thread and read by the other. The render thread writes the first two and the
// game thread the third.
std::atomic<bool> isOpen;    // between opened(1) and opened(0)
std::atomic<bool> capturing; // a key row waits for a key, so the hotkey doesn't close the page
std::atomic<bool> inMission; // a mission or its loading

// Under `lock`. The game thread writes `published` and takes `pending`. The render thread copies
// `published` shared, and on Apply writes `pending` and both flags exclusive.
struct Published
{
    alignas(8) uint8_t own[settings::kSettingsMax]; // the player's own, saved
    alignas(
        8) uint8_t host[settings::kSettingsMax]; // the host's values in the kHostShared settings
    View view;
    bool applyPending;
};
SRWLOCK lock = SRWLOCK_INIT;
Published published;
alignas(8) uint8_t pending[settings::kSettingsMax]; // the draft Apply handed over
bool applyPending;

// Game thread.
uint32_t hotKey;
uint32_t hotMods;
bool hotWas; // the hotkey was down at the last tick

// Render thread, the frame.
// how far the menu was dragged from the middle
float moveX;
float moveY;
bool dragging; // being dragged by its title line
// the mouse's place when the drag began, less the move
float grabX;
float grabY;

// Render thread, the page.
Published seen;                                   // `published` as it was at this frame's Measure
alignas(8) uint8_t draft[settings::kSettingsMax]; // what the rows edit
int capture = -1;                                 // the key row waiting for a key, or -1
float saved;                                      // seconds "saved" still shows
float wheelRest; // the part of a wheel notch left over on a number row

// ---- the page ----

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
void rowDefault(const settings::Setting& setting, char* out, int size)
{
    const void* s = spec.schema->defaults;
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

void pageOpen()
{
    AcquireSRWLockShared(&lock);
    memcpy(draft, published.own, spec.schema->size);
    ReleaseSRWLockShared(&lock);
    capture = -1;
    saved = 0.0f;
}

// As tall as its rows.
void pageMeasure(const PageIn& frame, PageOut& out)
{
    const settings::Schema& schema = *spec.schema;
    const HfDraw& d = *frame.draw;
    AcquireSRWLockShared(&lock);
    seen = published;
    ReleaseSRWLockShared(&lock);
    const float pad = scale(16.0f);
    const float rowH = scale(26.0f);
    const float headH = scale(26.0f);
    float noteH = 0.0f;
    if (seen.view.legacy)
        noteH = menu::wrap(d,
                           0,
                           0,
                           frame.width - 2.0f * pad,
                           spec.legacyNote,
                           scale(12.0f),
                           HF_FACE_BODY,
                           0,
                           false) +
                scale(8.0f);
    uint32_t groups = 0;
    for (uint32_t i = 0; i < schema.count; i++)
        if (schema.settings[i].group != nullptr)
            groups++;
    out.bottom = frame.top + static_cast<float>(groups) * headH +
                 static_cast<float>(schema.count) * rowH + scale(14.0f) + noteH + scale(22.0f) +
                 scale(12.0f);
}

void pageDraw(const PageIn& frame, PageOut& out)
{
    const settings::Schema& schema = *spec.schema;
    const HfDraw& d = *frame.draw;
    const HfInput& in = *frame.input;
    const Published& v = seen;
    if (saved > 0.0f)
        saved -= frame.dt;
    const bool inGame = inMission.load();

    const float width = frame.width;
    const float pad = scale(16.0f);
    const float rowH = scale(26.0f);
    const float headH = scale(26.0f);
    const float ctlW = scale(92.0f);
    const float left = frame.left;
    const float right = left + width;
    const float ctlX = right - pad - ctlW;
    menu::clearBoxHit();
    bool hit = false; // the mouse is over a row this frame, so a press there doesn't drag

    const char* cardFirst = nullptr; // the hover card's first line and body, nullptr for none
    const char* cardBody = nullptr;
    char cardText[64];

    // the row waiting for a key takes any key but Esc (which closes the menu), a mouse button or a
    // lone modifier
    if (capture >= 0)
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
            const settings::Setting& setting = schema.settings[capture];
            settings::word(draft, setting)[0] = key;
            if (setting.kind == settings::Kind::Combo)
                settings::word(draft, setting)[1] = input::modsDown();
            capture = -1;
            break;
        }
    const bool clicked = (in.pressed & HF_MOUSE_LEFT) != 0;
    bool used = false;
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
        bool onRow = !frame.dragging && isOver(in, left, y0, right, y1);
        if (onRow)
            hit = true;
        // the tip's card shows over the row up to its control, a gap short of it
        float nameX1 = ctlX - scale(6.0f);
        bool onName = onRow && in.x < nameX1;
        if (onName)
            d.rect(left + 1.0f, y0, nameX1, y1, HF_RGBA(29, 31, 35, 255), 0, 0.0f);
        char name[64];
        const bool edited = rowChanged(setting, draft, v.own); // not applied yet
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
            menu::sharedMark(d, mx, cy, host ? menu::kGold : menu::kFaint);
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
            rowDefault(setting, cardText + 8, static_cast<int>(sizeof cardText) - 8);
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
            uint32_t* value = settings::word(draft, setting);
            uint32_t lo = setting.min;
            uint32_t hi = setting.max;
            uint32_t shown = host ? *settings::word(v.host, setting) : *value;
            // wheel up over the row adds one
            if (onRow && !host && in.wheel != 0.0f)
            {
                wheelRest += in.wheel;
                for (; wheelRest >= 1.0f; wheelRest -= 1.0f)
                    if (*value < hi)
                        (*value)++;
                for (; wheelRest <= -1.0f; wheelRest += 1.0f)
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
                (*value)--;
                used = true;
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
                (*value)++;
                used = true;
            }
            float nx0 = ctlX + scale(25.0f);
            float nx1 = ctlX + scale(67.0f);
            // the number's box gets an outline like a button's
            bool hot = !host && isOver(in, nx0, by0, nx1, by1);
            d.rect(nx0,
                   by0,
                   nx1,
                   by1,
                   HF_RGBA(22, 23, 26, 255),
                   hot ? menu::kHotLine : HF_RGBA(68, 71, 76, 255),
                   1.0f);
            wsprintfA(text, "%u", shown);
            d.text((nx0 + nx1) * 0.5f,
                   cy,
                   text,
                   scale(13.0f),
                   HF_FACE_TITLE,
                   HF_ALIGN_CENTRE,
                   host ? HF_RGBA(108, 111, 116, 255) : HF_RGBA(214, 214, 214, 255));
        }
        else if (setting.kind == settings::Kind::Toggle)
        {
            uint8_t* value = settings::flag(draft, setting);
            bool on = (host ? *settings::flag(v.host, setting) : *value) != 0;
            Look chosen = host ? Look::Host : Look::Chosen;
            Look other = host ? Look::Off : Look::Outline;
            if (menu::box(d, in, ctlX, by0, ctlX + scale(44.5f), by1, "off", on ? other : chosen) &&
                on)
            {
                *value = 0;
                used = true;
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
                used = true;
            }
        }
        else
        {
            const uint32_t* combo = settings::word(draft, setting);
            if (capture == row && setting.kind == settings::Kind::Combo)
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
            else if (capture == row)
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
                          capture == row ? Look::Focus : Look::Plain))
            {
                capture = capture == row ? -1 : row;
                used = true;
            }
        }
        y += rowH;
    }
    if (clicked && !used)
        capture = -1; // a click elsewhere cancels the wait for a key
    out.capturing = capture >= 0;

    // the old file's note, then the legend and the buttons
    y += scale(14.0f);
    if (v.view.legacy)
        y = menu::wrap(d,
                       left + pad,
                       y,
                       width - 2.0f * pad,
                       spec.legacyNote,
                       scale(12.0f),
                       HF_FACE_BODY,
                       menu::kNote,
                       true) +
            scale(8.0f);
    float fy0 = y;
    float fy1 = y + scale(22.0f);
    float fcy = y + scale(11.0f);
    menu::sharedMark(d, left + pad + scale(7.0f), fcy, v.view.hostOn ? menu::kGold : menu::kFaint);
    float legendW = d.text(left + pad + scale(18.0f),
                           fcy,
                           sharedTitle(v.view),
                           scale(12.0f),
                           HF_FACE_BODY,
                           HF_ALIGN_LEFT,
                           v.view.hostOn ? HF_RGBA(185, 164, 99, 255) : menu::kDim);
    if (!frame.dragging && isOver(in, left + pad, fy0, left + pad + scale(18.0f) + legendW, fy1))
    {
        cardFirst = sharedTitle(v.view);
        cardBody = sharedBody(v.view);
    }
    bool changed = memcmp(draft, v.own, schema.size) != 0;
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
    {
        out.close = true;
        frame.close();
    }
    if (menu::box(d,
                  in,
                  ax0,
                  fy0,
                  ax1,
                  fy1,
                  saved > 0.0f ? "saved" : "apply",
                  changed && !v.applyPending ? Look::Chosen : Look::Off))
    {
        AcquireSRWLockExclusive(&lock);
        memcpy(pending, draft, schema.size);
        applyPending = published.applyPending = true;
        ReleaseSRWLockExclusive(&lock);
        saved = 2.0f;
    }
    if (menu::box(d,
                  in,
                  dx0,
                  fy0,
                  dx1,
                  fy1,
                  "defaults",
                  memcmp(draft, schema.defaults, schema.size) != 0 ? Look::Outline : Look::Off))
        memcpy(draft, schema.defaults, schema.size);

    out.onControl = hit || menu::boxHit();
    if (cardFirst != nullptr)
        menu::hoverCard(d, in, cardFirst, cardBody, false); // last, so it is over everything
}

void settingsPage(const PageIn& frame, PageOut& out)
{
    switch (frame.pass)
    {
        case Pass::Open:
            pageOpen();
            break;
        case Pass::Measure:
            pageMeasure(frame, out);
            break;
        case Pass::Draw:
            pageDraw(frame, out);
            break;
    }
}

// ---- the frame ----

void closeScreen()
{
    api()->screen_show(mod(), screenId, 0);
}

int frameDraw(void*, const HfDraw* d, const HfInput* in, float dt)
{
    if (in->closing)
        return 0;
    PageIn pageIn{};
    PageOut pageOut{};
    pageIn.draw = d;
    pageIn.input = in;
    pageIn.dt = dt;
    pageIn.close = closeScreen;

    // as tall as its page, in the middle of the screen
    const float width = scale(460.0f);
    const float titleH = scale(44.0f);
    pageIn.pass = Pass::Measure;
    pageIn.top = titleH;
    pageIn.width = width;
    framePage(pageIn, pageOut);
    const float height = pageOut.bottom;
    // dragged by its title line, and kept on the screen
    if (dragging && !(in->down & HF_MOUSE_LEFT))
        dragging = false;
    if (dragging)
    {
        moveX = in->x - grabX;
        moveY = in->y - grabY;
    }
    float maxX = (d->width - width) * 0.5f;
    float maxY = (d->height - height) * 0.5f;
    if (maxX < 0.0f)
        maxX = 0.0f;
    if (maxY < 0.0f)
        maxY = 0.0f;
    moveX = moveX < -maxX ? -maxX : moveX > maxX ? maxX : moveX;
    moveY = moveY < -maxY ? -maxY : moveY > maxY ? maxY : moveY;
    const float left = (d->width - width) * 0.5f + moveX;
    const float right = left + width;
    const float top = (d->height - height) * 0.5f + moveY;
    const float bottom = top + height;
    // the dim over the game
    d->rect(0.0f, 0.0f, d->width, d->height, HF_RGBA(0, 0, 0, 107), 0, 0.0f);
    d->rect(left, top, right, bottom, HF_RGBA(12, 13, 15, 240), HF_RGBA(44, 46, 50, 255), 1.0f);

    // the title and the version, centred together
    const char* card = nullptr;         // the hover card's line, nullptr for none
    const Manifest& about = manifest(); // version, release date and id, "" when unknown
    float titleW = d->text_width(frameTitle, scale(18.0f), HF_FACE_TITLE);
    float versionW =
        about.version[0] ? d->text_width(about.version, scale(13.0f), HF_FACE_BODY) : 0.0f;
    float gap = about.version[0] ? scale(8.0f) : 0.0f;
    float tx = (left + right - titleW - gap - versionW) * 0.5f;
    float ty = top + scale(25.0f);
    d->text(tx, ty, frameTitle, scale(18.0f), HF_FACE_TITLE, HF_ALIGN_LEFT, menu::kTitle);
    if (about.id[0] && !dragging &&
        isOver(*in,
               tx - scale(2.0f),
               ty - scale(11.0f),
               tx + titleW + scale(2.0f),
               ty + scale(11.0f)))
        card = about.id; // the title's hover card shows the mod's id
    if (about.version[0])
    {
        float vx = tx + titleW + gap;
        d->text(vx,
                ty + scale(1.5f),
                about.version,
                scale(13.0f),
                HF_FACE_BODY,
                HF_ALIGN_LEFT,
                menu::kFaint);
        if (about.released[0] && !dragging &&
            isOver(*in,
                   vx - scale(2.0f),
                   ty - scale(9.0f),
                   vx + versionW + scale(2.0f),
                   ty + scale(9.0f)))
            card = about.released;
    }

    pageIn.pass = Pass::Draw;
    pageIn.left = left;
    pageIn.top = top + titleH;
    pageIn.dragging = dragging;
    framePage(pageIn, pageOut);
    capturing.store(pageOut.capturing);

    // a press on the menu that no row or box took drags it, which is known only now, with
    // everything drawn
    if (!dragging && (in->pressed & HF_MOUSE_LEFT) && isOver(*in, left, top, right, bottom) &&
        !pageOut.onControl)
    {
        dragging = true;
        grabX = in->x - moveX;
        grabY = in->y - moveY;
    }
    // in the regular face, dimmed. Last, so it is over everything
    if (card != nullptr)
        menu::hoverCard(*d, *in, card, nullptr, true);
    return 1;
}

void frameOpened(void*, int open)
{
    isOpen.store(open != 0);
    if (!open)
    {
        capturing.store(false);
        return;
    }
    PageIn pageIn{};
    PageOut pageOut{};
    pageIn.pass = Pass::Open;
    framePage(pageIn, pageOut);
}

} // namespace

bool add(const Spec& given)
{
    if (!HMK_HAS(screen_show))
    {
        log("no settings menu (HellForge without screens over the game): "
            "the settings file still works");
        return false;
    }
    if (given.schema->size > settings::kSettingsMax)
    {
        log("no settings menu (%s has %u bytes of settings and the kit takes %u)",
            given.schema->title,
            given.schema->size,
            settings::kSettingsMax);
        return false;
    }
    manifest(); // reads the manifest now, so the frame's draw never does
    spec = given;
    frameTitle = spec.title;
    framePage = settingsPage;
    screen = {};
    screen.size = sizeof(HfScreen);
    screen.name = spec.screenName;
    screen.flags = HF_SCREEN_MODAL;
    screen.draw = frameDraw;
    screen.opened = frameOpened;
    screenId = api()->add_screen(mod(), &screen);
    if (screenId == 0)
        log("no settings menu (the screen was refused; modloader.log says why)");
    return screenId != 0;
}

void hotkey(uint32_t key, uint32_t mods)
{
    hotKey = key;
    hotMods = mods;
}

void publish(const void* own, const void* host, const View& view)
{
    if (screenId == 0)
        return;
    AcquireSRWLockExclusive(&lock);
    memcpy(published.own, own, spec.schema->size);
    memcpy(published.host, host, spec.schema->size);
    published.view = view;
    published.view.legacy = view.legacy && spec.legacyNote != nullptr;
    published.applyPending = applyPending;
    ReleaseSRWLockExclusive(&lock);
}

void inGame(bool now)
{
    inMission.store(now);
}

bool take(void* out)
{
    bool taken = false;
    AcquireSRWLockExclusive(&lock);
    if (applyPending)
    {
        memcpy(out, pending, spec.schema->size);
        applyPending = false;
        taken = true;
    }
    ReleaseSRWLockExclusive(&lock);
    return taken;
}

// The hotkey opens or closes the page when exactly its modifiers are held.
void tick()
{
    if (screenId == 0)
        return;
    const bool down =
        input::gameFocused() && input::keyDown(hotKey) && input::modsDown() == hotMods;
    if (down && !hotWas && !capturing.load())
        api()->screen_show(mod(), screenId, isOpen.load() ? 0 : 1);
    hotWas = down;
}

} // namespace hmk::page
