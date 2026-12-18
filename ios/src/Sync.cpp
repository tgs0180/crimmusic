#include "Sync.hpp"
#include "Platform.hpp"
#include "StringUtils.hpp"
#include <exception>
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>

Sync::~Sync() {
    if (thread.joinable()) thread.join();
}

void Sync::start(const std::string& server, const std::filesystem::path& statsFolder, const std::string& device,
                 const std::filesystem::path& collectionFolder, const std::set<std::string>& deleted) {
    std::lock_guard<std::mutex> lock(mutex);
    if (shared.state == SyncState::Checking || shared.state == SyncState::Copying) return;
    shared = SyncSnapshot{};
    if (server.empty()) {
        shared.state = SyncState::Error;
        shared.error = "Fill in the server address first";
        return;
    }
    shared.state = SyncState::Checking;
    if (thread.joinable()) thread.join();
    thread = std::thread(&Sync::worker, this, server, statsFolder, device, collectionFolder, deleted);
}

bool Sync::busy() {
    std::lock_guard<std::mutex> lock(mutex);
    return shared.state == SyncState::Checking || shared.state == SyncState::Copying;
}

SyncSnapshot Sync::snapshot() {
    std::lock_guard<std::mutex> lock(mutex);
    return shared;
}

std::vector<std::filesystem::path> Sync::takeNewLyrics() {
    std::lock_guard<std::mutex> lock(mutex);
    std::vector<std::filesystem::path> songs;
    songs.swap(newLyrics);
    return songs;
}

void Sync::fail(const std::string& error) {
    std::lock_guard<std::mutex> lock(mutex);
    shared.state = SyncState::Error;
    shared.error = error;
}

// One file to copy, in either direction.
struct Job {
    enum Kind { SendSong, SendLyrics, GetSong, GetLyrics } kind;
    std::string name;                // file name, the same on both sides
    std::filesystem::path phoneFile; // where it is / will be on the phone
    std::filesystem::path song;      // the song on the phone it belongs to
};

static bool isType(const std::string& name, const char* extension) {
    std::string lower = toLower(name);
    std::string ext = extension;
    return lower.size() > ext.size() && lower.compare(lower.size() - ext.size(), ext.size(), ext) == 0;
}

// Downloads one file from the PC into the phone's music folder. It's written
// to a hidden ".part" file first and renamed when complete, so the library
// never sees half a song. Never replaces a file that's already there.
static bool download(const std::string& server, const std::string& name, const std::filesystem::path& target, int timeout) {
    std::error_code error;
    if (std::filesystem::exists(target, error)) return false;
    std::string data;
    if (platform::httpGet(server + "/file", { {"name", name} }, data, timeout) != 200) return false;
    std::filesystem::path partial = target.parent_path() / ("." + name + ".part");
    {
        std::ofstream out(partial, std::ios::binary);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!out) {
            out.close();
            std::filesystem::remove(partial, error);
            return false;
        }
    }
    std::filesystem::rename(partial, target, error);
    if (error) std::filesystem::remove(partial, error);
    return !error;
}

static std::string stemOf(const std::string& name) {
    return name.substr(0, name.size() - 4); // ".mp3" and ".lrc" are both 4 long
}

// Device ids are made by Stats (like "iphone-4f2a91"); only allow that shape,
// since they become file names.
static bool plainId(const std::string& id) {
    if (id.empty() || id.size() > 48 || id == "mine") return false;
    for (char c : id) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (!ok) return false;
    }
    return true;
}

// Sends this phone's stats file to the PC and saves a copy of every other
// device's stats next to it. Each device only replaces its own file, so the
// stats screen can add them together without counting anything twice.
void Sync::syncStats(const std::string& server, const std::filesystem::path& statsFolder, const std::string& device) {
    auto statsFail = [this](const std::string& why) {
        std::lock_guard<std::mutex> lock(mutex);
        shared.statsError = why;
    };
    if (statsFolder.empty() || !plainId(device)) return statsFail("No stats to send yet");

    std::string answer;
    int code = platform::httpPostFile(server + "/stats", { {"device", device} }, statsFolder / "mine.json", answer, 30);
    if (code == 404) return statsFail("Restart crimserver on the PC to sync stats");
    if (code != 200) return statsFail("The PC didn't take the stats: " + answer);

    std::string body;
    if (platform::httpGet(server + "/stats", {}, body, 30) != 200) return statsFail("Couldn't get the PC's stats");
    try {
        for (const nlohmann::json& entry : nlohmann::json::parse(body)) {
            std::string id = entry.value("device", "");
            if (!plainId(id) || id == device) continue;
            // write + rename, so the stats screen never reads half a file
            std::filesystem::path target = statsFolder / (id + ".json");
            std::filesystem::path partial = statsFolder / ("." + id + ".json.part");
            {
                std::ofstream out(partial);
                out << entry.dump();
                if (!out) continue;
            }
            std::error_code error;
            std::filesystem::rename(partial, target, error);
        }
    }
    catch (const std::exception&) {
        return statsFail("The PC sent strange stats");
    }
    std::lock_guard<std::mutex> lock(mutex);
    shared.statsShared = true;
}

// Swaps playlists and sound presets. Returns the songs that were deleted on the PC.
std::set<std::string> Sync::syncCollection(const std::string& server, const std::filesystem::path& folder, const std::string& device) {
    auto problem = [this](const std::string& why) {
        std::lock_guard<std::mutex> lock(mutex);
        shared.playlistsError = why;
        return std::set<std::string>{};
    };
    if (folder.empty() || !plainId(device)) return {};
    std::string answer, body;
    int code = platform::httpPostFile(server + "/collection", { {"device", device} }, folder / "collection.json", answer, 30);
    if (code == 404) return problem("Restart crimserver on the PC to sync playlists");
    if (code != 200) return problem("The PC didn't take the playlists: " + answer);
    if (platform::httpGet(server + "/collection", {}, body, 30) != 200) return problem("Couldn't get the PC's playlists");
    std::set<std::string> deleted;
    try {
        nlohmann::json all = nlohmann::json::parse(body);
        if (all.contains("deletedSongs")) for (const auto& [name, when] : all["deletedSongs"].items()) deleted.insert(name);
        // (an empty answer: desktop crimmusic has no playlists yet)
        if (all.contains("playlists")) {
            std::error_code error;
            std::filesystem::create_directories(folder / "sync", error);
            std::filesystem::path partial = folder / "sync" / ".pc.json.part";
            {
                std::ofstream out(partial, std::ios::binary);
                out << body;
                if (!out) return problem("Couldn't save the PC's playlists");
            }
            std::filesystem::rename(partial, folder / "sync" / "pc.json", error);
        }
    }
    catch (const std::exception&) {
        return problem("The PC sent strange playlists");
    }
    std::lock_guard<std::mutex> lock(mutex);
    shared.playlistsShared = true;
    return deleted;
}

void Sync::worker(std::string server, std::filesystem::path statsFolder, std::string device,
                  std::filesystem::path collectionFolder, std::set<std::string> deleted) {
    // --- 1. what does the PC have?
    std::string body;
    int status = platform::httpGet(server + "/library", {}, body, 30);
    if (status == 0) return fail("Can't reach the server. Is crimserver running?");
    if (status == 404) return fail("crimserver is too old, restart it on the PC");
    if (status != 200) return fail("Server error: " + body);

    // (stats are small, so they go first)
    syncStats(server, statsFolder, device);
    std::set<std::string> deletedOnPc = syncCollection(server, collectionFolder, device);

    std::set<std::string> pc;
    try {
        for (const nlohmann::json& entry : nlohmann::json::parse(body)) {
            std::string name = entry.value("name", "");
            // Only plain file names: nothing that could point outside the music folder.
            bool plain = !name.empty() && name[0] != '.' && name.find('/') == std::string::npos && name.find('\\') == std::string::npos;
            if (plain && (isType(name, ".mp3") || isType(name, ".lrc"))) pc.insert(name);
        }
    }
    catch (const std::exception&) {
        return fail("The server sent something strange");
    }

    // --- 2. what does the phone have?
    std::filesystem::path folder = platform::musicFolder();
    std::set<std::string> phone;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        std::string name = entry.path().filename().string();
        if (entry.is_regular_file(error) && name[0] != '.' && (isType(name, ".mp3") || isType(name, ".lrc"))) phone.insert(name);
    }

    // --- 3. decide what to copy
    std::vector<Job> jobs;
    for (const std::string& name : phone) {
        if (!isType(name, ".mp3")) continue;
        std::string lrc = stemOf(name) + ".lrc";
        bool phoneLrc = phone.count(lrc) != 0;
        bool pcLrc = pc.count(lrc) != 0;
        if (pc.count(name) == 0 && deletedOnPc.count(name) != 0) continue; // you deleted it there
        // (the song goes first, so the PC never has lyrics without their song)
        if (pc.count(name) == 0) jobs.push_back(Job{Job::SendSong, name, folder / name, folder / name});
        if (phoneLrc && !pcLrc) jobs.push_back(Job{Job::SendLyrics, lrc, folder / lrc, folder / name});
        if (!phoneLrc && pcLrc) jobs.push_back(Job{Job::GetLyrics, lrc, folder / lrc, folder / name});
    }
    // Songs only the PC has come to the phone, with their lyrics.
    for (const std::string& name : pc) {
        if (!isType(name, ".mp3") || phone.count(name) != 0 || deleted.count(name) != 0) continue;
        std::string lrc = stemOf(name) + ".lrc";
        jobs.push_back(Job{Job::GetSong, name, folder / name, folder / name});
        if (pc.count(lrc) != 0 && phone.count(lrc) == 0) jobs.push_back(Job{Job::GetLyrics, lrc, folder / lrc, folder / name});
    }

    {
        std::lock_guard<std::mutex> lock(mutex);
        shared.state = SyncState::Copying;
        shared.total = static_cast<int>(jobs.size());
    }

    // --- 4. copy, one file at a time
    for (const Job& job : jobs) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            shared.current = job.name;
        }
        bool ok = false;
        std::string answer;
        if (job.kind == Job::GetSong || job.kind == Job::GetLyrics) {
            // Songs can be big, so give them plenty of time over Wi-Fi.
            ok = download(server, job.name, job.phoneFile, job.kind == Job::GetSong ? 300 : 30);
        }
        else {
            // Songs can be big, so give them plenty of time over Wi-Fi.
            int timeout = job.kind == Job::SendSong ? 300 : 30;
            int code = platform::httpPostFile(server + "/upload", { {"name", job.name} }, job.phoneFile, answer, timeout);
            ok = code == 200 || code == 409; // 409 = it's there already, which is fine too
        }

        std::lock_guard<std::mutex> lock(mutex);
        shared.done++;
        if (!ok) shared.failed++;
        else if (job.kind == Job::SendSong) shared.songsSent++;
        else if (job.kind == Job::SendLyrics) shared.lyricsSent++;
        else if (job.kind == Job::GetSong) shared.songsReceived++;
        else {
            shared.lyricsReceived++;
            newLyrics.push_back(job.song);
        }
    }

    std::lock_guard<std::mutex> lock(mutex);
    shared.state = SyncState::Done;
    shared.current.clear();
}
