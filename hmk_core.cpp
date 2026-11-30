// ---- context ------------------------------------------------------------------------------------
#include "hmk.hpp"
#include "hmk_page.hpp"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace hmk
{

namespace
{

const HfApi* g_api;
HfMod* g_mod;
void (*g_tick)();    // the mod's, set before the slot is asked for
bool g_slot;         // HellForge gave the game-thread slot
Manifest g_manifest; // "" when unknown
bool g_manifestRead; // set whatever the read gave, so no other thread ever reads the file

void gameThread(HfMod*, float, void*)
{
    page::tick(); // the kit's own tick, before the mod's
    if (g_tick != nullptr)
        g_tick();
}

// Copies a string field of a small JSON object into out, "" when the object has none.
void jsonText(const char* json, const char* key, char* out, size_t size)
{
    char quoted[40];
    out[0] = 0;
    snprintf(quoted, sizeof quoted, "\"%s\"", key);
    const char* v = strstr(json, quoted);
    if (v != nullptr)
        v = strchr(v + strlen(quoted), ':');
    if (v != nullptr)
        v = strchr(v, '"');
    if (v == nullptr)
        return;
    v++;
    size_t n = 0;
    while (v[n] && v[n] != '"' && n < size - 1)
        n++;
    memcpy(out, v, n);
    out[n] = 0;
}

void readManifest()
{
    const char* folder = g_api->mod_folder(g_mod);
    if (folder == nullptr)
        return;
    char path[1024];
    wchar_t wide[1024];
    static char text[4096];
    bool missing = false;
    snprintf(path, sizeof path, "%s\\hellforge-mod.json", folder);
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1024) ||
        !readText(wide, text, sizeof text, missing))
        return;
    jsonText(text, "version", g_manifest.version, sizeof g_manifest.version);
    jsonText(text, "released", g_manifest.released, sizeof g_manifest.released);
    jsonText(text, "id", g_manifest.id, sizeof g_manifest.id);
}

} // namespace

// A DLL that stays loaded keeps its globals, so a second start begins again from nothing.
void start(const HfApi* api, HfMod* mod)
{
    g_api = api;
    g_mod = mod;
    g_tick = nullptr;
    g_slot = false;
    g_manifest = {};
    g_manifestRead = false;
}

const HfApi* api()
{
    return g_api;
}
HfMod* mod()
{
    return g_mod;
}

void log(const char* format, ...)
{
    char line[1024];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(line, sizeof line, format, arguments);
    va_end(arguments);
    if (length < 0)
        line[0] = 0;
    line[sizeof line - 1] = 0;
    g_api->log(g_mod, "%s", line);
}

bool onTick(void (*tick)())
{
    g_tick = tick;
    if (!g_slot)
        g_slot = hf_on_game_thread(g_mod, gameThread, nullptr) == 0;
    return g_slot;
}

const Manifest& manifest()
{
    if (!g_manifestRead)
    {
        readManifest();
        g_manifestRead = true;
    }
    return g_manifest;
}

bool readText(const wchar_t* path, char* text, uint32_t size, bool& missing)
{
    missing = false;
    HANDLE file = CreateFileW(path,
                              GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr,
                              OPEN_EXISTING,
                              0,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        DWORD error = GetLastError();
        missing = error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
        if (!missing)
        {
            char name[768];
            if (WideCharToMultiByte(CP_UTF8, 0, path, -1, name, sizeof name, nullptr, nullptr) == 0)
                lstrcpyA(name, "a file");
            log("%s could not be opened (error %lu)", name, error);
        }
        return false;
    }
    DWORD got = 0;
    BOOL ok = ReadFile(file, text, size - 1, &got, nullptr);
    CloseHandle(file);
    if (!ok)
        return false;
    text[got] = 0;
    return true;
}

} // namespace hmk
