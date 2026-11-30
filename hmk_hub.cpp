#include "hmk_hub.hpp"

#include "hmk.hpp"
#include "hmk_frame.hpp"
#include "hmk_input.hpp"
#include "hmk_shared.hpp"

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace hmk::hub
{

namespace
{

static_assert(sizeof(HmkHub) == HMK_HUB_HEADER_BYTES_1, "the registry's header has a fixed size");
static_assert(sizeof(HmkSlot) == HMK_SLOT_BYTES_1, "a slot has a fixed size");
static_assert(sizeof(HmkHub) + HMK_HUB_SLOTS * sizeof(HmkSlot) <= HMK_HUB_BYTES);
static_assert(offsetof(HmkSlot, page) % alignof(void*) == 0);
// version 1 ends at these fields, whatever comes after them
static_assert(offsetof(HmkPageIn, scale) + sizeof(float) == HMK_PAGE_IN_BYTES_1);
static_assert(offsetof(HmkPageOut, height) + sizeof(float) == HMK_PAGE_OUT_BYTES_1);
static_assert(offsetof(HmkPage, summary) + sizeof(void*) == HMK_PAGE_BYTES_1);

constexpr uint32_t kReadyWaitMs = 200u;
constexpr uint32_t kWatched = 64u; // the most slots the host watches

// Set by join and add at init, and only read after.
HANDLE mapping;
HmkHub* hub;     // the registry, nullptr until joined
HfScreen screen; // HellForge copies only its name, so it stays
int screenId;
const HmkPage* ownPage; // what this mod's slot holds

// This mod's slot, or -1. Written at init, by the game thread and when the mod is taken out.
std::atomic<int> mine{-1};
// The mod has a page and was not taken out, so a slot the host freed is taken again.
std::atomic<bool> wanted{false};

// Game thread.
uint32_t hostSeen; // the host at the last tick, and its tick count then
uint32_t hostTicks;
uint32_t hostStale; // ticks of this mod since the host's count last moved
bool wasHost;
bool keyWas; // the menu's key was down at the last tick
// The host's. Each slot's tick count at the last tick, and this mod's ticks since it last moved.
uint32_t slotTicks[kWatched];
uint32_t slotStale[kWatched];

// A mod that was taken out without leaving keeps its slot live, with a page nothing stands behind
// any more. Its tick count stands still, and the host frees the slot.
void freeStopped(uint32_t me)
{
    for (uint32_t i = 0; i < hub->slot_count && i < kWatched; i++)
    {
        HmkSlot* s = slot(i);
        const uint32_t ticks = load(s->ticks);
        if (i + 1 == me || load(s->state) != HMK_SLOT_LIVE || ticks != slotTicks[i])
        {
            slotTicks[i] = ticks;
            slotStale[i] = 0;
        }
        else if (++slotStale[i] >= HMK_GONE_TICKS && swap(s->state, HMK_SLOT_LIVE, HMK_SLOT_FREE))
        {
            slotStale[i] = 0;
            log("settings menu: a mod's page is taken out of it, as its game updates stopped");
        }
    }
}

bool usable(const HmkHub& h)
{
    return h.magic == HMK_HUB_MAGIC && h.bytes <= HMK_HUB_BYTES &&
           h.header_bytes >= HMK_HUB_HEADER_BYTES_1 && h.slot_bytes >= HMK_SLOT_BYTES_1 &&
           h.slot_count != 0 &&
           h.header_bytes + static_cast<uint64_t>(h.slot_count) * h.slot_bytes <= h.bytes;
}

// Takes a free slot for this mod's page. False when every slot is taken.
bool claim()
{
    for (uint32_t i = 0; i < hub->slot_count; i++)
    {
        HmkSlot* s = slot(i);
        if (!swap(s->state, HMK_SLOT_FREE, HMK_SLOT_CLAIMED))
            continue;
        s->page = ownPage;
        store(s->state, HMK_SLOT_LIVE);
        mine.store(static_cast<int>(i));
        return true;
    }
    return false;
}

} // namespace

uint32_t load(const volatile uint32_t& word)
{
    return word;
}

void store(volatile uint32_t& word, uint32_t value)
{
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&word), static_cast<LONG>(value));
}

bool swap(volatile uint32_t& word, uint32_t from, uint32_t to)
{
    return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&word),
                                      static_cast<LONG>(to),
                                      static_cast<LONG>(from)) == static_cast<LONG>(from);
}

void join()
{
    mine.store(-1);
    wanted.store(false);
    hostSeen = hostTicks = hostStale = 0;
    wasHost = keyWas = false;
    screenId = 0;
    if (hub != nullptr)
        return; // a second start in the same DLL
    char name[64];
    snprintf(name, sizeof name, HMK_HUB_NAME, static_cast<unsigned long>(GetCurrentProcessId()));
    // creating or opening by name is one step, so only one mod ever sees a mapping it made
    mapping =
        CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, HMK_HUB_BYTES, name);
    const DWORD error = GetLastError();
    void* view = mapping != nullptr
                     ? MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, HMK_HUB_BYTES)
                     : nullptr;
    if (view == nullptr)
    {
        log("no settings menu (the mods' shared list could not be opened, error %lu)",
            GetLastError());
        return;
    }
    HmkHub* h = static_cast<HmkHub*>(view);
    if (error != ERROR_ALREADY_EXISTS)
    {
        h->magic = HMK_HUB_MAGIC;
        h->bytes = HMK_HUB_BYTES;
        h->header_bytes = sizeof(HmkHub);
        h->slot_bytes = sizeof(HmkSlot);
        h->slot_count = HMK_HUB_SLOTS;
        h->version = HMK_HUB_VERSION;
        shared::load(*h);
        store(h->ready, 1);
    }
    else
    {
        // its creator may still be filling it on another thread
        for (uint32_t waited = 0; load(h->ready) == 0 && waited < kReadyWaitMs; waited++)
            Sleep(1);
        if (load(h->ready) == 0 || !usable(*h))
        {
            log("no settings menu (the mods' shared list is not one this mod knows)");
            UnmapViewOfFile(view);
            return;
        }
    }
    hub = h;
}

void leave()
{
    wanted.store(false);
    const int index = mine.exchange(-1);
    if (hub == nullptr || index < 0)
        return;
    const uint32_t me = static_cast<uint32_t>(index) + 1;
    HmkSlot* s = slot(me - 1);
    if (s->page != ownPage)
        return; // the host took the slot back and another mod has it
    if (load(hub->host) == me)
    {
        // HellForge closes the screen without a call, so nothing else would clear these
        store(hub->open, 0);
        store(hub->capturing, 0);
        swap(hub->host, me, 0);
    }
    swap(s->state, HMK_SLOT_LIVE, HMK_SLOT_FREE);
}

HmkHub* registry()
{
    return hub;
}

HmkSlot* slot(uint32_t index)
{
    return reinterpret_cast<HmkSlot*>(reinterpret_cast<uint8_t*>(hub) + hub->header_bytes +
                                      static_cast<size_t>(index) * hub->slot_bytes);
}

bool add(const HmkPage& page, const char* screenName)
{
    if (hub == nullptr)
        return false; // the log said why at start
    screen = {};
    screen.size = sizeof(HfScreen);
    screen.name = screenName;
    screen.flags = HF_SCREEN_MODAL;
    screen.draw = frame::draw;
    screen.opened = frame::opened;
    screenId = api()->add_screen(mod(), &screen);
    if (screenId == 0)
    {
        log("no settings menu (the screen was refused; modloader.log says why)");
        return false;
    }
    ownPage = &page;
    if (!claim())
    {
        log("no settings menu (%u mods have a page in it already)", hub->slot_count);
        return false;
    }
    wanted.store(true);
    return true;
}

void show(bool open)
{
    api()->screen_show(mod(), screenId, open ? 1 : 0);
}

bool hosting()
{
    const int index = mine.load();
    return hub != nullptr && index >= 0 && load(hub->host) == static_cast<uint32_t>(index) + 1;
}

void tick()
{
    if (hub == nullptr)
        return;
    int index = mine.load();
    if (index >= 0)
    {
        const HmkSlot* held = slot(static_cast<uint32_t>(index));
        if (load(held->state) != HMK_SLOT_LIVE || held->page != ownPage)
        {
            // the host saw no tick of this mod for a while and freed the slot
            mine.store(-1);
            index = -1;
            log("settings menu: this mod's page was taken out of it");
        }
    }
    if (index < 0)
    {
        if (!wanted.load() || !claim())
            return;
        index = mine.load();
        log("settings menu: this mod's page is in it again");
    }
    const uint32_t me = static_cast<uint32_t>(index) + 1;
    HmkSlot* own = slot(me - 1);
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(&own->ticks));

    uint32_t host = load(hub->host);
    if (host == 0)
        host = swap(hub->host, 0, me) ? me : load(hub->host);
    else if (host != me)
    {
        // every mod ticks on the game thread in turn, so a host that ticks is seen to move
        const bool known = host <= hub->slot_count;
        const uint32_t ticks = known ? load(slot(host - 1)->ticks) : 0;
        const bool live = known && load(slot(host - 1)->state) == HMK_SLOT_LIVE;
        if (host != hostSeen || ticks != hostTicks)
            hostStale = 0;
        else
            hostStale++;
        hostSeen = host;
        hostTicks = ticks;
        if ((!live || hostStale >= HMK_GONE_TICKS) && swap(hub->host, host, me))
        {
            log("settings menu: the mod that hosted it is gone");
            if (live)
                swap(slot(host - 1)->state, HMK_SLOT_LIVE, HMK_SLOT_FREE);
            host = me;
        }
    }
    const bool isHost = host == me;
    if (isHost && !wasHost)
    {
        store(hub->host_version, HMK_HUB_VERSION);
        // a host taken out with the screen open never saw it close
        store(hub->open, 0);
        store(hub->capturing, 0);
        hostStale = 0;
        memset(slotStale, 0, sizeof slotStale);
        char name[48];
        const uint32_t combo = load(hub->menu_key);
        input::comboName(combo & 0xFFFF, combo >> 16 & 7, name, sizeof name);
        log("settings menu: hosted by this mod, %s opens and closes it", name);
    }
    // another mod took the host's place while this one ran, and its screen may be open
    if (wasHost && !isHost)
        show(false);
    wasHost = isHost;
    shared::tick(*hub, isHost);
    if (!isHost)
    {
        keyWas = false;
        return;
    }
    freeStopped(me);
    // the key opens or closes the screen when exactly its modifiers are held
    const uint32_t combo = load(hub->menu_key);
    const bool down = input::gameFocused() && input::keyDown(combo & 0xFFFF) &&
                      input::modsDown() == (combo >> 16 & 7);
    if (down && !keyWas && load(hub->capturing) == 0)
        show(load(hub->open) == 0);
    keyWas = down;
}

} // namespace hmk::hub
