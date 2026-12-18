#include "Scrobbler.hpp"
#include "Host.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

void Scrobbler::open(const std::filesystem::path& where) {
    folder = where;
    // (another server that speaks the same language, for testing)
    if (const char* other = std::getenv("CRIMMUSIC_LISTENBRAINZ")) server = other;
    std::ifstream saved(folder / "listenbrainz-token");
    std::getline(saved, token);
    std::ifstream waiting(folder / "scrobbles.json");
    json all = json::parse(waiting, nullptr, false);
    if (all.is_array()) {
        for (const json& j : all) {
            if (!j.is_object()) continue;
            pending.push_back(Listen{ j.value("at", 0LL), j.value("title", ""), j.value("artist", ""), j.value("album", "") });
        }
    }
    needCheck = !token.empty();
    state.checking = needCheck;
    thread = std::thread(&Scrobbler::worker, this);
}

Scrobbler::~Scrobbler() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
    }
    wake.notify_all();
    if (thread.joinable()) thread.join();
}

void Scrobbler::setToken(const std::string& text) {
    std::string clean;
    for (char c : text) if (std::isalnum(static_cast<unsigned char>(c)) || c == '-') clean += c;
    std::lock_guard<std::mutex> lock(mutex);
    token = clean;
    std::filesystem::path path = folder / "listenbrainz-token";
    std::error_code error;
    if (token.empty()) std::filesystem::remove(path, error);
    else {
        { std::ofstream create(path); }
        // only you may read it
        std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, error);
        std::ofstream(path) << token << "\n";
    }
    state = ScrobbleStatus{};
    state.waiting = static_cast<int>(pending.size());
    state.checking = needCheck = !token.empty();
    wake.notify_all();
}

bool Scrobbler::hasToken() {
    std::lock_guard<std::mutex> lock(mutex);
    return !token.empty();
}

ScrobbleStatus Scrobbler::status() {
    std::lock_guard<std::mutex> lock(mutex);
    ScrobbleStatus copy = state;
    copy.waiting = static_cast<int>(pending.size());
    return copy;
}

void Scrobbler::update(bool playing, const Track* track, double length, double dt) {
    if (track == nullptr) {
        file.clear();
        return;
    }
    if (track->file != file) {
        file = track->file;
        listened = 0;
        counted = announced = false;
        startedAt = static_cast<long long>(std::time(nullptr));
    }
    if (!playing) return;
    listened += dt;
    if (track->artist.empty() || track->artist == "Unknown") return; // the server needs an artist
    Listen listen{ startedAt, track->title, track->artist, track->album };
    if (!announced && listened > 3) {
        announced = true;
        std::lock_guard<std::mutex> lock(mutex);
        if (token.empty()) return;
        nowPlaying.assign(1, listen);
        wake.notify_all();
    }
    if (!counted && length >= 30 && listened >= std::min(length / 2, 240.0)) {
        counted = true;
        std::lock_guard<std::mutex> lock(mutex);
        if (token.empty()) return;
        pending.push_back(listen);
        savePending();
        wake.notify_all();
    }
}

void Scrobbler::savePending() {
    json all = json::array();
    for (const Listen& l : pending) all.push_back({ {"at", l.at}, {"title", l.title}, {"artist", l.artist}, {"album", l.album} });
    std::filesystem::path partial = folder / "scrobbles.json.part";
    {
        std::ofstream out(partial);
        out << all.dump(-1, ' ', false, json::error_handler_t::replace);
        if (!out) return;
    }
    std::error_code error;
    std::filesystem::rename(partial, folder / "scrobbles.json", error);
}

// ------------------------------------------------------------------ on the background thread
bool Scrobbler::check(const std::string& with) {
    std::string answer;
    int code = host::request("GET", server + "/1/validate-token", { "Authorization: Token " + with }, "", answer);
    json j = json::parse(answer, nullptr, false);
    std::lock_guard<std::mutex> lock(mutex);
    if (token != with) return false; // changed meanwhile
    state.checking = false;
    if (code == 0 || code >= 500) {
        state.message = "Can't reach ListenBrainz, trying again later";
        return false;
    }
    state.connected = code == 200 && j.is_object() && j.value("valid", false);
    state.user = state.connected ? j.value("user_name", "") : "";
    state.message = state.connected ? "" : "ListenBrainz doesn't know this token";
    needCheck = false;
    return state.connected;
}

int Scrobbler::submit(const std::string& with, const std::string& type, const std::deque<Listen>& listens) {
    json payload = json::array();
    for (const Listen& l : listens) {
        json about = { {"artist_name", l.artist}, {"track_name", l.title}, {"additional_info", { {"media_player", "crimmusic"}, {"submission_client", "crimmusic"} }} };
        if (!l.album.empty()) about["release_name"] = l.album;
        json one = { {"track_metadata", about} };
        if (type != "playing_now") one["listened_at"] = l.at;
        payload.push_back(one);
    }
    std::string answer;
    return host::request("POST", server + "/1/submit-listens", { "Authorization: Token " + with, "Content-Type: application/json" },
                         json{ {"listen_type", type}, {"payload", payload} }.dump(-1, ' ', false, json::error_handler_t::replace), answer);
}

void Scrobbler::worker() {
    auto tryAgainAt = std::chrono::steady_clock::now();
    while (true) {
        std::string with;
        std::deque<Listen> batch, playing;
        bool checkNow = false;
        {
            std::unique_lock<std::mutex> lock(mutex);
            auto waiting = [this] { return !token.empty() && (needCheck || (state.connected && (!pending.empty() || !nowPlaying.empty()))); };
            if (!waiting()) wake.wait(lock, [&] { return stopping || waiting(); });
            // After a failure: wait a minute (but stop right away when the app closes).
            std::string before = token;
            wake.wait_until(lock, tryAgainAt, [&] { return stopping || token != before; });
            if (stopping) return;
            if (token != before) tryAgainAt = std::chrono::steady_clock::now(); // a new token: try at once
            if (token.empty()) continue;
            with = token;
            checkNow = needCheck;
            playing.swap(nowPlaying);
            for (std::size_t i = 0; i < pending.size() && i < 50; i++) batch.push_back(pending[i]);
        }
        auto later = [&] { tryAgainAt = std::chrono::steady_clock::now() + std::chrono::seconds(60); };
        if (checkNow) {
            if (!check(with)) {
                std::lock_guard<std::mutex> lock(mutex);
                if (needCheck && token == with) later();
                continue;
            }
        }
        if (!playing.empty()) submit(with, "playing_now", playing); // not important if this one fails
        if (batch.empty()) continue;
        int code = submit(with, batch.size() == 1 ? "single" : "import", batch);
        std::lock_guard<std::mutex> lock(mutex);
        if (token != with) continue;
        if (code == 200 || code == 400) {
            // (400 = something in it isn't accepted; sending it again won't help)
            pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(batch.size()));
            savePending();
            if (code == 200) state.sent += static_cast<int>(batch.size());
            state.message = code == 200 ? "" : "ListenBrainz refused a song";
        }
        else if (code == 401) {
            state.connected = false;
            state.message = "ListenBrainz doesn't know this token";
        }
        else {
            state.message = "Can't reach ListenBrainz, trying again later";
            later();
        }
    }
}
