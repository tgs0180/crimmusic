#include "Paint.hpp"
#include "Analysis.hpp"
#include "Player.hpp"
#include "Session.hpp"
#include <complex>
#include <cstdio>
#include "imgui_internal.h"

namespace paint {

std::string fit(ImFont* font, float size, const std::string& text, float maxWidth) {
    if (width(font, size, text) <= maxWidth) return text;
    std::string cut = text;
    while (!cut.empty() && width(font, size, cut + "...") > maxWidth) {
        cut.pop_back();
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) cut.pop_back();
        if (!cut.empty() && static_cast<unsigned char>(cut.back()) >= 0xC0) cut.pop_back();
    }
    return cut + "...";
}

std::vector<std::string> wrap(ImFont* font, float size, const std::string& text, float maxWidth) {
    std::vector<std::string> lines;
    std::string line, word;
    auto flush = [&] {
        if (word.empty()) return;
        std::string longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && width(font, size, longer) > maxWidth) {
            lines.push_back(line);
            line = word;
        }
        else line = longer;
        word.clear();
    };
    for (char c : text) {
        if (c == ' ') flush();
        else if (c == '\n') {
            flush();
            lines.push_back(line);
            line.clear();
        }
        else word += c;
    }
    flush();
    if (!line.empty()) lines.push_back(line);
    for (std::string& l : lines) l = fit(font, size, l, maxWidth); // (one very long word)
    return lines;
}

std::string duration(double seconds) {
    long long total = static_cast<long long>(seconds);
    char buffer[40];
    if (total >= 3600) std::snprintf(buffer, sizeof(buffer), "%lld h %lld m", total / 3600, (total / 60) % 60);
    else if (total >= 60) std::snprintf(buffer, sizeof(buffer), "%lld m", total / 60);
    else std::snprintf(buffer, sizeof(buffer), "%lld s", total);
    return buffer;
}

std::string clock(double seconds) {
    int total = std::max(0, static_cast<int>(seconds));
    char buffer[24];
    if (total >= 3600) std::snprintf(buffer, sizeof(buffer), "%d:%02d:%02d", total / 3600, (total / 60) % 60, total % 60);
    else std::snprintf(buffer, sizeof(buffer), "%d:%02d", total / 60, total % 60);
    return buffer;
}

std::string day(const std::string& iso) {
    static const char* months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    int y = 0, m = 0, d = 0;
    if (std::sscanf(iso.c_str(), "%d-%d-%d", &y, &m, &d) != 3 || m < 1 || m > 12) return iso;
    return std::to_string(d) + " " + months[m - 1] + " " + std::to_string(y);
}

// ------------------------------------------------------------------ light
void light(ImDrawList* dl, float cx, float cy, float radius, unsigned int colour, float alpha) {
    if (alpha <= 0.002f || radius <= 0) return;
    // Two rings, so it's soft at the edge instead of a cone.
    const int parts = radius > 60 ? 40 : 16;
    const ImVec2 uv = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    dl->PrimReserve(parts * 9, parts * 2 + 1);
    unsigned int centre = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(ImVec2(cx, cy), uv, col(colour, alpha));
    for (int ring = 0; ring < 2; ring++) {
        float r = ring == 0 ? radius * 0.45f : radius;
        ImU32 c = col(colour, ring == 0 ? alpha * 0.36f : 0.0f);
        for (int i = 0; i < parts; i++) {
            float a = i * 6.2831853f / parts;
            dl->PrimWriteVtx(ImVec2(cx + std::cos(a) * r, cy + std::sin(a) * r), uv, c);
        }
    }
    for (int i = 0; i < parts; i++) {
        unsigned int in = centre + 1 + i, in2 = centre + 1 + (i + 1) % parts, out = in + parts, out2 = in2 + parts;
        for (unsigned int index : { centre, in, in2, in, out, out2, in, out2, in2 }) dl->PrimWriteIdx(static_cast<ImDrawIdx>(index));
    }
}

static float haloPower() { return glow * (0.75f + 0.75f * pulse); }

void halo(ImDrawList* dl, const Rect& r, float rounding, unsigned int colour, float strength) {
    float power = haloPower() * strength;
    if (power <= 0.01f) return;
    // Boxes on top of each other, each a bit bigger. A big box glows further.
    float reach = std::clamp(std::min(r.w, r.h) * 0.17f, 7.0f, 64.0f) * (0.8f + 0.4f * pulse);
    const int layers = std::clamp(static_cast<int>(reach * 0.6f), 8, 30); // (enough to not see the steps)
    for (int i = layers; i >= 1; i--) {
        float k = static_cast<float>(i) / layers, g = reach * k * k + 1;
        dl->AddRectFilled(ImVec2(r.x - g, r.y - g), ImVec2(r.x + r.w + g, r.y + r.h + g), col(colour, 0.77f / layers * power), rounding + g);
    }
}

void haloCircle(ImDrawList* dl, float cx, float cy, float radius, unsigned int colour, float strength) {
    light(dl, cx, cy, radius * (2.1f + 0.5f * pulse), colour, 0.75f * haloPower() * strength);
}

void haloText(ImDrawList* dl, ImFont* font, float size, float x, float y, unsigned int colour, float alpha, const std::string& text) {
    float power = haloPower() * alpha;
    if (power <= 0.01f) return;
    for (int ring = 1; ring <= 2; ring++) {
        float d = size * 0.055f * ring;
        ImU32 c = col(colour, (ring == 1 ? 0.15f : 0.08f) * power);
        for (int i = 0; i < 8; i++) {
            float a = i * 0.7853982f;
            write(dl, font, size, x + std::cos(a) * d, y + std::sin(a) * d, c, text);
        }
    }
}

unsigned int tinted(unsigned int rgb) {
    if (accentTurn == 0) return rgb;
    float h, s, v;
    ImGui::ColorConvertRGBtoHSV(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, h, s, v);
    h += accentTurn;
    float r, g, b;
    ImGui::ColorConvertHSVtoRGB(h - std::floor(h), s, v, r, g, b);
    auto part = [](float c) { return static_cast<unsigned int>(std::clamp(c, 0.0f, 1.0f) * 255 + 0.5f); };
    return part(r) << 16 | part(g) << 8 | part(b);
}

void waveform(ImDrawList* dl, const Rect& r, const SongShape* shape, float fraction, float alpha) {
    const float step = 4.0f, thick = 2.5f;
    int count = std::max(1, static_cast<int>(r.w / step));
    float playedTo = r.x + r.w * fraction;
    if (fraction > 0) halo(dl, Rect{ r.x, r.cy() - r.h * 0.12f, r.w * std::min(fraction, 1.0f), r.h * 0.24f }, r.h * 0.12f, crimson, 0.7f * alpha);
    for (int i = 0; i < count; i++) {
        float level = 0;
        if (shape != nullptr && !shape->wave.empty()) {
            std::size_t from = shape->wave.size() * i / count;
            std::size_t to = std::max(from + 1, shape->wave.size() * (i + 1) / count);
            for (std::size_t k = from; k < to && k < shape->wave.size(); k++) level = std::max(level, shape->wave[k] / 255.0f);
        }
        float h = std::max(3.0f, level * r.h);
        float x = r.x + i * step;
        bool played = x + thick / 2 <= playedTo;
        dl->AddRectFilled(ImVec2(x, r.cy() - h / 2), ImVec2(x + thick, r.cy() + h / 2), played ? col(crimson, alpha) : col(text, 0.22f * alpha), 1.2f);
    }
}

}

// ------------------------------------------------------------------ the visualizer
static void fft(std::vector<std::complex<float>>& a) {
    std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; i++) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        std::complex<float> step = std::polar(1.0f, -6.2831853f / len);
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<float> w = 1;
            for (std::size_t k = 0; k < len / 2; k++) {
                std::complex<float> even = a[i + k], odd = a[i + k + len / 2] * w;
                a[i + k] = even + odd;
                a[i + k + len / 2] = even - odd;
                w *= step;
            }
        }
    }
}

void SoundView::listen(Player& player) {
    if (frame == ImGui::GetFrameCount()) return;
    frame = ImGui::GetFrameCount();
    const int n = 2048;
    samples.resize(n);
    bool on = player.isPlaying();
    if (on) player.recentAudio(samples.data(), n);
    else std::fill(samples.begin(), samples.end(), 0.0f);

    std::vector<std::complex<float>> data(n);
    for (int i = 0; i < n; i++) data[i] = samples[i] * (0.5f - 0.5f * std::cos(6.2831853f * i / n));
    if (on) fft(data);
    float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    for (int b = 0; b < bars; b++) {
        // low notes left, high notes right; every step the same musical distance
        float from = 40.0f * std::pow(14000.0f / 40.0f, static_cast<float>(b) / bars);
        float to = 40.0f * std::pow(14000.0f / 40.0f, static_cast<float>(b + 1) / bars);
        int i0 = std::max(1, static_cast<int>(from * n / audioRate));
        int i1 = std::max(i0 + 1, static_cast<int>(to * n / audioRate));
        float most = 0;
        if (on) for (int i = i0; i < i1 && i < n / 2; i++) most = std::max(most, std::abs(data[i]));
        float db = 20.0f * std::log10(most / (n * 0.25f) + 1e-6f) + b * 0.35f; // high notes are always softer
        float target = std::clamp((db + 52.0f) / 56.0f, 0.0f, 1.0f);
        float speed = target > level[b] ? 28.0f : 7.0f; // up fast, down slowly
        level[b] += (target - level[b]) * std::min(1.0f, dt * speed);
    }
}

float SoundView::bass(Player& player) {
    listen(player);
    float sum = 0;
    for (int b = 0; b < 8; b++) sum += level[b];
    // (only the loud part counts, so it jumps instead of staying on)
    return std::clamp((sum / 8 - 0.45f) / 0.45f, 0.0f, 1.0f);
}

void SoundView::draw(ImDrawList* dl, const paint::Rect& r, Player& player, Visualizer mode, float alpha) {
    if (mode != Visualizer::Bars && mode != Visualizer::Wave) return;
    listen(player);
    if (mode == Visualizer::Bars) {
        float step = r.w / bars;
        for (int b = 0; b < bars; b++) {
            float h = level[b] * r.h;
            if (h < 1) continue;
            float x = r.x + b * step + step * 0.15f;
            ImU32 low = paint::col(paint::crimson, alpha), high = paint::col(paint::pink, alpha * 0.35f);
            if (paint::glow > 0) paint::light(dl, x + step * 0.35f, r.y + r.h - h, step * 2.2f, paint::pink, alpha * paint::glow * level[b]);
            dl->AddRectFilledMultiColor(ImVec2(x, r.y + r.h - h), ImVec2(x + step * 0.7f, r.y + r.h), high, high, low, low);
        }
        return;
    }
    const int points = 160;
    // (with glow, each line is first drawn wide and faint)
    for (int pass = paint::glow > 0 ? 0 : 2; pass < 4; pass++) {
        int line = pass % 2;
        bool wide = pass < 2;
        for (int i = 0; i < points; i++) {
            float along = static_cast<float>(i) / (points - 1);
            float edge = std::sin(along * 3.14159f); // calm at both sides
            float v = samples.empty() ? 0 : samples[static_cast<std::size_t>(along * (samples.size() / 2 - 1)) + (line ? 300 : 0)];
            dl->PathLineTo(ImVec2(r.x + along * r.w, r.cy() + std::clamp(v, -1.0f, 1.0f) * edge * r.h * 0.5f * (line ? -0.8f : 1.0f)));
        }
        dl->PathStroke(paint::col(line ? paint::pink : paint::crimson, alpha * (line ? 0.4f : 1.0f) * (wide ? 0.25f * paint::glow : 1.0f)), wide ? 11.0f : 2.5f);
    }
}

void SoundView::ring(ImDrawList* dl, const paint::Rect& cover, Player& player, float alpha, bool round) {
    listen(player);
    // Walk around the cover; the bars stand out from its edge.
    const int around = bars * 4;
    float side = cover.w;
    for (int i = 0; i < around; i++) {
        float at = (i + 0.5f) / around * 4.0f;
        int edge = static_cast<int>(at);
        float along = at - edge;
        int b = i % (bars * 2);
        if (b >= bars) b = bars * 2 - 1 - b; // up and down again, so it has no seam
        float h = 2 + level[b] * level[b] * side * 0.075f;
        if (!round && (along < 0.03f || along > 0.97f)) continue; // the rounded corners
        ImVec2 p, out;
        if (round) {
            float a = at * 1.5707963f;
            out = ImVec2(std::sin(a), -std::cos(a));
            p = ImVec2(cover.cx() + out.x * side / 2, cover.cy() + out.y * side / 2);
        }
        else if (edge == 0) { p = ImVec2(cover.x + along * side, cover.y); out = ImVec2(0, -1); }
        else if (edge == 1) { p = ImVec2(cover.x + side, cover.y + along * side); out = ImVec2(1, 0); }
        else if (edge == 2) { p = ImVec2(cover.x + side - along * side, cover.y + side); out = ImVec2(0, 1); }
        else { p = ImVec2(cover.x, cover.y + side - along * side); out = ImVec2(-1, 0); }
        dl->AddLine(ImVec2(p.x + out.x * 4, p.y + out.y * 4), ImVec2(p.x + out.x * (4 + h), p.y + out.y * (4 + h)),
                    paint::col(paint::mix(paint::crimson, paint::pink, level[b]), alpha * (0.35f + 0.65f * level[b])), 2.5f);
    }
}
