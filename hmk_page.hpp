// A mod's page in the settings menu that hariyomari's mods share, drawn from the mod's schema
// (hmk_settings.hpp, hmk_sheet.hpp).
//
// The menu is one screen over the game. Whichever mod started first hosts it (hmk_hub.hpp), and a
// list beside it picks a mod's page. The page is drawn on HellForge's render thread and never calls
// the game. It edits a draft. Apply hands the draft to the game thread, where the mod takes it
// (take), saves it, puts it in force and shows the result back (publish).
#pragma once

#include "hmk_settings.hpp"
#include "hmk_sheet.hpp"

#include <cstdint>

namespace hmk::page
{

// The strings and the schema are not copied, so they stay valid for as long as the mod runs.
struct Spec
{
    const settings::Schema* schema;
    const char* title; // in the menu's list and at its top, in lower case like the rows
    // HellForge's name in its logs for the screen this mod hosts the menu on
    const char* screenName;
    const char* legacyNote; // shown while the old settings file is still there, or nullptr
};

// Adds the page, for the mod's init. It shows the schema's defaults until the first publish. False
// when this HellForge has no screens over the game or the menu has no room, and the log says which.
bool add(const Spec& spec);

using View = sheet::View;

// What the page shows from now on. `own` is the mod's saved settings. `host` is a settings struct
// that holds the host's values in its kHostShared settings, read only while view.hostOn
// (hmk_coop.hpp fills one). Game thread, or init before the first tick.
void publish(const void* own, const void* host, const View& view);

// Whether a mission or its loading is on. The kWaitsMission rows say so. Game thread.
void inGame(bool now);

// True when Apply was pressed since the last call, with the draft copied to `draft`. Game thread.
bool take(void* draft);

} // namespace hmk::page
