#include "Session.hpp"
#include "Host.hpp"
#include "Recommend.hpp"
#include "StringUtils.hpp"
#include "Tags.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numeric>

using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

static float secondsSince(Clock::time_point when) {
    return std::chrono::duration<float>(Clock::now() - when).count();
}

// Writes to a temporary file first, so a crash never leaves half a file.
static bool writeJson(const std::filesystem::path& file, const json& data) {
    std::filesystem::path partial = file;
    partial += ".part";
    {
        std::ofstream out(partial);
        out << data.dump(1, ' ', false, json::error_handler_t::replace);
        if (!out) return false;
    }
    std::error_code error;
    std::filesystem::rename(partial, file, error);
    return !error;
}

static json lookToJson(const Look& l) {
    return { {"name", l.name}, {"accent", l.accent}, {"second", l.second}, {"tone", l.tone}, {"shade", static_cast<int>(l.shade)},
             {"backdrop", static_cast<int>(l.backdrop)}, {"glow", l.glow}, {"beat", l.beat}, {"moving", l.moving}, {"corners", l.corners},
             {"rainbow", l.rainbow}, {"fromCover", l.fromCover}, {"record", l.record} };
}

static Look lookFromJson(const json& j) {
    Look l;
    if (!j.is_object()) return l;
    l.name = j.value("name", l.name);
    l.accent = j.value("accent", l.accent) & 0xFFFFFF;
    l.second = j.value("second", l.second) & 0xFFFFFF;
    l.tone = j.value("tone", l.tone) & 0xFFFFFF;
    l.shade = static_cast<Shade>(std::clamp(j.value("shade", 0), 0, 2));
    l.backdrop = static_cast<Backdrop>(std::clamp(j.value("backdrop", 0), 0, 8));
    l.glow = std::clamp(j.value("glow", l.glow), 0.0f, 1.0f);
    l.beat = j.value("beat", l.beat);
    l.moving = j.value("moving", l.moving);
    l.corners = std::clamp(j.value("corners", l.corners), 0.0f, 2.0f);
    l.rainbow = j.value("rainbow", l.rainbow);
    l.fromCover = j.value("fromCover", l.fromCover);
    l.record = j.value("record", l.record);
    return l;
}

static json optionsToJson(const AppOptions& o) {
    json mine = json::array();
    for (const Look& l : o.myLooks) mine.push_back(lookToJson(l));
    return { {"look", lookToJson(o.look)}, {"myLooks", mine}, {"coverSize", o.coverSize},
             {"transition", static_cast<int>(o.transition)}, {"blendSeconds", o.blendSeconds}, {"skipSilence", o.skipSilence},
             {"softPause", o.softPause}, {"visualizer", static_cast<int>(o.visualizer)}, {"waveform", o.waveform}, {"grid", o.grid},
             {"sort", static_cast<int>(o.sort)}, {"sortReversed", o.sortReversed}, {"goalMinutes", o.goalMinutes}, {"sound", soundToJson(o.sound)} };
}

static void readOptions(const json& j, AppOptions& o) {
    if (!j.is_object()) return;
    o.transition = static_cast<Transition>(std::clamp(j.value("transition", static_cast<int>(o.transition)), 0, 3));
    o.blendSeconds = std::clamp(j.value("blendSeconds", o.blendSeconds), 1.0f, 15.0f);
    o.skipSilence = j.value("skipSilence", o.skipSilence);
    o.softPause = j.value("softPause", o.softPause);
    o.visualizer = static_cast<Visualizer>(std::clamp(j.value("visualizer", static_cast<int>(o.visualizer)), 0, 3));
    o.waveform = j.value("waveform", o.waveform);
    o.grid = j.value("grid", o.grid);
    o.sort = static_cast<SortMode>(std::clamp(j.value("sort", static_cast<int>(o.sort)), 0, 5));
    o.sortReversed = j.value("sortReversed", o.sortReversed);
    o.goalMinutes = std::clamp(j.value("goalMinutes", o.goalMinutes), 0, 600);
    o.coverSize = std::clamp(j.value("coverSize", o.coverSize), 0.6f, 1.8f);
    if (j.contains("look")) o.look = lookFromJson(j["look"]);
    if (j.contains("myLooks") && j["myLooks"].is_array()) {
        // (a backup adds its looks to the ones you have)
        for (const json& one : j["myLooks"]) {
            Look l = lookFromJson(one);
            auto same = std::find_if(o.myLooks.begin(), o.myLooks.end(), [&](const Look& m) { return m.name == l.name; });
            if (same == o.myLooks.end()) o.myLooks.push_back(l);
        }
    }
    if (j.contains("sound")) o.sound = soundFromJson(j["sound"]);
}

// ------------------------------------------------------------------ start and stop
void Session::open(const std::filesystem::path& folder, const AppOptions& defaults) {
    home = folder;
    options = defaults;
    std::error_code error;
    std::filesystem::create_directories(home / "sync", error);
    loadState();
    collection.open(home / "collection.json");
    readSyncedCollections();
    analysis.open(home / "analysis.json");
    scrobbler.open(home);
    lastTick = lastSave = lastLook = Clock::now();
}

void Session::loadState() {
    std::ifstream in(home / "state.json");
    json j = json::parse(in, nullptr, false);
    if (!j.is_object()) return;
    try {
        readOptions(j.value("options", json::object()), options);
        seenAwards = j.value("seenAwards", std::set<std::string>{});
        awardsStarted = j.value("awardsStarted", false);
        goalSeenDay = j.value("goalSeenDay", "");
        json q = j.value("queue", json::object());
        savedQueue.current = q.value("current", "");
        savedQueue.listName = q.value("listName", "");
        savedQueue.list = q.value("list", std::vector<std::string>{});
        savedQueue.order = q.value("order", std::vector<std::pair<std::string, bool>>{});
        savedQueue.place = q.value("place", std::size_t{0});
        savedQueue.repeat = static_cast<RepeatMode>(std::clamp(q.value("repeat", 1), 0, 2));
        savedQueue.shuffle = q.value("shuffle", false);
        savedPosition = q.value("position", 0.0f);
        savedPlaying = q.value("playing", false);
        recentNames = j.value("recent", std::vector<std::string>{});
        tagsDone = j.value("tagsDone", std::map<std::string, long long>{});
    }
    catch (const std::exception&) {
        // something strange in the file: use what was read so far
    }
}

void Session::saveState() {
    json j = { {"options", optionsToJson(options)}, {"seenAwards", seenAwards}, {"awardsStarted", awardsStarted}, {"goalSeenDay", goalSeenDay},
               {"recent", recentNames}, {"tagsDone", tagsDone},
               {"queue", { {"current", savedQueue.current}, {"listName", savedQueue.listName}, {"list", savedQueue.list}, {"order", savedQueue.order},
                           {"place", savedQueue.place}, {"repeat", static_cast<int>(savedQueue.repeat)}, {"shuffle", savedQueue.shuffle},
                           {"position", savedPosition}, {"playing", savedPlaying} }} };
    writeJson(home / "state.json", j);
    optionsDirty = false;
}

void Session::save(Player& player, Library& library) {
    if (!library.empty()) {
        savedQueue = library.save();
        recentNames = library.recentlyPlayed();
        // (a preview from "For you" isn't in the library, so there's no place to remember)
        bool own = player.file() == library.currentSong();
        savedPosition = own ? player.position() : 0.0f;
        savedPlaying = own && player.isPlaying();
    }
    saveState();
    collection.save();
    analysis.save();
    lastSave = Clock::now();
}

bool Session::resume(Player& player, Library& library, bool keepPlaying) {
    library.setRecentlyPlayed(recentNames);
    if (library.empty()) return false;
    if (savedQueue.current.empty() || !library.restore(savedQueue)) return false;
    player.setSkipSilence(options.skipSilence);
    player.setFades(options.softPause);
    if (!player.load(library.currentSong(), savedPosition)) return false;
    lastFile = player.file();
    if (keepPlaying && savedPlaying) player.resume();
    return true;
}

// ------------------------------------------------------------------ every time around the main loop
void Session::tick(Player& player, Library& library, Stats& stats) {
    float dt = std::clamp(secondsSince(lastTick), 0.0f, 2.0f);
    lastTick = Clock::now();

    // --- the songs changed (new downloads, a sync, a deleted file)
    if (seenLibrary != library.version()) {
        seenLibrary = library.version();
        std::vector<std::string> names;
        std::vector<std::filesystem::path> files;
        for (std::size_t i = 0; i < library.size(); i++) {
            files.push_back(library.song(i).file);
            names.push_back(files.back().filename().string());
            collection.noteExists(names.back());
        }
        collection.seedLikes(names);
        lyricsIndex.build(files);
    }

    // --- the next song started by itself
    bool preview = Recommender::isPreview(player.file());
    if (player.takeAdvanced()) {
        stats.songEnded();
        scrobbler.songRestarted();
        if (library.repeatMode() != RepeatMode::One) library.next();
        // (normally the same; unless the queue changed at the very last moment)
        if (library.currentSong() != player.file()) {
            std::size_t index = library.find(player.file().filename().string());
            if (index < library.size()) library.playFrom(library.upcoming(library.size()), index, library.playingFrom());
        }
        preview = false;
    }

    // --- count what you hear
    const Track* track = nullptr;
    if (!library.empty() && player.loaded() && !preview && library.currentSong() == player.file()) track = &library.song(library.currentIndex());
    float length = player.length();
    if (track != nullptr && length > 0) {
        // How long the song lasts for *you*: shorter when it plays faster,
        // blends over early or skips silence. Otherwise it would never count
        // as played to the end.
        const SongShape* shape = analysis.get(player.file());
        float heard = length;
        if (shape != nullptr && options.skipSilence) heard = static_cast<float>(shape->soundEnd - shape->soundStart);
        if (options.transition == Transition::Crossfade || options.transition == Transition::Smart) heard -= std::min(options.blendSeconds + 2.0f, heard / 3);
        stats.update(player.isPlaying(), player.file(), heard / sound(library).speed, track);
    }
    else stats.update(false, {}, 0.0f, nullptr);
    scrobbler.update(player.isPlaying(), track, length, dt * sound(library).speed);

    if (player.file() != lastFile) {
        if (!lastFile.empty() && !Recommender::isPreview(lastFile)) library.notePlayed(lastFile.filename().string());
        lastFile = player.file();
        if (sleepSong && sleepStarted) pauseForSleep(player);
        sleepStarted = false;
        lastSave = {}; // remember the new song soon
    }
    if (sleepSong) sleepStarted = true;

    // --- sound
    const SoundSettings& wanted = sound(library);
    if (!soundApplied || wanted != appliedSound) {
        player.setSound(wanted);
        appliedSound = wanted;
        soundApplied = true;
    }
    player.setFades(options.softPause);
    player.setSkipSilence(options.skipSilence);

    // --- sleep timer
    if (sleepAt.time_since_epoch().count() != 0) {
        float left = sleepSecondsLeft();
        player.setSleepGain(std::clamp(left / 20.0f, 0.0f, 1.0f)); // the last 20 seconds fade away
        if (left <= 0) pauseForSleep(player);
    }
    else player.setSleepGain(1.0f);

    // --- what comes next
    planNext(player, library);
    if (player.isFinished()) {
        stats.songEnded();
        scrobbler.songRestarted();
        songFinished(player, library);
    }

    // --- now and then
    if (secondsSince(lastLook) > 3.0f) {
        lastLook = Clock::now();
        readSyncedCollections();
        collection.save();
    }
    if (lastNumbers.time_since_epoch().count() == 0 || secondsSince(lastNumbers) > 30.0f) refreshNumbers(stats);
    if (secondsSince(lastSave) > (player.isPlaying() ? 10.0f : 60.0f) || (optionsDirty && secondsSince(lastSave) > 1.0f)) save(player, library);
    applySyncedTags(library, stats);
}

void Session::pauseForSleep(Player& player) {
    player.pause();
    cancelSleep();
}

void Session::songFinished(Player& player, Library& library) {
    if (library.empty()) return;
    bool preview = Recommender::isPreview(player.file());
    if (sleepSong) {
        // Stop here; the next song is ready for tomorrow.
        cancelSleep();
        sleepStarted = false;
        if (!preview && library.repeatMode() != RepeatMode::One) library.next();
        player.load(library.currentSong(), 0.0f);
        lastFile = player.file();
        return;
    }
    if (!preview && library.repeatMode() == RepeatMode::One) player.play(library.currentSong());
    else if (!preview && library.repeatMode() == RepeatMode::Off && library.atEnd()) {
        // End of the list: rewind and pause, so the song stays on screen.
        player.pause();
        player.seek(0.0f);
    }
    else {
        library.next();
        player.play(library.currentSong());
    }
}

// ------------------------------------------------------------------ transitions
// Works out which song follows and how. Called all the time; the player only
// does something when the answer changes (a longer queue, another setting...).
void Session::planNext(Player& player, Library& library) {
    planText.clear();
    if (options.transition == Transition::Off || library.empty() || sleepSong || !player.loaded() || player.file() != library.currentSong()) {
        player.clearNext();
        return;
    }
    std::size_t index = library.repeatMode() == RepeatMode::One ? library.currentIndex() : library.peekNext();
    if (index >= library.size()) {
        player.clearNext();
        return;
    }
    const std::filesystem::path& file = library.song(index).file;
    const SongShape* now = analysis.get(player.file());
    const SongShape* then = analysis.get(file);
    double length = player.length();
    double left = length - player.position();
    if (left > 45 && player.isPlaying()) {
        // Plenty of time. Planning later means the queue can still change freely.
        player.clearNext();
        return;
    }

    NextSong next;
    next.file = file;
    double end = length;
    if (options.transition == Transition::Gapless) {
        // Cut the tiny silence that MP3 files have at both ends (or all of it).
        double most = options.skipSilence ? 60.0 : 0.15;
        if (now != nullptr) next.startAt = std::max(now->soundEnd, length - most);
        if (options.skipSilence) next.skipQuiet = true;
        else if (then != nullptr) next.skip = std::min(then->soundStart, most);
        planText = "Gapless";
        player.setNext(next);
        return;
    }

    if (now != nullptr) end = std::min(length, now->soundEnd);
    double blend = std::min<double>(options.blendSeconds, length / 3);
    if (then != nullptr) blend = std::min(blend, then->length / 3);
    next.skipQuiet = true;
    next.blend = blend;
    next.startAt = std::max(0.0, end - blend);
    planText = "Crossfade";

    if (options.transition == Transition::Smart && now != nullptr && then != nullptr && now->bpm > 0 && then->bpm > 0) {
        // Like a DJ: play the next song at this song's tempo, with the beats on
        // top of each other. Double or half the tempo fits too.
        double tempo = 0;
        for (double times : { 1.0, 0.5, 2.0 }) {
            double ratio = now->bpm / (then->bpm * times);
            if (std::fabs(ratio - 1) < 0.08 && (tempo == 0 || std::fabs(ratio - 1) < std::fabs(tempo - 1))) tempo = ratio;
        }
        if (tempo != 0) {
            double beat = 60.0 / now->bpm;
            double beats = std::max(4.0, std::round(blend / beat / 4) * 4); // whole bars
            double start = now->lastBeat;
            start -= std::ceil((start - (end - beats * beat)) / beat) * beat; // a beat, early enough
            if (start > 0) {
                next.startAt = start;
                next.blend = beats * beat;
                next.skip = then->firstBeat;
                next.skipQuiet = false;
                next.tempo = tempo;
                next.swapBass = true;
                planText = "Beat-matched";
            }
        }
    }
    // The moment has passed already (you jumped to the very end): go as soon as it ends.
    if (player.position() > next.startAt + 0.5) {
        if (player.next().file == file) return;
        next.startAt = -1;
        next.blend = 0;
        next.tempo = 1;
        next.swapBass = false;
    }
    player.setNext(next);
}

// ------------------------------------------------------------------ sound
static std::string soundArtist(const Library& library) {
    return toLower(library.song(library.currentIndex()).artist);
}

Session::Scope Session::soundScope(const Library& library) const {
    if (library.empty()) return Scope::All;
    if (Collection::sound(collection.songSound, library.currentSong().filename().string()) != nullptr) return Scope::Song;
    if (Collection::sound(collection.artistSound, soundArtist(library)) != nullptr) return Scope::Artist;
    return Scope::All;
}

const SoundSettings& Session::sound(const Library& library) const {
    if (library.empty()) return options.sound;
    if (const SoundSettings* s = Collection::sound(collection.songSound, library.currentSong().filename().string())) return *s;
    if (const SoundSettings* s = Collection::sound(collection.artistSound, soundArtist(library))) return *s;
    return options.sound;
}

void Session::setSound(const Library& library, Scope scope, const SoundSettings& sound) {
    if (scope == Scope::All || library.empty()) {
        options.sound = sound;
        optionsChanged();
    }
    else if (scope == Scope::Song) collection.setSound(collection.songSound, library.currentSong().filename().string(), sound);
    else collection.setSound(collection.artistSound, soundArtist(library), sound);
}

void Session::dropSound(const Library& library, Scope scope) {
    if (library.empty()) return;
    if (scope == Scope::Song) collection.dropSound(collection.songSound, library.currentSong().filename().string());
    if (scope == Scope::Artist) collection.dropSound(collection.artistSound, soundArtist(library));
}

// ------------------------------------------------------------------ sleep timer
void Session::sleepIn(float minutes) {
    sleepSong = false;
    sleepAt = Clock::now() + std::chrono::milliseconds(static_cast<long long>(minutes * 60000));
}

float Session::sleepSecondsLeft() const {
    if (sleepAt.time_since_epoch().count() == 0) return 0;
    return std::max(0.0f, std::chrono::duration<float>(sleepAt - Clock::now()).count());
}

// ------------------------------------------------------------------ lists
void Session::refreshNumbers(Stats& stats) {
    summary = stats.summary();
    lastNumbers = Clock::now();
    numbersVersion++;
}

std::vector<std::size_t> Session::sorted(const Library& library, std::vector<std::size_t> songs) const {
    std::map<std::string, int> plays;
    if (options.sort == SortMode::Played) for (const StatsSummary::Entry& e : summary.allSongs) plays[e.file] = e.plays;
    struct Key { std::string a, b; long long n = 0; std::size_t index = 0; };
    std::vector<Key> keys;
    for (std::size_t i : songs) {
        const Track& t = library.song(i);
        Key k;
        k.index = i;
        switch (options.sort) {
            case SortMode::FileName: break;
            case SortMode::Title: k.a = toLower(t.title); break;
            case SortMode::Artist: k.a = toLower(t.artist); k.b = toLower(t.title); break;
            case SortMode::Album: k.a = t.album.empty() ? "\xFF" : toLower(t.album); k.b = toLower(t.title); break; // no album: last
            case SortMode::Added: k.n = -t.added; break;             // newest first
            case SortMode::Played: k.n = -plays[t.file.filename().string()]; break;
        }
        keys.push_back(std::move(k));
    }
    std::stable_sort(keys.begin(), keys.end(), [](const Key& x, const Key& y) {
        if (x.n != y.n) return x.n < y.n;
        if (x.a != y.a) return x.a < y.a;
        if (x.b != y.b) return x.b < y.b;
        return x.index < y.index;
    });
    if (options.sortReversed) std::reverse(keys.begin(), keys.end());
    for (std::size_t i = 0; i < keys.size(); i++) songs[i] = keys[i].index;
    return songs;
}

const std::vector<std::size_t>& Session::view(const Library& library) {
    bool byPlays = options.sort == SortMode::Played;
    if (viewLibrary != library.version() || viewSort != options.sort || viewReversed != options.sortReversed || (byPlays && viewNumbers != numbersVersion)) {
        std::vector<std::size_t> all(library.size());
        std::iota(all.begin(), all.end(), 0);
        viewSongs = sorted(library, std::move(all));
        viewLibrary = library.version();
        viewSort = options.sort;
        viewReversed = options.sortReversed;
        viewNumbers = numbersVersion;
    }
    return viewSongs;
}

const char* Session::autoListName(AutoList which) {
    switch (which) {
        case AutoList::MostPlayed: return "Most played";
        case AutoList::RecentlyAdded: return "Recently added";
        case AutoList::Forgotten: return "Forgotten songs";
        default: return "Never played";
    }
}

std::vector<std::size_t> Session::autoList(const Library& library, AutoList which) const {
    std::map<std::string, const StatsSummary::Entry*> known;
    for (const StatsSummary::Entry& e : summary.allSongs) known[e.file] = &e;
    long long today = static_cast<long long>(std::time(nullptr));
    std::vector<std::pair<double, std::size_t>> scored; // lowest first
    for (std::size_t i = 0; i < library.size(); i++) {
        const Track& t = library.song(i);
        auto it = known.find(t.file.filename().string());
        const StatsSummary::Entry* e = it == known.end() ? nullptr : it->second;
        int plays = e == nullptr ? 0 : e->plays;
        switch (which) {
            case AutoList::MostPlayed: if (plays > 0) scored.emplace_back(-plays - e->seconds * 1e-7, i); break;
            case AutoList::RecentlyAdded: scored.emplace_back(-static_cast<double>(t.added), i); break;
            case AutoList::Forgotten: // played at least twice, but not in the last month
                if (plays >= 2 && today - e->lastPlayed > 30LL * 86400) scored.emplace_back(-plays, i);
                break;
            case AutoList::NeverPlayed: if (plays == 0) scored.emplace_back(0, i); break;
        }
    }
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::size_t most = which == AutoList::NeverPlayed ? scored.size() : 50;
    std::vector<std::size_t> result;
    for (std::size_t i = 0; i < scored.size() && i < most; i++) result.push_back(scored[i].second);
    return result;
}

std::vector<std::size_t> Session::songsOf(const Library& library, const Playlist& playlist) const {
    std::map<std::string, std::size_t> numbers;
    for (std::size_t i = 0; i < library.size(); i++) numbers[library.song(i).file.filename().string()] = i;
    std::vector<std::size_t> result;
    // (songs that aren't on this device are left out)
    for (const std::string& name : playlist.songs) {
        auto it = numbers.find(name);
        if (it != numbers.end()) result.push_back(it->second);
    }
    return result;
}

// ------------------------------------------------------------------ changing songs
bool Session::deleteSong(Player& player, Library& library, std::size_t index) {
    if (index >= library.size()) return false;
    std::filesystem::path file = library.song(index).file;
    if (!host::moveToTrash(file)) return false;
    std::filesystem::path lyrics = file;
    lyrics.replace_extension(".lrc");
    std::error_code error;
    if (std::filesystem::exists(lyrics, error)) host::moveToTrash(lyrics);
    collection.noteDeleted(file.filename().string());

    bool wasOn = player.file() == file;
    bool wasPlaying = player.isPlaying();
    player.clearNext();
    if (wasOn) library.next();
    library.rescan();
    if (wasOn) {
        if (library.empty()) player.stop();
        else if (wasPlaying) player.play(library.currentSong());
        else player.load(library.currentSong(), 0.0f);
    }
    return true;
}

// What the library shows for a song whose tags are these (see readTrack).
static std::string shownTitle(const std::string& title, const std::string& song) {
    return title.empty() ? std::filesystem::path(song).stem().string() : title;
}
static std::string shownArtist(const std::string& artist) { return artist.empty() ? "Unknown" : artist; }

void Session::songEdited(Library& library, Stats& stats, const std::string& song, const std::string& title, const std::string& artist, const std::string& album) {
    tagsDone[song] = collection.setTags(song, title, artist, album);
    stats.renamed(song, shownTitle(title, song), shownArtist(artist));
    optionsChanged(); // (so tagsDone is saved soon)
    library.rescan();
}

// Titles, artists and albums that were changed on another device: put them in
// the files here too. Each change is done once, so a file you change later with
// another program stays that way. One song at a time, so the screen never freezes.
void Session::applySyncedTags(Library& library, Stats& stats) {
    bool changed = collection.changedSince(tagsCollection);
    if (changed || tagsLibrary != library.version()) {
        tagsLibrary = library.version();
        tagsToDo.clear();
        for (const auto& [song, t] : collection.tags()) {
            auto done = tagsDone.find(song);
            if (done == tagsDone.end() || t.at > done->second) tagsToDo.push_back(song);
        }
    }
    while (!tagsToDo.empty()) {
        std::string song = tagsToDo.back();
        tagsToDo.pop_back();
        std::size_t index = library.find(song);
        if (index >= library.size()) continue; // not on this device (yet)
        const SavedTags& t = collection.tags().at(song);
        const Track& track = library.song(index);
        std::string title = shownTitle(t.title, song), artist = shownArtist(t.artist);
        bool same = track.title == title && track.artist == artist && track.album == t.album;
        if (!same && !writeTags(track.file, TagEdit{ t.title, t.artist, t.album, {} }).empty()) continue; // tried again next time
        tagsDone[song] = t.at;
        stats.renamed(song, title, artist);
        optionsChanged();
        if (!same) {
            tagsWritten++;
            break;
        }
    }
    if (tagsToDo.empty() && tagsWritten > 0) {
        news = tagsWritten == 1 ? "Updated the name of 1 song" : "Updated the names of " + std::to_string(tagsWritten) + " songs";
        tagsWritten = 0;
        library.rescan();
        refreshNumbers(stats);
    }
}

// Playlists and presets that came in with a sync are saved in the "sync"
// folder, one file per device. Merge the ones that changed.
void Session::readSyncedCollections() {
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(home / "sync", error)) {
        if (entry.path().extension() != ".json" || entry.path().filename().string()[0] == '.') continue;
        std::error_code ignored;
        auto time = entry.last_write_time(ignored);
        std::string name = entry.path().filename().string();
        auto seen = synced.find(name);
        if (seen != synced.end() && seen->second == time) continue;
        synced[name] = time;
        std::ifstream in(entry.path());
        try {
            collection.merge(Collection::fromJson(json::parse(in)));
        }
        catch (const std::exception&) {
            // half a file or something strange: skip it
        }
    }
}

// ------------------------------------------------------------------ backup
std::filesystem::path Session::makeBackup(Stats& stats) {
    stats.save();
    json all = { {"crimmusicBackup", 1}, {"collection", collection.toJson()}, {"options", optionsToJson(options)},
                 {"seenAwards", seenAwards}, {"stats", json::array()} };
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(stats.folder(), error)) {
        if (entry.path().extension() != ".json" || entry.path().filename().string()[0] == '.') continue;
        std::ifstream in(entry.path());
        json one = json::parse(in, nullptr, false);
        if (one.is_object()) all["stats"].push_back(std::move(one));
    }
    std::filesystem::path file = std::filesystem::temp_directory_path(error) / ("crimmusic backup " + statsDay(0) + ".json");
    return writeJson(file, all) ? file : std::filesystem::path();
}

std::string Session::restoreBackup(const std::filesystem::path& file, Stats& stats) {
    std::ifstream in(file);
    json all = json::parse(in, nullptr, false);
    if (!all.is_object() || !all.contains("crimmusicBackup")) return "That isn't a crimmusic backup";
    try {
        Collection saved = Collection::fromJson(all.value("collection", json::object()));
        collection.restore(saved);
        AppOptions restored = options;
        readOptions(all.value("options", json::object()), restored);
        options = restored;
        for (const std::string& award : all.value("seenAwards", std::vector<std::string>{})) seenAwards.insert(award);
        int number = 0;
        for (const json& one : all.value("stats", json::array())) {
            // loadStats reads files, so go through a temporary one
            std::filesystem::path temporary = home / (".restore-" + std::to_string(number++) + ".json");
            StatsData data;
            if (writeJson(temporary, one) && loadStats(temporary, data)) stats.restore(data);
            std::error_code error;
            std::filesystem::remove(temporary, error);
        }
    }
    catch (const std::exception&) {
        return "Part of the backup couldn't be read";
    }
    refreshNumbers(stats);
    optionsChanged();
    collection.save();
    return "Backup restored";
}
