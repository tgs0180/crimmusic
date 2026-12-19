#include "Library.hpp"
#include "Artists.hpp"
#include <algorithm>
#include <cstddef>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <sys/stat.h>
#include "StringUtils.hpp"
#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/tpropertymap.h>

static Track readTrack(const std::filesystem::path& file) {
    Track track;
    track.file = file;

    TagLib::FileRef ref(file.c_str());
    if (!ref.isNull() && ref.tag()) {
        track.title = ref.tag()->title().toCString(true);
        track.artist = ref.tag()->artist().toCString(true);
        track.album = ref.tag()->album().toCString(true);
        TagLib::PropertyMap properties = ref.properties();
        if (properties.contains("PURL")) track.url = properties["PURL"].front().toCString(true);
    }
    if (track.title.empty()) track.title = file.stem().string();
    if (track.artist.empty()) track.artist = "Unknown";
    track.artists = artistsOf(track.artist, track.title);
    struct stat info{};
    if (stat(file.c_str(), &info) == 0) track.added = static_cast<long long>(info.st_mtime);
    return track;
}

static std::string nameOf(const Track& track) { return track.file.filename().string(); }

// ------------------------------------------------------------------ the songs
bool Library::scan(const std::filesystem::path& root) {
    std::error_code error;
    if (!std::filesystem::is_directory(root, error)) return false;

    std::vector<Track> found;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, error)) {
        std::error_code ignored;
        if (!entry.is_regular_file(ignored)) continue;
        if (entry.path().filename().string()[0] == '.') continue; // half-finished downloads
        if (toLower(entry.path().extension().string()) != ".mp3") continue;
        found.push_back(readTrack(entry.path()));
    }
    std::sort(found.begin(), found.end(), [](const Track& a, const Track& b) { return a.file < b.file; });

    // The queue uses song numbers, and those may be different now.
    bool sameFolder = folder == root;
    std::map<std::filesystem::path, std::size_t> numbers;
    for (std::size_t i = 0; i < found.size(); i++) numbers[found[i].file] = i;
    std::set<std::filesystem::path> before;
    for (const Track& t : songs) before.insert(t.file);

    std::vector<std::size_t> newList;
    std::vector<QueueItem> newOrder;
    std::size_t newPlace = 0;
    if (sameFolder) {
        for (std::size_t i : list) {
            auto it = numbers.find(songs[i].file);
            if (it != numbers.end()) newList.push_back(it->second);
        }
        for (std::size_t i = 0; i < order.size(); i++) {
            if (i == place) newPlace = newOrder.size();
            auto it = numbers.find(songs[order[i].song].file);
            if (it != numbers.end()) newOrder.push_back(QueueItem{it->second, order[i].manual});
        }
        // New songs join when the whole library is playing.
        if (listName.empty() && !newOrder.empty()) {
            for (std::size_t i = 0; i < found.size(); i++) {
                if (before.count(found[i].file) != 0) continue;
                newList.push_back(i);
                std::size_t at = newOrder.size();
                if (shuffle && newPlace + 1 < newOrder.size()) at = newPlace + 1 + rng() % (newOrder.size() - newPlace);
                newOrder.insert(newOrder.begin() + static_cast<std::ptrdiff_t>(at), QueueItem{i, false});
            }
        }
    }
    songs = std::move(found);
    folder = root;
    list = std::move(newList);
    order = std::move(newOrder);
    place = order.empty() ? 0 : std::min(newPlace, order.size() - 1);
    changes++;
    if (order.empty() && !songs.empty()) setCurrent(0);
    return !songs.empty();
}

bool Library::rescan() { return !folder.empty() && scan(folder); }
std::size_t Library::size() const { return songs.size(); }
const Track& Library::song(std::size_t index) const { return songs[index]; }
bool Library::empty() const { return songs.empty(); }

std::size_t Library::find(const std::string& fileName) const {
    for (std::size_t i = 0; i < songs.size(); i++) if (nameOf(songs[i]) == fileName) return i;
    return songs.size();
}

// ------------------------------------------------------------------ playing
std::size_t Library::currentIndex() const { return order.empty() ? 0 : order[place].song; }

const std::filesystem::path& Library::currentSong() const {
    static const std::filesystem::path none;
    return songs.empty() ? none : songs[currentIndex()].file;
}

void Library::setCurrent(std::size_t index) {
    std::vector<std::size_t> all(songs.size());
    std::iota(all.begin(), all.end(), 0);
    playFrom(all, index, "");
}

void Library::playFrom(const std::vector<std::size_t>& from, std::size_t index, const std::string& name) {
    if (index >= songs.size()) return;
    list = from;
    listName = name;
    if (std::find(list.begin(), list.end(), index) == list.end()) list.insert(list.begin(), index);
    // Songs you added to the queue by hand stay next in line.
    std::vector<QueueItem> manual;
    for (std::size_t i = place + 1; i < order.size(); i++) if (order[i].manual) manual.push_back(order[i]);
    order.assign(1, QueueItem{index, false});
    place = 0;
    order.insert(order.end(), manual.begin(), manual.end());
    buildOrder();
}

// Makes the rest of the queue again. Keeps the current song and what was added by hand.
void Library::buildOrder() {
    if (order.empty()) return;
    QueueItem now = order[place];
    std::vector<QueueItem> manual;
    for (std::size_t i = place + 1; i < order.size(); i++) if (order[i].manual) manual.push_back(order[i]);

    std::vector<QueueItem> fresh;
    if (shuffle) {
        std::vector<std::size_t> rest;
        for (std::size_t i : list) if (i != now.song) rest.push_back(i);
        fresh.push_back(now);
        place = 0;
        for (std::size_t i : smartShuffle(std::move(rest), now.song)) fresh.push_back(QueueItem{i, false});
    }
    else {
        auto here = std::find(list.begin(), list.end(), now.song);
        place = here == list.end() ? 0 : static_cast<std::size_t>(here - list.begin());
        for (std::size_t i : list) fresh.push_back(QueueItem{i, false});
        if (here == list.end()) fresh.insert(fresh.begin(), now);
    }
    fresh.insert(fresh.begin() + static_cast<std::ptrdiff_t>(place) + 1, manual.begin(), manual.end());
    order = std::move(fresh);
}

std::vector<std::size_t> Library::smartShuffle(std::vector<std::size_t> todo, std::size_t after) {
    std::shuffle(todo.begin(), todo.end(), rng);
    // Songs you heard recently go to the back.
    std::size_t remember = std::min(recent.size(), std::min<std::size_t>(40, todo.size() / 2));
    std::set<std::string> heard(recent.end() - static_cast<std::ptrdiff_t>(remember), recent.end());
    std::stable_partition(todo.begin(), todo.end(), [&](std::size_t i) { return heard.count(nameOf(songs[i])) == 0; });

    // Never the same artist twice in a row, as long as there's someone else left.
    auto artist = [&](std::size_t i) { return toLower(songs[i].artist); };
    std::string previous = after < songs.size() ? artist(after) : "";
    for (std::size_t i = 0; i < todo.size(); i++) {
        if (artist(todo[i]) == previous) {
            for (std::size_t j = i + 1; j < todo.size(); j++) {
                if (artist(todo[j]) == previous) continue;
                std::rotate(todo.begin() + static_cast<std::ptrdiff_t>(i), todo.begin() + static_cast<std::ptrdiff_t>(j), todo.begin() + static_cast<std::ptrdiff_t>(j) + 1);
                break;
            }
        }
        previous = artist(todo[i]);
    }
    // Leftovers of one artist at the end: put them between others further up.
    for (std::size_t i = todo.size(); i-- > 1;) {
        if (artist(todo[i]) != artist(todo[i - 1])) continue;
        std::string who = artist(todo[i]);
        for (std::size_t j = 1; j + 1 < i; j++) {
            if (artist(todo[j - 1]) == who || artist(todo[j]) == who) continue;
            std::rotate(todo.begin() + static_cast<std::ptrdiff_t>(j), todo.begin() + static_cast<std::ptrdiff_t>(i), todo.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            i++;
            break;
        }
    }
    return todo;
}

void Library::notePlayed(const std::string& fileName) {
    recent.erase(std::remove(recent.begin(), recent.end(), fileName), recent.end());
    recent.push_back(fileName);
    if (recent.size() > 100) recent.erase(recent.begin());
}

void Library::next() {
    if (order.empty()) return;
    if (place + 1 < order.size()) {
        place++;
        return;
    }
    // Round again: what was added by hand has had its turn.
    if (list.empty()) return;
    std::size_t last = order[place].song;
    place = 0;
    if (shuffle) {
        order.clear();
        for (std::size_t i : smartShuffle(list, last)) order.push_back(QueueItem{i, false});
        // (with only a few songs the last one can come up first again)
        if (order.size() > 1 && order[0].song == last) std::swap(order[0], order[1]);
    }
    else {
        order.clear();
        for (std::size_t i : list) order.push_back(QueueItem{i, false});
    }
}

void Library::previous() {
    if (order.empty()) return;
    place = place == 0 ? order.size() - 1 : place - 1;
}

RepeatMode Library::repeatMode() const { return repeat; }
void Library::setRepeatMode(RepeatMode mode) { repeat = mode; }
bool Library::atEnd() const { return order.empty() || place + 1 == order.size(); }
bool Library::shuffled() const { return shuffle; }

void Library::setShuffle(bool on) {
    shuffle = on;
    buildOrder();
}

// ------------------------------------------------------------------ the queue
std::vector<std::size_t> Library::upcoming(std::size_t count) const {
    std::vector<std::size_t> result;
    for (std::size_t i = place + 1; i < order.size() && result.size() < count; i++) result.push_back(order[i].song);
    return result;
}

std::vector<QueueItem> Library::queue() const {
    if (order.empty()) return {};
    return std::vector<QueueItem>(order.begin() + static_cast<std::ptrdiff_t>(place) + 1, order.end());
}

std::size_t Library::peekNext() const {
    if (order.empty()) return songs.size();
    if (place + 1 < order.size()) return order[place + 1].song;
    // (a new shuffle isn't known in advance; next() makes it)
    if (repeat == RepeatMode::Off || shuffle || list.empty()) return songs.size();
    return list.front();
}

void Library::playNext(std::size_t index) {
    if (index >= songs.size() || order.empty()) return;
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(place) + 1, QueueItem{index, true});
}

void Library::addToQueue(std::size_t index) {
    if (index >= songs.size() || order.empty()) return;
    std::size_t at = place + 1;
    while (at < order.size() && order[at].manual) at++;
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(at), QueueItem{index, true});
}

void Library::removeFromQueue(std::size_t which) {
    std::size_t at = place + 1 + which;
    if (at < order.size()) order.erase(order.begin() + static_cast<std::ptrdiff_t>(at));
}

void Library::moveInQueue(std::size_t from, std::size_t to) {
    std::size_t a = place + 1 + from, b = place + 1 + to;
    if (a >= order.size() || b >= order.size() || a == b) return;
    QueueItem item = order[a];
    order.erase(order.begin() + static_cast<std::ptrdiff_t>(a));
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(b), item);
}

void Library::clearQueued() {
    for (std::size_t i = order.size(); i-- > place + 1;) {
        if (order[i].manual) order.erase(order.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void Library::skipTo(std::size_t which) {
    if (place + 1 + which < order.size()) place += 1 + which;
}

// ------------------------------------------------------------------ after a restart
Library::Saved Library::save() const {
    Saved saved;
    if (!songs.empty()) saved.current = currentSong().filename().string();
    saved.listName = listName;
    for (std::size_t i : list) saved.list.push_back(nameOf(songs[i]));
    for (const QueueItem& item : order) saved.order.emplace_back(nameOf(songs[item.song]), item.manual);
    saved.place = place;
    saved.repeat = repeat;
    saved.shuffle = shuffle;
    return saved;
}

bool Library::restore(const Saved& saved) {
    repeat = saved.repeat;
    shuffle = saved.shuffle;
    std::map<std::string, std::size_t> numbers;
    for (std::size_t i = 0; i < songs.size(); i++) numbers[nameOf(songs[i])] = i;
    auto current = numbers.find(saved.current);
    if (current == numbers.end()) {
        if (!songs.empty()) setCurrent(0);
        return false;
    }
    std::set<std::size_t> known;
    list.clear();
    for (const std::string& name : saved.list) {
        auto it = numbers.find(name);
        if (it == numbers.end()) continue;
        list.push_back(it->second);
        known.insert(it->second);
    }
    listName = saved.listName;
    order.clear();
    place = 0;
    for (std::size_t i = 0; i < saved.order.size(); i++) {
        if (i == saved.place) place = order.size();
        auto it = numbers.find(saved.order[i].first);
        if (it != numbers.end()) order.push_back(QueueItem{it->second, saved.order[i].second});
    }
    if (order.empty() || place >= order.size() || order[place].song != current->second) {
        playFrom(list, current->second, listName);
        return true;
    }
    // Songs that were added while the app was closed.
    if (listName.empty()) {
        for (std::size_t i = 0; i < songs.size(); i++) {
            if (known.count(i) != 0) continue;
            list.push_back(i);
            order.push_back(QueueItem{i, false});
        }
    }
    return true;
}
