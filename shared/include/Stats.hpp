#pragma once
// Listening stats, like a "Wrapped": how long you listen, per session, which
// songs and artists, how often a song was played all the way to the end, at
// what time of day you listen, and so on.
//
// Every device keeps its own stats in "mine.json" in its stats folder. When
// you sync, the devices swap copies of those files (saved as "<device>.json"),
// and the stats screen adds them all together. Because each device only ever
// replaces its *own* file on the other side, syncing twice never counts
// anything twice.
//
// Used by both apps: the desktop one and the iPhone one.
#include <array>
#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include "Track.hpp"

struct SongStats {
    std::string title;
    std::string artist;
    double seconds = 0;        // time spent listening to it
    int plays = 0;             // listened for at least 30 s (or half the song if it's short)
    int fullPlays = 0;         // played to the end, without skipping big parts
    int skips = 0;             // switched away before it ended
    long long firstPlayed = 0; // unix time
    long long lastPlayed = 0;
};

// One song in one year, for the yearly "Wrapped".
struct YearSong {
    double seconds = 0;
    int plays = 0;
};

// Everything one device has counted.
struct StatsData {
    std::string device;          // unique id, like "iphone-4f2a91"
    std::string deviceName;      // "iPhone", "PC"
    long long since = 0;         // when counting started (unix time)
    double seconds = 0;          // total listening time

    // A session is a stretch of listening without a break of 15+ minutes.
    int sessions = 0;            // finished sessions
    double sessionSeconds = 0;   // their total length
    double longestSession = 0;
    double openSession = 0;      // length of the session that's still going
    long long lastListen = 0;    // last moment music was playing (unix time)

    std::map<std::string, SongStats> songs; // key: the song's file name
    std::array<double, 24> hours{};         // seconds per hour of the day
    std::array<double, 7> weekdays{};       // seconds per weekday, Monday first
    std::map<std::string, double> days;     // "2026-12-06" -> seconds
    std::map<std::string, std::map<std::string, YearSong>> years; // "2026" -> songs by file name
};

bool loadStats(const std::filesystem::path& file, StatsData& data);
bool saveStats(const std::filesystem::path& file, const StatsData& data);

// The numbers the stats screen shows, for all devices together.
struct StatsSummary {
    struct Entry {
        std::string name;     // song title or artist
        std::string detail;   // the artist (for songs)
        std::string file;     // the song's file name (for songs)
        double seconds = 0;
        int plays = 0;
        int fullPlays = 0;
        int skips = 0;
        long long lastPlayed = 0;
    };

    double seconds = 0;
    int sessions = 0;
    double averageSession = 0;
    double longestSession = 0;
    int plays = 0;
    int fullPlays = 0;
    int skips = 0;
    int songsHeard = 0;
    int artistsHeard = 0;
    int daysListened = 0;
    int longestStreak = 0;           // most days in a row with music
    std::string topDay;              // "2026-12-06"
    double topDaySeconds = 0;
    int topHour = -1;                // 0-23, -1 = no data yet
    int topWeekday = -1;             // 0 = Monday
    std::array<double, 24> hours{};
    std::array<double, 7> weekdays{};
    long long since = 0;
    std::map<std::string, double> days; // "2026-12-06" -> seconds
    int streak = 0;                  // days in a row right now (today may still be empty)
    double todaySeconds = 0;
    std::vector<std::string> devices; // names of the devices that were added up

    std::vector<Entry> allSongs;      // every song you listened to, most played first
    std::vector<Entry> topSongs;      // most played
    std::vector<Entry> topArtists;    // most listened (time)
    std::vector<Entry> mostFinished;  // most often played to the end
    std::vector<Entry> mostSkipped;
};

// One year, for the "Wrapped" cards.
struct YearSummary {
    int year = 0;
    double seconds = 0;
    int plays = 0, songs = 0, artists = 0, days = 0, longestStreak = 0;
    std::string topDay;
    double topDaySeconds = 0;
    int topMonth = -1;               // 0 = January
    double topMonthSeconds = 0;
    std::vector<StatsSummary::Entry> topSongs;   // up to 5, most played first
    std::vector<StatsSummary::Entry> topArtists; // up to 5, longest listened first
};

// "2026-12-06" for today, or that many days ago. And days since 1970 for such a day.
std::string statsDay(int daysAgo);
long long statsDayNumber(const std::string& day);

class Stats {
    public:
        Stats() = default;
        Stats(const Stats&) = delete;
        Stats& operator=(const Stats&) = delete;
        ~Stats();

        // folder: where mine.json and the other devices' files live.
        // deviceName: shown on the stats screen. idPrefix: start of a new device id.
        void open(const std::filesystem::path& folder, const std::string& deviceName, const std::string& idPrefix);

        // Call every time through the main loop. song is the file that's
        // loaded in the player (empty if none), length its length in seconds,
        // track its title/artist (nullptr if unknown).
        void update(bool playing, const std::filesystem::path& song, float length, const Track* track);

        // Call when a song reaches its end (before the next one starts).
        void songEnded();

        // A song got another title or artist: count it under the new one right away.
        void renamed(const std::string& song, const std::string& title, const std::string& artist);

        void save();

        // Adds this device's stats and every synced copy together.
        StatsSummary summary();
        YearSummary year(int year);
        std::vector<int> years(); // the years there is something to show for, newest first

        // For backups: this device's numbers, and putting a backup back. Never
        // replaces newer numbers with older ones.
        const StatsData& own() const { return data; }
        void restore(const StatsData& backup);

        const std::string& device() const { return data.device; }
        const std::filesystem::path& folder() const { return statsFolder; }
        std::filesystem::path ownFile() const { return statsFolder / "mine.json"; }

    private:
        std::vector<StatsData> everyDevice() const;
        void finishPlay(bool reachedEnd);
        void closeSession();

        std::filesystem::path statsFolder;
        StatsData data;
        bool ready = false;
        bool dirty = false;

        // the song that's playing now ("one play" of it)
        std::filesystem::path playFile;
        std::string playTitle;
        std::string playArtist;
        double playListened = 0;
        float playLength = 0;
        bool playCounted = false;

        std::chrono::steady_clock::time_point lastTick{};
        std::chrono::steady_clock::time_point lastSave{};
};
