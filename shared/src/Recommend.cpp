#include "Recommend.hpp"
#include <algorithm>
#include <exception>
#include <map>
#include <nlohmann/json.hpp>
#include <taglib/fileref.h>
#include <taglib/tag.h>

// ------------------------------------------------------------------ text helpers
// Lower case letters and digits only, so "AC/DC" and "ac dc" look the same.
// (Bytes of non-English letters like é or 日 are kept as they are.)
static std::string simple(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (c >= 'A' && c <= 'Z') out += static_cast<char>(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 128) out += static_cast<char>(c);
    }
    return out;
}

static std::string lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

// Cuts text at the first of the markers (searched without caring about case).
static std::string cutAt(const std::string& text, std::initializer_list<const char*> markers) {
    std::string low = lower(text);
    std::size_t end = text.size();
    for (const char* marker : markers) {
        std::size_t at = low.find(marker);
        if (at != std::string::npos && at > 0) end = std::min(end, at);
    }
    return text.substr(0, end);
}

// "Song (Remastered 2011) - Live" -> "Song"
static std::string mainTitle(const std::string& title) {
    return cutAt(title, { " (", " [", " - ", " feat", " ft." });
}

// "Artist A, Artist B feat. C" -> "Artist A"
static std::string mainArtist(const std::string& artist) {
    return cutAt(artist, { ", ", " & ", " feat", " ft.", " x ", " / ", ";", " and " });
}

std::string Recommendation::fileName() const {
    std::string name = artist + " - " + title;
    for (char& c : name) {
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' ||
            static_cast<unsigned char>(c) < 32) c = '_';
    }
    while (!name.empty() && (name.front() == '.' || name.front() == ' ')) name.erase(name.begin());
    if (name.size() > 150) name.resize(150);
    return name.empty() ? "song" : name;
}

std::string Recommendation::searchQuery() const {
    std::string query;
    for (char c : artist + " - " + title) {
        if (c != '*') query += c;
    }
    return query;
}

std::string Recommendation::key() const {
    return simple(mainArtist(artist)) + "|" + simple(mainTitle(title));
}

// ------------------------------------------------------------------ Recommender
Recommender::Recommender(HttpGet get) : httpGet(std::move(get)) {
    // Previews left over from last time (the app crashed or was killed).
    std::error_code error;
    std::filesystem::remove_all(previewFolder(), error);
}

Recommender::~Recommender() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        stop = true;
    }
    if (loadThread.joinable()) loadThread.join();
    for (std::thread& thread : downloadThreads) {
        if (thread.joinable()) thread.join();
    }
    std::error_code error;
    std::filesystem::remove_all(previewFolder(), error);
}

bool Recommender::stopping() {
    std::lock_guard<std::mutex> lock(mutex);
    return stop;
}

RecommendSnapshot Recommender::snapshot() {
    std::lock_guard<std::mutex> lock(mutex);
    RecommendSnapshot snap = shared;
    for (Recommendation& song : snap.songs) {
        auto it = previews.find(song.key());
        if (it == previews.end()) continue;
        song.preview = it->second.state;
        song.previewFile = it->second.file;
        song.previewError = it->second.error;
    }
    return snap;
}

std::string Recommender::takeFinished() {
    std::lock_guard<std::mutex> lock(mutex);
    if (finished.empty()) return "";
    std::string title = finished.front();
    finished.erase(finished.begin());
    return title;
}

void Recommender::refresh(const StatsSummary& stats, const std::vector<Track>& library) {
    const std::size_t maxSeeds = 6;

    // Favourite artists: first the ones you listen to most...
    std::vector<std::string> seeds;
    std::vector<std::string> seen;
    auto addSeed = [&](const std::string& artist) {
        std::string name = mainArtist(artist);
        std::string id = simple(name);
        if (id.empty() || id == "unknown" || id == "unknownartist" || id == "variousartists") return;
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) return;
        seen.push_back(id);
        seeds.push_back(name);
    };
    for (const StatsSummary::Entry& entry : stats.topArtists) {
        if (seeds.size() >= maxSeeds) break;
        addSeed(entry.name);
    }

    // ...then the ones you have the most songs of.
    std::map<std::string, std::pair<std::string, int>> counts; // simple name -> (name, songs)
    for (const Track& track : library) {
        std::string name = mainArtist(track.artist);
        auto& entry = counts[simple(name)];
        if (entry.first.empty()) entry.first = name;
        entry.second++;
    }
    std::vector<std::pair<std::string, int>> byCount;
    for (const auto& item : counts) byCount.push_back(item.second);
    std::stable_sort(byCount.begin(), byCount.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    for (const auto& item : byCount) {
        if (seeds.size() >= maxSeeds) break;
        addSeed(item.first);
    }

    // What you already have, as one long simple string per song, so a
    // recommendation can be checked with two "contains" tests.
    std::vector<std::string> owned;
    owned.reserve(library.size());
    for (const Track& track : library) {
        owned.push_back(simple(track.title) + "~" + simple(track.artist) + "~" + simple(track.file.stem().string()));
    }

    std::lock_guard<std::mutex> lock(mutex);
    if (shared.state == RecommendState::Loading) return;
    if (seeds.empty()) {
        shared.state = RecommendState::Error;
        shared.error = "Add or play some music first";
        return;
    }
    shared.state = RecommendState::Loading;
    shared.error.clear();
    shared.seeds = seeds;
    if (loadThread.joinable()) loadThread.join();
    loadThread = std::thread(&Recommender::loadWorker, this, seeds, std::move(owned));
}

void Recommender::loadWorker(std::vector<std::string> seeds, std::vector<std::string> owned) {
    struct Found {
        Recommendation song;
        std::size_t seed = 0;     // which favourite it was found through first
        std::size_t position = 0; // its place in that favourite's radio
    };
    std::map<std::string, Found> found;
    int answered = 0;

    for (std::size_t i = 0; i < seeds.size(); i++) {
        if (stopping()) return;
        const std::string& seed = seeds[i];

        // 1. Find the artist on Deezer.
        std::string body;
        int status = httpGet("https://api.deezer.com/search/artist", { {"q", seed}, {"limit", "1"} }, body);
        if (status != 200) continue;
        answered++;
        long long artistId = 0;
        try {
            nlohmann::json json = nlohmann::json::parse(body);
            if (!json.contains("data") || !json["data"].is_array() || json["data"].empty()) continue;
            const nlohmann::json& artist = json["data"][0];
            std::string name = artist.value("name", "");
            // Make sure it's really the same artist and not just the closest match.
            std::string a = simple(name), b = simple(seed);
            if (a.empty() || (a.find(b) == std::string::npos && b.find(a) == std::string::npos)) continue;
            artistId = artist.value("id", 0LL);
        }
        catch (const std::exception&) {
            continue;
        }
        if (artistId == 0 || stopping()) continue;

        // 2. Its radio: songs by it and by similar artists.
        body.clear();
        status = httpGet("https://api.deezer.com/artist/" + std::to_string(artistId) + "/radio", {}, body);
        if (status != 200) continue;
        try {
            nlohmann::json json = nlohmann::json::parse(body);
            if (!json.contains("data") || !json["data"].is_array()) continue;
            std::size_t position = 0;
            for (const nlohmann::json& entry : json["data"]) {
                Recommendation song;
                song.title = entry.value("title_short", entry.value("title", ""));
                if (entry.contains("artist") && entry["artist"].is_object()) song.artist = entry["artist"].value("name", "");
                if (entry.contains("album") && entry["album"].is_object()) song.album = entry["album"].value("title", "");
                if (entry.contains("duration") && entry["duration"].is_number()) song.duration = entry["duration"].get<float>();
                if (song.title.empty() || song.artist.empty()) continue;

                // 3. Skip it if it's already in the library.
                std::string title = simple(mainTitle(song.title));
                std::string artist = simple(mainArtist(song.artist));
                if (title.empty()) continue;
                bool have = std::any_of(owned.begin(), owned.end(), [&](const std::string& o) {
                    return o.find(title) != std::string::npos && o.find(artist) != std::string::npos;
                });
                if (have) continue;

                Found& f = found[song.key()];
                if (f.song.title.empty()) {
                    f.song = song;
                    f.song.because = seed;
                    f.seed = i;
                    f.position = position++;
                }
                f.song.score++; // found through one more of your favourites
            }
        }
        catch (const std::exception&) {
            continue;
        }
    }

    // Best first: songs found through the most favourites. Ties take turns
    // between your favourites (1st of each radio, then 2nd of each, ...), so
    // one artist doesn't fill the whole list.
    std::vector<Found> list;
    for (auto& item : found) list.push_back(std::move(item.second));
    std::stable_sort(list.begin(), list.end(), [](const Found& a, const Found& b) {
        if (a.song.score != b.song.score) return a.song.score > b.song.score;
        if (a.position != b.position) return a.position < b.position;
        return a.seed < b.seed;
    });

    // At most 3 songs per artist, 40 in total, so the list stays varied.
    std::vector<Recommendation> songs;
    std::map<std::string, int> perArtist;
    for (Found& f : list) {
        if (songs.size() >= 40) break;
        int& n = perArtist[simple(mainArtist(f.song.artist))];
        if (n >= 3) continue;
        n++;
        songs.push_back(std::move(f.song));
    }

    std::lock_guard<std::mutex> lock(mutex);
    // Keep showing downloads that are busy or done for songs that are still on the list.
    for (Recommendation& song : songs) {
        for (const Recommendation& old : shared.songs) {
            if (old.key() == song.key() && old.download != Recommendation::Download::None) {
                song.download = old.download;
                song.error = old.error;
            }
        }
    }
    if (answered == 0) {
        shared.state = RecommendState::Error;
        shared.error = "Can't reach Deezer. Are you online?";
        return;
    }
    shared.songs = std::move(songs);
    shared.state = RecommendState::Ready;
}

// ------------------------------------------------------------------ download
void Recommender::download(std::size_t index, Fetch fetch, const std::filesystem::path& musicFolder) {
    Recommendation song;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (stop || index >= shared.songs.size()) return;
        Recommendation& wanted = shared.songs[index];
        if (wanted.download == Recommendation::Download::Busy || wanted.download == Recommendation::Download::Done) return;
        wanted.download = Recommendation::Download::Busy;
        wanted.error.clear();
        song = wanted;
    }
    downloadThreads.emplace_back(&Recommender::downloadWorker, this, song, std::move(fetch), musicFolder);
}

void Recommender::downloadWorker(Recommendation song, Fetch fetch, std::filesystem::path folder) {
    // Already previewed? Then copy that file instead of downloading it again.
    // (cleanPreviews() leaves it alone while this download is Busy.)
    std::filesystem::path previewed;
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto it = previews.find(song.key());
        if (it != previews.end() && it->second.state == Recommendation::Preview::Ready) previewed = it->second.file;
    }

    std::string error;
    std::filesystem::path saved;
    bool ok;
    if (!previewed.empty()) {
        saved = folder / (song.fileName() + ".mp3");
        std::error_code fsError;
        ok = std::filesystem::exists(saved, fsError) || std::filesystem::copy_file(previewed, saved, fsError);
        if (!ok) error = "Couldn't copy the preview";
    }
    else {
        ok = fetch(song, folder, saved, error);
    }
    if (ok) writeTags(saved, song);

    std::lock_guard<std::mutex> lock(mutex);
    for (Recommendation& s : shared.songs) {
        if (s.key() == song.key()) {
            s.download = ok ? Recommendation::Download::Done : Recommendation::Download::Failed;
            s.error = ok ? "" : error;
        }
    }
    if (ok) finished.push_back(song.title);
}

// ------------------------------------------------------------------ previews
std::filesystem::path Recommender::previewFolder() {
    std::error_code error;
    std::filesystem::path temp = std::filesystem::temp_directory_path(error);
    if (error) temp = ".";
    return temp / "crimmusic-previews";
}

bool Recommender::isPreview(const std::filesystem::path& file) {
    return !file.empty() && file.parent_path() == previewFolder();
}

void Recommender::preview(std::size_t index, Fetch fetch) {
    Recommendation song;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (stop || index >= shared.songs.size()) return;
        song = shared.songs[index];
        PreviewFile& p = previews[song.key()];
        wantedPreview = song.key();
        if (p.state == Recommendation::Preview::Loading) return; // it'll play when it's ready
        if (p.state == Recommendation::Preview::Ready) {         // still there: play it again
            toPlay = p.file;
            wantedPreview.clear();
            return;
        }
        p = PreviewFile{ Recommendation::Preview::Loading, {}, "" };
    }
    downloadThreads.emplace_back(&Recommender::previewWorker, this, song, std::move(fetch));
}

void Recommender::previewWorker(Recommendation song, Fetch fetch) {
    std::filesystem::path folder = previewFolder();
    std::error_code fsError;
    std::filesystem::create_directories(folder, fsError);

    std::string error;
    std::filesystem::path saved;
    bool ok = fetch(song, folder, saved, error);
    if (ok) writeTags(saved, song);

    std::lock_guard<std::mutex> lock(mutex);
    PreviewFile& p = previews[song.key()];
    if (ok) {
        p = PreviewFile{ Recommendation::Preview::Ready, saved, "" };
        if (wantedPreview == song.key()) toPlay = saved;
    }
    else {
        p = PreviewFile{ Recommendation::Preview::Failed, {}, error };
    }
    if (wantedPreview == song.key()) wantedPreview.clear();
}

std::filesystem::path Recommender::takePreviewToPlay() {
    std::lock_guard<std::mutex> lock(mutex);
    std::filesystem::path file = toPlay;
    toPlay.clear();
    return file;
}

void Recommender::cleanPreviews(const std::filesystem::path& playing) {
    std::lock_guard<std::mutex> lock(mutex);
    for (auto it = previews.begin(); it != previews.end();) {
        const PreviewFile& p = it->second;
        bool copying = std::any_of(shared.songs.begin(), shared.songs.end(), [&](const Recommendation& s) {
            return s.download == Recommendation::Download::Busy && s.key() == it->first;
        });
        bool keep = p.state != Recommendation::Preview::Ready || p.file == playing || p.file == toPlay || copying;
        if (keep) {
            ++it;
            continue;
        }
        std::error_code error;
        std::filesystem::remove(p.file, error);
        it = previews.erase(it);
    }
}

bool Recommender::writeTags(const std::filesystem::path& file, const Recommendation& song) {
    TagLib::FileRef ref(file.c_str());
    if (ref.isNull() || ref.tag() == nullptr) return false;
    ref.tag()->setTitle(TagLib::String(song.title, TagLib::String::UTF8));
    ref.tag()->setArtist(TagLib::String(song.artist, TagLib::String::UTF8));
    if (!song.album.empty()) ref.tag()->setAlbum(TagLib::String(song.album, TagLib::String::UTF8));
    return ref.save();
}
