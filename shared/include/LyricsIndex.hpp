#pragma once
// Finds songs by a piece of their lyrics. Reads the .lrc files next to the
// songs in the background.
// This file is the same in desktop crimmusic and crimmusic-ios.
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class LyricsIndex {
    public:
        LyricsIndex() = default;
        ~LyricsIndex();
        LyricsIndex(const LyricsIndex&) = delete;
        LyricsIndex& operator=(const LyricsIndex&) = delete;

        void build(const std::vector<std::filesystem::path>& songs);
        // The first line that contains the text, per song. Small and capital
        // letters and punctuation don't matter. Nothing for very short texts.
        std::map<std::filesystem::path, std::string> search(const std::string& text);

        static std::string simplify(const std::string& text);

    private:
        struct Line { std::string shown, plain; };
        std::mutex mutex;
        std::map<std::filesystem::path, std::vector<Line>> songs;
        bool building = false;
        std::thread thread;
        std::string lastText;
        std::map<std::filesystem::path, std::string> lastResult;
        int version = 0, lastVersion = -1;
};
