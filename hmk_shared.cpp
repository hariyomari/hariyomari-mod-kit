#include "hmk_shared.hpp"

#include "hmk.hpp"
#include "hmk_hub.hpp"
#include "hmk_shared_schema.hpp"
#include "hmk_sheet.hpp"

#include <type_traits>

namespace hmk::shared
{

namespace
{

// What the schema asks of the struct, and hmk_hub.h of the modifiers' bits.
static_assert(sizeof(Shared) <= settings::kSettingsMax);
static_assert(std::has_unique_object_representations_v<Shared>, "Shared has padding");
static_assert(offsetof(Shared, menuMods) == offsetof(Shared, menuKey) + sizeof(uint32_t),
              "menu_key's modifiers come right after its key");
static_assert(input::kCtrl == 1 && input::kShift == 2 && input::kAlt == 4);

// The sheet's draft, capture and Apply are split between the threads as hmk_sheet.hpp says.
sheet::Sheet own;

void frameCall(void*, const HmkPageIn* in, HmkPageOut* out)
{
    sheet::frame(own, in, out);
}

void shownCall(void*, int shown)
{
    sheet::shown(own, shown != 0);
}

constexpr HmkPage kPage = {
    .size = sizeof(HmkPage),
    .version = HMK_HUB_VERSION,
    .id = "",
    .title = "settings menu",
    .mod_version = "",
    .released = "",
    .frame = frameCall,
    .shown = shownCall,
    .user = nullptr,
    .summary = "the keys that open this menu and its size, for every mod in it.",
};

// Game thread.
uint32_t stampSeen; // the registry's stamp when the page was last filled
bool fileChecked;   // this host looked for shared.ini

Shared fromRegistry(const HmkHub& hub)
{
    const uint32_t combo = hub::load(hub.menu_key);
    return {
        .menuKey = combo & 0xFFFF,
        .menuMods = combo >> 16 & 7,
        .menuSize = hub::load(hub.menu_size),
    };
}

// The stamp goes up last, so a mod that sees it move reads the new values.
void toRegistry(HmkHub& hub, const Shared& s, bool stamp)
{
    hub::store(hub.menu_key, s.menuKey | s.menuMods << 16);
    hub::store(hub.menu_size, s.menuSize);
    if (stamp)
        InterlockedIncrement(reinterpret_cast<volatile LONG*>(&hub.stamp));
}

void publish(const HmkHub& hub)
{
    const Shared s = fromRegistry(hub);
    sheet::publish(own, &s, &s, {});
}

} // namespace

void load(HmkHub& hub)
{
    Shared s;
    settings::read(kSchema, &s);
    toRegistry(hub, s, false);
}

void seed(uint32_t key, uint32_t mods, const char* where)
{
    HmkHub* hub = hub::registry();
    if (hub == nullptr)
        return;
    if (settings::exists(kSchema))
    {
        log("menu_key in %s is not read any more: the settings menu's key is in %s now",
            where,
            kSchema.file);
        return;
    }
    // 0.4.0 wrote its default in every file, so only a key the player chose is kept
    if (key == VK_OEM_PLUS && mods == input::kCtrl)
        return;
    Shared s = fromRegistry(*hub);
    s.menuKey = key;
    s.menuMods = mods;
    settings::clamp(kSchema, &s);
    toRegistry(*hub, s, true);
    const bool saved = settings::update(kSchema, &s);
    log("menu_key in %s is the settings menu's key from now on%s %s",
        where,
        saved ? ", kept in" : ", but could not be saved in",
        kSchema.file);
}

const HmkPage& page()
{
    return kPage;
}

void start()
{
    own.schema = &kSchema;
    own.legacyNote = nullptr;
    stampSeen = 0;
    fileChecked = false;
    const HmkHub* hub = hub::registry();
    if (hub != nullptr)
        publish(*hub);
}

void tick(HmkHub& hub, bool hosting)
{
    const uint32_t stamp = hub::load(hub.stamp);
    if (stamp != stampSeen)
    {
        stampSeen = stamp;
        publish(hub);
    }
    if (!hosting)
    {
        fileChecked = false;
        return;
    }
    if (!fileChecked)
    {
        // by the host's first tick every mod that started with the game has read its own file, so
        // none of them has a menu_key to give
        fileChecked = true;
        if (!settings::exists(kSchema))
        {
            const Shared s = fromRegistry(hub);
            if (settings::update(kSchema, &s))
                log("%s written with the settings menu's settings", kSchema.file);
        }
    }
    Shared asked;
    if (!sheet::take(own, &asked))
        return;
    settings::clamp(kSchema, &asked);
    toRegistry(hub, asked, true);
    const bool saved = settings::update(kSchema, &asked);
    char name[48];
    input::comboName(asked.menuKey, asked.menuMods, name, sizeof name);
    log("settings menu: applied%s; %s opens and closes it, size %u%%",
        saved ? " and saved" : " (not saved)",
        name,
        asked.menuSize);
    stampSeen = hub::load(hub.stamp);
    publish(hub);
}

} // namespace hmk::shared
