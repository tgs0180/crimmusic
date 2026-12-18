#pragma once
// Plays the music. A background thread reads and mixes the songs a little
// ahead of time (so transitions are exact to the sample, also when the window
// is hidden), and the sound card takes it from there.
//
// This file is the same in desktop crimmusic and crimmusic-ios.
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "Deck.hpp"
#include "Sound.hpp"
#include "miniaudio.h"

// The song that should follow, and how. Times are in seconds of the songs.
struct NextSong {
    std::filesystem::path file;
    double startAt = -1;      // place in the *current* song where the next one starts (-1 = when it ends)
    double skip = 0;          // how much of the start of the next song to skip
    bool skipQuiet = false;   // also skip silence at its start
    double blend = 0;         // how long both play at once (0 = none)
    double tempo = 1;         // makes the next song a bit faster/slower at first, to match the beat
    bool swapBass = false;    // only one song has bass at a time, like a DJ does it

    bool operator==(const NextSong& o) const {
        return file == o.file && startAt == o.startAt && skip == o.skip && skipQuiet == o.skipQuiet && blend == o.blend && tempo == o.tempo && swapBass == o.swapBass;
    }
};

class Player {
    public:
        Player() = default;
        Player(const Player&) = delete;
        Player& operator=(const Player&) = delete;
        ~Player();

        bool init();
        bool play(const std::filesystem::path& file);
        // Loads a song without starting it (to continue where you left off).
        bool load(const std::filesystem::path& file, float position);
        void togglePause();
        void pause();
        void resume();
        void stop();
        void seek(float seconds);
        bool isFinished();   // the song ended and nothing follows it
        bool isPlaying();
        bool loaded() const;
        const std::filesystem::path& file() const { return current; } // empty = nothing loaded
        float position();
        float length();

        void setVolume(float volume);
        float volume();

        // --- transitions: say what comes next in advance. When the next song
        // starts, takeAdvanced() returns true once.
        bool setNext(const NextSong& next);
        void clearNext();
        const NextSong& next() const { return upcoming; } // file is empty = nothing
        bool takeAdvanced();

        // --- sound
        void setSound(const SoundSettings& settings);
        void setFades(bool on) { fades = on; }       // soft pause, resume and skip
        void setSkipSilence(bool on) { skipSilence = on; }
        void setSleepGain(float gain) { sleepGain = gain; } // the sleep timer turns this down

        // The last `count` samples you hear right now (mono), for the visualizer.
        void recentAudio(float* out, int count);

    private:
        using DeckPtr = std::unique_ptr<Deck>;
        static void onAudio(ma_device* device, void* output, const void* input, ma_uint32 frames);
        void fillOutput(float* stereo, int frames);
        void mixer();
        int mix(float* stereo, int frames);
        void startNext();
        DeckPtr openDeck(const std::filesystem::path& file) const;
        void replaceDeck(DeckPtr deck, bool start);
        void wake();

        ma_context context{};
        ma_device device{};
        ma_pcm_rb ring{};
        bool contextReady = false, deviceReady = false, ringReady = false;

        std::thread thread;
        std::atomic<bool> quit{false};

        // everything below is shared with the mixer thread and needs the mutex
        std::mutex mutex;
        DeckPtr main;
        std::vector<DeckPtr> leaving;     // songs that are fading out
        DeckPtr nextDeck;
        NextSong nextPlan;
        SoundSettings sound;
        std::unique_ptr<Effects> effects;
        std::vector<float> ghost;         // last bit of sound before a seek, fades out
        std::size_t ghostAt = 0;

        std::atomic<bool> playing{false};
        std::atomic<bool> flush{false};
        std::atomic<bool> ended{false};
        std::atomic<int> advanced{0};
        std::atomic<float> atSecond{0.0f};
        std::atomic<float> totalSeconds{0.0f};
        std::atomic<float> loudness{1.0f};
        std::atomic<float> sleepGain{1.0f};
        std::atomic<bool> fades{true};
        std::atomic<bool> skipSilence{false};
        float pauseGain = 0.0f;           // only used by the sound card's thread
        float outGain = 1.0f;

        std::mutex tapMutex;
        std::vector<float> tap;
        std::size_t tapAt = 0;

        // only used by the main thread
        std::filesystem::path current;
        NextSong upcoming;
};
