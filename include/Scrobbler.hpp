#pragma once
// Sends what you play to your ListenBrainz profile ("scrobbling").
//
// A song counts after half of it or 4 minutes, whichever comes first. Without
// internet the plays wait in a file and are sent later. It does nothing until
// you fill in your token (listenbrainz.org > Settings > User token).
//
// This file is the same in desktop crimmusic and crimmusic-ios.
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include "Track.hpp"

struct ScrobbleStatus {
    bool connected = false;   // the token was accepted
    bool checking = false;
    std::string user;
    std::string message;      // something went wrong
    int waiting = 0;          // plays that still have to be sent
    int sent = 0;             // since the app started
};

class Scrobbler {
    public:
        Scrobbler() = default;
        ~Scrobbler();
        Scrobbler(const Scrobbler&) = delete;
        Scrobbler& operator=(const Scrobbler&) = delete;

        void open(const std::filesystem::path& folder);
        void setToken(const std::string& token);   // "" = disconnect
        bool hasToken();
        ScrobbleStatus status();

        // Call often. track is nullptr when nothing that counts is loaded.
        void update(bool playing, const Track* track, double length, double dt);
        void songRestarted() { file.clear(); }     // the same song plays again

    private:
        struct Listen { long long at = 0; std::string title, artist, album; };
        void worker();
        bool check(const std::string& token);
        int submit(const std::string& token, const std::string& type, const std::deque<Listen>& listens);
        void savePending();

        std::filesystem::path folder;
        std::string server = "https://api.listenbrainz.org";

        // the song that's playing (main thread only)
        std::filesystem::path file;
        double listened = 0;
        long long startedAt = 0;
        bool counted = false;
        bool announced = false;

        std::mutex mutex;
        std::condition_variable wake;
        std::string token;
        bool needCheck = false;
        std::deque<Listen> pending;
        std::deque<Listen> nowPlaying;
        ScrobbleStatus state;
        bool stopping = false;
        std::thread thread;
};
