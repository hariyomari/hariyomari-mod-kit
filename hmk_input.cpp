// ---- keys ---------------------------------------------------------------------------------------
#include "hmk_input.hpp"

#include <windows.h>

#include <cstring>

namespace hmk::input
{

namespace
{

bool isKeyEnd(char ch)
{
    return ch == 0 || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '#';
}

} // namespace

bool gameFocused()
{
    DWORD pid = 0;
    HWND window = GetForegroundWindow();
    if (window != nullptr)
        GetWindowThreadProcessId(window, &pid);
    return pid == GetCurrentProcessId();
}

bool keyDown(uint32_t key)
{
    if ((GetAsyncKeyState(static_cast<int>(key)) & 0x8000) != 0)
        return true;
    if (key == VK_OEM_PLUS)
        return (GetAsyncKeyState(VK_ADD) & 0x8000) != 0;
    if (key == VK_OEM_MINUS)
        return (GetAsyncKeyState(VK_SUBTRACT) & 0x8000) != 0;
    return false;
}

uint32_t modsDown()
{
    return ((GetAsyncKeyState(VK_CONTROL) & 0x8000) ? kCtrl : 0) |
           ((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? kShift : 0) |
           ((GetAsyncKeyState(VK_MENU) & 0x8000) ? kAlt : 0);
}

bool isModifier(uint32_t key)
{
    return key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU ||
           (key >= VK_LSHIFT && key <= VK_RMENU) || key == VK_LWIN || key == VK_RWIN;
}

struct NamedKey
{
    const char* name;
    uint32_t key;
};

// keys the settings files name, beside letters, digits, F keys, Plus and Minus
constexpr NamedKey kNamedKeys[] = {
    {
        .name = "Insert",
        .key = VK_INSERT,
    },
    {
        .name = "Delete",
        .key = VK_DELETE,
    },
    {
        .name = "Home",
        .key = VK_HOME,
    },
    {
        .name = "End",
        .key = VK_END,
    },
    {
        .name = "PageUp",
        .key = VK_PRIOR,
    },
    {
        .name = "PageDown",
        .key = VK_NEXT,
    },
};

uint32_t parseKey(const char* v)
{
    for (const NamedKey& named : kNamedKeys)
    {
        const size_t length = strlen(named.name);
        if (_strnicmp(v, named.name, length) == 0 && isKeyEnd(v[length]))
            return named.key;
    }
    if (_strnicmp(v, "plus", 4) == 0 && isKeyEnd(v[4]))
        return VK_OEM_PLUS;
    if (_strnicmp(v, "minus", 5) == 0 && isKeyEnd(v[5]))
        return VK_OEM_MINUS;
    bool end1 = isKeyEnd(v[1]);
    if (((*v >= 'A' && *v <= 'Z') || (*v >= 'a' && *v <= 'z') || (*v >= '0' && *v <= '9')) && end1)
        return static_cast<uint32_t>(*v >= 'a' && *v <= 'z' ? *v - 'a' + 'A' : *v);
    uint32_t code = 0;
    if ((*v == 'F' || *v == 'f') && v[1] >= '1' && v[1] <= '9')
    {
        for (v++; *v >= '0' && *v <= '9' && code < 100; v++)
            code = code * 10 + static_cast<uint32_t>(*v - '0');
        return code >= 1 && code <= 24 ? VK_F1 + code - 1 : 0;
    }
    for (; *v >= '0' && *v <= '9' && code < 256; v++)
        code = code * 10 + static_cast<uint32_t>(*v - '0');
    return code < 255 ? code : 0;
}

bool parseCombo(const char* v, uint32_t& key, uint32_t& mods)
{
    char text[40];
    size_t n = 0;
    while (!isKeyEnd(v[n]) && n < sizeof text - 1)
        n++;
    memcpy(text, v, n);
    text[n] = 0;
    uint32_t m = 0;
    char* part = text;
    for (;;)
    {
        char* plus = strchr(part, '+');
        if (plus == nullptr)
            break;
        if (plus == part) // a "+" on its own is the Plus key, the last part
            break;
        *plus = 0;
        if (_stricmp(part, "ctrl") == 0 || _stricmp(part, "control") == 0)
            m |= kCtrl;
        else if (_stricmp(part, "shift") == 0)
            m |= kShift;
        else if (_stricmp(part, "alt") == 0)
            m |= kAlt;
        else
            return false;
        part = plus + 1;
    }
    uint32_t k = strcmp(part, "+") == 0   ? VK_OEM_PLUS
                 : strcmp(part, "-") == 0 ? VK_OEM_MINUS
                                          : parseKey(part);
    if (k == 0)
        return false;
    key = k;
    mods = m;
    return true;
}

void keyText(uint32_t key, char* out)
{
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))
    {
        out[0] = static_cast<char>(key);
        out[1] = 0;
    }
    else if (key == VK_OEM_PLUS || key == VK_ADD)
        lstrcpyA(out, "Plus");
    else if (key == VK_OEM_MINUS || key == VK_SUBTRACT)
        lstrcpyA(out, "Minus");
    else if (key >= VK_F1 && key <= VK_F24)
        wsprintfA(out, "F%u", key - VK_F1 + 1);
    else
    {
        for (const NamedKey& named : kNamedKeys)
            if (named.key == key)
            {
                lstrcpyA(out, named.name);
                return;
            }
        wsprintfA(out, "%u", key);
    }
}

void keyName(uint32_t key, char* out, int size)
{
    for (const NamedKey& named : kNamedKeys)
        if (named.key == key)
        {
            lstrcpynA(out, named.name, size);
            CharLowerA(out);
            return;
        }
    if (key >= 'A' && key <= 'Z')
    {
        out[0] = static_cast<char>(key - 'A' + 'a');
        out[1] = 0;
        return;
    }
    if (key >= '0' && key <= '9')
    {
        out[0] = static_cast<char>(key);
        out[1] = 0;
        return;
    }
    if (key == VK_OEM_PLUS)
    {
        lstrcpynA(out, "plus", size);
        return;
    }
    if (key == VK_OEM_MINUS)
    {
        lstrcpynA(out, "minus", size);
        return;
    }
    LONG code = static_cast<LONG>(MapVirtualKeyA(key, MAPVK_VK_TO_VSC) << 16);
    if ((key >= VK_PRIOR && key <= VK_DOWN) || key == VK_INSERT || key == VK_DELETE ||
        key == VK_DIVIDE || key == VK_NUMLOCK || key == VK_RCONTROL || key == VK_RMENU)
        code |= 1 << 24; // an extended key
    if ((code >> 16) == 0 || GetKeyNameTextA(code, out, size) <= 0)
        wsprintfA(out, "key %u", key);
    CharLowerA(out);
}

void comboName(uint32_t key, uint32_t mods, char* out, int size)
{
    char name[32];
    keyName(key, name, sizeof name);
    wsprintfA(out,
              "%s%s%s%s",
              (mods & kCtrl) ? "ctrl + " : "",
              (mods & kShift) ? "shift + " : "",
              (mods & kAlt) ? "alt + " : "",
              name);
    out[size - 1] = 0;
}

} // namespace hmk::input
