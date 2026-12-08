// A mod's settings in co-op. The host's value of every kHostShared setting (hmk_settings.hpp) is
// everyone's in the lobby. The host puts them in a row of the mod's shared table, which HellForge
// gives every machine of the lobby, late joiners too. A joined player uses the row while it is
// there, and it never changes their own settings.
#pragma once

#include "hmk_settings.hpp"

namespace hmk::coop
{

// The same two as sheet::View has, for the page's publish.
struct Lobby
{
    bool hosting; // the host of a lobby
    bool hostOn;  // joined, with the host's values in force
};

// Forgets the lobby. hmk::start calls it.
void start();

// Fills `inForce` with `own`, and while joined with the host's values in its kHostShared settings.
// As the host it shares `own`'s. `inForce` is what the mod puts in force and what the page's
// publish takes as `host`. Game thread, every so often and after a change to `own`. With a
// HellForge that has no shared table, every player keeps their own settings.
Lobby sync(const settings::Schema& schema, const void* own, void* inForce);

} // namespace hmk::coop
