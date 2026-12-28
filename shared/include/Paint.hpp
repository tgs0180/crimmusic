#pragma once
// Colours and small drawing helpers for everything both apps draw themselves.
// Used by both apps: the desktop one and the iPhone one.
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <vector>
#include "imgui.h"

struct SongShape;
class Player;
enum class Visualizer;

namespace paint {
    // The colours of the look you chose (see Theme.hpp, which changes them).
    // What's here is the classic look.
    inline unsigned int base    = 0x0d0809;
    inline unsigned int surface = 0x1b1114;
    inline unsigned int overlay = 0x2a191d;
    inline unsigned int muted   = 0x75595f;
    inline unsigned int subtle  = 0xa8898f;
    inline unsigned int text    = 0xefe1e3;
    inline unsigned int pink    = 0xff6b9a;
    inline unsigned int crimson = 0xe01040;
    inline unsigned int bright  = 0xfc0556;
    inline unsigned int blood   = 0x8c0a26;
    constexpr unsigned int gold   = 0xffc857;

    // The rest of the look.
    inline float glow = 0.0f;        // how much things glow, 0 to 1
    inline float pulse = 0.0f;       // jumps up with every bass note, 0 to 1
    inline float corners = 1.0f;     // how round: 0 = square, 1 = normal
    inline float accentTurn = 0.0f;  // how far the accent colour is from the classic crimson (part of a circle)

    struct Rect {
        float x = 0, y = 0, w = 0, h = 0;
        bool has(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
        ImVec2 min() const { return ImVec2(x, y); }
        ImVec2 max() const { return ImVec2(x + w, y + h); }
        float cx() const { return x + w / 2; }
        float cy() const { return y + h / 2; }
    };

    struct Fonts {
        ImFont* regular = nullptr;
        ImFont* semi = nullptr;
        ImFont* bold = nullptr;
    };

    // (doesn't use ImGui's style, so it also works for pictures drawn off screen)
    inline ImU32 col(unsigned int rgb, float alpha = 1.0f) {
        return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f));
    }
    inline unsigned int mix(unsigned int a, unsigned int b, float t) {
        auto part = [&](int shift) {
            float x = (a >> shift) & 0xFF, y = (b >> shift) & 0xFF;
            return static_cast<unsigned int>(x + (y - x) * std::clamp(t, 0.0f, 1.0f) + 0.5f) << shift;
        };
        return part(16) | part(8) | part(0);
    }

    inline float easeOut(float t) { t = 1.0f - std::clamp(t, 0.0f, 1.0f); return 1.0f - t * t * t; }
    // Shoots past the end a little and comes back.
    inline float easeBack(float t) {
        t = std::clamp(t, 0.0f, 1.0f) - 1.0f;
        return 1.0f + 2.7f * t * t * t + 1.7f * t * t;
    }

    inline float width(ImFont* font, float size, const std::string& text) {
        return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str(), text.c_str() + text.size()).x;
    }
    inline void write(ImDrawList* dl, ImFont* font, float size, float x, float y, ImU32 colour, const std::string& text) {
        dl->AddText(font, size, ImVec2(x, y), colour, text.c_str(), text.c_str() + text.size());
    }
    inline void centred(ImDrawList* dl, ImFont* font, float size, float cx, float y, ImU32 colour, const std::string& text) {
        write(dl, font, size, cx - width(font, size, text) / 2, y, colour, text);
    }
    // Cuts text off with "..." so it fits (careful not to cut a letter in half).
    std::string fit(ImFont* font, float size, const std::string& text, float maxWidth);
    // Splits text into lines that fit.
    std::vector<std::string> wrap(ImFont* font, float size, const std::string& text, float maxWidth);

    inline void fill(ImDrawList* dl, const Rect& r, ImU32 colour, float rounding = 0.0f) { dl->AddRectFilled(r.min(), r.max(), colour, rounding * corners); }

    // A light that gets weaker towards its edge.
    void light(ImDrawList* dl, float cx, float cy, float radius, unsigned int colour, float alpha);
    // The glow around a box, a button or a word. Draw it before the thing itself.
    // These draw nothing when the look has no glow.
    void halo(ImDrawList* dl, const Rect& r, float rounding, unsigned int colour, float strength = 1.0f);
    void haloCircle(ImDrawList* dl, float cx, float cy, float radius, unsigned int colour, float strength = 1.0f);
    void haloText(ImDrawList* dl, ImFont* font, float size, float x, float y, unsigned int colour, float alpha, const std::string& text);
    // A colour that was picked to go with crimson, turned to go with the accent colour.
    unsigned int tinted(unsigned int rgb);

    std::string duration(double seconds);       // "1 h 6 m"
    std::string clock(double seconds);          // "3:07"
    std::string day(const std::string& iso);    // "2026-12-06" -> "6 Dec 2026"

    // The seek bar as a waveform. shape may be nullptr (then it's a row of dots).
    void waveform(ImDrawList* dl, const Rect& r, const SongShape* shape, float fraction, float alpha = 1.0f);
}

// The moving bars, wave or ring that follow the music.
class SoundView {
    public:
        void draw(ImDrawList* dl, const paint::Rect& r, Player& player, Visualizer mode, float alpha);
        // Bars around a square (the cover), for Visualizer::Ring.
        void ring(ImDrawList* dl, const paint::Rect& cover, Player& player, float alpha, bool round = false);
        // How loud the bass is right now, 0 to 1.
        float bass(Player& player);

    private:
        static constexpr int bars = 48;
        void listen(Player& player);
        std::vector<float> level = std::vector<float>(bars, 0.0f);
        std::vector<float> samples;
        int frame = -1;
};
