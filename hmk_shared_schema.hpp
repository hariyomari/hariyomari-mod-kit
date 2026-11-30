// The settings menu's own settings as data. The struct, its defaults, and the table that
// shared.ini and the menu's own page are made from.
#pragma once

#include "hmk_input.hpp"
#include "hmk_settings.hpp"

#include <windows.h>

#include <cstddef>
#include <iterator>

namespace hmk::shared
{

struct Shared
{
    uint32_t menuKey;  // a Windows virtual-key code
    uint32_t menuMods; // input::kCtrl, kShift and kAlt bits, held with menuKey
    uint32_t menuSize; // in percent
};

inline constexpr Shared kDefaults = {
    .menuKey = VK_INSERT,
    .menuMods = 0,
    .menuSize = 110,
};

// The menu's texts are lower case throughout, as the menu shows them.
inline constexpr settings::Setting kSettings[] = {
    {
        .key = "menu_key",
        .kind = settings::Kind::Combo,
        .offset = offsetof(Shared, menuKey),
        .comment =
            "The keys that open and close the settings menu: a letter, a digit, F1 to F24, Insert, Delete, Home, End,\n"
            "PageUp, PageDown, Plus, Minus or a Windows virtual-key code, with Ctrl+, Shift+ or Alt+ in front if you\n"
            "like (Insert, Ctrl+Plus, F7).",
        .group = "menu",
        .label = "settings menu key",
        .tip = "the key that opens and closes this menu, with or without modifier keys.",
    },
    {
        .key = "menu_size",
        .kind = settings::Kind::Number,
        .offset = offsetof(Shared, menuSize),
        .min = 80,
        .max = 160,
        .comment = "The settings menu's size in percent, 80 to 160.",
        .label = "menu size",
        .tip = "how large this menu is, in percent, from 80 to 160.",
    },
};

inline constexpr settings::Schema kSchema = {
    .title = "Settings that hariyomari's mods share",
    .file = "shared.ini",
    .settings = kSettings,
    .count = std::size(kSettings),
    .retired = nullptr,
    .retiredCount = 0,
    .defaults = &kDefaults,
    .size = sizeof(Shared),
};

} // namespace hmk::shared
