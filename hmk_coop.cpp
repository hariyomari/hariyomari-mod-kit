// ---- the host's settings ------------------------------------------------------------------------
#include "hmk_coop.hpp"

#include "hmk.hpp"
#include "hmk_settings.hpp"

#include <windows.h>

#include <cstdint>
#include <cstring>

namespace hmk::coop
{

namespace
{

constexpr uint64_t kRowKey = 0x54534F484B4D48ull; // "HMKHOST"
constexpr uint32_t kMagic = 0x31434D48u;          // "HMC1"
constexpr uint32_t kRetryMs = 5000u;
constexpr uint32_t kLogLimit = 64u;

// The host's row. `values` holds the shared settings one after another in the schema's order, a
// Toggle as 1 byte, a Number or a Key as 4 and a Combo as 8. `mark` is made from their names and
// kinds, so a row from a version of the mod with other shared settings isn't read.
struct Row
{
    uint32_t magic;
    uint32_t mark;
    uint8_t values[HF_SHARE_VALUE_MAX - 8];
};

// Game thread.
uint32_t role = HF_SESSION_SOLO;
uint32_t version = 0xFFFFFFFFu; // the session's when the role was last read
Row shared;                     // what this machine set as the host
uint32_t sharedBytes;
ULONGLONG refusedAt; // when the shared table last refused the row, 0 for not
bool hostOn;
bool tooLong; // the log said the shared settings don't fit in a row
uint32_t logged;

uint32_t width(const settings::Setting& setting)
{
    switch (setting.kind)
    {
        case settings::Kind::Toggle:
            return 1;
        case settings::Kind::Combo:
            return 8;
        case settings::Kind::Number:
        case settings::Kind::Key:
            break;
    }
    return 4;
}

// Puts the shared settings of `from` in a row. Returns the row's bytes, or 0 when the schema shares
// nothing or more than a row holds.
uint32_t pack(const settings::Schema& schema, const void* from, Row& row)
{
    uint32_t at = 0;
    uint32_t mark = 2166136261u; // FNV-1a
    for (uint32_t i = 0; i < schema.count; i++)
    {
        const settings::Setting& setting = schema.settings[i];
        if ((setting.flags & settings::kHostShared) == 0)
            continue;
        const uint32_t bytes = width(setting);
        if (at + bytes > sizeof row.values)
            return 0;
        memcpy(row.values + at, settings::flag(from, setting), bytes);
        at += bytes;
        for (const char* c = setting.key; *c; c++)
            mark = (mark ^ static_cast<uint8_t>(*c)) * 16777619u;
        mark = (mark ^ static_cast<uint8_t>(setting.kind)) * 16777619u;
    }
    row.magic = kMagic;
    row.mark = mark;
    return at != 0 ? at + 8 : 0;
}

// Puts a row's values in the shared settings of `into`.
void unpack(const settings::Schema& schema, const Row& row, void* into)
{
    uint32_t at = 0;
    for (uint32_t i = 0; i < schema.count; i++)
    {
        const settings::Setting& setting = schema.settings[i];
        if ((setting.flags & settings::kHostShared) == 0)
            continue;
        const uint32_t bytes = width(setting);
        memcpy(settings::flag(into, setting), row.values + at, bytes);
        if (setting.kind == settings::Kind::Toggle)
            *settings::flag(into, setting) = row.values[at] != 0;
        at += bytes;
    }
}

bool anyShared(const settings::Schema& schema)
{
    for (uint32_t i = 0; i < schema.count; i++)
        if ((schema.settings[i].flags & settings::kHostShared) != 0)
            return true;
    return false;
}

} // namespace

void start()
{
    role = HF_SESSION_SOLO;
    version = 0xFFFFFFFFu;
    shared = {};
    sharedBytes = 0;
    refusedAt = 0;
    hostOn = false;
    tooLong = false;
    logged = 0;
}

Lobby sync(const settings::Schema& schema, const void* own, void* inForce)
{
    memcpy(inForce, own, schema.size);
    if (!anyShared(schema) || !HMK_HAS(share_get))
        return {};
    Row mine{};
    const uint32_t bytes = pack(schema, own, mine);
    if (bytes == 0)
    {
        if (!tooLong)
            log("co-op: %s shares more settings than a row of the shared table holds: each player "
                "keeps their own",
                schema.title);
        tooLong = true;
        return {};
    }

    HfSession session{};
    api()->session(mod(), &session);
    if (session.version != version || session.role != role)
    {
        if (session.role != role)
            HMK_LOG_CAPPED(logged,
                           kLogLimit,
                           "co-op: %s",
                           session.role == HF_SESSION_HOST
                               ? "hosting; this machine's shared settings are everyone's"
                           : session.role == HF_SESSION_JOINER
                               ? "joined; the host's shared settings apply"
                               : "solo; this machine's own settings apply");
        version = session.version;
        role = session.role;
        shared = {};
        sharedBytes = 0;
        refusedAt = 0;
    }

    bool on = false;
    if (role == HF_SESSION_HOST)
    {
        const ULONGLONG ms = GetTickCount64();
        const bool changed = bytes != sharedBytes || memcmp(&mine, &shared, bytes) != 0;
        if (changed && (refusedAt == 0 || ms - refusedAt >= kRetryMs))
        {
            if (api()->share_set(mod(), kRowKey, &mine, bytes) == 0)
            {
                shared = mine;
                sharedBytes = bytes;
                refusedAt = 0;
                HMK_LOG_CAPPED(logged,
                               kLogLimit,
                               "co-op: shared this machine's settings with the lobby");
            }
            else
            {
                refusedAt = ms; // the loader's log says why
                HMK_LOG_CAPPED(logged,
                               kLogLimit,
                               "co-op: the shared table refused this machine's settings; tried "
                               "again in %u s",
                               kRetryMs / 1000);
            }
        }
    }
    else if (role == HF_SESSION_JOINER)
    {
        Row theirs{};
        if (api()->share_get(mod(), kRowKey, &theirs, sizeof theirs) == bytes &&
            theirs.magic == kMagic && theirs.mark == mine.mark)
        {
            unpack(schema, theirs, inForce);
            settings::clamp(schema, inForce);
            on = true;
        }
    }
    if (on != hostOn)
        HMK_LOG_CAPPED(logged,
                       kLogLimit,
                       on ? "co-op: the host's settings are in force"
                          : "co-op: no host's settings now; this machine's own apply");
    hostOn = on;
    return {
        .hosting = role == HF_SESSION_HOST,
        .hostOn = on,
    };
}

} // namespace hmk::coop
