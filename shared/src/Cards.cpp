#include "Cards.hpp"
#include "Icons.hpp"
#include "imgui_impl_sdlrenderer3.h"
#include "imgui_internal.h"
#include <SDL3/SDL.h>
#include <cstdint>

using namespace paint;

namespace cards {

static void cover(ImDrawList* dl, SDL_Texture* texture, const Rect& r, float rounding, float alpha) {
    if (texture != nullptr) {
        dl->AddImageRounded((ImTextureID)(intptr_t)texture, r.min(), r.max(), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, static_cast<int>(255 * alpha)), rounding);
        return;
    }
    fill(dl, r, col(overlay, alpha), rounding);
    icon::note(dl, r.cx(), r.cy(), r.w * 0.45f, col(muted, alpha));
}

// A light that gets weaker towards the edge.
static void glow(ImDrawList* dl, float cx, float cy, float r, unsigned int colour, float alpha) {
    const int parts = 48;
    const ImVec2 uv = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    dl->PrimReserve(parts * 3, parts + 1);
    unsigned int centre = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(ImVec2(cx, cy), uv, col(colour, alpha));
    for (int i = 0; i < parts; i++) {
        float a = i * 6.2831853f / parts;
        dl->PrimWriteVtx(ImVec2(cx + std::cos(a) * r, cy + std::sin(a) * r), uv, col(colour, 0.0f));
    }
    for (int i = 0; i < parts; i++) {
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(centre));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(centre + 1 + i));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(centre + 1 + (i + 1) % parts));
    }
}

void wrapped(ImDrawList* dl, const Fonts& f, const Rect& r, const YearSummary& y, int card, float time, const std::vector<SDL_Texture*>& covers) {
    const float s = r.w / 360.0f; // everything below is for a card of 360 x 640
    dl->PushClipRect(r.min(), r.max(), true);
    const unsigned int tops[wrappedCount] = { blood, 0x5a0a3c, 0x7a1208, 0x3a0a4a, 0x6b0f2a, 0x8c0a26 };
    const unsigned int bottoms[wrappedCount] = { 0x1a0509, 0x14040f, 0x180604, 0x0f0414, 0x12040a, 0x1a0509 };
    ImU32 top = col(tops[card]), bottom = col(bottoms[card]);
    dl->AddRectFilledMultiColor(r.min(), r.max(), top, top, bottom, bottom);
    // big soft circles drift in the background
    for (int i = 0; i < 3; i++) {
        float a = std::min(time, 60.0f) * 0.25f + i * 2.1f + card;
        float x = r.cx() + std::cos(a) * 130 * s, yy = r.cy() + std::sin(a * 0.8f) * 220 * s;
        glow(dl, x, yy, (110 + i * 30) * s, i == 1 ? pink : crimson, 0.16f);
    }

    auto in = [&](int step) { return easeOut((time - 0.15f - step * 0.16f) / 0.5f); };
    auto say = [&](ImFont* font, float size, float at, unsigned int colour, const std::string& words, int step) {
        float k = in(step);
        std::string shown = fit(font, size * s, words, 316 * s);
        write(dl, font, size * s, r.x + 24 * s, r.y + (at + (1 - k) * 18) * s, col(colour, k), shown);
    };
    // the number counts up while the card appears
    float counting = easeOut((time - 0.3f) / 1.3f);
    auto count = [&](double n) { return std::to_string(static_cast<long long>(n * counting + 0.5)); };
    const std::string year = std::to_string(y.year);
    static const char* months[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };

    say(f.semi, 14, 28, text, "crimmusic", 0);
    write(dl, f.semi, 14 * s, r.x + r.w - 24 * s - width(f.semi, 14 * s, year), r.y + 28 * s, col(text, in(0)), year);

    switch (card) {
        case 0: {
            say(f.semi, 22, 190, text, "In " + year + " you listened for", 1);
            say(f.bold, 76, 222, text, count(y.seconds / 60), 2);
            say(f.bold, 34, 304, pink, "minutes", 3);
            say(f.regular, 17, 366, text, "That's " + duration(y.seconds) + ", on " + std::to_string(y.days) + (y.days == 1 ? " day." : " different days."), 5);
            say(f.regular, 17, 392, text, std::to_string(y.plays) + " songs played.", 6);
            break;
        }
        case 1: {
            say(f.semi, 22, 76, text, "Your song of the year", 1);
            float k = easeBack((time - 0.4f) / 0.6f);
            float size = 250 * s * std::max(0.0f, k);
            float tilt = std::sin(std::min(time, 100.0f) * 1.2f) * 4 * s;
            if (size > 4) cover(dl, covers.empty() ? nullptr : covers[0], Rect{ r.cx() - size / 2, r.y + 252 * s - size / 2 + tilt, size, size }, 16 * s, std::clamp(k, 0.0f, 1.0f));
            if (y.topSongs.empty()) break;
            say(f.bold, 30, 412, text, y.topSongs[0].name, 4);
            say(f.regular, 19, 452, pink, y.topSongs[0].detail, 5);
            say(f.semi, 18, 500, text, "Played " + count(y.topSongs[0].plays) + " times", 6);
            say(f.regular, 16, 526, text, duration(y.topSongs[0].seconds) + " of your year", 7);
            break;
        }
        case 2: {
            say(f.semi, 22, 76, text, "Your top songs", 1);
            for (std::size_t i = 0; i < y.topSongs.size(); i++) {
                float k = in(2 + static_cast<int>(i));
                float at = r.y + (130 + i * 88 + (1 - k) * 24) * s;
                write(dl, f.bold, 30 * s, r.x + 24 * s, at + 16 * s, col(i == 0 ? pink : text, k), std::to_string(i + 1));
                cover(dl, i < covers.size() ? covers[i] : nullptr, Rect{ r.x + 56 * s, at, 66 * s, 66 * s }, 8 * s, k);
                write(dl, f.semi, 18 * s, r.x + 136 * s, at + 10 * s, col(text, k), fit(f.semi, 18 * s, y.topSongs[i].name, 202 * s));
                write(dl, f.regular, 15 * s, r.x + 136 * s, at + 36 * s, col(subtle, k), fit(f.regular, 15 * s, y.topSongs[i].detail, 202 * s));
            }
            break;
        }
        case 3: {
            say(f.semi, 22, 76, text, "Your top artists", 1);
            double most = y.topArtists.empty() ? 1 : y.topArtists[0].seconds;
            for (std::size_t i = 0; i < y.topArtists.size(); i++) {
                float k = in(2 + static_cast<int>(i));
                float at = r.y + (136 + i * 86) * s;
                write(dl, f.bold, (i == 0 ? 28 : 22) * s, r.x + 24 * s, at, col(i == 0 ? pink : text, k), fit(f.bold, (i == 0 ? 28 : 22) * s, y.topArtists[i].name, 312 * s));
                float bar = 312 * s * static_cast<float>(y.topArtists[i].seconds / most) * easeOut((time - 0.5f - i * 0.16f) / 0.8f);
                fill(dl, Rect{ r.x + 24 * s, at + 38 * s, std::max(2 * s, bar), 8 * s }, col(i == 0 ? pink : crimson, k), 4 * s);
                write(dl, f.regular, 13 * s, r.x + 24 * s, at + 51 * s, col(subtle, k), duration(y.topArtists[i].seconds));
            }
            break;
        }
        case 4: {
            say(f.semi, 22, 110, text, "Your biggest day", 1);
            say(f.bold, 36, 142, pink, y.topDay.empty() ? "-" : day(y.topDay), 2);
            say(f.regular, 17, 190, text, duration(y.topDaySeconds) + " of music", 3);
            say(f.semi, 22, 260, text, "Your month", 4);
            say(f.bold, 36, 292, pink, y.topMonth < 0 ? "-" : months[y.topMonth], 5);
            say(f.regular, 17, 340, text, duration(y.topMonthSeconds) + " of music", 6);
            say(f.semi, 22, 410, text, "Longest streak", 7);
            say(f.bold, 36, 442, pink, count(y.longestStreak) + (y.longestStreak == 1 ? " day" : " days"), 8);
            icon::flame(dl, r.x + r.w - 62 * s, r.y + 456 * s, 60 * s * in(8), col(0xff7a2f), col(gold), time);
            break;
        }
        default: {
            say(f.bold, 34, 70, text, "My " + year, 1);
            float k = in(2);
            cover(dl, covers.empty() ? nullptr : covers[0], Rect{ r.x + 24 * s, r.y + 126 * s, 130 * s, 130 * s }, 12 * s, k);
            write(dl, f.regular, 14 * s, r.x + 170 * s, r.y + 132 * s, col(subtle, k), "Minutes");
            write(dl, f.bold, 34 * s, r.x + 170 * s, r.y + 148 * s, col(text, k), count(y.seconds / 60));
            write(dl, f.regular, 14 * s, r.x + 170 * s, r.y + 198 * s, col(subtle, k), "Songs / artists");
            write(dl, f.bold, 26 * s, r.x + 170 * s, r.y + 214 * s, col(text, k), count(y.songs) + " / " + count(y.artists));
            auto column = [&](const char* title, const std::vector<StatsSummary::Entry>& list, float x, int step) {
                float q = in(step);
                write(dl, f.semi, 14 * s, r.x + x * s, r.y + 290 * s, col(pink, q), title);
                for (std::size_t i = 0; i < list.size(); i++)
                    write(dl, f.semi, 16 * s, r.x + x * s, r.y + (318 + i * 30) * s, col(text, q), fit(f.semi, 16 * s, std::to_string(i + 1) + "  " + list[i].name, 148 * s));
            };
            column("Top songs", y.topSongs, 24, 3);
            column("Top artists", y.topArtists, 188, 4);
            float q = in(5);
            icon::flame(dl, r.x + 40 * s, r.y + 520 * s, 32 * s * q, col(0xff7a2f, q), col(gold, q), time);
            write(dl, f.semi, 17 * s, r.x + 64 * s, r.y + 511 * s, col(text, q), std::to_string(y.longestStreak) + " days in a row");
            break;
        }
    }
    dl->PopClipRect();
}

void lyric(ImDrawList* dl, const Fonts& f, const Rect& r, const std::vector<std::string>& lines, const std::string& title, const std::string& artist,
           SDL_Texture* texture, int style) {
    const float s = r.w / 360.0f;
    dl->PushClipRect(r.min(), r.max(), true);
    unsigned int words = text, small = subtle;
    if (style == 0) { // crimson
        ImU32 a = col(bright), b = col(crimson), c = col(blood);
        dl->AddRectFilledMultiColor(r.min(), r.max(), a, b, c, b);
        small = 0xffd6e0;
    }
    else if (style == 1) { // dark
        fill(dl, r, col(base));
        glow(dl, r.x + r.w, r.y, 330 * s, crimson, 0.30f);
        words = pink;
    }
    else if (style == 2) { // light
        fill(dl, r, col(0xf8e9ec));
        words = 0x3a0612;
        small = 0x8c4a5a;
    }
    else { // the cover itself, darkened
        if (texture != nullptr) dl->AddImage((ImTextureID)(intptr_t)texture, r.min(), r.max());
        else fill(dl, r, col(overlay));
        dl->AddRectFilledMultiColor(r.min(), r.max(), col(0, 0.55f), col(0, 0.55f), col(0, 0.88f), col(0, 0.88f));
    }
    Rect art{ r.x + 24 * s, r.y + 24 * s, 48 * s, 48 * s };
    cover(dl, texture, art, 6 * s, 1);
    write(dl, f.semi, 17 * s, art.x + 60 * s, art.y + 4 * s, col(words), fit(f.semi, 17 * s, title, 250 * s));
    write(dl, f.regular, 14 * s, art.x + 60 * s, art.y + 27 * s, col(small), fit(f.regular, 14 * s, artist, 250 * s));

    // As big as possible, as long as everything fits.
    float size = 32;
    std::vector<std::string> shown;
    for (; size >= 12; size -= 1) {
        shown.clear();
        for (const std::string& line : lines) for (const std::string& part : wrap(f.bold, size * s, line, 312 * s)) shown.push_back(part);
        if (shown.size() * size * 1.28f <= 210) break;
    }
    float y = r.y + (90 + (216 - shown.size() * size * 1.28f) / 2) * s;
    for (const std::string& line : shown) {
        write(dl, f.bold, size * s, r.x + 24 * s, y, col(words), line);
        y += size * 1.28f * s;
    }
    icon::note(dl, r.x + 32 * s, r.y + 334 * s, 15 * s, col(small));
    write(dl, f.semi, 13 * s, r.x + 46 * s, r.y + 326 * s, col(small), "crimmusic");
    dl->PopClipRect();
}

}

// ------------------------------------------------------------------ into a file
PictureMaker::PictureMaker() = default;
PictureMaker::~PictureMaker() = default;

void PictureMaker::start(int w, int h, const std::string& fileName, const Draw& draw) {
    list = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
    list->_ResetForNewFrame();
    list->PushTexture(ImGui::GetIO().Fonts->TexRef);
    list->PushClipRect(ImVec2(0, 0), ImVec2(static_cast<float>(w), static_cast<float>(h)));
    width = w;
    height = h;
    name = fileName;
    draw(list.get(), Rect{ 0, 0, static_cast<float>(w), static_cast<float>(h) });
}

std::filesystem::path PictureMaker::finish(SDL_Renderer* renderer) {
    if (!list) return {};
    error = true;
    std::filesystem::path file;
    SDL_Texture* canvas = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height);
    if (canvas != nullptr) {
        float scaleX = 1, scaleY = 1;
        SDL_GetRenderScale(renderer, &scaleX, &scaleY);
        SDL_SetRenderTarget(renderer, canvas);
        SDL_SetRenderScale(renderer, 1, 1);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        ImDrawData data;
        data.Valid = true;
        data.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
        data.FramebufferScale = ImVec2(1, 1);
        data.AddDrawList(list.get());
        ImGui_ImplSDLRenderer3_RenderDrawData(&data, renderer);
        SDL_Surface* picture = SDL_RenderReadPixels(renderer, nullptr);
        SDL_SetRenderTarget(renderer, nullptr);
        SDL_SetRenderScale(renderer, scaleX, scaleY);
        SDL_DestroyTexture(canvas);
        if (picture != nullptr) {
            std::error_code ignored;
            file = std::filesystem::temp_directory_path(ignored) / name;
            // (a PNG without see-through parts)
            SDL_Surface* solid = SDL_ConvertSurface(picture, SDL_PIXELFORMAT_RGB24);
            error = solid == nullptr || !SDL_SavePNG(solid, file.string().c_str());
            SDL_DestroySurface(solid);
            SDL_DestroySurface(picture);
        }
    }
    list.reset();
    return error ? std::filesystem::path() : file;
}
