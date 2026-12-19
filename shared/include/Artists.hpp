#pragma once
// Finds everyone who is on a song, so a feature counts for all of them.
// Looks in the artist field ("Nettspend, xaviersobased", "A x B", "A & B")
// and in the title ("uncomfy (feat. OsamaSon)", "liveleak [ft. A + B]").
// Used by both apps: the desktop one and the iPhone one.
#include <map>
#include <string>
#include <vector>

// The main artist comes first. Nobody is in the list twice, and it's never
// empty ("Unknown" if there is no artist).
std::vector<std::string> artistsOf(const std::string& artist, const std::string& title);

// The same artist is often written in different ways ("XAVIERSOBASED",
// "xaviersobased"). This remembers them all and picks the most used one.
class ArtistSpelling {
    public:
        // main: the first artist of the song. Names in titles are often in
        // capitals, so those only count when there is nothing better.
        void add(const std::string& name, bool main) { seen[key(name)][name] += main ? 1000 : 1; }
        std::string best(const std::string& name) const;
        static std::string key(const std::string& name);

    private:
        std::map<std::string, std::map<std::string, int>> seen;
};
