// DRAFT. This header is not settled until two mods have run with it, and it may change until then.
//
// The settings screen that hariyomari's HellForge mods share, as far as two mods see each other.
// Each mod carries its own copy of the kit, of whatever version, so this header is all they have in
// common. It compiles as C and as C++. Only plain C types cross it, every struct begins with its
// size, and fields are only ever added at the end. Nothing in it is ever changed or removed.
//
// The mods of one game find each other in the registry, a named file mapping. Each mod with a page
// takes a slot. One of them hosts. The host owns the screen, watches the menu's key and draws the
// box, the list of mods and the title line. It calls the page of the entry chosen in the list
// twice a frame, to measure it and then to draw it.
#ifndef HMK_HUB_H
#define HMK_HUB_H

#include <stdint.h>

// Goes up by one each time a field is added.
#define HMK_HUB_VERSION 1u

// The structs' sizes in version 1. Compare another mod's `size` with these, since sizeof grows with
// this header.
#define HMK_PAGE_IN_BYTES_1 48u
#define HMK_PAGE_OUT_BYTES_1 12u
#define HMK_PAGE_BYTES_1 72u
#define HMK_SLOT_BYTES_1 64u
#define HMK_HUB_HEADER_BYTES_1 256u

// ---- a page ----

// HmkPageIn::flags
#define HMK_IN_MEASURE 1u  // answer the page's height and draw nothing
#define HMK_IN_DRAGGING 2u // the box is being dragged, so nothing is under the mouse

// HmkPageOut::flags
#define HMK_OUT_ON_CONTROL 1u // the mouse is on a control, so a press there drags nothing
#define HMK_OUT_CAPTURING 2u  // a control waits for a key, so the menu's key closes nothing
#define HMK_OUT_CLOSE 4u      // close was pressed, and the host closes the screen

// What the host hands a page. `draw` and `input` are HellForge's, valid during the call only.
typedef struct HmkPageIn
{
    uint32_t size;    // sizeof(HmkPageIn) of the host
    uint32_t version; // HMK_HUB_VERSION of the host
    uint32_t flags;   // HMK_IN_...
    float dt;         // seconds since the last frame
    const struct HfDraw* draw;
    const struct HfInput* input;
    // The page's left and top edge and its width, in the screen's units. Only the width is set
    // with HMK_IN_MEASURE.
    float left;
    float top;
    float width;
    float scale; // the menu's size, which every size on a page is multiplied by (1.17 for 117%)
} HmkPageIn;

// What a page answers. The host sets `size` and zeroes the rest before the call.
typedef struct HmkPageOut
{
    uint32_t size;  // sizeof(HmkPageOut) of the host
    uint32_t flags; // HMK_OUT_...
    float height;   // with HMK_IN_MEASURE, the page's height at the width given
} HmkPageOut;

// A mod's page. The struct and its strings stay valid for as long as the mod's DLL is loaded,
// which is until the game ends. The host calls `frame` and `shown` on HellForge's render thread.
typedef struct HmkPage
{
    uint32_t size;           // sizeof(HmkPage) of the mod
    uint32_t version;        // HMK_HUB_VERSION of the mod
    const char* id;          // the mod's id, the title's hover card
    const char* title;       // in the list and on the title line
    const char* mod_version; // beside the title, "" for none
    const char* released;    // the version's hover card, "" for none
    void (*frame)(void* user, const HmkPageIn* in, HmkPageOut* out);
    // 1 before the page's first frame, when the screen opens or the page is chosen in the list.
    // 0 after its last. May be NULL.
    void (*shown)(void* user, int shown);
    void* user;
    const char* summary; // the hover card of the mod's entry in the list, "" for none
} HmkPage;

// ---- the registry ----

// The mapping's name, with the process id. It is HMK_HUB_BYTES long and starts as zeroes.
#define HMK_HUB_NAME "Local\\hariyomari-hub-v1-%lu"
#define HMK_HUB_BYTES 4096u
#define HMK_HUB_MAGIC 0x314B4D48u // "HMK1"
#define HMK_HUB_SLOTS 16u

// HmkSlot::state
#define HMK_SLOT_FREE 0u
#define HMK_SLOT_CLAIMED 1u // taken, `page` is not set yet
#define HMK_SLOT_LIVE 2u    // `page` may be called

// HmkHub::selected for the menu's own page, which the host draws itself
#define HMK_SELECT_MENU 0xFFFFFFFFu

// A mod whose `ticks` stood still for this many game updates of another mod is gone.
#define HMK_GONE_TICKS 120u

// HmkHub::list
#define HMK_LIST_AUTO 0u // the player hasn't chosen, and the list is open
#define HMK_LIST_CLOSED 1u
#define HMK_LIST_OPEN 2u

// The words of the registry are read and written one at a time and never under a lock. The ones
// that several mods write are swapped with an interlocked compare and exchange.
//
// A mod takes a slot by swapping `state` from FREE to CLAIMED. It then sets `page` and stores LIVE.
// It gives the slot back by swapping LIVE to FREE. `page` stays valid memory after that, since a
// DLL is never unloaded, but it is called only while the slot is LIVE.
typedef struct HmkSlot
{
    volatile uint32_t state; // HMK_SLOT_...
    volatile uint32_t ticks; // counted up by the mod at each game update
    const HmkPage* volatile page;
    uint32_t reserved[12];
} HmkSlot;

// The mod that creates the mapping fills the words before `ready` and the menu's settings, then
// stores `ready`. The others wait for `ready` and find the slots by `header_bytes` and
// `slot_bytes`.
//
// A mod with a slot hosts by swapping `host` from 0 to its slot's index + 1, and then stores its
// `host_version`. Every mod with a slot counts its `ticks` up at each game update, all on the game
// thread in turn. A host whose `ticks` stood still for HMK_GONE_TICKS updates of another mod is
// gone, and that mod swaps itself in. A mod that is taken out frees its slot and, when it hosts,
// swaps `host` back to 0. One that went without doing so has its slot freed by the host, after
// its `ticks` stood still for HMK_GONE_TICKS of the host's updates. A mod that finds its slot
// freed takes one again.
//
// A mod may also take `host` from a host that still runs, by swapping itself in. A host that
// finds another mod there closes its screen and hosts no more. No kit does so yet. It is how a
// later one can put a newer menu in front of an older one.
//
// `open`, `capturing`, `selected` and `list` are the host's to write, on the render thread. When
// the slot that `selected` names is not LIVE, the host shows the first that is.
typedef struct HmkHub
{
    uint32_t magic;        // HMK_HUB_MAGIC
    uint32_t bytes;        // HMK_HUB_BYTES
    uint32_t header_bytes; // sizeof(HmkHub) of the creator, where the slots begin
    uint32_t slot_bytes;   // sizeof(HmkSlot) of the creator
    uint32_t slot_count;   // HMK_HUB_SLOTS
    uint32_t version;      // HMK_HUB_VERSION of the creator
    volatile uint32_t ready;
    volatile uint32_t host;         // the hosting slot's index + 1, 0 for none
    volatile uint32_t host_version; // HMK_HUB_VERSION of the host
    volatile uint32_t open;         // 1 while the screen is open
    volatile uint32_t capturing;    // 1 while a page waits for a key
    // the chosen slot's index + 1, HMK_SELECT_MENU, or 0 while the player hasn't chosen
    volatile uint32_t selected;
    volatile uint32_t list; // HMK_LIST_...
    // The menu's settings, which the host changes on the game thread. The key that opens and
    // closes the screen is a virtual-key code in the low 16 bits, with the modifiers held with it
    // in bits 16 to 18 (Ctrl, Shift, Alt). The bits above are 0 and a host leaves them out.
    volatile uint32_t menu_key;
    volatile uint32_t menu_size; // the menu's size in percent
    volatile uint32_t stamp;     // counted up after a change to the menu's settings
    uint32_t reserved[48];
} HmkHub;

#endif
