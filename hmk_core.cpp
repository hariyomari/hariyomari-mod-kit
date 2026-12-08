// ---- context ------------------------------------------------------------------------------------
#include "hmk.hpp"
#include "hmk_coop.hpp"
#include "hmk_hub.hpp"

#include <windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace hmk
{

namespace
{

const HfApi* hfApi;
HfMod* hfMod;
bool gotSlot; // HellForge gave the game-thread slot
// The mod's tick, nullptr until onTick. Written at init and read by the game thread.
std::atomic<void (*)()> modTick;
Manifest ownManifest; // "" when unknown
bool manifestRead;    // set whatever the read gave, so no other thread ever reads the file

void gameThread(HfMod*, float, void*)
{
    hub::tick(); // the kit's own tick, before the mod's
    void (*tick)() = modTick.load();
    if (tick != nullptr)
        tick();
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

// Reads a file in the mod's folder into `text`.
bool readModFile(const char* name, char* text, uint32_t size)
{
    const char* folder = hfApi->mod_folder(hfMod);
    if (folder == nullptr)
        return false;
    char path[1024];
    wchar_t wide[1024];
    bool missing = false;
    snprintf(path, sizeof path, "%s\\%s", folder, name);
    return MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1024) &&
           readText(wide, text, size, missing);
}

void readManifest()
{
    static char text[4096];
    if (readModFile("hellforge-mod.json", text, sizeof text))
    {
        jsonText(text, "version", ownManifest.version, sizeof ownManifest.version);
        jsonText(text, "released", ownManifest.released, sizeof ownManifest.released);
        jsonText(text, "id", ownManifest.id, sizeof ownManifest.id);
    }
    if (!readModFile("hmk-mod.json", text, sizeof text))
        return;
    char released[sizeof ownManifest.released];
    jsonText(text, "released", released, sizeof released);
    if (released[0])
        memcpy(ownManifest.released, released, sizeof released);
    jsonText(text, "summary", ownManifest.summary, sizeof ownManifest.summary);
}

} // namespace

// A DLL that stays loaded keeps its globals, so a second start begins again from nothing.
void start(const HfApi* api, HfMod* mod)
{
    hfApi = api;
    hfMod = mod;
    modTick.store(nullptr);
    ownManifest = {};
    manifestRead = false;
    coop::start();
    hub::join();
    // the slot is taken now, so the settings menu works whatever the mod finds out about the game
    gotSlot = hf_on_game_thread(hfMod, gameThread, nullptr) == 0;
}

void stop()
{
    modTick.store(nullptr);
    hub::leave();
}

const HfApi* api()
{
    return hfApi;
}
HfMod* mod()
{
    return hfMod;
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
    hfApi->log(hfMod, "%s", line);
}

bool onTick(void (*tick)())
{
    modTick.store(tick);
    return gotSlot;
}

const Manifest& manifest()
{
    if (!manifestRead)
    {
        readManifest();
        manifestRead = true;
    }
    return ownManifest;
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
