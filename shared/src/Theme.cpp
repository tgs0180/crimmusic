#include "Theme.hpp"
#include "imgui_internal.h"
#include <SDL3/SDL.h>
#include <array>

using namespace paint;

namespace {

constexpr float turn = 6.2831853f;

struct State {
    Look look;
    float angle = 0;        // of the record
    float hue = 0;          // of the rainbow
    float time = 0;         // of the moving background (stands still when moving is off)
    unsigned int coverA = 0, coverB = 0; // slides from one cover's colours to the next
};
State now;

// ------------------------------------------------------------------ colours
struct Hsl { float h, s, l; };

Hsl toHsl(unsigned int rgb) {
    float r = ((rgb >> 16) & 0xFF) / 255.0f, g = ((rgb >> 8) & 0xFF) / 255.0f, b = (rgb & 0xFF) / 255.0f;
    float most = std::max({ r, g, b }), least = std::min({ r, g, b }), d = most - least;
    Hsl c{ 0, 0, (most + least) / 2 };
    if (d < 0.0001f) return c;
    c.s = d / (1 - std::fabs(2 * c.l - 1));
    if (most == r) c.h = (g - b) / d;
    else if (most == g) c.h = (b - r) / d + 2;
    else c.h = (r - g) / d + 4;
    c.h /= 6;
    if (c.h < 0) c.h += 1;
    return c;
}

unsigned int fromHsl(float h, float s, float l) {
    h -= std::floor(h);
    s = std::clamp(s, 0.0f, 1.0f);
    l = std::clamp(l, 0.0f, 1.0f);
    float a = s * std::min(l, 1 - l);
    auto part = [&](float n) {
        float k = std::fmod(n + h * 12, 12.0f);
        return static_cast<unsigned int>((l - a * std::max(-1.0f, std::min({ k - 3, 9 - k, 1.0f }))) * 255 + 0.5f);
    };
    return part(0) << 16 | part(8) << 8 | part(4);
}

unsigned int shiftHue(unsigned int rgb, float by) {
    Hsl c = toHsl(rgb);
    return fromHsl(c.h + by, c.s, c.l);
}

// Makes a colour from a cover fit for buttons: not too dark and not too light.
unsigned int usable(unsigned int rgb, float low, float high) {
    Hsl c = toHsl(rgb);
    return fromHsl(c.h, c.s < 0.08f ? c.s : std::max(c.s, 0.55f), std::clamp(c.l, low, high));
}

// Fills in paint::base, paint::text and so on for a look.
void setColours(const Look& look) {
    Look classic;
    accentTurn = 0;
    if (look.accent == classic.accent && look.second == classic.second && look.tone == classic.tone && look.shade == Shade::Dark) {
        base = 0x0d0809; surface = 0x1b1114; overlay = 0x2a191d; muted = 0x75595f; subtle = 0xa8898f; text = 0xefe1e3;
        pink = 0xff6b9a; crimson = 0xe01040; bright = 0xfc0556; blood = 0x8c0a26;
        return;
    }
    Hsl a = toHsl(look.accent), t = toHsl(look.tone);
    float s = t.s;
    crimson = look.accent;
    pink = look.second;
    bright = fromHsl(a.h, std::min(1.0f, a.s * 1.15f), std::min(0.72f, a.l + 0.06f));
    blood = fromHsl(a.h, a.s, a.l * 0.6f);
    accentTurn = a.s < 0.05f ? 0 : a.h - toHsl(classic.accent).h;
    if (look.shade == Shade::Black) {
        base = 0x000000;
        surface = fromHsl(t.h, s * 0.25f, 0.065f);
        overlay = fromHsl(t.h, s * 0.27f, 0.115f);
    }
    else if (look.shade == Shade::Tinted) {
        base = fromHsl(t.h, s * 0.62f, 0.075f);
        surface = fromHsl(t.h, s * 0.50f, 0.135f);
        overlay = fromHsl(t.h, s * 0.45f, 0.195f);
    }
    else {
        base = fromHsl(t.h, s * 0.27f, 0.041f);
        surface = fromHsl(t.h, s * 0.26f, 0.086f);
        overlay = fromHsl(t.h, s * 0.29f, 0.131f);
    }
    float up = look.shade == Shade::Tinted ? 0.06f : 0.0f;
    muted = fromHsl(t.h, s * 0.16f, 0.404f + up);
    subtle = fromHsl(t.h, s * 0.18f, 0.598f + up);
    paint::text = fromHsl(t.h, s * 0.35f, 0.91f);
}

// ------------------------------------------------------------------ shapes
// Always the same "random" number (0 to 1) for the same i.
float chance(int i, int salt) {
    unsigned int n = static_cast<unsigned int>(i) * 374761393u + static_cast<unsigned int>(salt) * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0f;
}

float wrapped(float v) { return v - std::floor(v); }

// Glowing curtains: see-through at the top and bottom, bright in between.
void curtain(ImDrawList* dl, const Rect& r, float t, int which, unsigned int colour, float alpha) {
    const int parts = 28;
    const ImVec2 uv = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    dl->PrimReserve(parts * 12, (parts + 1) * 3);
    unsigned int first = dl->_VtxCurrentIdx;
    for (int i = 0; i <= parts; i++) {
        float along = static_cast<float>(i) / parts;
        float wave = std::sin(along * 5.0f + t * 0.35f + which * 2.1f) * 0.09f + std::sin(along * 11.0f - t * 0.22f + which) * 0.035f;
        float middle = r.y + r.h * (0.22f + which * 0.17f + wave);
        float shimmer = 0.6f + 0.4f * std::sin(along * 17.0f + t * 0.6f + which * 1.3f);
        float px = r.x + along * r.w;
        dl->PrimWriteVtx(ImVec2(px, middle - r.h * 0.30f), uv, col(colour, 0));
        dl->PrimWriteVtx(ImVec2(px, middle), uv, col(colour, alpha * shimmer));
        dl->PrimWriteVtx(ImVec2(px, middle + r.h * 0.16f), uv, col(colour, 0));
    }
    for (int i = 0; i < parts; i++) {
        for (int half = 0; half < 2; half++) {
            unsigned int a = first + i * 3 + half, b = a + 1, c = a + 3, d = a + 4;
            for (unsigned int index : { a, b, d, a, d, c }) dl->PrimWriteIdx(static_cast<ImDrawIdx>(index));
        }
    }
}

void drawBackdrop(ImDrawList* dl, const Rect& r, Backdrop kind, float t, float strength) {
    if (kind == Backdrop::Plain || r.w <= 0 || r.h <= 0) return;
    const float big = std::max(r.w, r.h);
    const float unit = std::min(r.w, r.h) / 390.0f;  // 1 on a phone
    const float s = strength * (0.85f + 0.5f * pulse);
    dl->PushClipRect(r.min(), r.max(), true);
    switch (kind) {
        case Backdrop::Plain: break;
        case Backdrop::Light:
            light(dl, r.x + r.w * (0.5f + 0.12f * std::sin(t * 0.2f)), r.y - big * 0.05f, big * 0.62f, crimson, 0.34f * s);
            light(dl, r.x + r.w * (0.85f + 0.1f * std::cos(t * 0.17f)), r.y + r.h, big * 0.45f, pink, 0.13f * s);
            break;
        case Backdrop::Aurora:
            curtain(dl, r, t, 0, crimson, 0.30f * s);
            curtain(dl, r, t * 1.2f + 9, 1, pink, 0.20f * s);
            curtain(dl, r, t * 0.8f + 4, 2, mix(crimson, pink, 0.5f), 0.16f * s);
            break;
        case Backdrop::Lights:
            for (int i = 0; i < 6; i++) {
                float px = r.x + r.w * (0.5f + 0.48f * std::sin(t * (0.10f + 0.03f * i) + i * 1.9f));
                float py = r.y + r.h * (0.5f + 0.46f * std::cos(t * (0.08f + 0.025f * i) + i * 2.7f));
                light(dl, px, py, big * (0.20f + 0.07f * (i % 3)), i % 2 ? pink : crimson, 0.20f * s);
            }
            break;
        case Backdrop::Stars:
            light(dl, r.x + r.w * 0.75f, r.y + r.h * 0.2f, big * 0.5f, crimson, 0.14f * s);
            light(dl, r.x + r.w * 0.15f, r.y + r.h * 0.8f, big * 0.4f, pink, 0.08f * s);
            for (int i = 0; i < 110; i++) {
                float depth = 0.3f + 0.7f * chance(i, 3);
                float px = r.x + r.w * wrapped(chance(i, 1) + t * 0.004f * depth);
                float py = r.y + r.h * chance(i, 2);
                float twinkle = 0.45f + 0.55f * std::sin(t * (0.6f + 1.6f * chance(i, 4)) + i);
                float size = (0.5f + 1.1f * depth) * std::clamp(unit, 0.4f, 1.6f);
                unsigned int colour = i % 5 == 0 ? pink : paint::text;
                if (i % 11 == 0) light(dl, px, py, size * 7, colour, 0.30f * s * twinkle);
                dl->AddCircleFilled(ImVec2(px, py), size, col(colour, std::clamp(0.65f * depth * twinkle * strength, 0.0f, 1.0f)), 6);
            }
            break;
        case Backdrop::Embers:
            light(dl, r.x + r.w * 0.5f, r.y + r.h * 1.05f, big * 0.6f, crimson, 0.32f * s);
            for (int i = 0; i < 46; i++) {
                float age = wrapped(chance(i, 1) + t * (0.03f + 0.05f * chance(i, 2)));
                float px = r.x + r.w * chance(i, 3) + std::sin(t * 0.8f + i) * 14 * unit;
                float py = r.y + r.h * (1.03f - age);
                float size = (1.0f + 1.6f * chance(i, 4)) * std::clamp(unit, 0.4f, 1.6f);
                float fade = std::min(1.0f, age * 8) * (1 - age) * (0.7f + 0.3f * std::sin(t * 5 + i * 3));
                unsigned int colour = mix(pink, crimson, age);
                light(dl, px, py, size * 6, colour, 0.35f * fade * s);
                dl->AddCircleFilled(ImVec2(px, py), size, col(colour, 0.9f * fade * strength), 8);
            }
            break;
        case Backdrop::Sunset: {
            float horizon = r.y + r.h * 0.62f, floor = r.y + r.h - horizon;
            light(dl, r.cx(), horizon, big * 0.42f, crimson, 0.40f * s);
            // the sun, with stripes cut out of it
            float sun = std::min(r.w, r.h) * 0.24f;
            for (int i = 0; i < 24; i++) {
                float from = -1 + i / 12.0f, to = -1 + (i + (i > 10 ? 0.80f - (i - 10) * 0.035f : 1.0f)) / 12.0f;
                if (from >= 0.55f) break;
                float middle = (from + to) / 2, half = std::sqrt(std::max(0.0f, 1 - middle * middle)) * sun;
                float top = horizon - sun * 0.55f;
                dl->AddRectFilled(ImVec2(r.cx() - half, top + from * sun), ImVec2(r.cx() + half, top + to * sun), col(mix(pink, crimson, i / 18.0f), 0.24f * strength));
            }
            fill(dl, Rect{ r.x, horizon, r.w, floor }, col(base, 0.75f));
            for (int i = 0; i < 11; i++) { // the floor comes towards you
                float k = (i + wrapped(t * 0.35f)) / 11;
                float py = horizon + floor * k * k;
                dl->AddLine(ImVec2(r.x, py), ImVec2(r.x + r.w, py), col(pink, 0.34f * k * s), 1.2f);
            }
            for (int i = -14; i <= 14; i++)
                dl->AddLine(ImVec2(r.cx() + i * r.w * 0.035f, horizon), ImVec2(r.cx() + i * r.w * 0.19f, r.y + r.h), col(pink, 0.15f * s), 1.2f);
            dl->AddLine(ImVec2(r.x, horizon), ImVec2(r.x + r.w, horizon), col(pink, 0.5f * strength), 1.5f);
            break;
        }
        case Backdrop::Rain: {
            light(dl, r.cx(), r.y, big * 0.55f, crimson, 0.18f * s);
            const int drops = std::clamp(static_cast<int>(r.w / 13), 12, 110);
            for (int i = 0; i < drops; i++) {
                float length = r.h * (0.08f + 0.17f * chance(i, 2));
                float px = r.x + (i + 0.5f) * r.w / drops;
                float py = r.y - length + (r.h + length) * wrapped(chance(i, 1) + t * (0.05f + 0.10f * chance(i, 3)));
                unsigned int colour = i % 4 == 0 ? pink : crimson;
                ImU32 head = col(colour, 0.50f * s * (0.4f + 0.6f * chance(i, 4))), tail = col(colour, 0);
                dl->AddRectFilledMultiColor(ImVec2(px, py), ImVec2(px + 1.6f, py + length), tail, tail, head, head);
            }
            break;
        }
        case Backdrop::Scanlines: {
            light(dl, r.cx(), r.cy(), big * 0.65f, crimson, 0.20f * s);
            for (float py = r.y; py < r.y + r.h; py += 4) dl->AddRectFilled(ImVec2(r.x, py), ImVec2(r.x + r.w, py + 1), col(crimson, 0.09f * strength));
            float sweep = r.y + r.h * (wrapped(t * 0.07f) * 1.3f - 0.15f), h = r.h * 0.13f;
            ImU32 none = col(pink, 0), some = col(pink, 0.09f * s);
            dl->AddRectFilledMultiColor(ImVec2(r.x, sweep - h), ImVec2(r.x + r.w, sweep), none, none, some, some);
            break;
        }
    }
    dl->PopClipRect();
}

Look make(const char* name, unsigned int accent, unsigned int second, unsigned int tone, Shade shade, Backdrop backdrop, float glow, bool beat = false, float corners = 1.0f) {
    Look l;
    l.name = name;
    l.accent = accent;
    l.second = second;
    l.tone = tone;
    l.shade = shade;
    l.backdrop = backdrop;
    l.glow = glow;
    l.beat = beat;
    l.corners = corners;
    return l;
}

}

namespace theme {

const std::vector<LookGroup>& presets() {
    static const std::vector<LookGroup> all = [] {
        std::vector<LookGroup> g;
        g.push_back({ "Calm", {
            Look{},
            make("Midnight",   0x3b6ef0, 0x8fb4ff, 0x3b6ef0, Shade::Dark,   Backdrop::Plain, 0),
            make("Forest",     0x2f9a57, 0x9fe0a8, 0x2f9a57, Shade::Dark,   Backdrop::Plain, 0),
            make("Lavender",   0x8a63e0, 0xcdb4ff, 0x8a63e0, Shade::Tinted, Backdrop::Plain, 0, false, 1.5f),
            make("Coffee",     0xb0703a, 0xe8c39a, 0xa06a40, Shade::Tinted, Backdrop::Plain, 0),
            make("Rose",       0xd6568a, 0xffb8d2, 0xd6568a, Shade::Tinted, Backdrop::Light, 0, false, 1.6f),
            make("Silver",     0x7d828c, 0xe4e7ee, 0x808080, Shade::Dark,   Backdrop::Plain, 0),
            make("Blackout",   0xe01040, 0xff6b9a, 0x808080, Shade::Black,  Backdrop::Plain, 0),
            make("Brick",      0xc8452e, 0xffa585, 0xc8452e, Shade::Dark,   Backdrop::Plain, 0, false, 0),
        } });
        g.push_back({ "Glowing", {
            make("Neon crimson", 0xf01048, 0xff7aa8, 0xe01040, Shade::Black, Backdrop::Light,     0.8f, true),
            make("Neon blue",    0x1478ff, 0x5ce1ff, 0x1478ff, Shade::Black, Backdrop::Light,     0.8f, true),
            make("Toxic",        0x17a34a, 0x8dff5c, 0x17a34a, Shade::Black, Backdrop::Light,     0.9f, true),
            make("Ultraviolet",  0x8b2cf5, 0xe08bff, 0x7a2cf5, Shade::Black, Backdrop::Lights,    0.9f, true),
            make("Hot pink",     0xf0249a, 0xff9be0, 0xf0249a, Shade::Dark,  Backdrop::Lights,    0.8f, true, 1.5f),
            make("Molten gold",  0xc47f10, 0xffd873, 0xc47f10, Shade::Black, Backdrop::Embers,    0.7f, true),
            make("Ice",          0x2592b8, 0xc4f4ff, 0x2592b8, Shade::Dark,  Backdrop::Stars,     0.6f),
            make("Ghost",        0x7f8aa3, 0xffffff, 0x7f8aa3, Shade::Black, Backdrop::Light,     0.7f),
        } });
        g.push_back({ "Moving", {
            make("Aurora",       0x0f9d80, 0x9a7bff, 0x14807a, Shade::Dark,   Backdrop::Aurora,    0.5f),
            make("Blood moon",   0xc4122e, 0xff8a5c, 0xc4122e, Shade::Black,  Backdrop::Stars,     0.6f, true),
            make("Campfire",     0xe05a14, 0xffc061, 0xc04a14, Shade::Dark,   Backdrop::Embers,    0.6f),
            make("Deep space",   0x5a55f0, 0xc7a6ff, 0x4a48d0, Shade::Black,  Backdrop::Stars,     0.5f),
            make("Lava lamp",    0xe23a2e, 0xffa02e, 0xb02a50, Shade::Tinted, Backdrop::Lights,    0.6f, false, 1.8f),
            make("Under water",  0x1583c4, 0x5ff0d8, 0x1573b4, Shade::Tinted, Backdrop::Aurora,    0.4f, false, 1.5f),
            make("Crimson rain", 0xe01040, 0xff6b9a, 0xe01040, Shade::Dark,   Backdrop::Rain,      0.5f),
        } });
        Look rainbow = make("Rainbow",     0xe0207a, 0x4fd6ff, 0x7050c0, Shade::Black, Backdrop::Lights, 0.9f, true);
        rainbow.rainbow = true;
        Look chameleon = make("Chameleon", 0xe01040, 0xff6b9a, 0xe01040, Shade::Dark, Backdrop::Lights, 0.6f, true);
        chameleon.fromCover = true;
        Look vinyl = make("Record player", 0xb5533a, 0xf2c99a, 0x9a5a40, Shade::Dark, Backdrop::Light, 0.3f);
        vinyl.record = true;
        Look club = make("Nightclub",      0xd11fd6, 0x39e6ff, 0x5a2fd0, Shade::Black, Backdrop::Lights, 1.0f, true, 1.5f);
        club.record = true;
        g.push_back({ "Wild", {
            make("Synthwave",  0xe8268f, 0x3fe0ff, 0x6a2fd0, Shade::Tinted, Backdrop::Sunset,    0.8f, true, 0.6f),
            make("Cyberpunk",  0xd42a5b, 0x2ff3e0, 0x2a50c0, Shade::Black,  Backdrop::Rain,      0.9f, true, 0),
            make("Hacker",     0x138a3a, 0x5cff7e, 0x138a3a, Shade::Black,  Backdrop::Rain,      0.7f, false, 0),
            make("Old terminal", 0xb86e08, 0xffbf47, 0xb86e08, Shade::Black, Backdrop::Scanlines, 0.6f, false, 0),
            rainbow, chameleon, vinyl, club,
        } });
        return g;
    }();
    return all;
}

Look surprise() {
    float h = SDL_randf();
    static const float steps[] = { 0.0f, 0.08f, -0.08f, 0.33f, 0.45f, 0.5f };
    float other = h + steps[SDL_rand(6)];
    Look l;
    l.name = "Surprise";
    l.accent = fromHsl(h, 0.65f + 0.3f * SDL_randf(), 0.40f + 0.12f * SDL_randf());
    l.second = fromHsl(other, 1.0f, 0.70f + 0.12f * SDL_randf());
    l.tone = fromHsl(SDL_rand(3) == 0 ? other : h, 0.7f, 0.5f);
    l.shade = static_cast<Shade>(SDL_rand(3));
    l.backdrop = static_cast<Backdrop>(SDL_rand(9));
    l.glow = 0.05f * SDL_rand(21);
    l.beat = SDL_rand(2) == 0;
    static const float corners[] = { 0, 0.6f, 1, 1, 1.5f, 2 };
    l.corners = corners[SDL_rand(6)];
    l.record = SDL_rand(5) == 0;
    return l;
}

void update(const Look& chosen, float bass, bool playing, unsigned int coverAccent, unsigned int coverSecond) {
    float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    Look look = chosen;
    if (look.fromCover) {
        // slide over to the colours of the new cover (or your own, when it has none)
        unsigned int a = coverAccent == 0 ? look.accent : usable(coverAccent, 0.38f, 0.55f);
        unsigned int b = coverAccent == 0 ? look.second : usable(coverSecond, 0.70f, 0.82f);
        auto slide = [&](unsigned int from, unsigned int to) {
            if (from == 0) return to;
            unsigned int next = mix(from, to, dt * 4);
            // (rounding would stop it just before the end)
            for (int shift : { 0, 8, 16 }) {
                int p = (next >> shift) & 0xFF, q = (to >> shift) & 0xFF, was = (from >> shift) & 0xFF;
                if (p == was && p != q) next += (p < q ? 1u : ~0u) * (1u << shift);
            }
            return next;
        };
        now.coverA = slide(now.coverA, a);
        now.coverB = slide(now.coverB, b);
        look.accent = look.tone = now.coverA;
        look.second = now.coverB;
    }
    else now.coverA = now.coverB = 0;
    if (look.rainbow) {
        now.hue = wrapped(now.hue + dt / 40);
        look.accent = shiftHue(look.accent, now.hue);
        look.second = shiftHue(look.second, now.hue);
        look.tone = shiftHue(look.tone, now.hue);
    }
    else now.hue = 0;
    if (look.moving) now.time += dt;
    if (playing) now.angle = std::fmod(now.angle + dt * 0.9f, turn);
    now.look = look;
    setColours(look);
    corners = look.corners;
    glow = look.glow;
    float target = look.beat ? std::clamp(bass, 0.0f, 1.0f) : 0.0f;
    pulse += (target - pulse) * std::min(1.0f, dt * (target > pulse ? 30.0f : 8.0f));
}

bool hasBackdrop() { return now.look.backdrop != Backdrop::Plain; }
bool record() { return now.look.record; }

void backdrop(ImDrawList* dl, const Rect& r, float strength) {
    dl->PushClipRect(r.min(), r.max(), false); // (all the way to the edges of the window)
    drawBackdrop(dl, r, now.look.backdrop, now.time + 20, strength);
    dl->PopClipRect();
}

void preview(ImDrawList* dl, const Rect& r, const Look& look) {
    // Borrow the real colours for a moment.
    const std::array<unsigned int, 10> colours{ base, surface, overlay, muted, subtle, paint::text, pink, crimson, bright, blood };
    const float oldGlow = glow, oldPulse = pulse, oldCorners = corners, oldTurn = accentTurn;
    Look shown = look;
    float t = static_cast<float>(ImGui::GetTime());
    if (look.rainbow) {
        shown.accent = shiftHue(look.accent, wrapped(t / 12));
        shown.second = shiftHue(look.second, wrapped(t / 12));
    }
    setColours(shown);
    glow = look.glow;
    corners = look.corners;
    pulse = look.beat ? std::pow(0.5f + 0.5f * std::sin(t * 6.5f), 3.0f) * 0.8f : 0;

    const float round = 12 * corners;
    fill(dl, r, col(base), round);
    // (a little smaller, so it stays inside the round corners)
    float in = std::min(round, 14.0f) * 0.3f;
    drawBackdrop(dl, Rect{ r.x + in, r.y + in, r.w - in * 2, r.h - in * 2 }, look.backdrop, (look.moving ? t : 0) + 20, 1.0f);

    Rect art{ r.x + 12, r.y + 12, 38, 38 };
    float artRound = look.record ? 19 : 7 * corners;
    halo(dl, art, artRound, crimson, 0.5f);
    ImU32 a = col(crimson), b = col(pink);
    int first = dl->VtxBuffer.Size;
    fill(dl, art, a, artRound);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, first, dl->VtxBuffer.Size, art.min(), art.max(), b, a);
    if (look.record) dl->AddCircleFilled(ImVec2(art.cx(), art.cy()), 4, col(base));
    float tx = art.x + art.w + 10, room = r.x + r.w - 12 - tx;
    fill(dl, Rect{ tx, art.y + 8, room * 0.85f, 6 }, col(paint::text), 3 * corners);
    fill(dl, Rect{ tx, art.y + 22, room * 0.55f, 5 }, col(subtle), 2.5f * corners);
    Rect bar{ r.x + 12, art.y + art.h + 14, r.w - 24, 4 };
    fill(dl, bar, col(paint::text, 0.18f), 2 * corners);
    Rect done{ bar.x, bar.y, bar.w * 0.55f, bar.h };
    halo(dl, done, 2, crimson, 0.35f);
    fill(dl, done, a, 2 * corners);
    dl->AddCircleFilled(ImVec2(done.x + done.w, bar.cy()), 4.5f, col(paint::text));
    dl->AddRect(r.min(), r.max(), col(overlay), round, 1.0f);

    base = colours[0]; surface = colours[1]; overlay = colours[2]; muted = colours[3]; subtle = colours[4];
    paint::text = colours[5]; pink = colours[6]; crimson = colours[7]; bright = colours[8]; blood = colours[9];
    glow = oldGlow;
    pulse = oldPulse;
    corners = oldCorners;
    accentTurn = oldTurn;
}

void cover(ImDrawList* dl, const Rect& r, ImTextureID texture, float rounding, float alpha) {
    ImU32 tint = IM_COL32(255, 255, 255, static_cast<int>(255 * std::clamp(alpha, 0.0f, 1.0f)));
    if (!now.look.record) {
        dl->AddImageRounded(texture, r.min(), r.max(), ImVec2(0, 0), ImVec2(1, 1), tint, rounding * corners);
        return;
    }
    // A record: black with grooves, and the cover as its (big) label.
    ImVec2 c(r.cx(), r.cy());
    float radius = r.w / 2;
    dl->AddCircleFilled(c, radius, col(0x0a0a0b, alpha), 96);
    for (int i = 0; i < 7; i++) dl->AddCircle(c, radius * (0.965f - i * 0.032f), col(0xffffff, 0.055f * alpha), 96, 1.0f);
    float label = radius * 0.73f;
    int first = dl->VtxBuffer.Size;
    dl->AddImageRounded(texture, ImVec2(c.x - label, c.y - label), ImVec2(c.x + label, c.y + label), ImVec2(0, 0), ImVec2(1, 1), tint, label);
    float cs = std::cos(now.angle), sn = std::sin(now.angle);
    for (int i = first; i < dl->VtxBuffer.Size; i++) {
        ImVec2& p = dl->VtxBuffer[i].pos;
        float dx = p.x - c.x, dy = p.y - c.y;
        p = ImVec2(c.x + dx * cs - dy * sn, c.y + dx * sn + dy * cs);
    }
    // the shine stays where the lamp is
    for (int side = 0; side < 2; side++) {
        float at = -0.8f + side * 3.14159f;
        for (int i = 1; i <= 7; i++) { // (narrower every time, so the edges are soft)
            float half = 0.06f * i;
            dl->PathArcTo(c, radius * 0.85f, at - half, at + half, 16);
            dl->PathStroke(col(0xffffff, 0.014f * alpha), radius * 0.22f);
        }
    }
    dl->AddCircleFilled(c, radius * 0.045f, col(base, alpha), 24);
}

unsigned int withHue(unsigned int rgb, float hue) {
    Hsl c = toHsl(rgb);
    return fromHsl(hue / 360.0f, std::max(c.s, 0.5f), c.l);
}

float hueOf(unsigned int rgb) { return toHsl(rgb).h * 360.0f; }

}
