// hariyomari-mod-kit holds what hariyomari's HellForge mods share. HellForge builds every .cpp here
// into the mod's DLL.
//
// This header is the context the rest of the kit works in, which is the mod's HellForge API, its
// log, its game-thread slot and its manifest. A mod includes it as "mod-kit/hmk.hpp" and calls
// hmk::start before anything else in the kit.
#pragma once

#include "hellforge_mod.h"

#include <cstddef>
#include <cstdint>

namespace hmk
{

// The kit's own version, shown by the settings menu's host.
inline constexpr char kVersion[] = "0.1.0";

struct Manifest
{
    // "" when the manifest has none
    char version[24];
    char released[24];
    char id[64];
    char summary[256];
};

// The first call in hellforge_mod_init. It keeps the two pointers, joins the list of mods that share
// the settings menu (hmk_hub.hpp) and takes the mod's game-thread slot for the kit's tick.
void start(const HfApi* api, HfMod* mod);
const HfApi* api();
HfMod* mod();

// For hellforge_mod_unload. Leaves that list, so another mod hosts the settings menu.
void stop();

// A line in the mod's log, cut at 1023 bytes. HellForge keeps no more of a line.
[[gnu::format(printf, 1, 2)]] void log(const char* format, ...);

// One game-thread slot for the kit and the mod. HellForge has 16 for all mods together, and start
// took this mod's. The kit's own tick runs first, then `tick` from the next game update on. Returns
// false when HellForge refused the slot.
bool onTick(void (*tick)());

// "version" and "id" from the mod's hellforge-mod.json, and "released" (yyyy-mm-dd) and "summary"
// from hmk-mod.json beside it, the kit's own fields. The summary is the hover card of the mod's
// entry in the settings menu's list. A "released" in hellforge-mod.json is read too. The first call
// after start reads the file, so make that call at init. Later calls only return what was read, on
// any thread.
const Manifest& manifest();

// Reads at most size - 1 bytes and ends them with a 0. `missing` is set when the file isn't there.
// Any other failure to open it is logged.
bool readText(const wchar_t* path, char* text, uint32_t size, bool& missing);

} // namespace hmk

// True when this HellForge has the HfApi function `field`. Functions are only ever added at the end
// of HfApi.
#define HMK_HAS(field) (hmk::api()->size >= offsetof(HfApi, field) + sizeof(void*))

// Logs while `counter` is under `limit` and counts the line, so a session's log shows the first few
// of a kind.
#define HMK_LOG_CAPPED(counter, limit, ...)                                                        \
    do                                                                                             \
    {                                                                                              \
        if ((counter) < (limit))                                                                   \
        {                                                                                          \
            (counter)++;                                                                           \
            hmk::log(__VA_ARGS__);                                                                 \
        }                                                                                          \
    } while (0)
