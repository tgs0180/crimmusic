#pragma once
// Things the shared code needs from the system, which work differently on a PC
// and on an iPhone.
//   PC:     src/Host.cpp (in crimmusic-ios: src/platform/desktop/Host.cpp)
//   iPhone: src/platform/ios/Host.mm
#include <filesystem>
#include <string>
#include <vector>

struct SDL_Window;

namespace host {
    // Sends an HTTP request. headers are whole lines like "Accept: text/html".
    // Returns the status code, or 0 when there was no answer. Takes a while, so
    // only call it from a background thread.
    int request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                const std::string& body, std::string& answer, int timeoutSeconds = 15);

    // Moves a file to the trash. If there is no trash, it is deleted for good.
    bool moveToTrash(const std::filesystem::path& file);

    // Hands a finished picture or backup to the user: the share sheet on
    // iPhone, a folder on the PC. Returns a message to show (may be empty).
    std::string shareFile(SDL_Window* window, const std::filesystem::path& file);

    enum class Pick { None, Picture, Backup };
    void pickFile(SDL_Window* window, Pick kind);
    // The file that was picked, once.
    Pick takePicked(std::filesystem::path& file);
}
