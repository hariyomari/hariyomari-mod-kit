#include "hmk_page.hpp"

#include "hmk.hpp"
#include "hmk_hub.hpp"
#include "hmk_shared.hpp"

namespace hmk::page
{

namespace
{

// Set by add at init. The menu's host reads `entry` through the registry from then on.
sheet::Sheet mine;
HmkPage entry;
bool added;

void frameCall(void*, const HmkPageIn* in, HmkPageOut* out)
{
    sheet::frame(mine, in, out);
}

void shownCall(void*, int shown)
{
    sheet::shown(mine, shown != 0);
}

} // namespace

bool add(const Spec& given)
{
    added = false;
    if (!HMK_HAS(screen_show))
    {
        log("no settings menu (HellForge without screens over the game): "
            "the settings file still works");
        return false;
    }
    if (given.schema->size > settings::kSettingsMax)
    {
        log("no settings menu (%s has %u bytes of settings and the kit takes %u)",
            given.schema->title,
            given.schema->size,
            settings::kSettingsMax);
        return false;
    }
    const Manifest& about = manifest(); // read now, so no draw ever reads the file
    mine.schema = given.schema;
    mine.legacyNote = given.legacyNote;
    sheet::publish(mine, given.schema->defaults, given.schema->defaults, {});
    entry = {
        .size = sizeof(HmkPage),
        .version = HMK_HUB_VERSION,
        .id = about.id,
        .title = given.title,
        .mod_version = about.version,
        .released = about.released,
        .frame = frameCall,
        .shown = shownCall,
        .user = nullptr,
        .summary = about.summary,
    };
    shared::start();
    added = hub::add(entry, given.screenName);
    return added;
}

void publish(const void* own, const void* host, const View& view)
{
    if (added)
        sheet::publish(mine, own, host, view);
}

void inGame(bool now)
{
    mine.inMission.store(now);
}

bool take(void* draft)
{
    return added && sheet::take(mine, draft);
}

} // namespace hmk::page
