#pragma once
// Changes the sample rate of a song: most MP3 files have 44100 samples per
// second, the player works with 48000. It calculates each new sample from the
// 64 (or more) old ones around it, so you don't hear a difference.
// (The "windowed sinc" method.)
//
// Used by both apps: the desktop one and the iPhone one.
#include <cstdint>
#include <vector>

class Converter {
    public:
        // False: this combination isn't possible (a very unusual sample rate).
        bool set(int fromRate, int toRate);
        bool used() const { return !table.empty(); }

        // Makes `frame` the next one to come out. Returns the source frame that
        // has to be pushed first.
        std::int64_t start(std::int64_t frame);
        void push(const float* stereo, int frames);
        void finish();                        // the source has nothing left
        bool finished() const { return left >= 0; }
        int pull(float* stereo, int frames);  // less than `frames`: push more first

        std::int64_t converted(std::int64_t sourceFrames) const; // the new length

    private:
        int up = 1, down = 1;     // 44100 -> 48000 is 160 / 147
        int taps = 0;             // how many old samples make one new sample
        std::vector<float> table; // for every position between two samples: `taps` weights
        std::vector<float> in;
        std::size_t inAt = 0;     // first old sample for the next new one
        int phase = 0;
        std::int64_t left = -1;   // new samples still to come, -1 = not known yet
        std::int64_t pushed = 0;  // source frames so far, counted from the start of the song
        std::int64_t made = 0;    // new frames so far, also from the start of the song
};
