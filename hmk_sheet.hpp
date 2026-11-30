// A settings page drawn from a schema (hmk_settings.hpp), with a row for each setting, the note
// about an old file, the legend and the close, apply and defaults buttons. A mod's page is one
// (hmk_page.hpp) and the settings menu's own page is another (hmk_shared.hpp).
//
// A sheet is drawn on HellForge's render thread and never calls the game. It edits a draft. Apply
// hands the draft to the game thread, where its owner takes it (take), puts it in force and shows
// the result back (publish).
#pragma once

#include "hellforge_mod.h"
#include "hmk_hub.h"
#include "hmk_settings.hpp"

#include <windows.h>

#include <atomic>
#include <cstdint>

namespace hmk::sheet
{

struct View
{
    bool hostOn;  // joined a host whose values are in force for the kHostShared settings
    bool hosting; // the host of a lobby
    bool legacy;  // the old settings file is still there
};

struct Published
{
    alignas(8) uint8_t own[settings::kSettingsMax]; // the player's own, saved
    // the host's values in the kHostShared settings
    alignas(8) uint8_t host[settings::kSettingsMax];
    View view;
    bool applyPending;
};

struct Sheet
{
    // Set before the page is added, and only read after. The strings and the schema are not copied.
    const settings::Schema* schema;
    const char* legacyNote; // shown while the old settings file is still there, or nullptr

    // Written by the game thread and read by the render thread.
    std::atomic<bool> inMission; // a mission or its loading

    // Under `lock`. The game thread writes `published` and takes `pending`. The render thread copies
    // `published` shared, and on Apply writes `pending` and both flags exclusive.
    SRWLOCK lock = SRWLOCK_INIT;
    Published published;
    alignas(8) uint8_t pending[settings::kSettingsMax]; // the draft Apply handed over
    bool applyPending;

    // Render thread.
    Published seen;                                   // `published` as it was when last measured
    alignas(8) uint8_t draft[settings::kSettingsMax]; // what the rows edit
    int capture = -1;                                 // the key row waiting for a key, or -1
    int editing = -1;                                 // the number row being typed into, or -1
    char typed[12];                                   // the digits typed into it so far
    float saved;                                      // seconds "saved" still shows
    float wheelRest; // the part of a wheel notch left over on a number row
};

// What the sheet shows from now on. `own` is the saved settings. `host` is a settings struct that
// holds the host's values in its kHostShared settings, read only while view.hostOn. Game thread, or
// init.
void publish(Sheet& sheet, const void* own, const void* host, const View& view);

// True when Apply was pressed since the last call, with the draft copied to `draft`. Game thread.
bool take(Sheet& sheet, void* draft);

// The sheet comes into view, which starts its draft again from what was published, or goes out of
// it. Render thread.
void shown(Sheet& sheet, bool now);

// Measures or draws the sheet, as HmkPage::frame is asked to. Render thread.
void frame(Sheet& sheet, const HmkPageIn* in, HmkPageOut* out);

} // namespace hmk::sheet
