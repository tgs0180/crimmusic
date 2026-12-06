#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <thread>
#include <filesystem>

enum class DownloadState{ Downloading, Done, Failed};

enum class Source { SoundCloud, YouTube };

struct RemoteTrack {
    std::string id;
    std::string title;
    std::string uploader;
    std::string url;
    float duration{0.0f};
    Source source = Source::SoundCloud;
};

struct Download {
    RemoteTrack track;
    DownloadState state = DownloadState::Downloading;
};

enum class SearchState { Idle, Searching, Results, Error};

struct SearchSnapshot {
    SearchState state = SearchState::Idle;
    std::vector<RemoteTrack> results;
    std::string error;
    std::vector<Download> downloads;
};

class SoundCloud {
    public:
        static bool runSearch(const std::string& query, Source source, std::vector<RemoteTrack>& out, std::string& error);
        SoundCloud() = default;
        ~SoundCloud();
        SoundCloud(const SoundCloud&) = delete;
        SoundCloud& operator=(const SoundCloud&) = delete;
        void startSearch(const std::string& query, Source source);
        SearchSnapshot snapshot();
        // fileName: what to call the MP3 (without ".mp3"); empty = the name from the site.
        static bool runDownload(const RemoteTrack& track, const std::filesystem::path& folder, std::string& error, const std::string& fileName = "");
        void startDownload(const RemoteTrack& track);
        void setDownloadFolder(const std::filesystem::path& folder);
        const std::filesystem::path& downloadPath() const { return downloadFolder; }
        bool takeFinishedDownloads();

    private:
        void searchWorker(std::string query, Source source);
        std::mutex mutex;
        SearchSnapshot shared;
        std::thread searchThread;
        void downloadWorker(RemoteTrack track, std::filesystem::path folder);
        std::vector<std::thread> downloadThreads;
        std::filesystem::path downloadFolder;
        bool downloadFinished = false;

    };