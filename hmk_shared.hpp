// The settings every hariyomari mod uses, which today are the settings menu's own (its key and its
// size). They live in the registry while the game runs and in %LOCALAPPDATA%\hariyomari\shared.ini
// between games. The menu's host draws their page and applies a change made on it.
#pragma once

#include "hmk_hub.h"

#include <cstdint>

namespace hmk::shared
{

// Reads shared.ini into a registry this mod just created, or the defaults when it is missing.
void load(HmkHub& hub);

// A mod's own settings file still had a menu_key line, as 0.4.0 wrote it. While shared.ini is
// missing, its value becomes the menu's key and shared.ini is written. `where` names the mod's
// file in the log.
void seed(uint32_t key, uint32_t mods, const char* where);

// The menu's own page, the list's last entry. The host calls it like any mod's.
const HmkPage& page();

// Fills that page from the registry. For the mod's init, before it adds its own page.
void start();

// Keeps that page in step with the registry. With `hosting` it also writes shared.ini when it is
// missing, and puts an Apply from the page in the registry first and in shared.ini after. Game
// thread.
void tick(HmkHub& hub, bool hosting);

} // namespace hmk::shared
