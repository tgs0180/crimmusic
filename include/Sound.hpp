#pragma once
// Everything that changes how the music sounds: equalizer, bass boost, reverb,
// echo, 8D, speed and the limiter.
//
//  - SoundSettings: the knobs. Can be saved as JSON (presets, per song...).
//  - Effects: applies them to the audio. The Player runs all audio through it.
//
// This file is the same in desktop crimmusic and crimmusic-ios.
#include <array>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <utility>
#include <vector>

struct SoundSettings {
    static constexpr int bandCount = 10;
    static const std::array<float, bandCount>& bandFrequencies(); // 31 Hz ... 16 kHz

    float bassBoost = 0.0f;              // 0..1
    float bass = 0.0f;                   // the simple sliders, -12..12 dB
    float mid = 0.0f;
    float treble = 0.0f;
    std::array<float, bandCount> eq{};   // -12..12 dB per band
    float reverb = 0.0f;                 // 0..1
    float echo = 0.0f;                   // 0..1
    float around = 0.0f;                 // "8D": 0..1
    float speed = 1.0f;                  // 0.5..2
    bool keepPitch = true;               // false: faster also sounds higher, like a tape
    bool limiter = true;                 // stops loud bass from crackling

    bool operator==(const SoundSettings& other) const;
    bool operator!=(const SoundSettings& other) const { return !(*this == other); }
    bool isFlat() const;                 // nothing changed at all
    void clamp();                        // keeps every value in its range

    static const std::vector<std::pair<std::string, SoundSettings>>& builtInPresets();
};

nlohmann::json soundToJson(const SoundSettings& s);
SoundSettings soundFromJson(const nlohmann::json& j); // strange values get clamped, never throws

// A small filter that makes part of the sound louder or quieter (RBJ cookbook).
class Biquad {
    public:
        enum class Type { LowShelf, Peak, HighShelf };
        void set(Type type, float frequency, float gainDb, float q, float sampleRate);
        void process(float* stereo, int frames);
        void reset() { z = {}; }

    private:
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<float, 4> z{};
        bool active = false;
};

class Effects {
    public:
        explicit Effects(float sampleRate);
        // New settings fade in over a few hundredths of a second, so moving a
        // slider never clicks.
        void set(const SoundSettings& wanted);
        void process(float* stereo, int frames); // in place, left/right interleaved

    private:
        void processBlock(float* stereo, int frames);
        void updateFilters();
        void runReverb(float* stereo, int frames);
        void runEcho(float* stereo, int frames);
        void runAround(float* stereo, int frames);
        void runLimiter(float* stereo, int frames);

        float rate;
        SoundSettings target;
        SoundSettings now;
        bool filtersDirty = true;
        std::array<Biquad, SoundSettings::bandCount + 5> filters;

        struct Comb { std::vector<float> buffer; int at = 0; float low = 0; };
        struct AllPass { std::vector<float> buffer; int at = 0; };
        std::array<std::array<Comb, 8>, 2> combs;
        std::array<std::array<AllPass, 4>, 2> allPasses;

        std::vector<float> echoBuffer;
        int echoAt = 0;

        std::vector<float> aroundBuffer; // short mono-per-ear delay
        int aroundAt = 0;
        double aroundPhase = 0.0;
        std::array<float, 2> aroundLow{};

        std::vector<float> limitBuffer;  // look-ahead, so it can duck *before* a peak
        std::vector<float> limitPeaks;
        int limitAt = 0;
        float limitGain = 1.0f;
        float limitTarget = 1.0f;
        float limitStep = 0.0f;
        int limitHold = 0;
        float limitOn = 1.0f;
};
