#pragma once
class Player;
class Library;
class SoundCloud;
class Stats;
struct SDL_Window;
struct SDL_Renderer;
#include <string>
#include <mutex>
#include <filesystem>
#include "CoverCache.hpp"
#include "IconSet.hpp"
#include "Lyrics.hpp"
#include "LyricsMaker.hpp"
#include"imgui.h"
#include "Track.hpp"
#include "Stats.hpp"
#include "Recommend.hpp"
#include "Paint.hpp"
#include "Panels.hpp"
#include "Session.hpp"

struct Area {
    float x, y, w, h;
};



class UI {
    public:
        UI() =default;
        UI(const UI&) = delete;
        UI& operator=(const UI&) = delete;
        ~UI();

        bool init();
        bool processEvents();
        void draw(Player& player, Library& library, SoundCloud& soundcloud, Stats& stats, Session& session);
        bool takeChosenFolder(std::filesystem::path& out);
        bool NowPlayingTarget{false};
        float nowPlayingSlide{0.0f};
        bool JustOpened{false};
        
    private:
        SDL_Window* window = nullptr;
        SDL_Renderer* renderer = nullptr;
        bool sdlReady = false;
        bool imguiReady = false;
        char searchText[128] = "";
        bool quit{false};
        static void onFolderChosen(void* userdata, const char* const* filelist, int filter);
        bool showSoundCloud{false};
        char soundCloudQuery[128] = "";
        int searchSource{0};

        std::mutex folderMutex;
        std::string chosenFolder;

        CoverCache covers{160};
        CoverCache bigCovers{512};
        IconSet icons;
        void drawVolume(Player& player, float width);
        void drawLyrics(Player& player, Library& library, float x, float y, float width, float height);

        Lyrics lyrics;
        std::filesystem::path lyricsSong;
        int shownLine = -1;
        int previousLine = -1;
        float lineSlide = 1.0f;

        void drawMakeLyrics(Library& library);
        void saveMadeLyrics(const MakerResult& result);
        static void onMp3Chosen(void* userdata, const char* const* filelist, int filter);
        static void onTxtChosen(void* userdata, const char* const* filelist, int filter);
        LyricsMaker maker;
        bool showMakeLyrics{false};
        std::filesystem::path makeSong;
        char makeLyricsText[65536] = "";
        std::string pendingMp3;
        std::string pendingTxt;
        std::string dialogLocation;
        std::string makeStatus;

        struct EditRow {
            char time[16] = "";
            char text[512] = "";
        };
        void loadEditLyrics(const std::filesystem::path& song);
        bool saveEditLyrics();
        void drawEditLyrics(Player& player, Library& library);
        bool showEditLyrics{false};
        std::filesystem::path editSong;
        std::vector<std::string> editHeader;
        std::vector<EditRow> editRows;
        bool editDirty{false};
        std::string editStatus;

        void drawNpTopBar(Area a, Player& player, Library& library);
        void drawNpHeader(Area a, const Track& track);
        void drawNpCover(Area a, const Track& track);
        void drawNpTitle(Area a, const Track& track);
        void drawNpControls(Area a, Player& player, Library& library);
        void drawNpProgress(Area a, Player& player, bool timesBeside = false);
        void drawNpLyrics(Area a, Player& player, const Track& track);
        void drawNpBottomBar(Area a, Player& player, Library& library);
        bool npIcon(const char* id, const char* icon, float cx, float cy, float size, unsigned int tint);
        // a round button with one of the icons from Icons.hpp
        using DrawIcon = void (*)(ImDrawList*, float, float, float, ImU32);
        bool roundIcon(const char* id, DrawIcon icon, float cx, float cy, float size, unsigned int tint, const char* tip);
        float npLyricScroll{0.0f};
        std::filesystem::path npLyricSong;

        // the library screen (grid of covers)
        void drawLibTopBar(Area a, Library& library);
        void drawLibGrid(Player& player, Library& library);
        void drawLibTile(Area a, std::size_t index, const std::string& lyric, Player& player, Library& library);
        void drawLibRow(Area a, std::size_t index, const std::string& lyric, Player& player, Library& library);
        void drawLibTools(Area a, Library& library);
        void playFromLibrary(std::size_t index, Player& player, Library& library);
        void drawLibPlayerBar(Area a, Player& player, Library& library);
        void drawVolumeBar(Area a, Player& player);

        void layoutPortrait(Area full, const Track& track, Player& player, Library& library);
        void layoutDesktop(Area full, const Track& track, Player& player, Library& library);

        bool desktopLayout{false};

        Session* session{nullptr};   // set at the start of every draw()
        Panels panels;               // queue, playlists, sound, awards...
        SoundView soundView;         // the visualizer
        std::string toast;           // a message at the bottom
        float toastTime{0.0f};
        void drawToast(const paint::Rect& screen);

        // listening stats window ("wrapped")
        void drawStats(Stats& stats);
        void drawTopSongs();
        bool showTopSongs{false};
        bool showStats{false};
        StatsSummary statsSummary;
        float statsAge{0.0f};

        // song recommendations ("For you"), from Deezer
        void drawForYou(Player& player, Library& library, SoundCloud& soundcloud, Stats& stats);
        void refreshForYou(Library& library, Stats& stats);
        static int httpGet(const std::string& url, const Recommender::Query& query, std::string& body);
        Recommender recommender{&UI::httpGet};
        bool showForYou{false};

        ImFont* fontRegular{nullptr};
        ImFont* fontBold{nullptr};
};