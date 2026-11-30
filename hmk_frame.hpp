// What the settings menu's host draws around a page. That is the dim over the game, the box, the
// title line with the version, the list of mods beside the box and the dragging. The two functions
// are the callbacks of the host's screen, on HellForge's render thread.
#pragma once

#include "hellforge_mod.h"

namespace hmk::frame
{

int draw(void* user, const HfDraw* d, const HfInput* in, float dt);
void opened(void* user, int open);

} // namespace hmk::frame
