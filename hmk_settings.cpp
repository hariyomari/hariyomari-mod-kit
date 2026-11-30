// ---- the settings file --------------------------------------------------------------------------
#include "hmk_settings.hpp"

#include "hmk.hpp"
#include "hmk_input.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace hmk::settings
{

namespace
{

constexpr char kFolder[] = "hariyomari"; // under %LOCALAPPDATA%
constexpr uint32_t kWriteLogLimit = 16u;
uint32_t g_writeLogged; // lines about a write that failed

// Text put together in a buffer of the caller's. `full` is set once a part didn't fit.
struct Text
{
    char* at;
    size_t size;
    size_t length;
    bool full;
};

[[gnu::format(printf, 2, 3)]] void add(Text& text, const char* format, ...)
{
    if (text.full)
        return;
    va_list arguments;
    va_start(arguments, format);
    int n = vsnprintf(text.at + text.length, text.size - text.length, format, arguments);
    va_end(arguments);
    if (n < 0)
        text.at[text.length] = 0;
    if (n < 0 || static_cast<size_t>(n) >= text.size - text.length)
        text.full = true;
    else
        text.length += static_cast<size_t>(n);
}

bool isKey(const char* text, size_t length, const char* key)
{
    return strlen(key) == length && memcmp(text, key, length) == 0;
}

// The old file sat beside the mod's folder and not in it, since co-op compares the folder's files,
// a zip install has no folder a player can edit, and an update replaces the folder. The mod's
// folder is mods\<folder>, or mods\.unpacked\<zip> for a zip.
bool oldSettingsPath(const Schema& schema, char* path, size_t size, wchar_t* wide, int wideCount)
{
    const char* folder = api()->mod_folder(mod());
    if (folder == nullptr || strlen(folder) + strlen(schema.file) + 3 > size)
        return false;
    strcpy(path, folder);
    char* mods = nullptr;
    for (char* p = path; *p; p++)
    {
        if (*p == '/')
            *p = '\\';
        if (*p == '\\' && _strnicmp(p + 1, "mods", 4) == 0 && (p[5] == '\\' || p[5] == '/'))
            mods = p;
    }
    if (mods != nullptr)
        mods[5] = 0; // cut after the last "\mods" in the path
    else
    {
        char* slash = strrchr(path, '\\');
        if (slash == nullptr)
            return false;
        *slash = 0; // the folder's parent
    }
    strcat(path, "\\");
    strcat(path, schema.file);
    return MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, wideCount) != 0;
}

// Makes the folder too when `make` is set.
bool settingsPath(const Schema& schema, wchar_t* path, DWORD count, bool make)
{
    wchar_t local[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (n == 0 || n >= MAX_PATH || n + sizeof kFolder + strlen(schema.file) + 2 > count)
        return false;
    wsprintfW(path, L"%s\\%hs", local, kFolder);
    if (make)
        CreateDirectoryW(path, nullptr);
    lstrcatW(path, L"\\");
    int length = lstrlenW(path);
    return MultiByteToWideChar(CP_UTF8,
                               0,
                               schema.file,
                               -1,
                               path + length,
                               static_cast<int>(count) - length) != 0;
}

// Puts a line's value in its setting. A value that can't be read leaves the setting as it was.
void readValue(const Setting& setting, const char* v, void* settings)
{
    switch (setting.kind)
    {
        case Kind::Key:
        {
            uint32_t code = input::parseKey(v);
            if (code != 0)
                *word(settings, setting) = code;
            break;
        }
        case Kind::Combo:
        {
            uint32_t key = 0;
            uint32_t mods = 0;
            uint32_t* combo = word(settings, setting);
            if (input::parseCombo(v, key, mods))
                combo[0] = key, combo[1] = mods;
            break;
        }
        case Kind::Toggle:
            *flag(settings, setting) =
                !(_strnicmp(v, "off", 3) == 0 || _strnicmp(v, "no", 2) == 0 ||
                  _strnicmp(v, "false", 5) == 0 || *v == '0');
            break;
        case Kind::Number:
        {
            uint32_t value = 0;
            bool digits = false;
            for (; *v >= '0' && *v <= '9'; v++)
            {
                value = value * 10 + static_cast<uint32_t>(*v - '0');
                digits = true;
                if (value > 1000)
                    break;
            }
            if (digits)
                *word(settings, setting) = value;
            break;
        }
    }
}

// Reads `name = value` lines into settings. `where` names the file in the log.
void parseSettings(const Schema& schema, char* text, void* settings, const char* where)
{
    uint32_t retired = 0; // a bit for each retired key the file has
    for (char* line = text; line != nullptr && *line;)
    {
        char* end = strchr(line, '\n');
        if (end != nullptr)
            *end = 0;
        while (*line == ' ' || *line == '\t')
            line++;
        char* eq = strchr(line, '=');
        if (*line != '#' && *line != ';' && eq != nullptr)
        {
            char* keyEnd = eq;
            while (keyEnd > line && (keyEnd[-1] == ' ' || keyEnd[-1] == '\t'))
                keyEnd--;
            size_t keyLen = static_cast<size_t>(keyEnd - line);
            const char* v = eq + 1;
            while (*v == ' ' || *v == '\t')
                v++;
            for (uint32_t i = 0; i < schema.retiredCount && i < 32; i++)
                if (isKey(line, keyLen, schema.retired[i].key))
                    retired |= 1u << i;
            const Setting* setting = nullptr;
            for (uint32_t i = 0; i < schema.count && setting == nullptr; i++)
                if (isKey(line, keyLen, schema.settings[i].key))
                    setting = &schema.settings[i];
            if (setting != nullptr)
                readValue(*setting, v, settings);
        }
        line = end != nullptr ? end + 1 : nullptr;
    }
    char read[1024];
    Text out{
        .at = read,
        .size = sizeof read,
        .length = 0,
        .full = false,
    };
    add(out, "read %s, before limits: ", where);
    for (uint32_t i = 0; i < schema.count; i++)
    {
        const Setting& setting = schema.settings[i];
        const char* gap = i != 0 ? ", " : "";
        switch (setting.kind)
        {
            case Kind::Number:
                add(out, "%s%s = %u", gap, setting.key, *word(settings, setting));
                break;
            case Kind::Toggle:
                add(out, "%s%s = %s", gap, setting.key, *flag(settings, setting) ? "on" : "off");
                break;
            case Kind::Key:
                add(out, "%s%s = 0x%02X", gap, setting.key, *word(settings, setting));
                break;
            case Kind::Combo:
                add(out,
                    "%s%s = 0x%02X (modifiers %u)",
                    gap,
                    setting.key,
                    word(settings, setting)[0],
                    word(settings, setting)[1]);
                break;
        }
    }
    log("%s", read);
    for (uint32_t i = 0; i < schema.retiredCount && i < 32; i++)
        if (retired & (1u << i))
            log("%s in %s is not a setting any more and was not read: %s",
                schema.retired[i].key,
                where,
                schema.retired[i].note);
}

} // namespace

void clamp(const Schema& schema, void* settings)
{
    for (uint32_t i = 0; i < schema.count; i++)
    {
        const Setting& setting = schema.settings[i];
        switch (setting.kind)
        {
            case Kind::Number:
            {
                uint32_t* value = word(settings, setting);
                *value = std::clamp(*value, setting.min, setting.max);
                break;
            }
            case Kind::Toggle:
                break;
            case Kind::Key:
            {
                uint32_t* key = word(settings, setting);
                if (*key == 0 || *key > 254)
                    *key = *word(schema.defaults, setting);
                break;
            }
            case Kind::Combo:
            {
                // a menu's key can't be Esc (it closes the menu), a mouse button or a modifier on its
                // own
                uint32_t* combo = word(settings, setting);
                const uint32_t* usual = word(schema.defaults, setting);
                uint32_t m = combo[0];
                if (m == 0 || m > 254 || m == VK_ESCAPE || m == VK_LBUTTON || m == VK_RBUTTON ||
                    m == VK_MBUTTON || m == VK_XBUTTON1 || m == VK_XBUTTON2 || input::isModifier(m))
                {
                    combo[0] = usual[0];
                    combo[1] = usual[1];
                }
                combo[1] &= input::kCtrl | input::kShift | input::kAlt;
                break;
            }
        }
    }
}

bool write(const Schema& schema, const void* settings, bool legacyNote)
{
    wchar_t path[MAX_PATH + 64];
    wchar_t temp[MAX_PATH + 72];
    if (!settingsPath(schema, path, MAX_PATH + 64, true))
        return false;
    char text[4096];
    char key[12];
    Text out{
        .at = text,
        .size = sizeof text,
        .length = 0,
        .full = false,
    };
    add(out, "# %s\r\n\r\n", schema.title);
    if (legacyNote)
        add(out,
            "#\r\n# This file was autogenerated from the %s file in your HellForge mods folder.\r\n",
            schema.file);
    for (uint32_t i = 0; i < schema.count; i++)
    {
        const Setting& setting = schema.settings[i];
        if (setting.comment != nullptr)
        {
            add(out, "\r\n");
            for (const char* line = setting.comment; line != nullptr;)
            {
                const char* end = strchr(line, '\n');
                int length = static_cast<int>(end != nullptr ? end - line : strlen(line));
                add(out, length != 0 ? "# %.*s\r\n" : "#%.*s\r\n", length, line);
                line = end != nullptr ? end + 1 : nullptr;
            }
        }
        switch (setting.kind)
        {
            case Kind::Number:
                add(out, "%s = %u\r\n", setting.key, *word(settings, setting));
                break;
            case Kind::Toggle:
                add(out, "%s = %s\r\n", setting.key, *flag(settings, setting) ? "on" : "off");
                break;
            case Kind::Key:
                input::keyText(*word(settings, setting), key);
                add(out, "%s = %s\r\n", setting.key, key);
                break;
            case Kind::Combo:
            {
                input::keyText(word(settings, setting)[0], key);
                uint32_t mods = word(settings, setting)[1];
                add(out,
                    "%s = %s%s%s%s\r\n",
                    setting.key,
                    (mods & input::kCtrl) ? "Ctrl+" : "",
                    (mods & input::kShift) ? "Shift+" : "",
                    (mods & input::kAlt) ? "Alt+" : "",
                    key);
                break;
            }
        }
    }
    if (out.full)
        return false;
    wsprintfW(temp, L"%s.tmp", path);
    HANDLE file =
        CreateFileW(temp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        HMK_LOG_CAPPED(g_writeLogged,
                       kWriteLogLimit,
                       "the settings file could not be written (error %lu)",
                       GetLastError());
        return false;
    }
    DWORD written = 0;
    DWORD size = static_cast<DWORD>(out.length);
    BOOL ok = WriteFile(file, text, size, &written, nullptr) && written == size;
    CloseHandle(file);
    if (ok)
        ok = MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING);
    if (!ok)
    {
        HMK_LOG_CAPPED(g_writeLogged,
                       kWriteLogLimit,
                       "the settings file could not be written (error %lu)",
                       GetLastError());
        DeleteFileW(temp);
        return false;
    }
    return true;
}

Loaded load(const Schema& schema, void* out)
{
    static char text[4096]; // not on the stack, init runs on HellForge's thread
    Loaded loaded{};
    memcpy(out, schema.defaults, schema.size);
    if (schema.size > kSettingsMax)
    {
        log("%s has %u bytes of settings and the kit takes %u: its settings file is neither read nor written",
            schema.title,
            schema.size,
            kSettingsMax);
        return loaded;
    }
    wchar_t path[MAX_PATH + 64];
    bool missing = true;
    loaded.havePath = settingsPath(schema, path, MAX_PATH + 64, false);
    if (!loaded.havePath)
        log("no %%LOCALAPPDATA%% for the settings file; it is neither read nor written");
    else if (readText(path, text, sizeof text, missing))
    {
        char where[160];
        snprintf(where,
                 sizeof where,
                 "the settings file (%s\\%s in the game's AppData)",
                 kFolder,
                 schema.file);
        parseSettings(schema, text, out, where);
    }
    char oldPath[1024];
    wchar_t oldWide[1024];
    bool oldMissing = true;
    if (oldSettingsPath(schema, oldPath, sizeof oldPath, oldWide, 1024) &&
        readText(oldWide, text, sizeof text, oldMissing))
    {
        loaded.legacy = true;
        parseSettings(schema, text, out, oldPath);
        log("%s is still there: its settings are copied into the settings file at every start, until it is deleted",
            oldPath);
    }
    clamp(schema, out);
    if (loaded.havePath && (loaded.legacy || missing))
    {
        if (write(schema, out, loaded.legacy))
            log("settings file %s (%s\\%s in the game's AppData; userdata\\environment\\Local in the HellForge folder)",
                loaded.legacy ? "written from the old file's settings"
                              : "written with the defaults",
                kFolder,
                schema.file);
    }
    return loaded;
}

} // namespace hmk::settings
