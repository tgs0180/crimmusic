#pragma once
// Your playlists, sound presets, per-song sound and changed song names:
// everything that is synced between the PC and the phone besides the songs
// themselves.
//
// Every change remembers *when* it was made. Merging two devices' collections
// takes the newest change of each single thing, so you can add a song on the
// phone and remove another on the PC and both survive. Songs are remembered by
// file name, like in Stats and Sync.
//
// Used by both apps: the desktop one and the iPhone one.
#include <filesystem>
#include <map>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <vector>
#include "Sound.hpp"

struct Playlist {
    std::string id;                           // never changes; "likes" is the Likes list
    std::string name;
    long long nameAt = 0;                     // when it got this name (milliseconds)
    std::vector<std::string> songs;           // file names
    std::map<std::string, long long> changed; // per song: when it was last added or removed
    long long orderAt = 0;                    // when songs were last moved around
    long long deletedAt = 0;
    long long restoredAt = 0;

    bool deleted() const { return deletedAt > restoredAt; }
    bool has(const std::string& song) const;
};

struct SavedSound {
    SoundSettings sound;
    long long at = 0;
    bool deleted = false;
};

// A title, artist and album you changed. Session puts them in the MP3 file on
// every device.
struct SavedTags {
    std::string title, artist, album;
    long long at = 0;
};

class Collection {
    public:
        static constexpr const char* likesId = "likes";

        void open(const std::filesystem::path& file);
        bool save();                          // only writes when something changed
        bool changedSince(int& seen) const;   // did anything change since `seen`?

        // --- playlists
        std::vector<const Playlist*> playlists() const; // Likes first, then by name
        const Playlist* playlist(const std::string& id) const;
        std::string create(const std::string& name);    // returns the id
        void rename(const std::string& id, const std::string& name);
        void remove(const std::string& id);
        void add(const std::string& id, const std::string& song);
        void take(const std::string& id, const std::string& song);
        void move(const std::string& id, std::size_t from, std::size_t to);
        bool liked(const std::string& song) const;
        void setLiked(const std::string& song, bool on);
        // The first time: put every song you have now in Likes. Returns true when it did.
        bool seedLikes(const std::vector<std::string>& songs);

        // --- sound
        std::map<std::string, SavedSound> presets;      // your own, by name
        std::map<std::string, SavedSound> songSound;    // by file name
        std::map<std::string, SavedSound> artistSound;  // by artist
        void setSound(std::map<std::string, SavedSound>& where, const std::string& key, const SoundSettings& sound);
        void dropSound(std::map<std::string, SavedSound>& where, const std::string& key);
        static const SoundSettings* sound(const std::map<std::string, SavedSound>& where, const std::string& key);

        // --- changed titles, artists and albums, by file name
        long long setTags(const std::string& song, const std::string& title, const std::string& artist, const std::string& album); // returns when
        const std::map<std::string, SavedTags>& tags() const { return songTags; }

        // --- songs deleted on this device, so a sync doesn't bring them back
        void noteDeleted(const std::string& song);
        void noteExists(const std::string& song);
        const std::map<std::string, long long>& deletedHere() const { return gone; }

        nlohmann::json toJson() const;
        static Collection fromJson(const nlohmann::json& j);
        void merge(const Collection& other);            // newest change wins
        void restore(const Collection& backup);         // brings back everything in the backup

    private:
        static long long now();
        void touch() { version++; dirty = true; }
        Playlist* find(const std::string& id);

        std::filesystem::path file;
        std::map<std::string, Playlist> lists;
        std::map<std::string, long long> gone;
        std::map<std::string, SavedTags> songTags;
        bool seeded = false;
        bool dirty = false;
        int version = 1;
};
