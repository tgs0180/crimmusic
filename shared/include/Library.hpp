#pragma once
// All songs in the music folder, plus the queue: the list of songs that's being
// played and the place in it.
//
// This file is the same in desktop crimmusic and crimmusic-ios.
#include <cstddef>
#include <filesystem>
#include <random>
#include <string>
#include <vector>
#include "Track.hpp"

enum class RepeatMode {Off, All, One};

struct QueueItem {
    std::size_t song = 0;
    bool manual = false;  // added with "Play next" or "Add to queue"
};

class Library {
    public:
        bool scan(const std::filesystem::path& root);
        bool rescan();
        std::size_t size() const;
        const Track& song(std::size_t index) const;
        bool empty() const;
        // Goes up every time the songs change, so others know to look again.
        int version() const { return changes; }
        // The index of a song, or size() if it's not here.
        std::size_t find(const std::string& fileName) const;

        std::size_t currentIndex() const;
        const std::filesystem::path& currentSong() const;
        void next();
        void previous();
        bool atEnd() const;
        RepeatMode repeatMode() const;
        void setRepeatMode(RepeatMode mode);
        bool shuffled() const;
        void setShuffle(bool on);

        // Plays from the whole library...
        void setCurrent(std::size_t index);
        // ...or from a list of songs (a playlist, an artist, a sorted view).
        void playFrom(const std::vector<std::size_t>& list, std::size_t index, const std::string& name);
        const std::string& playingFrom() const { return listName; }

        // --- the queue. Numbers count from the song after the current one: 0 = next.
        std::vector<std::size_t> upcoming(std::size_t count) const;
        std::vector<QueueItem> queue() const;
        // The song next() would go to, or size() if there is none.
        std::size_t peekNext() const;
        void playNext(std::size_t index);
        void addToQueue(std::size_t index);
        void removeFromQueue(std::size_t place);
        void moveInQueue(std::size_t from, std::size_t to);
        void clearQueued();               // only what was added by hand
        void skipTo(std::size_t place);   // jump ahead in the queue

        // --- smart shuffle: songs you just heard come later, and the same
        // artist doesn't play twice in a row (if there's a choice).
        void notePlayed(const std::string& fileName);
        const std::vector<std::string>& recentlyPlayed() const { return recent; }
        void setRecentlyPlayed(std::vector<std::string> names) { recent = std::move(names); }

        // --- to continue after a restart
        struct Saved {
            std::string current, listName;
            std::vector<std::string> list;                       // file names
            std::vector<std::pair<std::string, bool>> order;     // file name, manual
            std::size_t place = 0;
            RepeatMode repeat = RepeatMode::All;
            bool shuffle = false;
        };
        Saved save() const;
        bool restore(const Saved& saved);

    private:
        void buildOrder();
        std::vector<std::size_t> smartShuffle(std::vector<std::size_t> list, std::size_t after);

        std::vector<Track> songs;
        std::filesystem::path folder;
        RepeatMode repeat = RepeatMode::All;
        bool shuffle{false};
        int changes = 0;

        std::vector<std::size_t> list;    // what we're playing from, in normal order
        std::string listName;             // "" = the whole library
        std::vector<QueueItem> order;     // the real playing order
        std::size_t place{0};             // where we are in it
        std::vector<std::string> recent;  // newest last
        std::mt19937 rng{std::random_device{}()};
};
