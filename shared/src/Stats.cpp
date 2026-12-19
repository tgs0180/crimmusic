#include "Stats.hpp"
#include "Artists.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <fstream>
#include <nlohmann/json.hpp>
#include <random>
#include <set>

using json = nlohmann::json;

namespace {
    const long long sessionGap = 15 * 60;  // a break this long starts a new session
    const double shortestSession = 30.0;   // shorter "sessions" (a quick tap on play) don't count
    const double fullPart = 0.9;           // listened to 90% of a song that ended = a full play

    long long now() {
        return static_cast<long long>(std::time(nullptr));
    }

    std::tm localTime(long long when) {
        std::time_t t = static_cast<std::time_t>(when);
        std::tm result{};
#ifdef _WIN32
        localtime_s(&result, &t);
#else
        localtime_r(&t, &result);
#endif
        return result;
    }

    std::string dayName(const std::tm& tm) {
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
        return buffer;
    }

    // "2026-12-06" -> days since 1970, to find days in a row.
    long long dayNumber(const std::string& day) {
        int y = 0, m = 0, d = 0;
        if (std::sscanf(day.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return -1;
        // (days-from-civil, works for any date in the Gregorian calendar)
        y -= m <= 2;
        long long era = (y >= 0 ? y : y - 399) / 400;
        long long yoe = y - era * 400;
        long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
        long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468;
    }

    std::string randomId(const std::string& prefix) {
        std::random_device random;
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), "%06x", static_cast<unsigned>(random()) & 0xFFFFFF);
        return prefix + "-" + buffer;
    }
}

std::string statsDay(int daysAgo) {
    std::tm tm = localTime(now());
    tm.tm_hour = 12; // (noon, so a change to summer time can't skip a day)
    tm.tm_mday -= daysAgo;
    tm.tm_isdst = -1;
    std::mktime(&tm);
    return dayName(tm);
}

long long statsDayNumber(const std::string& day) { return dayNumber(day); }

// ------------------------------------------------------------------ the file
bool saveStats(const std::filesystem::path& file, const StatsData& data) {
    json songs = json::object();
    for (const auto& [name, s] : data.songs) {
        songs[name] = {
            {"title", s.title}, {"artist", s.artist}, {"seconds", s.seconds},
            {"plays", s.plays}, {"fullPlays", s.fullPlays}, {"skips", s.skips},
            {"firstPlayed", s.firstPlayed}, {"lastPlayed", s.lastPlayed},
        };
    }
    json years = json::object();
    for (const auto& [year, list] : data.years) {
        for (const auto& [name, s] : list) years[year][name] = { {"seconds", s.seconds}, {"plays", s.plays} };
    }
    json out = {
        {"version", 1},
        {"device", data.device},
        {"deviceName", data.deviceName},
        {"since", data.since},
        {"seconds", data.seconds},
        {"sessions", data.sessions},
        {"sessionSeconds", data.sessionSeconds},
        {"longestSession", data.longestSession},
        {"openSession", data.openSession},
        {"lastListen", data.lastListen},
        {"hours", data.hours},
        {"weekdays", data.weekdays},
        {"days", data.days},
        {"songs", songs},
        {"years", years},
    };

    // Write a temporary file and rename it, so a crash never leaves half a file.
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::filesystem::path partial = file.parent_path() / ("." + file.filename().string() + ".part");
    {
        std::ofstream stream(partial);
        stream << out.dump(1);
        if (!stream) return false;
    }
    std::filesystem::rename(partial, file, error);
    return !error;
}

bool loadStats(const std::filesystem::path& file, StatsData& data) {
    std::ifstream stream(file);
    if (!stream) return false;
    try {
        json in = json::parse(stream);
        StatsData loaded;
        loaded.device = in.value("device", "");
        loaded.deviceName = in.value("deviceName", "");
        loaded.since = in.value("since", 0LL);
        loaded.seconds = in.value("seconds", 0.0);
        loaded.sessions = in.value("sessions", 0);
        loaded.sessionSeconds = in.value("sessionSeconds", 0.0);
        loaded.longestSession = in.value("longestSession", 0.0);
        loaded.openSession = in.value("openSession", 0.0);
        loaded.lastListen = in.value("lastListen", 0LL);
        if (in.contains("hours") && in["hours"].is_array() && in["hours"].size() == 24) loaded.hours = in["hours"].get<std::array<double, 24>>();
        if (in.contains("weekdays") && in["weekdays"].is_array() && in["weekdays"].size() == 7) loaded.weekdays = in["weekdays"].get<std::array<double, 7>>();
        if (in.contains("days") && in["days"].is_object()) loaded.days = in["days"].get<std::map<std::string, double>>();
        if (in.contains("songs") && in["songs"].is_object()) {
            for (const auto& [name, s] : in["songs"].items()) {
                SongStats song;
                song.title = s.value("title", "");
                song.artist = s.value("artist", "");
                song.seconds = s.value("seconds", 0.0);
                song.plays = s.value("plays", 0);
                song.fullPlays = s.value("fullPlays", 0);
                song.skips = s.value("skips", 0);
                song.firstPlayed = s.value("firstPlayed", 0LL);
                song.lastPlayed = s.value("lastPlayed", 0LL);
                loaded.songs[name] = song;
            }
        }
        if (in.contains("years") && in["years"].is_object()) {
            for (const auto& [year, list] : in["years"].items()) {
                for (const auto& [name, s] : list.items()) loaded.years[year][name] = YearSong{ s.value("seconds", 0.0), s.value("plays", 0) };
            }
        }
        else if (!loaded.songs.empty() && loaded.since > 0) {
            // A file from before years were counted. Those versions only existed
            // for a few weeks, so everything in it is from the year it started.
            auto& year = loaded.years[std::to_string(localTime(loaded.since).tm_year + 1900)];
            for (const auto& [name, s] : loaded.songs) year[name] = YearSong{ s.seconds, s.plays };
        }
        if (loaded.device.empty()) return false;
        data = std::move(loaded);
        return true;
    }
    catch (const std::exception&) {
        return false; // broken file: ignore it
    }
}

// ------------------------------------------------------------------ counting
Stats::~Stats() {
    if (ready) {
        finishPlay(false);
        save();
    }
}

void Stats::open(const std::filesystem::path& folder, const std::string& deviceName, const std::string& idPrefix) {
    statsFolder = folder;
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (!loadStats(ownFile(), data)) {
        data = StatsData{};
        data.device = randomId(idPrefix);
        data.since = now();
    }
    data.deviceName = deviceName;
    // The app was closed in the middle of a session long enough ago: that session is over.
    if (data.lastListen != 0 && now() - data.lastListen > sessionGap) closeSession();
    ready = true;
    lastTick = std::chrono::steady_clock::now();
    lastSave = lastTick;
    save();
}

void Stats::closeSession() {
    if (data.openSession >= shortestSession) {
        data.sessions++;
        data.sessionSeconds += data.openSession;
        data.longestSession = std::max(data.longestSession, data.openSession);
    }
    data.openSession = 0;
    dirty = true;
}

void Stats::finishPlay(bool reachedEnd) {
    if (playFile.empty() || playListened < 1.0) return;
    auto found = data.songs.find(playFile.filename().string());
    if (found == data.songs.end()) return;
    SongStats& song = found->second;
    bool mostOfIt = playLength > 0 && playListened >= playLength * fullPart;
    if (reachedEnd && mostOfIt) {
        song.fullPlays++;
        if (!playCounted) {
            song.plays++;
            data.years[dayName(localTime(now())).substr(0, 4)][found->first].plays++;
        }
    }
    else if (!reachedEnd && !mostOfIt) {
        song.skips++;
    }
    playListened = 0;
    playCounted = true; // so nothing gets counted twice for this play
    dirty = true;
}

void Stats::songEnded() {
    if (!ready) return;
    finishPlay(true);
    // Forget the song, so the next update() starts a new play even when the
    // same song plays again (repeat one).
    playFile.clear();
}

void Stats::update(bool playing, const std::filesystem::path& song, float length, const Track* track) {
    if (!ready) return;
    auto tick = std::chrono::steady_clock::now();
    double dt = std::chrono::duration<double>(tick - lastTick).count();
    lastTick = tick;
    // Never count a big jump (the computer slept, the app was frozen).
    dt = std::clamp(dt, 0.0, 2.0);

    if (song != playFile) {
        finishPlay(false);
        playFile = song;
        playListened = 0;
        playCounted = false;
    }
    if (track != nullptr) {
        playTitle = track->title;
        playArtist = track->artist;
    }
    if (length > 0) playLength = length;

    if (playing && !song.empty() && dt > 0) {
        long long wall = now();
        if (data.lastListen != 0 && wall - data.lastListen > sessionGap) closeSession();
        data.openSession += dt;
        data.lastListen = wall;
        data.seconds += dt;

        std::tm tm = localTime(wall);
        data.hours[tm.tm_hour] += dt;
        data.weekdays[(tm.tm_wday + 6) % 7] += dt; // tm_wday starts on Sunday
        std::string today = dayName(tm);
        data.days[today] += dt;
        YearSong& thisYear = data.years[today.substr(0, 4)][song.filename().string()];
        thisYear.seconds += dt;

        SongStats& stats = data.songs[song.filename().string()];
        if (!playTitle.empty()) stats.title = playTitle;
        if (!playArtist.empty()) stats.artist = playArtist;
        if (stats.title.empty()) stats.title = song.stem().string();
        stats.seconds += dt;
        if (stats.firstPlayed == 0) stats.firstPlayed = wall;
        stats.lastPlayed = wall;

        playListened += dt;
        double needed = playLength > 0 ? std::min(30.0, playLength * 0.5) : 30.0;
        if (!playCounted && playListened >= needed) {
            stats.plays++;
            thisYear.plays++;
            playCounted = true;
        }
        dirty = true;
    }

    // Save now and then, so a crash (or iOS closing the app) loses little.
    if (dirty && tick - lastSave > std::chrono::seconds(20)) save();
}

void Stats::renamed(const std::string& song, const std::string& title, const std::string& artist) {
    if (!ready) return;
    auto it = data.songs.find(song);
    if (it != data.songs.end() && (it->second.title != title || it->second.artist != artist)) {
        it->second.title = title;
        it->second.artist = artist;
        dirty = true;
    }
    if (playFile.filename() == song) {
        playTitle = title;
        playArtist = artist;
    }
}

void Stats::save() {
    if (!ready) return;
    saveStats(ownFile(), data);
    dirty = false;
    lastSave = std::chrono::steady_clock::now();
}

// ------------------------------------------------------------------ adding up
// This device (straight from memory, so it's up to date) + every synced copy.
std::vector<StatsData> Stats::everyDevice() const {
    std::vector<StatsData> all{ data };
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(statsFolder, error)) {
        std::string name = entry.path().filename().string();
        if (name == "mine.json" || name[0] == '.' || entry.path().extension() != ".json") continue;
        StatsData other;
        if (loadStats(entry.path(), other) && other.device != data.device) all.push_back(std::move(other));
    }
    return all;
}

StatsSummary Stats::summary() {
    StatsSummary sum;
    if (!ready) return sum;
    std::vector<StatsData> all = everyDevice();

    std::map<std::string, SongStats> songs;
    std::map<std::string, double> days;
    for (const StatsData& d : all) {
        sum.devices.push_back(d.deviceName.empty() ? d.device : d.deviceName);
        sum.seconds += d.seconds;
        sum.sessions += d.sessions;
        double sessionSeconds = d.sessionSeconds;
        sum.longestSession = std::max(sum.longestSession, d.longestSession);
        if (d.openSession >= shortestSession) {
            // the session that's still going counts too
            sum.sessions++;
            sessionSeconds += d.openSession;
            sum.longestSession = std::max(sum.longestSession, d.openSession);
        }
        sum.averageSession += sessionSeconds; // divided below
        if (d.since > 0 && (sum.since == 0 || d.since < sum.since)) sum.since = d.since;
        for (int i = 0; i < 24; i++) sum.hours[i] += d.hours[i];
        for (int i = 0; i < 7; i++) sum.weekdays[i] += d.weekdays[i];
        for (const auto& [day, seconds] : d.days) days[day] += seconds;
        for (const auto& [name, s] : d.songs) {
            SongStats& total = songs[name];
            if (total.title.empty()) total.title = s.title;
            if (total.artist.empty()) total.artist = s.artist;
            total.seconds += s.seconds;
            total.plays += s.plays;
            total.fullPlays += s.fullPlays;
            total.skips += s.skips;
            if (s.firstPlayed != 0 && (total.firstPlayed == 0 || s.firstPlayed < total.firstPlayed)) total.firstPlayed = s.firstPlayed;
            total.lastPlayed = std::max(total.lastPlayed, s.lastPlayed);
        }
    }
    sum.averageSession = sum.sessions > 0 ? sum.averageSession / sum.sessions : 0.0;

    // songs and artists
    std::map<std::string, StatsSummary::Entry> artists;
    ArtistSpelling spelling;
    std::vector<StatsSummary::Entry> songList;
    for (const auto& [name, s] : songs) {
        if (s.seconds < 1.0) continue;
        sum.plays += s.plays;
        sum.fullPlays += s.fullPlays;
        sum.skips += s.skips;
        songList.push_back(StatsSummary::Entry{ s.title, s.artist, name, s.seconds, s.plays, s.fullPlays, s.skips, s.lastPlayed });
        // A song with a feature counts completely for everyone on it.
        bool main = true;
        for (const std::string& artist : artistsOf(s.artist.empty() ? "Unknown artist" : s.artist, s.title)) {
            spelling.add(artist, main);
            main = false;
            StatsSummary::Entry& a = artists[ArtistSpelling::key(artist)];
            a.name = artist;
            a.seconds += s.seconds;
            a.plays += s.plays;
            a.fullPlays += s.fullPlays;
            a.skips += s.skips;
        }
    }
    for (auto& [name, e] : artists) e.name = spelling.best(e.name);
    sum.songsHeard = static_cast<int>(songList.size());
    sum.artistsHeard = static_cast<int>(artists.size());

    auto top = [](std::vector<StatsSummary::Entry> list, auto better, auto keep) {
        std::vector<StatsSummary::Entry> result;
        std::sort(list.begin(), list.end(), better);
        for (const StatsSummary::Entry& e : list) {
            if (result.size() == 5) break;
            if (keep(e)) result.push_back(e);
        }
        return result;
    };
    using E = StatsSummary::Entry;
    sum.allSongs = songList;
    std::sort(sum.allSongs.begin(), sum.allSongs.end(), [](const E& a, const E& b) {
        return a.plays != b.plays ? a.plays > b.plays : a.seconds > b.seconds;
    });
    sum.topSongs = top(songList,
        [](const E& a, const E& b) { return a.plays != b.plays ? a.plays > b.plays : a.seconds > b.seconds; },
        [](const E& e) { return e.plays > 0; });
    std::vector<E> artistList;
    for (const auto& [name, e] : artists) artistList.push_back(e);
    sum.topArtists = top(artistList,
        [](const E& a, const E& b) { return a.seconds > b.seconds; },
        [](const E& e) { return e.seconds >= 1.0; });
    sum.mostFinished = top(songList,
        [](const E& a, const E& b) { return a.fullPlays != b.fullPlays ? a.fullPlays > b.fullPlays : a.seconds > b.seconds; },
        [](const E& e) { return e.fullPlays > 0; });
    sum.mostSkipped = top(songList,
        [](const E& a, const E& b) { return a.skips != b.skips ? a.skips > b.skips : a.seconds < b.seconds; },
        [](const E& e) { return e.skips > 0; });

    // days, streaks, when you listen
    std::set<long long> dayNumbers;
    for (const auto& [day, seconds] : days) {
        if (seconds < 1.0) continue;
        sum.daysListened++;
        if (seconds > sum.topDaySeconds) {
            sum.topDaySeconds = seconds;
            sum.topDay = day;
        }
        long long n = dayNumber(day);
        if (n >= 0) dayNumbers.insert(n);
    }
    int run = 0;
    long long previous = -2;
    for (long long n : dayNumbers) {
        run = (n == previous + 1) ? run + 1 : 1;
        sum.longestStreak = std::max(sum.longestStreak, run);
        previous = n;
    }
    sum.days = days;
    std::string today = statsDay(0);
    auto todayFound = days.find(today);
    if (todayFound != days.end()) sum.todaySeconds = todayFound->second;
    long long day = dayNumber(today);
    if (dayNumbers.count(day) == 0) day--; // you can still listen today
    while (dayNumbers.count(day) != 0) { sum.streak++; day--; }
    double best = 0;
    for (int i = 0; i < 24; i++) if (sum.hours[i] > best) { best = sum.hours[i]; sum.topHour = i; }
    best = 0;
    for (int i = 0; i < 7; i++) if (sum.weekdays[i] > best) { best = sum.weekdays[i]; sum.topWeekday = i; }
    return sum;
}

std::vector<int> Stats::years() {
    std::set<int> found;
    for (const StatsData& d : everyDevice()) {
        for (const auto& [year, songs] : d.years) if (!songs.empty()) found.insert(std::atoi(year.c_str()));
    }
    return std::vector<int>(found.rbegin(), found.rend());
}

YearSummary Stats::year(int wanted) {
    YearSummary sum;
    sum.year = wanted;
    const std::string key = std::to_string(wanted);
    std::map<std::string, StatsSummary::Entry> songs, artists;
    std::map<std::string, double> days;
    for (const StatsData& d : everyDevice()) {
        for (const auto& [day, seconds] : d.days) if (day.compare(0, 4, key) == 0) days[day] += seconds;
        auto year = d.years.find(key);
        if (year == d.years.end()) continue;
        for (const auto& [name, s] : year->second) {
            StatsSummary::Entry& e = songs[name];
            auto about = d.songs.find(name);
            if (about != d.songs.end()) {
                if (e.name.empty()) e.name = about->second.title;
                if (e.detail.empty()) e.detail = about->second.artist;
            }
            e.file = name;
            e.seconds += s.seconds;
            e.plays += s.plays;
        }
    }
    ArtistSpelling spelling;
    std::vector<StatsSummary::Entry> songList, artistList;
    for (auto& [name, e] : songs) {
        if (e.seconds < 1.0) continue;
        if (e.name.empty()) e.name = std::filesystem::path(name).stem().string();
        sum.plays += e.plays;
        bool main = true;
        for (const std::string& artist : artistsOf(e.detail.empty() ? "Unknown artist" : e.detail, e.name)) {
            spelling.add(artist, main);
            main = false;
            StatsSummary::Entry& a = artists[ArtistSpelling::key(artist)];
            a.name = artist;
            a.seconds += e.seconds;
            a.plays += e.plays;
        }
        songList.push_back(e);
    }
    for (auto& [name, e] : artists) {
        e.name = spelling.best(e.name);
        artistList.push_back(e);
    }
    sum.songs = static_cast<int>(songList.size());
    sum.artists = static_cast<int>(artistList.size());
    std::sort(songList.begin(), songList.end(), [](const auto& a, const auto& b) { return a.plays != b.plays ? a.plays > b.plays : a.seconds > b.seconds; });
    std::sort(artistList.begin(), artistList.end(), [](const auto& a, const auto& b) { return a.seconds > b.seconds; });
    if (songList.size() > 5) songList.resize(5);
    if (artistList.size() > 5) artistList.resize(5);
    sum.topSongs = std::move(songList);
    sum.topArtists = std::move(artistList);

    std::array<double, 12> months{};
    long long previous = -2;
    int run = 0;
    for (const auto& [day, seconds] : days) { // (in order of date)
        if (seconds < 1.0) continue;
        sum.seconds += seconds;
        sum.days++;
        if (seconds > sum.topDaySeconds) { sum.topDaySeconds = seconds; sum.topDay = day; }
        int month = std::atoi(day.c_str() + 5) - 1;
        if (month >= 0 && month < 12) months[month] += seconds;
        long long n = dayNumber(day);
        run = n == previous + 1 ? run + 1 : 1;
        sum.longestStreak = std::max(sum.longestStreak, run);
        previous = n;
    }
    for (int m = 0; m < 12; m++) if (months[m] > sum.topMonthSeconds) { sum.topMonthSeconds = months[m]; sum.topMonth = m; }
    return sum;
}

void Stats::restore(const StatsData& backup) {
    if (!ready || backup.device.empty()) return;
    if (backup.device == data.device) {
        // This same device: only useful if the backup knows more.
        if (backup.seconds <= data.seconds) return;
        std::string name = data.deviceName;
        data = backup;
        data.deviceName = name;
        save();
        return;
    }
    // Another device (or this one before it was reinstalled): add it next to ours.
    for (char c : backup.device) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-') return;
    if (backup.device == "mine") return;
    std::filesystem::path file = statsFolder / (backup.device + ".json");
    StatsData have;
    if (loadStats(file, have) && have.seconds >= backup.seconds) return;
    saveStats(file, backup);
}
