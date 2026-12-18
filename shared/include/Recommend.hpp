#pragma once
// Song recommendations ("For you"), from Deezer's free API (no key needed).
//
// How the list is made:
//  1. Pick your favourite artists: the top artists from your listening stats,
//     topped up with the artists you have the most songs of.
//  2. Ask Deezer for each one's "artist radio": a mix of songs by that artist
//     and by similar artists.
//  3. Leave out songs you already have. A song that shows up for several of
//     your favourites (or for your very favourite) ranks higher.
//
// Downloading a recommendation means: search YouTube for "artist - title" and
// download the top result. That works differently on the PC (yt-dlp) and on
// the iPhone (asks crimserver), so the app passes that part in as a function.
//
// Previews: the same download, but into a temporary folder. The app plays it,
// and as soon as the player moves on to another song the file is deleted.
// Downloading a song you just previewed copies the preview instead.
//
// This file is the same in desktop crimmusic and crimmusic-ios.
#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "Stats.hpp"
#include "Track.hpp"

struct Recommendation {
    enum class Download { None, Busy, Done, Failed };
    enum class Preview { None, Loading, Ready, Failed };

    std::string title;
    std::string artist;
    std::string album;
    std::string because;    // the favourite artist it was found through
    float duration = 0.0f;  // seconds
    int score = 0;          // how many of your favourites it was found through
    Download download = Download::None;
    std::string error;      // why the download failed
    Preview preview = Preview::None;
    std::filesystem::path previewFile; // the temporary file, once it's Ready
    std::string previewError;

    // "Artist - Title", safe to use as a file name (without ".mp3").
    std::string fileName() const;
    // What to search YouTube for: "Artist - Title", without characters that
    // break the search (YouTube finds nothing for "F*CK", but does for "FCK").
    std::string searchQuery() const;
    // Something that's the same for the same song, however it's written.
    std::string key() const;
};

enum class RecommendState { Idle, Loading, Ready, Error };

struct RecommendSnapshot {
    RecommendState state = RecommendState::Idle;
    std::string error;
    std::vector<std::string> seeds;            // the favourite artists that were used
    std::vector<Recommendation> songs;         // best first
};

class Recommender {
    public:
        using Query = std::vector<std::pair<std::string, std::string>>;
        // HTTP GET; the query gets URL-encoded. Returns the status code (0 = no answer).
        using HttpGet = std::function<int(const std::string& url, const Query& query, std::string& body)>;
        // Finds one song online and saves it in folder; saved = the new file.
        // Runs on a background thread. On failure: return false and fill in error.
        using Fetch = std::function<bool(const Recommendation& song, const std::filesystem::path& folder,
                                         std::filesystem::path& saved, std::string& error)>;

        explicit Recommender(HttpGet get);
        ~Recommender();
        Recommender(const Recommender&) = delete;
        Recommender& operator=(const Recommender&) = delete;

        // Makes a new list in the background. library: the songs you already have.
        void refresh(const StatsSummary& stats, const std::vector<Track>& library);
        RecommendSnapshot snapshot();

        // Downloads songs[index] of the latest snapshot into musicFolder.
        void download(std::size_t index, Fetch fetch, const std::filesystem::path& musicFolder);

        // Downloads songs[index] into the preview folder. When it's ready,
        // takePreviewToPlay() hands it over once (only the last one asked for).
        void preview(std::size_t index, Fetch fetch);
        std::filesystem::path takePreviewToPlay();
        // Call every frame with the file the player has loaded: deletes the
        // previews that aren't playing anymore.
        void cleanPreviews(const std::filesystem::path& playing);
        static std::filesystem::path previewFolder();
        static bool isPreview(const std::filesystem::path& file);
        // Title of a song that finished downloading since the last call, or "".
        std::string takeFinished();

        // Puts title/artist/album tags in a downloaded MP3, so the library and
        // the lyrics search see the right names (YouTube titles are messy).
        static bool writeTags(const std::filesystem::path& file, const Recommendation& song);

    private:
        void loadWorker(std::vector<std::string> seeds, std::vector<std::string> owned);
        void downloadWorker(Recommendation song, Fetch fetch, std::filesystem::path folder);
        void previewWorker(Recommendation song, Fetch fetch);
        bool stopping();

        HttpGet httpGet;
        std::mutex mutex;
        RecommendSnapshot shared;
        std::vector<std::string> finished;

        struct PreviewFile {
            Recommendation::Preview state = Recommendation::Preview::None;
            std::filesystem::path file;
            std::string error;
        };
        std::map<std::string, PreviewFile> previews; // by Recommendation::key()
        std::string wantedPreview;                   // the one to play when it's ready
        std::filesystem::path toPlay;
        bool stop = false;
        std::thread loadThread;
        std::vector<std::thread> downloadThreads;
};
