#include "Collection.hpp"
#include "StringUtils.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <nlohmann/json.hpp>
#include <random>
#include <set>

using json = nlohmann::json;

bool Playlist::has(const std::string& song) const {
    return std::find(songs.begin(), songs.end(), song) != songs.end();
}

long long Collection::now() {
    // Always later than the last time, so two quick changes keep their order.
    static long long last = 0;
    long long time = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    last = std::max(time, last + 1);
    return last;
}

// ------------------------------------------------------------------ the file
json Collection::toJson() const {
    json out = { {"version", 1}, {"seeded", seeded}, {"playlists", json::array()}, {"deletedSongs", gone} };
    for (const auto& [id, p] : lists) {
        out["playlists"].push_back({ {"id", id}, {"name", p.name}, {"nameAt", p.nameAt}, {"songs", p.songs}, {"changed", p.changed},
                                     {"orderAt", p.orderAt}, {"deletedAt", p.deletedAt}, {"restoredAt", p.restoredAt} });
    }
    auto sounds = [](const std::map<std::string, SavedSound>& from) {
        json all = json::object();
        for (const auto& [key, s] : from) all[key] = { {"sound", soundToJson(s.sound)}, {"at", s.at}, {"deleted", s.deleted} };
        return all;
    };
    out["presets"] = sounds(presets);
    out["songSound"] = sounds(songSound);
    out["artistSound"] = sounds(artistSound);
    out["songTags"] = json::object();
    for (const auto& [song, t] : songTags) out["songTags"][song] = { {"title", t.title}, {"artist", t.artist}, {"album", t.album}, {"at", t.at} };
    return out;
}

// Throws when the file isn't what we expect; callers catch that.
Collection Collection::fromJson(const json& in) {
    Collection c;
    c.seeded = in.value("seeded", false);
    for (const json& j : in.value("playlists", json::array())) {
        Playlist p;
        p.id = j.value("id", "");
        if (p.id.empty()) continue;
        p.name = j.value("name", "");
        p.nameAt = j.value("nameAt", 0LL);
        p.songs = j.value("songs", std::vector<std::string>{});
        p.changed = j.value("changed", std::map<std::string, long long>{});
        p.orderAt = j.value("orderAt", 0LL);
        p.deletedAt = j.value("deletedAt", 0LL);
        p.restoredAt = j.value("restoredAt", 0LL);
        c.lists[p.id] = std::move(p);
    }
    c.gone = in.value("deletedSongs", std::map<std::string, long long>{});
    auto sounds = [&](const char* key, std::map<std::string, SavedSound>& to) {
        json all = in.value(key, json::object());
        for (const auto& [name, j] : all.items()) {
            to[name] = SavedSound{ soundFromJson(j.value("sound", json::object())), j.value("at", 0LL), j.value("deleted", false) };
        }
    };
    sounds("presets", c.presets);
    sounds("songSound", c.songSound);
    sounds("artistSound", c.artistSound);
    json changedTags = in.value("songTags", json::object());
    for (const auto& [song, j] : changedTags.items()) {
        c.songTags[song] = SavedTags{ j.value("title", ""), j.value("artist", ""), j.value("album", ""), j.value("at", 0LL) };
    }
    return c;
}

void Collection::open(const std::filesystem::path& where) {
    std::ifstream in(where);
    if (in) {
        try {
            *this = fromJson(json::parse(in));
        }
        catch (const std::exception&) {
            // A broken file: keep it, so nothing is lost, and start fresh.
            std::error_code error;
            std::filesystem::path broken = where;
            broken += ".broken";
            std::filesystem::rename(where, broken, error);
            *this = Collection{};
        }
    }
    file = where;
    if (lists.count(likesId) == 0) {
        Playlist likes;
        likes.id = likesId;
        likes.name = "likes";
        lists[likesId] = likes;
    }
    version++;
}

bool Collection::save() {
    if (!dirty || file.empty()) return true;
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::filesystem::path partial = file;
    partial += ".part";
    {
        std::ofstream out(partial);
        out << toJson().dump(1, ' ', false, json::error_handler_t::replace);
        if (!out) return false;
    }
    std::filesystem::rename(partial, file, error);
    if (!error) dirty = false;
    return !error;
}

bool Collection::changedSince(int& seen) const {
    bool changed = seen != version;
    seen = version;
    return changed;
}

// ------------------------------------------------------------------ playlists
Playlist* Collection::find(const std::string& id) {
    auto it = lists.find(id);
    return it == lists.end() ? nullptr : &it->second;
}

const Playlist* Collection::playlist(const std::string& id) const {
    auto it = lists.find(id);
    return it == lists.end() || it->second.deleted() ? nullptr : &it->second;
}

std::vector<const Playlist*> Collection::playlists() const {
    std::vector<const Playlist*> result;
    for (const auto& [id, p] : lists) if (!p.deleted()) result.push_back(&p);
    std::sort(result.begin(), result.end(), [](const Playlist* a, const Playlist* b) {
        if ((a->id == likesId) != (b->id == likesId)) return a->id == likesId;
        std::string x = toLower(a->name), y = toLower(b->name);
        return x != y ? x < y : a->id < b->id;
    });
    return result;
}

std::string Collection::create(const std::string& name) {
    std::random_device random;
    char id[32];
    std::snprintf(id, sizeof(id), "p%08x%08x", static_cast<unsigned>(random()), static_cast<unsigned>(random()));
    Playlist p;
    p.id = id;
    p.name = name;
    p.nameAt = p.restoredAt = p.orderAt = now();
    lists[p.id] = p;
    touch();
    return id;
}

void Collection::rename(const std::string& id, const std::string& name) {
    Playlist* p = find(id);
    if (p == nullptr || name.empty()) return;
    p->name = name;
    p->nameAt = now();
    touch();
}

void Collection::remove(const std::string& id) {
    Playlist* p = find(id);
    if (p == nullptr || id == likesId) return;
    p->deletedAt = now();
    touch();
}

void Collection::add(const std::string& id, const std::string& song) {
    Playlist* p = find(id);
    if (p == nullptr || p->has(song)) return;
    p->songs.push_back(song);
    p->changed[song] = now();
    touch();
}

void Collection::take(const std::string& id, const std::string& song) {
    Playlist* p = find(id);
    if (p == nullptr || !p->has(song)) return;
    p->songs.erase(std::find(p->songs.begin(), p->songs.end(), song));
    p->changed[song] = now();
    touch();
}

void Collection::move(const std::string& id, std::size_t from, std::size_t to) {
    Playlist* p = find(id);
    if (p == nullptr || from >= p->songs.size() || to >= p->songs.size() || from == to) return;
    std::string song = p->songs[from];
    p->songs.erase(p->songs.begin() + static_cast<std::ptrdiff_t>(from));
    p->songs.insert(p->songs.begin() + static_cast<std::ptrdiff_t>(to), song);
    p->orderAt = now();
    touch();
}

bool Collection::liked(const std::string& song) const {
    const Playlist* likes = playlist(likesId);
    return likes != nullptr && likes->has(song);
}

void Collection::setLiked(const std::string& song, bool on) {
    if (on) add(likesId, song);
    else take(likesId, song);
}

bool Collection::seedLikes(const std::vector<std::string>& songs) {
    if (seeded || songs.empty()) return false;
    Playlist* likes = find(likesId);
    for (const std::string& song : songs) {
        if (likes->changed.count(song) != 0) continue; // you already decided about this one
        likes->songs.push_back(song);
        likes->changed[song] = 1; // "very long ago", so any later like or unlike wins
    }
    seeded = true;
    touch();
    return true;
}

// ------------------------------------------------------------------ sound
void Collection::setSound(std::map<std::string, SavedSound>& where, const std::string& key, const SoundSettings& sound) {
    where[key] = SavedSound{ sound, now(), false };
    touch();
}

void Collection::dropSound(std::map<std::string, SavedSound>& where, const std::string& key) {
    auto it = where.find(key);
    if (it == where.end() || it->second.deleted) return;
    it->second.deleted = true;
    it->second.at = now();
    touch();
}

const SoundSettings* Collection::sound(const std::map<std::string, SavedSound>& where, const std::string& key) {
    auto it = where.find(key);
    return it == where.end() || it->second.deleted ? nullptr : &it->second.sound;
}

long long Collection::setTags(const std::string& song, const std::string& title, const std::string& artist, const std::string& album) {
    long long at = now();
    songTags[song] = SavedTags{ title, artist, album, at };
    touch();
    return at;
}

void Collection::noteDeleted(const std::string& song) {
    gone[song] = now();
    touch();
}

void Collection::noteExists(const std::string& song) {
    if (gone.erase(song) > 0) touch();
}

// ------------------------------------------------------------------ merging
static Playlist mergeLists(const Playlist& a, const Playlist& b) {
    Playlist out = a;
    if (b.nameAt > a.nameAt) {
        out.name = b.name;
        out.nameAt = b.nameAt;
    }
    out.deletedAt = std::max(a.deletedAt, b.deletedAt);
    out.restoredAt = std::max(a.restoredAt, b.restoredAt);
    out.orderAt = std::max(a.orderAt, b.orderAt);

    std::set<std::string> inA(a.songs.begin(), a.songs.end()), inB(b.songs.begin(), b.songs.end());
    auto when = [](const Playlist& p, const std::string& song) {
        auto it = p.changed.find(song);
        return it == p.changed.end() ? 0LL : it->second;
    };
    auto wanted = [&](const std::string& song) {
        long long atA = when(a, song), atB = when(b, song);
        if (atA == atB) return inA.count(song) != 0 || inB.count(song) != 0;
        return atA > atB ? inA.count(song) != 0 : inB.count(song) != 0;
    };
    // The order of whoever moved songs around last; the other's extra songs go at the end.
    const Playlist& first = b.orderAt > a.orderAt ? b : a;
    const Playlist& second = b.orderAt > a.orderAt ? a : b;
    out.songs.clear();
    std::set<std::string> have;
    for (const Playlist* p : { &first, &second }) {
        for (const std::string& song : p->songs) {
            if (have.count(song) == 0 && wanted(song)) {
                out.songs.push_back(song);
                have.insert(song);
            }
        }
    }
    for (const auto& [song, at] : b.changed) out.changed[song] = std::max(at, when(a, song));
    return out;
}

void Collection::merge(const Collection& other) {
    json before = toJson();
    for (const auto& [id, p] : other.lists) {
        auto it = lists.find(id);
        if (it == lists.end()) lists[id] = p;
        else it->second = mergeLists(it->second, p);
    }
    auto sounds = [](std::map<std::string, SavedSound>& mine, const std::map<std::string, SavedSound>& theirs) {
        for (const auto& [key, s] : theirs) {
            auto it = mine.find(key);
            if (it == mine.end() || s.at > it->second.at) mine[key] = s;
        }
    };
    sounds(presets, other.presets);
    sounds(songSound, other.songSound);
    sounds(artistSound, other.artistSound);
    for (const auto& [song, t] : other.songTags) if (t.at > songTags[song].at) songTags[song] = t;
    // (deletedSongs stays per device: deleting on the phone doesn't delete on the PC)
    if (toJson() != before) touch();
}

void Collection::restore(const Collection& backup) {
    for (const auto& [id, p] : backup.lists) {
        if (p.deleted()) continue;
        if (lists.count(id) == 0) lists[id] = p;
        Playlist& mine = lists[id];
        if (mine.deleted()) mine.restoredAt = now();
        for (const std::string& song : p.songs) add(id, song);
    }
    auto sounds = [this](std::map<std::string, SavedSound>& mine, const std::map<std::string, SavedSound>& theirs) {
        for (const auto& [key, s] : theirs) if (!s.deleted && sound(mine, key) == nullptr) setSound(mine, key, s.sound);
    };
    sounds(presets, backup.presets);
    sounds(songSound, backup.songSound);
    sounds(artistSound, backup.artistSound);
    for (const auto& [song, t] : backup.songTags) if (t.at > songTags[song].at) songTags[song] = t;
    if (backup.seeded) seeded = true;
    touch();
}
