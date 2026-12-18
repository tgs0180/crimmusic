#pragma once
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>
#include "CoverCache.hpp"
#include "Lyrics.hpp"
#include "Online.hpp"
#include "Panels.hpp"
#include "Recommend.hpp"
#include "Session.hpp"
#include "Stats.hpp"
#include "Sync.hpp"
#include "Track.hpp"

class Player;
class Library;
struct SDL_Window;
struct SDL_Renderer;
union SDL_Event;
struct ImFont;
struct ImDrawList;

struct Area {
    float x, y, w, h;
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// One finger (or the mouse on desktop), read from ImGui every frame.
struct Touch {
    bool down = false;       // finger is on the screen
    bool pressed = false;    // finger touched down this frame
    bool released = false;   // finger lifted this frame
    float x = 0, y = 0;      // where it is now
    float startX = 0, startY = 0; // where it touched down
    bool moved = false;      // moved far enough that it's a drag, not a tap
};

class UI {
    public:
        UI() = default;
        UI(const UI&) = delete;
        UI& operator=(const UI&) = delete;
        ~UI();

        bool init();
        bool processEvents();
        void draw(Player& player, Library& library, Session& session);

        bool inBackground() const { return background; }
        bool takeRescanRequest();
        // The stats the stats screen shows and Sync sends to the PC.
        void setStats(Stats& s) { stats = &s; }
        void showToast(const std::string& message);

    private:
        SDL_Window* window = nullptr;
        SDL_Renderer* renderer = nullptr;
        bool sdlReady = false;
        bool imguiReady = false;
        std::atomic<bool> background{false};
        bool rescanRequested = false;
        static bool onAppEvent(void* userdata, SDL_Event* event);

        ImFont* fontRegular = nullptr;
        ImFont* fontSemiBold = nullptr;
        ImFont* fontBold = nullptr;

        CoverCache covers{144};
        CoverCache bigCovers{768};
        Lyrics lyrics;

        Session* session = nullptr;  // set at the start of every draw()
        Panels panels;               // queue, playlists, sound, awards...
        SoundView soundView;         // the visualizer

        Touch touch;
        void readTouch();
        bool tapped(const Area& area) const;

        // library screen
        char searchText[128] = "";
        float scroll = 0.0f;
        float scrollVelocity = 0.0f;
        float scrollStart = 0.0f;
        bool scrollTouch = false;
        void drawLibrary(Player& player, Library& library, Area screen, float bottom, bool input);
        void drawHeader(Library& library, Area a, bool input);
        void drawSongList(Player& player, Library& library, Area a, bool input);
        void drawSongGrid(Player& player, Library& library, Area a, float top, const std::vector<std::size_t>& shown, const std::vector<std::string>& sung, bool input);
        void openSong(Player& player, Library& library, std::size_t index);
        void drawEmpty(Area a, const char* title, const char* text);
        void drawMiniPlayer(Player& player, Library& library, Area a, bool input);
        void drawToast(Area above);
        float updateScroll(Area a, float contentHeight, bool input);

        // online search (SoundCloud / YouTube through crimserver on the PC)
        Online online;
        bool onlineOpen = false;
        char serverText[128] = "";
        bool serverTextLoaded = false;
        static constexpr float searchButtonsHeight = 92.0f;
        void drawSearchButtons(Area a, bool input);
        void startOnlineSearch(Source source);
        void drawOnline(Area a, bool input);
        bool drawServerField(Area field, bool input);

        // sync with desktop crimmusic on the PC (also through crimserver)
        Sync sync;
        bool syncOpen = false;
        SyncState lastSyncState = SyncState::Idle;
        void drawSync(Area a, bool input);

        // listening stats ("wrapped")
        Stats* stats = nullptr;
        bool statsOpen = false;
        StatsSummary statsSummary;
        float statsAge = 0.0f;      // seconds since statsSummary was made
        float statsHeight = 0.0f;   // height of everything on the stats screen (for scrolling)
        void drawStats(Area a, bool input);
        bool topSongsOpen = false;  // the full "Top songs" ranking
        int topSongsSort = 0;       // 0 plays, 1 time, 2 full plays, 3 skips
        void drawTopSongs(Area a, bool input);

        // song recommendations ("For you"), from Deezer
        static int deezerGet(const std::string& url, const Recommender::Query& query, std::string& body);
        Recommender recommender{&UI::deezerGet};
        bool forYouOpen = false;
        void refreshForYou(Library& library);
        void drawForYou(Player& player, Library& library, Area a, bool input);

        std::string toast;
        float toastTime = 0.0f;

        // now playing sheet
        bool sheetOpen = false;
        float sheetSlide = 0.0f;   // 0 = hidden, 1 = fully open
        float sheetDrag = 0.0f;    // how far it's being pulled down
        // What the finger is doing on the now playing screen. Decided once it
        // has moved a bit: sideways on the cover = change song, down = close.
        enum class SheetGesture { None, PullDown, CoverSwipe, Ignored };
        SheetGesture gesture = SheetGesture::None;
        float coverOffset = 0.0f;  // sideways shift of the cover while/after swiping
        float coverFlash = 0.0f;   // seconds left to show the play/pause icon on the cover
        bool seeking = false;
        float seekFraction = 0.0f;
        std::filesystem::path sheetSong;
        void drawNowPlaying(Player& player, Library& library, Area screen);
        void drawNpCover(Area a, const Track& track, float alpha);
        void drawNpProgress(Player& player, Area a, bool input);
        void drawNpControls(Player& player, Library& library, Area a, bool input);
        void drawNpLyrics(Player& player, const Track& track, Area a, bool input);
        void drawNpTools(Library& library, Area a, bool input);

        float lyricScroll = 0.0f;
        std::filesystem::path lyricSong;
};
