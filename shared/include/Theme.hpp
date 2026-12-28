#pragma once
// How the app looks: the colours, the glow, the moving background and the
// shapes. A Look is one complete set of those choices. There's a list of
// ready-made ones, and you can change them and keep your own.
//
// Used by both apps: the desktop one and the iPhone one.
#include <string>
#include <vector>
#include "Paint.hpp"

enum class Backdrop { Plain, Light, Aurora, Lights, Stars, Embers, Sunset, Rain, Scanlines };
enum class Shade { Dark, Black, Tinted };

struct Look {
    std::string name = "Classic crimson";
    unsigned int accent = 0xe01040;      // buttons, the seek bar...
    unsigned int second = 0xff6b9a;      // the lyric line, the current song...
    unsigned int tone = 0xe01040;        // which colour the greys lean to
    Shade shade = Shade::Dark;
    Backdrop backdrop = Backdrop::Plain;
    float glow = 0.0f;                   // 0 = none, 1 = a lot
    bool beat = false;                   // the glow jumps with the bass
    bool moving = true;                  // the background moves
    float corners = 1.0f;                // 0 = square, 1 = normal, 2 = very round
    bool rainbow = false;                // the colours slowly go round
    bool fromCover = false;              // the colours come from the album cover
    bool record = false;                 // the big cover is a turning record

    bool operator==(const Look& o) const {
        return name == o.name && sameStyle(o);
    }
    bool sameStyle(const Look& o) const {
        return accent == o.accent && second == o.second && tone == o.tone && shade == o.shade && backdrop == o.backdrop && glow == o.glow &&
               beat == o.beat && moving == o.moving && corners == o.corners && rainbow == o.rainbow && fromCover == o.fromCover && record == o.record;
    }
};

struct LookGroup {
    const char* name;
    std::vector<Look> looks;
};

namespace theme {
    // The ready-made looks. The very first one is how the app always looked.
    const std::vector<LookGroup>& presets();
    // Something nobody has ever seen before.
    Look surprise();

    // Call at the start of every frame, before drawing anything: sets the
    // colours in paint::. bass: how loud the low notes are now (0 to 1).
    // coverAccent/coverSecond: colours of the current cover, or 0.
    void update(const Look& look, float bass, bool playing, unsigned int coverAccent, unsigned int coverSecond);

    // The background of a whole screen. Draws nothing for Backdrop::Plain.
    void backdrop(ImDrawList* dl, const paint::Rect& r, float strength = 1.0f);
    bool hasBackdrop();

    // A small picture of what a look looks like, for the list of looks.
    void preview(ImDrawList* dl, const paint::Rect& r, const Look& look);

    // The big cover (or the turning record).
    bool record();
    void cover(ImDrawList* dl, const paint::Rect& r, ImTextureID texture, float rounding, float alpha);

    // Another hue for a colour, and back. hue: 0 to 360.
    unsigned int withHue(unsigned int rgb, float hue);
    float hueOf(unsigned int rgb);
}
