#include "Artists.hpp"
#include "StringUtils.hpp"
#include <algorithm>
#include <array>

namespace {
    // Names with a "," or "&" in them that really are one artist.
    // (Names like "Tyler, The Creator" are recognised by the "The".)
    const std::array<const char*, 6> oneName = {
        "simon & garfunkel", "earth, wind & fire", "hall & oates", "daryl hall & john oates", "mumford & sons", "crosby, stills & nash"
    };

    std::string trim(const std::string& s) {
        std::size_t from = s.find_first_not_of(" \t");
        if (from == std::string::npos) return "";
        return s.substr(from, s.find_last_not_of(" \t") - from + 1);
    }

    void add(std::vector<std::string>& list, const std::string& name) {
        std::string clean = trim(name);
        if (clean.empty()) return;
        for (const std::string& there : list) if (toLower(there) == toLower(clean)) return;
        list.push_back(clean);
    }

    // "A, B x C" -> A, B, C
    void split(std::vector<std::string>& list, const std::string& names) {
        static const std::array<const char*, 12> between = {
            ", ", "; ", " & ", " + ", " x ", " / ", " feat. ", " feat ", " ft. ", " ft ", " featuring ", " w/ "
        };
        const std::string low = toLower(names);
        if (std::find(oneName.begin(), oneName.end(), trim(low)) != oneName.end()) {
            add(list, names);
            return;
        }
        std::size_t start = 0;
        for (std::size_t i = 0; i < low.size();) {
            std::size_t length = 0;
            for (const char* word : between) {
                std::string w = word;
                if (low.compare(i, w.size(), w) == 0) { length = w.size(); break; }
            }
            // "Tyler, The Creator" and "Somebody & The Band" are one name
            if (length == 0 || low.compare(i + length, 4, "the ") == 0) { i++; continue; }
            add(list, names.substr(start, i - start));
            i += length;
            start = i;
        }
        add(list, names.substr(start));
    }

    // Where the names start after "feat." and such, or npos.
    std::size_t featureStart(const std::string& low, std::size_t i) {
        if (i == 0) return std::string::npos;
        char before = low[i - 1];
        bool bracket = before == '(' || before == '[';
        if (!bracket && before != ' ') return std::string::npos;
        for (const char* word : { "featuring ", "feat. ", "feat.", "feat ", "ft. ", "ft.", "ft ", "w/" }) {
            std::string w = word;
            if (low.compare(i, w.size(), w) == 0) return i + w.size();
        }
        if (bracket && low.compare(i, 5, "with ") == 0) return i + 5;
        return std::string::npos;
    }

    // The names from there on: until the bracket closes or the producers start.
    std::string featureNames(const std::string& title, const std::string& low, std::size_t from) {
        std::string names;
        int open = 0;
        for (std::size_t i = from; i < title.size(); i++) {
            char c = title[i];
            if (c == '(' || c == '[') {
                if (!trim(names).empty()) break;
                open++;             // "(feat. [Somebody])"
                continue;
            }
            if (c == ')' || c == ']') {
                if (open == 0) break;
                open--;
                continue;
            }
            if (low.compare(i, 5, " prod") == 0 || low.compare(i, 3, " | ") == 0 || low.compare(i, 3, " - ") == 0) break;
            names += c;
        }
        return names;
    }
}

std::vector<std::string> artistsOf(const std::string& artist, const std::string& title) {
    std::vector<std::string> list;
    split(list, artist);
    const std::string low = toLower(title);
    for (std::size_t i = 0; i < low.size(); i++) {
        std::size_t from = featureStart(low, i);
        if (from == std::string::npos) continue;
        split(list, featureNames(title, low, from));
        i = from - 1;
    }
    if (list.empty()) list.push_back("Unknown");
    return list;
}

std::string ArtistSpelling::key(const std::string& name) { return toLower(name); }

std::string ArtistSpelling::best(const std::string& name) const {
    auto found = seen.find(key(name));
    if (found == seen.end()) return name;
    std::string result = name;
    int most = 0;
    for (const auto& [spelling, count] : found->second) if (count > most) { most = count; result = spelling; }
    return result;
}
