#pragma once
// Changes the title, artist, album and cover inside an MP3 file.
// Used by both apps: the desktop one and the iPhone one.
#include <filesystem>
#include <string>

struct TagEdit {
    std::string title, artist, album;
    std::filesystem::path cover;  // a JPEG or PNG; empty = keep the cover it has
};

// Returns an empty string when it worked, otherwise what went wrong.
// The song may be playing: the old file stays readable until it's done with.
std::string writeTags(const std::filesystem::path& song, const TagEdit& edit);
