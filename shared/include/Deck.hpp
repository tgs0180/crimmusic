#pragma once
// One song being played, like one record player of a DJ. The Player has two or
// more of them during a transition and mixes them together.
//
//   MP3 file -> converter (to 48000 samples per second)
//            -> resampler (speed that also changes the pitch)
//            -> stretcher (speed that keeps the pitch)  -> fades -> out
//
// Used by both apps: the desktop one and the iPhone one.
#include <cstdint>
#include <filesystem>
#include <vector>
#include "Converter.hpp"
#include "Sound.hpp"
#include "miniaudio.h"

constexpr int audioRate = 48000; // everything inside the player runs at this rate

// Changes the tempo without changing the pitch (the "WSOLA" method): cut the
// sound into pieces of 70 ms, and glue them together closer or further apart,
// each time at the spot where the waves match best.
class Stretcher {
    public:
        bool used() const { return started || !in.empty(); }
        void reset();
        void push(const float* stereo, int frames) { in.insert(in.end(), stereo, stereo + frames * 2); }
        // Frames that still have to be pushed before it can make more output.
        int missing(double tempo) const;
        void process(double tempo);
        int pull(float* stereo, int frames);
        int waitingIn() const { return static_cast<int>(in.size() / 2); }
        int waitingOut() const { return static_cast<int>(out.size() / 2 - outAt); }

    private:
        static int needed(double tempo);
        static constexpr int sequence = 3360, overlap = 480, search = 960;
        std::vector<float> in, out, tail;
        std::size_t outAt = 0;
        double skipRest = 0;
        bool started = false;
};

class Deck {
    public:
        Deck() = default;
        ~Deck();
        Deck(const Deck&) = delete;
        Deck& operator=(const Deck&) = delete;

        bool open(const std::filesystem::path& file);
        // Fills up to `frames` frames; returns how many (less = the song ended).
        int read(float* stereo, int frames, double speed, bool keepPitch);
        void seek(double seconds);
        // Moves the start past silence (looks at most `most` seconds ahead).
        void skipQuietStart(double most);

        double position() const;          // seconds into the song
        double length() const { return static_cast<double>(total) / audioRate; }
        bool ended() const { return done; }
        const std::filesystem::path& file() const { return path; }

        // Volume fades. A fade out ends with the deck being finished.
        void fadeIn(double seconds);
        void fadeOut(double seconds);
        bool fadedOut() const { return fadeStep < 0 && gain <= 0; }

        // For beat-matched transitions: an extra speed change on top of the
        // normal speed that slowly goes back to 1, and turning the bass down.
        void matchTempo(double factor, double holdSeconds, double backSeconds);
        void bassFrom(float decibels) { bassNow = bassGoal = decibels; } // right away
        void bassTo(float decibels, double seconds, double waitSeconds);

    private:
        int decode(float* stereo, int frames); // the next bit of the file, at audioRate
        bool fill(int frames);            // makes sure `raw` has this many frames left
        int resample(float* stereo, int frames, double ratio);
        void shape(float* stereo, int frames);

        std::filesystem::path path;
        ma_decoder decoder{};
        Converter converter;              // only used if the file has another rate
        bool ready = false;
        bool sourceEnded = false;
        bool done = false;
        std::uint64_t total = 0;
        std::uint64_t readAt = 0;         // frames taken from the decoder
        std::vector<float> raw;
        std::size_t rawAt = 0;
        double part = 0;                  // position between two frames
        Stretcher stretcher;
        double lastRatio = 1, lastTempo = 1;

        float gain = 1, fadeStep = 0;
        double match = 1, matchStep = 0;
        std::int64_t matchHold = 0;
        Biquad bass;
        float bassNow = 0, bassGoal = 0, bassStep = 0;
        std::int64_t bassWait = 0;
};
