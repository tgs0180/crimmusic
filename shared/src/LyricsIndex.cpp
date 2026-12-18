#include "LyricsIndex.hpp"
#include "Lyrics.hpp"
#include <cctype>
#include <fstream>
#include <sstream>

LyricsIndex::~LyricsIndex() {
    if (thread.joinable()) thread.join();
}

// "Don't   Stop!" -> "dont stop"
std::string LyricsIndex::simplify(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); i++) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (text.compare(i, 3, "\xE2\x80\x99") == 0) { i += 2; continue; } // curly apostrophe
        if (c >= 0x80 || std::isalnum(c)) out += static_cast<char>(std::tolower(c));
        else if (c != '\'' && !out.empty() && out.back() != ' ') out += ' ';
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

void LyricsIndex::build(const std::vector<std::filesystem::path>& files) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (building) return;
        building = true;
    }
    if (thread.joinable()) thread.join();
    thread = std::thread([this, files] {
        std::map<std::filesystem::path, std::vector<Line>> found;
        for (const std::filesystem::path& song : files) {
            std::filesystem::path lrc = song;
            lrc.replace_extension(".lrc");
            std::ifstream in(lrc);
            if (!in) continue;
            std::stringstream text;
            text << in.rdbuf();
            std::vector<Line> lines;
            for (const LyricLine& line : Lyrics::parse(text.str())) {
                if (!line.text.empty()) lines.push_back(Line{ line.text, simplify(line.text) });
            }
            found[song] = std::move(lines);
        }
        std::lock_guard<std::mutex> lock(mutex);
        songs = std::move(found);
        version++;
        building = false;
    });
}

std::map<std::filesystem::path, std::string> LyricsIndex::search(const std::string& text) {
    std::string wanted = simplify(text);
    std::lock_guard<std::mutex> lock(mutex);
    if (wanted == lastText && version == lastVersion) return lastResult; // (asked every frame)
    lastText = wanted;
    lastVersion = version;
    lastResult.clear();
    if (wanted.size() < 4) return lastResult;
    for (const auto& [song, lines] : songs) {
        for (std::size_t i = 0; i < lines.size(); i++) {
            // also find a sentence that runs on into the next line
            bool hit = lines[i].plain.find(wanted) != std::string::npos;
            if (!hit && i + 1 < lines.size()) {
                std::string both = lines[i].plain + " " + lines[i + 1].plain;
                std::size_t at = both.find(wanted);
                hit = at != std::string::npos && at < lines[i].plain.size();
            }
            if (!hit) continue;
            lastResult[song] = lines[i].shown;
            break;
        }
    }
    return lastResult;
}
