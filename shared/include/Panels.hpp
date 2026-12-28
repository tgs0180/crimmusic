#pragma once
// The panel with all the extra screens: queue, playlists, artists, sound,
// transitions, awards, Wrapped and so on. On the PC it slides in on the right
// side, on the phone it covers the whole screen. It works with a mouse and
// with a finger.
//
// Used by both apps: the desktop one and the iPhone one.
#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include "Awards.hpp"
#include "Cards.hpp"
#include "Paint.hpp"
#include "Session.hpp"
#include "Theme.hpp"

class CoverCache;
class Lyrics;
struct SDL_Window;
struct SDL_Renderer;

enum class Page {
    Menu, Sound, Transitions, Sleep, Queue, Playlists, Playlist, Auto, Artists, Artist, Albums, Album,
    Song, AddTo, Edit, ShareLyrics, Awards, Wrapped, Looks, Adjust, Scrobble, Backup, Sort
};

class Panels {
    public:
        struct Env {
            Player& player;
            Library& library;
            Session& session;
            Stats& stats;
            CoverCache& covers;
            CoverCache& bigCovers;
            Lyrics& lyrics;
            SDL_Window* window;
            paint::Fonts fonts;
        };

        void open(Page page);
        void openSong(const std::filesystem::path& song);       // what can I do with this song?
        void shareLyrics(const std::filesystem::path& song);
        void toggle(Page page);                                 // closes it when it's already open
        void close() { opened = false; }
        void back();
        bool isOpen() const { return opened; }
        bool isOpen(Page page) const { return opened && !stack.empty() && stack.back().page == page; }
        bool visible() const { return slide > 0.0f || opened; }

        // Draws the panel and the animations on top. top/bottom: space to keep
        // clear (notch, home indicator).
        void draw(Env& env, const paint::Rect& screen, float top, float bottom);
        // Call after the frame was rendered: makes the pictures to share.
        void finishFrame(SDL_Renderer* renderer, SDL_Window* window);

        std::string takeToast();        // a message to show for a moment
        Celebrations celebrations;

    private:
        struct View { Page page; std::string arg; float scroll = 0; };
        void push(Page page, const std::string& arg = "");
        void toast(const std::string& text) { message = text; }

        // --- the parts screens are made of. Each one draws at `y` and moves it down.
        void heading(const std::string& text);
        void note(const std::string& text, unsigned int colour = paint::subtle);
        void gap(float size) { y += size; }
        bool button(const std::string& label, bool strong = false, bool enabled = true);
        int buttons(const std::vector<std::string>& labels); // next to each other; returns which, or -1
        int chips(const std::vector<std::string>& labels, int chosen);
        bool toggleRow(const std::string& label, const std::string& about, bool& value);
        bool slider(const char* id, const std::string& label, float& value, float low, float high, float normal, const std::function<std::string(float)>& show);
        using IconFn = void (*)(ImDrawList*, float, float, float, ImU32);
        bool row(IconFn icon, const std::string& label, const std::string& about = "", const std::string& right = "", unsigned int colour = paint::text);
        bool field(const char* id, const char* hint, char* text, std::size_t size, bool secret = false); // true = Enter
        // A list of songs. ownList: id of a playlist that can be changed here.
        void songs(const std::vector<std::size_t>& list, const std::string& name, const std::string& ownList);
        void playButtons(const std::vector<std::size_t>& list, const std::string& name);
        void songCover(const std::filesystem::path& file, const paint::Rect& r, float rounding);
        void songText(const Track& track, float x, float top, float w, bool current);

        // --- rows that can be dragged to another place
        bool dragHandle(const char* list, int index, int count, float rowsTop, float rowHeight);
        float dragShift(const char* list, int index, float rowHeight) const;
        bool takeDrop(const char* list, int& from, int& to);

        // --- touch
        bool tap(const paint::Rect& r) const;
        bool held(const paint::Rect& r) const;
        bool onScreen(float top, float h) const { return top + h > clip.y && top < clip.y + clip.h; }
        void readTouch();
        void scrolling(float contentHeight);

        // --- the screens
        void drawPage(const View& view);
        std::string title(const View& view) const;
        void pageMenu();
        void pageSound();
        void equalizer(SoundSettings& sound, bool& changed);
        void pageTransitions();
        void pageSleep();
        void pageQueue();
        void pagePlaylists();
        void pagePlaylist(const std::string& id);
        void pageAuto(const std::string& which);
        void pageGroups(bool artists);
        void pageGroup(bool artists, const std::string& name);
        void pageSong(const std::string& file);
        void pageAddTo(const std::string& file);
        void pageEdit(const std::string& file);
        void pageShareLyrics(const std::string& file);
        void pageAwards();
        void heatmap();
        void pageWrapped();
        void pageLooks();
        void pageAdjust();
        void lookTiles(const std::vector<Look>& looks);
        // A row of colours to choose from, and a slider for every colour in between.
        bool colourPicker(const char* id, const std::string& label, unsigned int& colour, const std::vector<unsigned int>& choices);
        void pageScrobble();
        void pageBackup();
        void pageSort();

        Env* env = nullptr;          // only valid while drawing
        ImDrawList* dl = nullptr;
        paint::Fonts f;
        paint::Rect clip;            // the part under the title bar
        float x = 0, w = 0, y = 0;   // where the next thing goes

        bool opened = false;
        bool justOpened = false;
        float slide = 0;
        std::vector<View> stack;
        std::string message;

        struct {
            bool mine = false, down = false, pressed = false, released = false, moved = false, twice = false;
            float x = 0, y = 0, startX = 0, startY = 0;
            double since = 0;
        } touch;
        std::string grabbed;         // the slider that's being moved
        float scrollStart = 0, scrollSpeed = 0;
        bool scrollTouch = false;
        std::string dragging;        // the list a row is being dragged in
        int dragFrom = -1, dragTo = -1;
        float dragY = 0;
        bool dropped = false;

        // what's typed or chosen on the screens
        char nameText[128] = "";
        bool naming = false;
        bool focusField = false;     // put the cursor in the next text field
        bool sureDelete = false;
        char titleText[256] = "", artistText[256] = "", albumText[256] = "";
        std::string editing;
        std::filesystem::path newCover;
        char lookName[48] = "";
        char tokenText[128] = "";
        int lyricFrom = -1, lyricTo = -1, lyricStyle = 0;
        int wrappedYear = 0, wrappedCard = 0;
        double wrappedSince = 0;
        YearSummary yearNumbers;
        double yearRead = -100;
        int heatWeeksBack = 0;
        std::string heatDay;
        PictureMaker pictures;
};
