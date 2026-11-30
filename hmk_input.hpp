/* Which keys are held now, and a key's text in a settings file and in a menu. A key is a Windows virtual-key code. */
#pragma once
#include <cstdint>

namespace hmk::input
{

/* The modifiers held with a key, as modsDown gives them and a key combination keeps them. */
constexpr uint32_t kCtrl = 1u;
constexpr uint32_t kShift = 2u;
constexpr uint32_t kAlt = 4u;

/* True while the foreground window is one of the game's process. */
bool gameFocused();

/* Plus and Minus count on the main keyboard and on the numpad. */
bool keyDown(uint32_t key);
uint32_t modsDown();

/* Shift, Ctrl, Alt or a Windows key, left, right or either. */
bool isModifier(uint32_t key);

/* A key in the file is one letter or digit, F1 to F24, Plus or Minus (main keyboard or numpad), or a virtual-key code
 * of two digits or more. 0 for none. */
uint32_t parseKey(const char* v);

/* Ctrl+, Shift+ and Alt+ in any order and case, then a key as parseKey reads it. "Ctrl++" is Ctrl+Plus. */
bool parseCombo(const char* v, uint32_t& key, uint32_t& mods);

/* The key as the file writes it, the reverse of parseKey. `out` holds 12 bytes or more. */
void keyText(uint32_t key, char* out);

/* The key as a menu shows it, in lower case. */
void keyName(uint32_t key, char* out, int size);

/* A key with its modifiers as the menu shows them, like "ctrl + plus". */
void comboName(uint32_t key, uint32_t mods, char* out, int size);

} // namespace hmk::input
