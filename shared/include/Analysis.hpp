#pragma once
// Listens to a whole song in the background and remembers what it found: the
// shape of the waveform, silence at the start and end, and the beat. Used for
// the seek bar, "skip silence" and beat-matched transitions.
//
// This file is the same in desktop crimmusic and crimmusic-ios.
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct SongShape {
    static constexpr int points = 240;
    std::vector<unsigned char> wave;  // loudness from start to end, 0..255
    double length = 0;                // seconds
    double soundStart = 0;            // where the silence at the start ends
    double soundEnd = 0;              // where the silence at the end starts
    double bpm = 0;                   // 0 = no clear beat
    double firstBeat = 0;             // a beat near the start...
    double lastBeat = 0;              // ...and one near the end
};

SongShape analyzeSong(const std::filesystem::path& file);
// Finds the tempo of a piece of audio. envelope: how much louder it gets, 100
// values per second. Returns beats per minute (0 = unclear) and the first beat.
double findBeat(const std::vector<float>& envelope, double guess, double& firstBeat);

class Analysis {
    public:
        Analysis() = default;
        ~Analysis();
        Analysis(const Analysis&) = delete;
        Analysis& operator=(const Analysis&) = delete;

        void open(const std::filesystem::path& cacheFile);
        // The result, or nullptr while it's still being worked out.
        const SongShape* get(const std::filesystem::path& song);
        void save();

    private:
        void worker();

        std::filesystem::path cacheFile;
        std::map<std::string, SongShape> known;  // by file name + size
        std::map<std::filesystem::path, std::string> keys;
        bool dirty = false;

        std::mutex mutex;
        std::condition_variable wake;
        std::deque<std::pair<std::filesystem::path, std::string>> todo;
        std::vector<std::pair<std::string, SongShape>> done;
        std::map<std::string, bool> asked;
        bool stopping = false;
        std::thread thread;
};
