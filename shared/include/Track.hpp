#pragma once
#include <filesystem>
#include <string>

struct Track {
    std::filesystem::path file;
    std::string title;
    std::string artist;
    std::string url;
    std::string album;
    long long added = 0; // when the file was made (unix time)
};
