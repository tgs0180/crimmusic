#include "CoverCache.hpp"
#include <SDL3/SDL_render.h>
#include <mutex>
#include <taglib/mpegfile.h>
#include <taglib/id3v2tag.h>
#include <taglib/attachedpictureframe.h>
#include <stb_image.h>
#include <stb_image_resize2.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>

// Sorts the pixels by hue into 12 groups. Colourful pixels count more than grey
// ones. The biggest group is the first colour, the best one that's clearly
// different is the second.
static std::pair<unsigned int, unsigned int> strongColours(const std::vector<unsigned char>& rgba) {
    struct Group { double weight = 0, r = 0, g = 0, b = 0; };
    std::array<Group, 12> groups;
    double r = 0, g = 0, b = 0;
    std::size_t count = 0;
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4 * 7) {
        int pr = rgba[i], pg = rgba[i + 1], pb = rgba[i + 2];
        int most = std::max({pr, pg, pb}), least = std::min({pr, pg, pb}), d = most - least;
        r += pr; g += pg; b += pb;
        count++;
        if (d < 24 || most < 40) continue;
        float hue = most == pr ? static_cast<float>(pg - pb) / d : most == pg ? static_cast<float>(pb - pr) / d + 2 : static_cast<float>(pr - pg) / d + 4;
        if (hue < 0) hue += 6;
        Group& group = groups[static_cast<std::size_t>(hue * 2) % 12];
        double weight = static_cast<double>(d) * d / most;
        group.weight += weight;
        group.r += pr * weight; group.g += pg * weight; group.b += pb * weight;
    }
    if (count == 0) return {0, 0};
    auto pack = [](double x, double y, double z) { return static_cast<unsigned int>(x) << 16 | static_cast<unsigned int>(y) << 8 | static_cast<unsigned int>(z); };
    int first = 0;
    for (int i = 1; i < 12; i++) if (groups[i].weight > groups[first].weight) first = i;
    if (groups[first].weight < count * 0.5) { // black and white
        unsigned int grey = std::max(1u, pack((r + g + b) / 3 / count, (r + g + b) / 3 / count, (r + g + b) / 3 / count));
        return {grey, grey};
    }
    int second = first;
    double best = groups[first].weight * 0.12;
    for (int i = 0; i < 12; i++) {
        int apart = std::abs(i - first);
        if (std::min(apart, 12 - apart) >= 2 && groups[i].weight > best) { best = groups[i].weight; second = i; }
    }
    auto colour = [&](const Group& x) { return pack(x.r / x.weight, x.g / x.weight, x.b / x.weight); };
    return {colour(groups[first]), colour(groups[second])};
}


bool CoverCache::loadCover(const std::filesystem::path &file, int size, std::vector<unsigned char> &out) {
    TagLib::MPEG::File mp3(file.c_str());
    auto* id3 = mp3.ID3v2Tag();
    if (id3 == nullptr) return false;
    auto frames = id3->frameListMap()["APIC"];
    if (frames.isEmpty()) return false;
    auto bites = static_cast<TagLib::ID3v2::AttachedPictureFrame*>(frames.front())->picture();
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* pixels = stbi_load_from_memory(
    reinterpret_cast<const unsigned char*>(bites.data()),   
    static_cast<int>(bites.size()),                        
    &width, &height, &channels,                     
    4);         
    if (pixels == nullptr) return false;
    out.resize(size * size * 4);
    stbir_resize_uint8_srgb(pixels, width, height, 0, out.data(), size, size, 0, STBIR_RGBA);
    stbi_image_free(pixels);
    return true;
}

bool CoverCache::rawCover(const std::filesystem::path &file, std::vector<unsigned char> &bytes) {
    TagLib::MPEG::File mp3(file.c_str());
    auto* id3 = mp3.ID3v2Tag();
    if (id3 == nullptr) return false;
    auto frames = id3->frameListMap()["APIC"];
    if (frames.isEmpty()) return false;
    auto picture = static_cast<TagLib::ID3v2::AttachedPictureFrame*>(frames.front())->picture();
    bytes.assign(picture.data(), picture.data() + picture.size());
    return !bytes.empty();
}

CoverCache::CoverCache(int size) : coverSize(size) {
    thread = std::thread(&CoverCache::worker, this);
}

int CoverCache::size() const {
    return coverSize;
}

void CoverCache::worker() {
    while (true) {
        std::filesystem::path file;
    {
        std::unique_lock<std::mutex> lock(mutex);
        wake.wait(lock, [this] {return stopping || !todo.empty();});
        if (stopping) return;
        file = todo.front();
        todo.pop_front();
    }
        std::vector<unsigned char> rgba;
        bool ok = loadCover(file, coverSize, rgba);
        if (!ok) rgba.clear();
        auto colours = strongColours(rgba);
    {
        std::lock_guard<std::mutex> lock(mutex);
        done.push_back(Pixels{file, std::move(rgba), colours});
    }
    }
}

void CoverCache::request(const std::filesystem::path &file) {
    if (requested.count(file) != 0) return;
    requested.insert(file);
    {
        std::lock_guard<std::mutex> lock(mutex);
        todo.push_back(file);
    }
    wake.notify_one();
}

void CoverCache::clear() {
    for (SDL_Texture* texture : old) SDL_DestroyTexture(texture);
    old.clear();
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
    }
    wake.notify_all();
    if (thread.joinable()) thread.join();
    for (auto& entry : textures) {
        if (entry.second != nullptr) SDL_DestroyTexture(entry.second);
    }
    textures.clear();
}

void CoverCache::update(SDL_Renderer *renderer) {
    for (SDL_Texture* texture : old) SDL_DestroyTexture(texture);
    old.clear();
    std::vector<Pixels> finished;
    {
        std::lock_guard<std::mutex> lock(mutex);
        finished.swap(done);
    }
    for (Pixels& p : finished) {
        strong[p.file] = p.colours;
        if (p.rgba.empty()) {textures[p.file] = nullptr; continue;}
        SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, coverSize, coverSize);
        if (texture == nullptr) {textures[p.file] = nullptr; continue;}
        SDL_UpdateTexture(texture, nullptr, p.rgba.data(), coverSize*4);
        textures[p.file] = texture;
    }
}

void CoverCache::forgetAllExcept(const std::filesystem::path &keep) {
    for (auto it = textures.begin(); it != textures.end();) {
        if (it->first == keep) { ++it; continue; }
        if (it->second != nullptr) SDL_DestroyTexture(it->second);
        requested.erase(it->first);
        it = textures.erase(it);
    }
}

void CoverCache::forget(const std::filesystem::path &file) {
    auto it = textures.find(file);
    if (it != textures.end()) {
        // (it may still be used by the frame that's being drawn right now)
        if (it->second != nullptr) old.push_back(it->second);
        textures.erase(it);
    }
    requested.erase(file);
}

SDL_Texture* CoverCache::get(const std::filesystem::path &file) const {
    auto it = textures.find(file);
    if (it == textures.end()) return nullptr;
    return it->second;
}

std::pair<unsigned int, unsigned int> CoverCache::colours(const std::filesystem::path &file) const {
    auto it = strong.find(file);
    return it == strong.end() ? std::pair<unsigned int, unsigned int>{0, 0} : it->second;
}

CoverCache::~CoverCache() {
    clear();
}