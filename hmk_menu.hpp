// The widgets of a menu drawn over the game. They draw only through HfDraw, so they are for a
// screen's draw callback on HellForge's render thread.
#pragma once

#include "hellforge_mod.h"

#include <cstdint>

namespace hmk::menu
{

// Every size in the menu is in the screen's units (1080 high at any resolution) times the menu's
// size. A page sets the size at the start of each call, from what the screen's host hands it.
void setScale(float size);
float scale(float n);

// Greys in the game's fonts. Light grey marks what is chosen, gold what the host set and blue what
// this machine sets for its lobby.
constexpr HfColour kText = HF_RGBA(207, 207, 207, 255);
constexpr HfColour kTitle = HF_RGBA(218, 218, 218, 255);
constexpr HfColour kDim = HF_RGBA(134, 137, 142, 255);
constexpr HfColour kFaint = HF_RGBA(116, 119, 124, 255);
constexpr HfColour kLine = HF_RGBA(52, 55, 59, 255);
constexpr HfColour kGold = HF_RGBA(194, 168, 78, 255);
constexpr HfColour kBlue = HF_RGBA(96, 156, 214, 255);
constexpr HfColour kNote = HF_RGBA(214, 150, 80, 255);
constexpr HfColour kHotLine = HF_RGBA(150, 153, 158, 255);   // an outline under the mouse
constexpr HfColour kFocusLine = HF_RGBA(214, 214, 214, 255); // a box waiting for a key
constexpr HfColour kChosen = HF_RGBA(212, 212, 212, 255);    // a chosen box
constexpr HfColour kChosenInk = HF_RGBA(17, 17, 17, 255);
constexpr HfColour kHover = HF_RGBA(29, 31, 35, 255); // behind a row under the mouse
constexpr HfColour kPanel = HF_RGBA(12, 13, 15, 240); // the menu's box
constexpr HfColour kPanelLine = HF_RGBA(44, 46, 50, 255);

// How a box looks. A Host or Off box takes no click.
enum class Look : uint8_t
{
    Plain,
    Chosen,  // light
    Outline, // a choice not chosen
    Host,    // the host's choice
    Off,
    Focus, // plain, waiting for a key
};

inline bool isOver(const HfInput& in, float x0, float y0, float x1, float y1)
{
    return in.x >= x0 && in.x < x1 && in.y >= y0 && in.y < y1;
}

// A click counts when the button goes up over the place it went down on, and not when the mouse
// left that place while held. Returns true on that release. `held` is set
// while the button is held over the place it went down on. A place is known by its rectangle, so
// it must not move while held.
bool click(const HfInput& in, float x0, float y0, float x1, float y1, bool* held = nullptr);

// Forgets a press whose release no control saw. Call it at the start of each frame's draw.
void track(const HfInput& in);

// Returns true when the box is clicked (see click). It looks pressed while held.
bool box(const HfDraw& d,
         const HfInput& in,
         float x0,
         float y0,
         float x1,
         float y1,
         const char* text,
         Look look);

// True when the mouse was over a box drawn since clearBoxHit, whatever its look. A menu calls
// clearBoxHit before it draws a frame and then knows whether a press landed on a box.
void clearBoxHit();
bool boxHit();

// The co-op mark, a small solid crown centred at x, y.
void sharedMark(const HfDraw& d, float x, float y, HfColour colour);

// Wraps text at spaces to `width` and returns the y after its last line. With `draw` false it only
// measures.
float wrap(const HfDraw& d,
           float x,
           float y,
           float width,
           const char* text,
           float size,
           uint32_t face,
           HfColour colour,
           bool draw);

// A card at the mouse, kept on the screen. The first line is in the heavier face, or with `light`
// in the regular face and the descriptions' grey. `body`, when not nullptr, is wrapped under it.
void hoverCard(const HfDraw& d, const HfInput& in, const char* first, const char* body, bool light);

} // namespace hmk::menu
