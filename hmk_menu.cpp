#include "hmk_menu.hpp"

#include <cstddef>
#include <cstring>

namespace hmk::menu
{

namespace
{

// Render thread.
bool overBox;         // the mouse is over a box
float factor = 1.17f; // the menu's size

} // namespace

void setScale(float size)
{
    factor = size;
}

float scale(float n)
{
    return n * factor;
}

bool box(const HfDraw& d,
         const HfInput& in,
         float x0,
         float y0,
         float x1,
         float y1,
         const char* text,
         Look look)
{
    const bool enabled = look != Look::Host && look != Look::Off;
    if (isOver(in, x0, y0, x1, y1))
        overBox = true; // even a disabled box is no place to drag the menu from
    const bool over = enabled && isOver(in, x0, y0, x1, y1);
    HfColour fill;
    HfColour line;
    HfColour ink;
    float thick = 1.0f;
    uint32_t face = HF_FACE_BODY;
    switch (look)
    {
        case Look::Chosen:
            fill = line = kChosen;
            ink = kChosenInk;
            face = HF_FACE_TITLE;
            break;
        case Look::Outline:
            fill = 0;
            line = HF_RGBA(68, 71, 76, 255);
            ink = HF_RGBA(133, 136, 141, 255);
            break;
        case Look::Host:
            fill = line = HF_RGBA(92, 94, 98, 255);
            ink = HF_RGBA(26, 26, 26, 255);
            face = HF_FACE_TITLE;
            break;
        case Look::Off:
            fill = 0;
            line = HF_RGBA(51, 54, 58, 255);
            ink = HF_RGBA(90, 93, 98, 255);
            break;
        default:
            fill = HF_RGBA(42, 44, 48, 255);
            line = HF_RGBA(68, 71, 76, 255);
            ink = kText;
            break;
    }
    if (over && look != Look::Chosen)
    {
        line = kHotLine;
        ink = HF_RGBA(235, 235, 235, 255);
    }
    if (look == Look::Focus)
    {
        line = kFocusLine;
        thick = 2.0f;
    }
    d.rect(x0, y0, x1, y1, fill, line, thick);
    d.text((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, text, scale(13.0f), face, HF_ALIGN_CENTRE, ink);
    return over && (in.pressed & HF_MOUSE_LEFT) != 0;
}

void clearBoxHit()
{
    overBox = false;
}
bool boxHit()
{
    return overBox;
}

void sharedMark(const HfDraw& d, float x, float y, HfColour colour)
{
    static const HfPoint kCrown[7] = {
        {
            .x = 1.5f,
            .y = 8.6f,
        },
        {
            .x = 1.5f,
            .y = 2.6f,
        },
        {
            .x = 4.6f,
            .y = 5.4f,
        },
        {
            .x = 7.0f,
            .y = 1.2f,
        },
        {
            .x = 9.4f,
            .y = 5.4f,
        },
        {
            .x = 12.5f,
            .y = 2.6f,
        },
        {
            .x = 12.5f,
            .y = 8.6f,
        },
    };
    HfPoint points[7];
    for (int i = 0; i < 7; i++)
        points[i] = HfPoint{
            .x = x + scale(kCrown[i].x - 7.0f),
            .y = y + scale(kCrown[i].y - 5.0f),
        };
    d.polygon(points, 7, colour);
}

float wrap(const HfDraw& d,
           float x,
           float y,
           float width,
           const char* text,
           float size,
           uint32_t face,
           HfColour colour,
           bool draw)
{
    char line[256];
    const char* rest = text;
    while (*rest)
    {
        size_t fit = 0;
        size_t n = 0;
        while (rest[n] && n < sizeof line - 1)
        {
            size_t word = n;
            while (rest[word] == ' ')
                word++;
            while (rest[word] && rest[word] != ' ')
                word++;
            if (word >= sizeof line)
                break;
            memcpy(line, rest, word);
            line[word] = 0;
            if (fit != 0 && d.text_width(line, size, face) > width)
                break;
            fit = n = word;
        }
        if (fit == 0)
            fit = strlen(rest) < sizeof line - 1 ? strlen(rest) : sizeof line - 1;
        memcpy(line, rest, fit);
        line[fit] = 0;
        if (draw)
            d.text(x, y + size * 0.6f, line, size, face, HF_ALIGN_LEFT, colour);
        y += size * 1.35f;
        rest += fit;
        while (*rest == ' ')
            rest++;
    }
    return y;
}

void hoverCard(const HfDraw& d, const HfInput& in, const char* first, const char* body, bool light)
{
    const float size = scale(13.0f);
    const float line = size * 1.35f;
    const float inset = scale(10.0f);
    const uint32_t face = light ? HF_FACE_BODY : HF_FACE_TITLE;
    float width = scale(250.0f);
    float inner = width - 2.0f * inset;
    if (body == nullptr)
        width = d.text_width(first, size, face) + 2.0f * inset;
    float height =
        scale(8.0f) + line +
        (body != nullptr ? scale(3.0f) + wrap(d, 0, 0, inner, body, size, HF_FACE_BODY, 0, false)
                         : 0.0f) +
        scale(6.0f);
    float x = in.x + scale(16.0f);
    float y = in.y + scale(20.0f);
    if (x + width > d.width - 4.0f)
        x = in.x - scale(16.0f) - width;
    if (y + height > d.height - 4.0f)
        y = in.y - scale(8.0f) - height;
    d.rect(x, y, x + width, y + height, HF_RGBA(27, 29, 32, 250), HF_RGBA(58, 60, 64, 255), 1.0f);
    d.text(x + inset,
           y + scale(8.0f) + size * 0.6f,
           first,
           size,
           face,
           HF_ALIGN_LEFT,
           light ? HF_RGBA(167, 170, 174, 255) : HF_RGBA(228, 228, 228, 255));
    if (body != nullptr)
        wrap(d,
             x + inset,
             y + scale(8.0f) + line + scale(3.0f),
             inner,
             body,
             size,
             HF_FACE_BODY,
             HF_RGBA(167, 170, 174, 255),
             true);
}

} // namespace hmk::menu
