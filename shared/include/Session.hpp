#pragma once
// Ties the player, the library and everything around them together: what plays
// next and how it blends over, which sound settings apply, the sleep timer,
// and continuing where you left off. The main loop calls tick() every time
// around; the screens read and change what's in here.
//
// Used by both apps: the desktop one and the iPhone one.
#include <chrono>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "Analysis.hpp"
#include "Collection.hpp"
#include "Library.hpp"
#include "LyricsIndex.hpp"
#include "Player.hpp"
#include "Scrobbler.hpp"
#include "Stats.hpp"
#include "Theme.hpp"

enum class Transition { Off, Gapless, Crossfade, Smart };
enum class SortMode { FileName, Title, Artist, Album, Added, Played };
enum class Visualizer { Off, Bars, Wave, Ring };
enum class AutoList { MostPlayed, RecentlyAdded, Forgotten, NeverPlayed };

// Your choices on this device (not synced).
struct AppOptions {
    Transition transition = Transition::Off;
    float blendSeconds = 6.0f;       // for Crossfade and Smart
    bool skipSilence = false;
    bool softPause = true;           // fade on pause, resume and skip
    Visualizer visualizer = Visualizer::Off;
    Look look;                       // colours, glow, background... (see Theme.hpp)
    std::vector<Look> myLooks;       // the ones you kept
    float coverSize = 1.0f;          // of the covers in the library
    bool waveform = true;            // draw the seek bar as a waveform
    bool grid = true;                // library as covers instead of a list
    SortMode sort = SortMode::FileName;
    bool sortReversed = false;
    int goalMinutes = 30;            // daily listening goal, 0 = none
    SoundSettings sound;             // for everything without its own sound
};

class Session {
    public:
        // folder: where the app may keep its own files.
        void open(const std::filesystem::path& folder, const AppOptions& defaults);
        // After the first library scan. Returns false if there was nothing to continue.
        bool resume(Player& player, Library& library, bool keepPlaying);
        void tick(Player& player, Library& library, Stats& stats);
        void save(Player& player, Library& library);

        AppOptions options;
        void optionsChanged() { optionsDirty = true; }

        Collection collection;
        Analysis analysis;
        Scrobbler scrobbler;
        LyricsIndex lyricsIndex;
        const std::filesystem::path& folder() const { return home; }

        // --- sound: a song's own settings beat the artist's, which beat the general ones
        enum class Scope { All, Artist, Song };
        Scope soundScope(const Library& library) const;             // what's in use now
        const SoundSettings& sound(const Library& library) const;
        void setSound(const Library& library, Scope scope, const SoundSettings& sound);
        void dropSound(const Library& library, Scope scope);        // back to the wider one

        // --- sleep timer
        void sleepIn(float minutes);
        void sleepAfterSong() { sleepAt = {}; sleepSong = true; }
        void cancelSleep() { sleepAt = {}; sleepSong = false; }
        bool sleeping() const { return sleepSong || sleepAt.time_since_epoch().count() != 0; }
        bool sleepsAfterSong() const { return sleepSong; }
        float sleepSecondsLeft() const;

        // --- lists of songs
        std::vector<std::size_t> sorted(const Library& library, std::vector<std::size_t> songs) const;
        // The whole library in the chosen order (remembered, so it's cheap to ask every frame).
        const std::vector<std::size_t>& view(const Library& library);
        std::vector<std::size_t> autoList(const Library& library, AutoList which) const;
        static const char* autoListName(AutoList which);
        std::vector<std::size_t> songsOf(const Library& library, const Playlist& playlist) const;
        const StatsSummary& numbers() const { return summary; }     // refreshed now and then
        void refreshNumbers(Stats& stats);

        // Deletes a song (moves it to the trash). Plays the next one if it was on.
        bool deleteSong(Player& player, Library& library, std::size_t index);
        // After you changed the tags of a song: the other devices get them too.
        void songEdited(Library& library, Stats& stats, const std::string& song, const std::string& title, const std::string& artist, const std::string& album);
        // Something to tell you, like "Updated 3 songs", or "".
        std::string takeNews() { return std::exchange(news, ""); }

        // --- backup: one file with playlists, sound, stats and options
        std::filesystem::path makeBackup(Stats& stats);
        std::string restoreBackup(const std::filesystem::path& file, Stats& stats); // message to show

        // --- awards you've already seen the animation of
        std::set<std::string> seenAwards;
        bool awardsStarted = false;      // false the very first time
        std::string goalSeenDay;

        // How the next song will come in, in words (for the screen).
        std::string planText;

    private:
        void planNext(Player& player, Library& library);
        void songFinished(Player& player, Library& library);
        void loadState();
        void saveState();
        void readSyncedCollections();
        void applySyncedTags(Library& library, Stats& stats);
        void pauseForSleep(Player& player);

        std::filesystem::path home;
        bool optionsDirty = false;
        Library::Saved savedQueue;
        std::vector<std::string> recentNames;
        float savedPosition = 0;
        bool savedPlaying = false;

        std::chrono::steady_clock::time_point lastTick{}, lastSave{}, lastLook{}, lastNumbers{};
        std::chrono::steady_clock::time_point sleepAt{};
        bool sleepSong = false;
        bool sleepStarted = false;       // the song to stop after is playing

        std::filesystem::path lastFile;
        SoundSettings appliedSound;
        bool soundApplied = false;
        int seenLibrary = -1;
        int seenCollection = 0;

        std::map<std::string, long long> tagsDone; // per song: which change is in the file already
        std::vector<std::string> tagsToDo;
        int tagsCollection = 0, tagsLibrary = -1;
        int tagsWritten = 0;
        std::string news;

        std::map<std::string, std::filesystem::file_time_type> synced;

        StatsSummary summary;
        int numbersVersion = 0;
        std::vector<std::size_t> viewSongs;
        int viewLibrary = -1, viewNumbers = -1;
        SortMode viewSort = SortMode::FileName;
        bool viewReversed = false;
};
