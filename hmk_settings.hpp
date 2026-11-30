// A mod's settings as a table, and the file they are kept in. The mod has a struct of its settings
// and one Setting for each of them. The table drives the file's parser, its writer, the limits and
// the settings page.
//
// The file is %LOCALAPPDATA%\hariyomari\<Schema::file>. HellForge gives the game a %LOCALAPPDATA%
// of its own that it can write while it runs. A file of the same name beside the mod's folder, in
// mods\, is where the settings were kept before. While it is there its settings are copied over the
// file's at every start.
//
// A menu_key line in a mod's file is from before the mods shared one settings menu. It is handed to
// the menu's own settings (hmk_shared.hpp) and is gone the next time the file is written.
#pragma once

#include <cstdint>

namespace hmk::settings
{

// The most bytes a mod's settings struct can have.
constexpr uint32_t kSettingsMax = 256u;

// In the struct a Number or a Key is a uint32_t, a Combo two of them (the key, then its modifiers)
// and a Toggle a uint8_t that is 0 or 1.
enum class Kind : uint8_t
{
    Number,
    Toggle,
    Key,
    Combo
};

// Setting::flags
constexpr uint32_t kHostShared = 1u;   // in co-op the host's value is everyone's
constexpr uint32_t kWaitsMission = 2u; // a change waits for the mission's end

struct Setting
{
    const char* key; // its name in the file
    Kind kind;
    uint16_t offset; // in the mod's settings struct
    // a Number's limits
    uint32_t min;
    uint32_t max;
    uint32_t flags;
    // the file's lines above this key, with "\n" between them and no "#". nullptr when the key
    // follows the one before it
    const char* comment;
    const char* group; // the page's header above this row, or nullptr
    const char* label; // the page's row
    const char* tip;   // its hover card
};

// A setting's place in a settings struct. `word` is for a Number, a Key and a Combo, whose
// modifiers are word(...)[1]. `flag` is for a Toggle.
inline uint32_t* word(void* settings, const Setting& setting)
{
    return reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(settings) + setting.offset);
}
inline const uint32_t* word(const void* settings, const Setting& setting)
{
    return reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(settings) +
                                             setting.offset);
}
inline uint8_t* flag(void* settings, const Setting& setting)
{
    return static_cast<uint8_t*>(settings) + setting.offset;
}
inline const uint8_t* flag(const void* settings, const Setting& setting)
{
    return static_cast<const uint8_t*>(settings) + setting.offset;
}

// A key old files may hold. It isn't read, and the log says so with `note` after "was not read: ".
// At most 32.
struct Retired
{
    const char* key;
    const char* note;
};

struct Schema
{
    const char* title; // the file's first line
    const char* file;  // the file's name, like "my-mod.ini"
    const Setting* settings;
    uint32_t count;
    const Retired* retired;
    uint32_t retiredCount;
    // a settings struct. It has no padding, since two are compared with memcmp
    const void* defaults;
    uint32_t size; // of the struct, kSettingsMax at most
};

struct Loaded
{
    bool havePath; // false when there is no %LOCALAPPDATA%, so the file is neither read nor written
    bool legacy;   // the old file in mods\ was there and its settings were copied
};

// Fills `out` with the defaults, then the file, then the old file over it, and brings it within the
// limits. Writes the file when it was missing or the old file was read. For the mod's init.
Loaded load(const Schema& schema, void* out);

// Writes to a temporary file first, then moves it over the settings file. `legacyNote` puts a line
// at the top that says the file was made from the old one.
bool write(const Schema& schema, const void* settings, bool legacyNote);

// For a file that kits of several versions write. Fills `out` with the defaults, then the file, and
// brings it within the limits. Nothing is written and no old file is looked for. True when the file
// was there. For the mod's init.
bool read(const Schema& schema, void* out);

// Writes the settings into the file as it is. A setting's line gets its new value where it stands,
// a setting the file lacks goes at the end with its comment, and every other line stays, so an
// older kit keeps the settings of a newer one. Writes the whole file when it is missing, and
// nothing when the file is longer than the kit reads.
bool update(const Schema& schema, const void* settings);

// True when the settings file is there.
bool exists(const Schema& schema);

// A Number goes into its range and a Key that is no key back to its default. A Combo goes back to
// its default when its key is no key, Esc, a mouse button or a modifier.
void clamp(const Schema& schema, void* settings);

} // namespace hmk::settings
