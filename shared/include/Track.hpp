#pragma once
#include <filesystem>
#include <string>
#include <vector>

struct Track {
    std::filesystem::path file;
    std::string title;
    std::string artist;               // as written in the file
    std::vector<std::string> artists; // everyone on it, also the features
    std::string url;
    std::string album;
    long long added = 0; // when the file was made (unix time)
};
