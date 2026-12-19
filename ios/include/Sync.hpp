#pragma once
// "Sync with PC": copies songs and lyrics between the phone and desktop
// crimmusic's music folder, through crimserver (server/crimserver.py).
//
//  - songs the PC doesn't have yet are sent to it (with their .lrc lyrics)
//  - songs the phone doesn't have yet are copied to the phone (with lyrics)
//  - lyrics the PC is missing for a song it does have are sent too
//  - lyrics the PC has but the phone doesn't (like ones made with the desktop
//    lyrics maker) are copied to the phone
//
//  - listening stats (see Stats.hpp) are swapped: this phone's own stats go to
//    the PC, and the PC's (and other devices') stats come back
//
//  - playlists, likes, sound presets and changed titles, artists and albums
//    (see Collection.hpp) are swapped too.
//    The PC's copy lands in sync/pc.json, and Session merges it
//
// A song you deleted on one side isn't copied back to it.
//
// Songs are matched by file name. A song or lyrics file that already exists on
// either side is never replaced; Session only changes the names inside it. Like Online, the work happens on a background thread and
// the UI reads a snapshot.
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

enum class SyncState { Idle, Checking, Copying, Done, Error };

struct SyncSnapshot {
    SyncState state = SyncState::Idle;
    int done = 0;            // files copied so far (while Copying)
    int total = 0;           // files to copy
    std::string current;     // name of the file being copied right now
    int songsSent = 0;       // results, once Done
    int lyricsSent = 0;
    int lyricsReceived = 0;
    int songsReceived = 0;
    int failed = 0;
    bool statsShared = false; // stats were swapped with the PC
    std::string statsError;   // why they weren't (the files still get synced)
    bool playlistsShared = false;
    std::string playlistsError;
    std::string error;       // when state is Error
};

class Sync {
    public:
        Sync() = default;
        ~Sync();
        Sync(const Sync&) = delete;
        Sync& operator=(const Sync&) = delete;

        // server is like "http://192.168.1.20:8765" (from Online::server()).
        // statsFolder and device come from Stats (folder() and device()); save
        // the stats before starting, so the newest numbers are sent.
        // collectionFolder: where Session keeps collection.json (saved already).
        // deleted: file names of songs that were deleted on this phone.
        void start(const std::string& server, const std::filesystem::path& statsFolder, const std::string& device,
                   const std::filesystem::path& collectionFolder, const std::set<std::string>& deleted);
        bool busy();
        SyncSnapshot snapshot();

        // Songs on the phone that got new lyrics since the last call, so the
        // UI can forget what it remembered about them and read the new .lrc.
        std::vector<std::filesystem::path> takeNewLyrics();

    private:
        void worker(std::string server, std::filesystem::path statsFolder, std::string device,
                    std::filesystem::path collectionFolder, std::set<std::string> deleted);
        std::set<std::string> syncCollection(const std::string& server, const std::filesystem::path& folder, const std::string& device);
        void syncStats(const std::string& server, const std::filesystem::path& statsFolder, const std::string& device);
        void fail(const std::string& error);

        std::mutex mutex;
        SyncSnapshot shared;
        std::vector<std::filesystem::path> newLyrics;
        std::thread thread;
};
