// A mod's settings page, a menu over the game drawn from the mod's schema (hmk_settings.hpp).
//
// The page is drawn on HellForge's render thread and never calls the game. It edits a draft. Apply
// hands the draft to the game thread, where the mod takes it (take), saves it, puts it in force
// and shows the result back (publish). The screen has no key of its own, since a screen's key
// can't have Ctrl, Shift or Alt. The kit's tick watches the hotkey and opens and closes it.
#pragma once

#include "hmk_settings.hpp"

#include <cstdint>

namespace hmk::page
{

// The strings and the schema are not copied, so they stay valid for as long as the mod runs.
struct Spec
{
    const settings::Schema* schema;
    const char* title;      // at the top of the menu, in lower case like the rows
    const char* screenName; // HellForge's name for the screen in its logs
    const char* legacyNote; // shown while the old settings file is still there, or nullptr
};

// Adds the screen, for the mod's init. False when this HellForge has no screens over the game or
// refused this one, and the log says which.
bool add(const Spec& spec);

// The key that opens and closes the page while exactly these modifiers are held.
void hotkey(uint32_t key, uint32_t mods);

struct View
{
    bool hostOn;  // joined a host whose values are in force for the kHostShared settings
    bool hosting; // the host of a lobby
    bool legacy;  // the old settings file is still there
};

// What the page shows from now on. `own` is the mod's saved settings. `host` is a settings struct
// that holds the host's values in its kHostShared settings, read only while view.hostOn. Game
// thread, or init before the first tick.
void publish(const void* own, const void* host, const View& view);

// Whether a mission or its loading is on. The kWaitsMission rows say so. Game thread.
void inGame(bool now);

// True when Apply was pressed since the last call, with the draft copied to `draft`. Game thread.
bool take(void* draft);

// Watches the hotkey. The kit's tick calls it on the game thread.
void tick();

} // namespace hmk::page
