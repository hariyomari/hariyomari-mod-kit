// The registry that the mods of one game share (hmk_hub.h), and this mod's part in it. A mod joins
// at start, takes a slot when it adds a page, and hosts the settings menu's screen when no other
// mod does.
#pragma once

#include "hellforge_mod.h"
#include "hmk_hub.h"

#include <cstdint>

namespace hmk::hub
{

// A word of the registry, on any thread. `store` and `swap` are interlocked. `swap` puts `to` in
// the word when it holds `from` and says whether it did.
uint32_t load(const volatile uint32_t& word);
void store(volatile uint32_t& word, uint32_t value);
bool swap(volatile uint32_t& word, uint32_t from, uint32_t to);

// Opens the registry, or creates it and reads the menu's settings into it. hmk::start calls it.
void join();

// Gives back the slot and the host's place. hmk::stop calls it.
void leave();

// nullptr when the registry could not be opened, which the log said at start.
HmkHub* registry();
HmkSlot* slot(uint32_t index);

// Takes a slot for `page` and adds the screen this mod hosts the menu on. `page` stays valid for as
// long as the DLL is loaded. For the mod's init.
bool add(const HmkPage& page, const char* screenName);

// Opens or closes the screen. Only the host calls it.
void show(bool open);

// True while this mod hosts the menu. Any thread.
bool hosting();

// Counts this mod's slot up and takes the host's place when it is free or its mod is gone. Takes a
// slot again when the host freed this mod's. The host also watches the menu's key and applies the
// menu's settings. Game thread.
void tick();

} // namespace hmk::hub
