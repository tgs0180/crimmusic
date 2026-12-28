#pragma once
#include <filesystem>
#include <map>
#include <set>
#include <deque>
#include <utility>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <thread>

struct SDL_Renderer;
struct SDL_Texture;

class CoverCache {
public:
    explicit CoverCache(int size);
    int size() const;
    ~CoverCache();
    CoverCache(const CoverCache&) = delete;
    CoverCache& operator=(const CoverCache&) = delete;

    void request(const std::filesystem::path& file);
    SDL_Texture* get(const std::filesystem::path& file) const;
    // The two colours that stand out most in a cover, or 0, 0 when it isn't loaded or has none.
    std::pair<unsigned int, unsigned int> colours(const std::filesystem::path& file) const;
    void update(SDL_Renderer* renderer);
    void clear();
    // Reads this cover again the next time it's needed (after it was changed).
    void forget(const std::filesystem::path& file);
    // Frees every cover except this one (big covers use a lot of memory).
    void forgetAllExcept(const std::filesystem::path& keep);

    // The cover image exactly as stored in the MP3 (JPEG or PNG bytes).
    static bool rawCover(const std::filesystem::path& file, std::vector<unsigned char>& bytes);

private:
    struct Pixels {
        std::filesystem::path file;
        std::vector<unsigned char> rgba;
        std::pair<unsigned int, unsigned int> colours{0, 0};
    };

    void worker();
    static bool loadCover(const std::filesystem::path& file, int size, std::vector<unsigned char>& out);

    const int coverSize;

    std::map<std::filesystem::path, SDL_Texture*> textures;
    std::map<std::filesystem::path, std::pair<unsigned int, unsigned int>> strong; // (tiny, so these are kept)
    std::vector<SDL_Texture*> old;   // to be freed before the next frame
    std::set<std::filesystem::path> requested;

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::filesystem::path> todo;
    std::vector<Pixels> done;
    bool stopping = false;

    std::thread thread;
};
