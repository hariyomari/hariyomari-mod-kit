#include "hmk_frame.hpp"

#include "hmk.hpp"
#include "hmk_hub.hpp"
#include "hmk_menu.hpp"
#include "hmk_shared.hpp"

#include <windows.h>

namespace hmk::frame
{

namespace
{

using menu::isOver;
using menu::scale;

constexpr float kListWidth = 190.0f;  // before the menu's size
constexpr float kListSeconds = 0.15f; // the list's way out or in
constexpr float kListEnd = 0.001f;
constexpr uint32_t kEntriesMax = 64u;
constexpr HfColour kEntryHeld = HF_RGBA(44, 47, 52, 255); // an entry pressed and held

// Render thread.
// how far the menu was dragged from the middle
float moveX;
float moveY;
bool dragging; // being dragged by an empty place of its box
// the mouse's place when the drag began, less the move
float grabX;
float grabY;
float listOut;          // how far the list is out, 0 to 1
bool listSnap;          // the screen just opened, so the list starts where it rests
const HmkPage* showing; // the page that was told it is shown, or nullptr
float boxHeight;        // the box's height at the last frame

// The pages the list offers this frame. The mods' come first, in the order of their slots, then
// the menu's own.
struct Entries
{
    const HmkPage* pages[kEntriesMax + 1];
    uint32_t select[kEntriesMax + 1]; // what HmkHub::selected holds for each
    uint32_t count;
    uint32_t mods; // how many of them are mods' pages
};

void collect(const HmkHub& hub, Entries& entries)
{
    entries.count = 0;
    for (uint32_t i = 0; i < hub.slot_count && entries.count < kEntriesMax; i++)
    {
        const HmkSlot* s = hub::slot(i);
        if (hub::load(s->state) != HMK_SLOT_LIVE)
            continue;
        // a page of a newer kit is larger, and only the fields known here are read
        const HmkPage* page = s->page;
        if (page == nullptr || page->size < HMK_PAGE_BYTES_1 || page->frame == nullptr)
            continue;
        entries.pages[entries.count] = page;
        entries.select[entries.count] = i + 1;
        entries.count++;
    }
    entries.mods = entries.count;
    entries.pages[entries.count] = &shared::page();
    entries.select[entries.count] = HMK_SELECT_MENU;
    entries.count++;
}

const char* text(const char* given)
{
    return given != nullptr ? given : "";
}

void tell(const HmkPage* page, int shown)
{
    if (page != nullptr && page->shown != nullptr)
        page->shown(page->user, shown);
}

// Tells the page that went out of view, when its mod still runs, and the one that came in.
void show(const Entries& entries, const HmkPage* page)
{
    if (page == showing)
        return;
    for (uint32_t i = 0; i < entries.count; i++)
        if (entries.pages[i] == showing)
            tell(showing, 0);
    showing = page;
    tell(page, 1);
}

// Where a list entry that begins at y ends, with its title wrapped to the list's width.
float entryEnd(const HfDraw& d, const char* title, float y)
{
    return menu::wrap(d,
                      0,
                      y + scale(3.0f),
                      scale(kListWidth) - 2.0f * scale(16.0f),
                      title,
                      scale(15.0f),
                      HF_FACE_BODY,
                      0,
                      false) +
           scale(3.0f);
}

// What the list took from the mouse this frame.
struct ListUse
{
    uint32_t pressed; // the entry pressed, or the number of entries
    bool onEntry;     // the mouse is on an entry, so a press there drags nothing
    // the hover card, nullptr for none
    const char* cardFirst;
    const char* cardBody;
    bool cardLight;
    float bottom; // the list's lower edge
};

// Draws a line across the list at y.
void rule(const HfDraw& d, float panel, float y)
{
    const float pad = scale(16.0f);
    d.rect(panel + pad,
           y + scale(5.0f),
           panel + scale(kListWidth) - pad,
           y + scale(6.0f),
           menu::kLine,
           0,
           0.0f);
}

// The list, `out` wide at the box's left edge and as tall as the box, or as its entries when they
// need more.
ListUse drawList(const HfDraw& d,
                 const HfInput& in,
                 const Entries& entries,
                 uint32_t current,
                 float out,
                 float left,
                 float top,
                 float bottom,
                 float titleH)
{
    static char kitCard[48];
    const float width = scale(kListWidth);
    const float pad = scale(16.0f);
    const float inset = scale(8.0f);
    const float size = scale(15.0f);
    const float panel = left - out; // the list's left edge, which moves
    // the room of a line across the list
    const float ruleH = scale(11.0f);
    const float gap = scale(2.0f);
    ListUse use = {
        .pressed = entries.count,
        .onEntry = false,
        .cardFirst = nullptr,
        .cardBody = nullptr,
        .cardLight = false,
        .bottom = bottom,
    };
    float end = top + titleH + ruleH;
    for (uint32_t i = 0; i < entries.count; i++)
        end = entryEnd(d, text(entries.pages[i]->title), end) + gap;
    end += (entries.mods != 0 ? ruleH : 0.0f) + scale(6.0f);
    if (bottom < end)
        bottom = end;
    use.bottom = bottom;
    d.rect(panel, top, left, bottom, menu::kPanel, menu::kPanelLine, 1.0f);
    d.clip_push(panel, top, left, bottom);
    const bool onList = !dragging && isOver(in, panel, top, left, bottom);

    // the header, in the face of the box's title, with the kit's version on its hover card
    const char* header = "mod settings";
    const float ty = top + scale(25.0f);
    const float headerW = d.text_width(header, size, HF_FACE_TITLE);
    const float mid = panel + width * 0.5f;
    d.text(mid, ty, header, size, HF_FACE_TITLE, HF_ALIGN_CENTRE, menu::kTitle);
    if (onList && isOver(in,
                         mid - headerW * 0.5f - scale(2.0f),
                         ty - scale(11.0f),
                         mid + headerW * 0.5f + scale(2.0f),
                         ty + scale(11.0f)))
    {
        wsprintfA(kitCard, "hariyomari mod kit %s", kVersion);
        use.cardFirst = kitCard;
        use.cardLight = true;
    }
    float y = top + titleH;
    rule(d, panel, y - ruleH);
    for (uint32_t i = 0; i < entries.count; i++)
    {
        const HmkPage& page = *entries.pages[i];
        if (i == entries.mods && i != 0)
        {
            rule(d, panel, y);
            y += ruleH;
        }
        const char* title = text(page.title);
        const bool chosen = i == current;
        const float y1 = entryEnd(d, title, y);
        const bool over = onList && isOver(in, panel + inset, y, panel + width - inset, y1);
        bool held = false;
        if (!dragging && menu::click(in, panel + inset, y, panel + width - inset, y1, &held) &&
            !chosen)
            use.pressed = i;
        if (chosen)
            d.rect(panel + inset, y, panel + width - inset, y1, menu::kChosen, menu::kChosen, 1.0f);
        else if (held)
            d.rect(panel + inset, y, panel + width - inset, y1, kEntryHeld, 0, 0.0f);
        else if (over)
            d.rect(panel + inset, y, panel + width - inset, y1, menu::kHover, 0, 0.0f);
        menu::wrap(d,
                   panel + pad,
                   y + scale(3.0f),
                   width - 2.0f * pad,
                   title,
                   size,
                   HF_FACE_BODY,
                   chosen ? menu::kChosenInk : menu::kText,
                   true);
        if (over)
        {
            use.onEntry = true;
            // the mod's id in bold over its summary, which a page of version 1 has
            const char* id = text(page.id);
            const char* summary = text(page.summary);
            use.cardFirst = id[0] ? id : title;
            use.cardBody = summary[0] ? summary : nullptr;
        }
        y = y1 + gap;
    }
    d.clip_pop();
    return use;
}

} // namespace

int draw(void*, const HfDraw* d, const HfInput* in, float dt)
{
    // a mod that hosts no more draws nothing while its screen closes
    if (in->closing || !hub::hosting())
        return 0;
    HmkHub& hub = *hub::registry();
    const float size = static_cast<float>(hub::load(hub.menu_size)) / 100.0f;
    menu::setScale(size);
    menu::track(*in);

    // the page chosen in the list, or the first when its mod is gone
    Entries entries;
    collect(hub, entries);
    const uint32_t selected = hub::load(hub.selected);
    uint32_t current = 0;
    for (uint32_t i = 0; i < entries.count; i++)
        if (entries.select[i] == selected)
            current = i;
    const HmkPage& page = *entries.pages[current];
    const bool turned = showing != nullptr && showing != &page;
    show(entries, &page);

    HmkPageIn pageIn{};
    HmkPageOut pageOut{};
    pageIn.size = sizeof pageIn;
    pageIn.version = HMK_HUB_VERSION;
    pageIn.dt = dt;
    pageIn.draw = d;
    pageIn.input = in;
    pageIn.scale = size;

    // as tall as its page, in the middle of the screen
    const float width = scale(460.0f);
    const float titleH = scale(44.0f);
    pageIn.flags = HMK_IN_MEASURE;
    pageIn.width = width;
    pageOut.size = sizeof pageOut;
    page.frame(page.user, &pageIn, &pageOut);
    const float height = titleH + pageOut.height;
    // another page of the list leaves the box's top where it was, so the list stays under the mouse
    if (turned)
        moveY += (height - boxHeight) * 0.5f;
    boxHeight = height;
    // the list slides out from under the box's left edge, eased at both ends
    const uint32_t list = hub::load(hub.list);
    const bool listOpen = list != HMK_LIST_CLOSED;
    if (listSnap)
        listOut = listOpen ? 1.0f : 0.0f;
    else
        listOut += (listOpen ? dt : -dt) / kListSeconds;
    listSnap = false;
    // the steps don't add up to exactly 1, so the ends are met a little early
    listOut = listOut < kListEnd ? 0.0f : listOut > 1.0f - kListEnd ? 1.0f : listOut;
    const float out = scale(kListWidth) * listOut * listOut * (3.0f - 2.0f * listOut);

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
    // a drag stops where the list still fits, so the way back starts at once
    float minX = dragging ? out - maxX : -maxX;
    if (minX > maxX)
        minX = maxX;
    moveX = moveX < minX ? minX : moveX > maxX ? maxX : moveX;
    moveY = moveY < -maxY ? -maxY : moveY > maxY ? maxY : moveY;

    float left = (d->width - width) * 0.5f + moveX;
    if (left < out)
        left = out; // the box makes room for the list at the screen's edge
    const float right = left + width;
    const float top = (d->height - height) * 0.5f + moveY;
    const float bottom = top + height;
    // the dim over the game
    d->rect(0.0f, 0.0f, d->width, d->height, HF_RGBA(0, 0, 0, 107), 0, 0.0f);
    ListUse listUse = {
        .pressed = entries.count,
        .onEntry = false,
        .cardFirst = nullptr,
        .cardBody = nullptr,
        .cardLight = false,
        .bottom = bottom,
    };
    if (out > 0.0f)
        listUse = drawList(*d, *in, entries, current, out, left, top, bottom, titleH);
    d->rect(left, top, right, bottom, menu::kPanel, menu::kPanelLine, 1.0f);

    // the arrow that opens and closes the list
    const float ty = top + scale(25.0f);
    const float ax0 = left + scale(8.0f);
    const float ay0 = ty - scale(12.0f);
    const float ax1 = left + scale(32.0f);
    const float ay1 = ty + scale(12.0f);
    const bool onArrow = !dragging && isOver(*in, ax0, ay0, ax1, ay1);
    bool arrowHeld = false;
    if (!dragging && menu::click(*in, ax0, ay0, ax1, ay1, &arrowHeld))
        hub::store(hub.list, listOpen ? HMK_LIST_CLOSED : HMK_LIST_OPEN);
    if (arrowHeld)
        d->rect(ax0, ay0, ax1, ay1, kEntryHeld, 0, 0.0f);
    d->text(left + scale(20.0f),
            ty,
            listOpen ? "<" : ">",
            scale(15.0f),
            HF_FACE_TITLE,
            HF_ALIGN_CENTRE,
            onArrow ? menu::kTitle : menu::kDim);

    // the title and the version, centred together
    const char* card = nullptr; // the hover card's line, nullptr for none
    const char* title = text(page.title);
    const char* version = text(page.mod_version);
    const char* released = text(page.released);
    const char* id = text(page.id);
    float titleW = d->text_width(title, scale(18.0f), HF_FACE_TITLE);
    float versionW = version[0] ? d->text_width(version, scale(13.0f), HF_FACE_BODY) : 0.0f;
    float gap = version[0] ? scale(8.0f) : 0.0f;
    float tx = (left + right - titleW - gap - versionW) * 0.5f;
    d->text(tx, ty, title, scale(18.0f), HF_FACE_TITLE, HF_ALIGN_LEFT, menu::kTitle);
    if (id[0] && !dragging &&
        isOver(*in,
               tx - scale(2.0f),
               ty - scale(11.0f),
               tx + titleW + scale(2.0f),
               ty + scale(11.0f)))
        card = id; // the title's hover card shows the mod's id
    if (version[0])
    {
        float vx = tx + titleW + gap;
        d->text(vx,
                ty + scale(1.5f),
                version,
                scale(13.0f),
                HF_FACE_BODY,
                HF_ALIGN_LEFT,
                menu::kFaint);
        if (released[0] && !dragging &&
            isOver(*in,
                   vx - scale(2.0f),
                   ty - scale(9.0f),
                   vx + versionW + scale(2.0f),
                   ty + scale(9.0f)))
            card = released;
    }

    pageIn.flags = dragging ? HMK_IN_DRAGGING : 0;
    pageIn.left = left;
    pageIn.top = top + titleH;
    pageOut = {};
    pageOut.size = sizeof pageOut;
    page.frame(page.user, &pageIn, &pageOut);
    hub::store(hub.capturing, (pageOut.flags & HMK_OUT_CAPTURING) != 0);
    if ((pageOut.flags & HMK_OUT_CLOSE) != 0)
        hub::show(false);

    // a press on the box or the list that no row, box, entry or arrow took drags them, which is
    // known only now, with everything drawn
    const bool onBox =
        isOver(*in, left, top, right, bottom) && !(pageOut.flags & HMK_OUT_ON_CONTROL) && !onArrow;
    const bool onList =
        out > 0.0f && isOver(*in, left - out, top, left, listUse.bottom) && !listUse.onEntry;
    if (!dragging && (in->pressed & HF_MOUSE_LEFT) && (onBox || onList))
    {
        dragging = true;
        // from where the box is drawn, which is not its own place while it makes room for the list
        moveX = left - (d->width - width) * 0.5f;
        grabX = in->x - moveX;
        grabY = in->y - moveY;
    }
    // in the regular face, dimmed. Last, so it is over everything
    if (card != nullptr)
        menu::hoverCard(*d, *in, card, nullptr, true);
    else if (listUse.cardFirst != nullptr && !dragging)
        menu::hoverCard(*d, *in, listUse.cardFirst, listUse.cardBody, listUse.cardLight);
    // the page pressed in the list is the next frame's
    if (listUse.pressed < entries.count)
        hub::store(hub.selected, entries.select[listUse.pressed]);
    return 1;
}

void opened(void*, int open)
{
    HmkHub& hub = *hub::registry();
    // a mod that hosts no more leaves the registry alone when its screen closes
    if (!hub::hosting())
        return;
    hub::store(hub.open, open != 0);
    if (open)
    {
        listSnap = true;
        showing = nullptr; // the first frame tells its page
        return;
    }
    hub::store(hub.capturing, 0);
    Entries entries;
    collect(hub, entries);
    show(entries, nullptr);
}

} // namespace hmk::frame
