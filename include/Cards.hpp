#pragma once
// Pictures to share: the yearly Wrapped cards and lyrics. The same code draws
// them on screen (moving) and into a PNG (big and still).
// This file is the same in desktop crimmusic and crimmusic-ios.
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "Paint.hpp"
#include "Stats.hpp"

struct SDL_Renderer;
struct SDL_Texture;

namespace cards {
    constexpr int wrappedCount = 6;
    // r should be 9:16. time: seconds since the card appeared (big = finished).
    void wrapped(ImDrawList* dl, const paint::Fonts& fonts, const paint::Rect& r, const YearSummary& year, int card, float time,
                 const std::vector<SDL_Texture*>& topCovers);

    constexpr int lyricStyles = 4;
    // r should be square.
    void lyric(ImDrawList* dl, const paint::Fonts& fonts, const paint::Rect& r, const std::vector<std::string>& lines,
               const std::string& title, const std::string& artist, SDL_Texture* cover, int style);
}

// Draws something into a PNG instead of onto the screen.
class PictureMaker {
    public:
        PictureMaker();
        ~PictureMaker();
        using Draw = std::function<void(ImDrawList* dl, const paint::Rect& area)>;
        // Call while drawing a frame...
        void start(int width, int height, const std::string& fileName, const Draw& draw);
        // ...and this after the frame was rendered. Returns the file, or an empty
        // path when there was nothing to do (or it failed; then failed() is true).
        std::filesystem::path finish(SDL_Renderer* renderer);
        bool failed() const { return error; }

    private:
        std::unique_ptr<ImDrawList> list;
        int width = 0, height = 0;
        std::string name;
        bool error = false;
};
