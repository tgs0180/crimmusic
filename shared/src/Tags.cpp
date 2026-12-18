#include "Tags.hpp"
#include <fstream>
#include <iterator>
#include <taglib/attachedpictureframe.h>
#include <taglib/id3v2tag.h>
#include <taglib/mpegfile.h>

std::string writeTags(const std::filesystem::path& song, const TagEdit& edit) {
    std::string picture;
    if (!edit.cover.empty()) {
        std::ifstream in(edit.cover, std::ios::binary);
        picture.assign(std::istreambuf_iterator<char>(in), {});
        bool jpeg = picture.size() > 3 && picture.compare(0, 2, "\xFF\xD8") == 0;
        bool png = picture.size() > 8 && picture.compare(1, 3, "PNG") == 0;
        if (!jpeg && !png) return "That picture isn't a JPEG or PNG";
    }

    // Work on a copy and swap it in when it's complete. If anything goes wrong
    // the song is untouched, and a song that's playing keeps playing.
    std::filesystem::path copy = song.parent_path() / ("." + song.filename().string() + ".part");
    std::error_code error;
    auto time = std::filesystem::last_write_time(song, error);
    std::filesystem::copy_file(song, copy, std::filesystem::copy_options::overwrite_existing, error);
    if (error) return "Could not write in the music folder";
    bool saved = false;
    {
        TagLib::MPEG::File file(copy.c_str());
        TagLib::ID3v2::Tag* tag = file.isValid() ? file.ID3v2Tag(true) : nullptr;
        if (tag != nullptr) {
            auto text = [](const std::string& s) { return TagLib::String(s, TagLib::String::UTF8); };
            tag->setTitle(text(edit.title));
            tag->setArtist(text(edit.artist));
            tag->setAlbum(text(edit.album));
            if (!picture.empty()) {
                tag->removeFrames("APIC");
                auto* frame = new TagLib::ID3v2::AttachedPictureFrame;
                frame->setMimeType(picture[0] == '\xFF' ? "image/jpeg" : "image/png");
                frame->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
                frame->setPicture(TagLib::ByteVector(picture.data(), static_cast<unsigned int>(picture.size())));
                tag->addFrame(frame); // (the tag cleans it up)
            }
            saved = file.save();
        }
    }
    if (!saved) {
        std::filesystem::remove(copy, error);
        return "Could not change this file";
    }
    std::filesystem::last_write_time(copy, time, error); // keeps its place in "date added"
    std::filesystem::rename(copy, song, error);
    if (error) {
        std::filesystem::remove(copy, error);
        return "Could not replace the file";
    }
    return "";
}
