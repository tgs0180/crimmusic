#include "Analysis.hpp"
#include "miniaudio.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>

// How well do beats at this tempo line up with the moments the music gets
// louder? Tries every starting point; compares with the average.
static double beatScore(const std::vector<float>& env, double lag, double& phase) {
    double best = 0;
    for (double start = 0; start < lag; start += 1.0) {
        double sum = 0;
        int count = 0;
        for (double at = start; at < env.size() - 1; at += lag) {
            int i = static_cast<int>(at + 0.5);
            sum += std::max(env[i], std::max(i > 0 ? env[i - 1] : 0.0f, env[i + 1]) * 0.8f);
            count++;
        }
        if (count > 0 && sum / count > best) {
            best = sum / count;
            phase = start;
        }
    }
    return best;
}

double findBeat(const std::vector<float>& env, double guess, double& firstBeat) {
    firstBeat = 0;
    if (env.size() < 600) return 0;
    double mean = 0;
    for (float v : env) mean += v;
    mean /= env.size();
    if (mean <= 0) return 0;

    double lag = 0;
    if (guess > 0) lag = 6000.0 / guess;
    else {
        // Compare the music with itself, shifted: it matches best one beat later.
        double best = 0;
        for (int l = 33; l <= 86; l++) { // 180..70 beats per minute
            double sum = 0;
            for (int times = 1; times <= 4; times *= 2) {
                double part = 0;
                int n = static_cast<int>(env.size()) - l * times;
                for (int i = 0; i < n; i++) part += (env[i] - mean) * (env[i + l * times] - mean);
                if (n > 0) sum += part / n;
            }
            double bpm = 6000.0 / l;
            double likely = std::exp(-0.5 * std::pow(std::log2(bpm / 118.0) / 0.7, 2)); // most music is around this
            if (sum * likely > best) { best = sum * likely; lag = l; }
        }
        if (lag == 0) return 0;
    }
    double bestScore = 0, bestLag = lag, phase = 0;
    double width = guess > 0 ? 0.01 : 0.03;
    for (double l = lag * (1 - width); l <= lag * (1 + width); l += 0.02) {
        double p = 0;
        double s = beatScore(env, l, p);
        if (s > bestScore) { bestScore = s; bestLag = l; phase = p; }
    }
    if (bestScore < mean * 2.6) return 0; // no clear beat
    firstBeat = phase / 100.0;
    return 6000.0 / bestLag;
}

SongShape analyzeSong(const std::filesystem::path& file) {
    SongShape shape;
    const int rate = 12000; // enough to hear beats, and quick to go through
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 1, rate);
    ma_decoder decoder;
    if (ma_decoder_init_file(file.string().c_str(), &config, &decoder) != MA_SUCCESS) return shape;

    const int hop = rate / 100;
    std::vector<float> loud, peaks; // 100 values per second
    std::vector<float> block(hop);
    while (true) {
        ma_uint64 got = 0;
        ma_decoder_read_pcm_frames(&decoder, block.data(), hop, &got);
        if (got == 0) break;
        float sum = 0, peak = 0;
        for (ma_uint64 i = 0; i < got; i++) {
            sum += block[i] * block[i];
            peak = std::max(peak, std::fabs(block[i]));
        }
        loud.push_back(std::sqrt(sum / got));
        peaks.push_back(peak);
        if (got < static_cast<ma_uint64>(hop)) break;
    }
    ma_decoder_uninit(&decoder);
    if (loud.empty()) return shape;
    shape.length = loud.size() / 100.0;

    // --- silence at the start and end
    const float quiet = 0.003f;
    std::size_t first = 0, last = peaks.size();
    while (first < peaks.size() && peaks[first] < quiet) first++;
    while (last > first && peaks[last - 1] < quiet) last--;
    if (first == peaks.size()) first = 0, last = peaks.size(); // all silent
    shape.soundStart = first / 100.0;
    shape.soundEnd = last / 100.0;

    // --- the waveform, scaled so the loudest part fills the bar
    shape.wave.resize(SongShape::points);
    std::vector<float> wave(SongShape::points);
    float most = 1e-6f;
    for (int p = 0; p < SongShape::points; p++) {
        std::size_t from = loud.size() * p / SongShape::points;
        std::size_t to = std::max(from + 1, loud.size() * (p + 1) / SongShape::points);
        for (std::size_t i = from; i < to && i < loud.size(); i++) wave[p] += loud[i] / (to - from);
        most = std::max(most, wave[p]);
    }
    for (int p = 0; p < SongShape::points; p++) shape.wave[p] = static_cast<unsigned char>(std::clamp(std::pow(wave[p] / most, 1.2f) * 255.0f, 0.0f, 255.0f));

    // --- the beat: look at how much louder each moment is than the one before
    std::vector<float> rise(loud.size(), 0.0f);
    for (std::size_t i = 1; i < loud.size(); i++) rise[i] = std::max(0.0f, std::log(1 + loud[i] * 40) - std::log(1 + loud[i - 1] * 40));
    double phase = 0;
    std::size_t middle = loud.size() / 2;
    std::size_t from = middle > 3000 ? middle - 3000 : 0;
    double bpm = findBeat(std::vector<float>(rise.begin() + from, rise.begin() + std::min(loud.size(), middle + 3000)), 0, phase);
    if (bpm > 0 && last - first > 4000) {
        // The exact tempo and beat at both ends, where the transitions are.
        double startBeat = 0, endBeat = 0;
        double startBpm = findBeat(std::vector<float>(rise.begin() + first, rise.begin() + first + 2000), bpm, startBeat);
        double endBpm = findBeat(std::vector<float>(rise.begin() + last - 2000, rise.begin() + last), bpm, endBeat);
        if (startBpm > 0 && endBpm > 0 && std::fabs(startBpm / endBpm - 1) < 0.015) {
            shape.bpm = bpm;
            shape.firstBeat = first / 100.0 + startBeat;
            shape.lastBeat = (last - 2000) / 100.0 + endBeat;
        }
    }
    return shape;
}

// ------------------------------------------------------------------ cache + thread
void Analysis::open(const std::filesystem::path& file) {
    cacheFile = file;
    std::ifstream in(file);
    if (in) {
        nlohmann::json all = nlohmann::json::parse(in, nullptr, false);
        if (all.is_object()) {
            for (const auto& [key, j] : all.items()) {
                try {
                    SongShape s;
                    s.length = j.at("length");
                    s.soundStart = j.at("start");
                    s.soundEnd = j.at("end");
                    s.bpm = j.at("bpm");
                    s.firstBeat = j.at("firstBeat");
                    s.lastBeat = j.at("lastBeat");
                    s.wave = j.at("wave").get<std::vector<unsigned char>>();
                    if (s.wave.size() == SongShape::points) known[key] = std::move(s);
                }
                catch (const std::exception&) {
                }
            }
        }
    }
    thread = std::thread(&Analysis::worker, this);
}

Analysis::~Analysis() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
    }
    wake.notify_all();
    if (thread.joinable()) thread.join();
    save();
}

void Analysis::save() {
    if (!dirty || cacheFile.empty()) return;
    nlohmann::json all = nlohmann::json::object();
    for (const auto& [key, s] : known) {
        all[key] = { {"length", s.length}, {"start", s.soundStart}, {"end", s.soundEnd}, {"bpm", s.bpm},
                     {"firstBeat", s.firstBeat}, {"lastBeat", s.lastBeat}, {"wave", s.wave} };
    }
    std::filesystem::path partial = cacheFile;
    partial += ".part";
    {
        std::ofstream out(partial);
        out << all.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        if (!out) return;
    }
    std::error_code error;
    std::filesystem::rename(partial, cacheFile, error);
    dirty = false;
}

const SongShape* Analysis::get(const std::filesystem::path& song) {
    if (song.empty()) return nullptr;
    std::vector<std::pair<std::string, SongShape>> finished;
    {
        std::lock_guard<std::mutex> lock(mutex);
        finished.swap(done);
    }
    for (auto& [key, shape] : finished) {
        if (!shape.wave.empty()) known[key] = std::move(shape);
        dirty = true;
    }

    auto key = keys.find(song);
    if (key == keys.end()) {
        std::error_code error;
        auto size = std::filesystem::file_size(song, error);
        if (error) return nullptr;
        key = keys.emplace(song, song.filename().string() + "|" + std::to_string(size)).first;
    }
    auto it = known.find(key->second);
    if (it != known.end()) return &it->second;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (asked[key->second]) return nullptr;
        asked[key->second] = true;
        todo.emplace_back(song, key->second);
    }
    wake.notify_one();
    return nullptr;
}

void Analysis::worker() {
    while (true) {
        std::pair<std::filesystem::path, std::string> job;
        {
            std::unique_lock<std::mutex> lock(mutex);
            wake.wait(lock, [this] { return stopping || !todo.empty(); });
            if (stopping) return;
            job = todo.front();
            todo.pop_front();
        }
        SongShape shape = analyzeSong(job.first);
        std::lock_guard<std::mutex> lock(mutex);
        done.emplace_back(job.second, std::move(shape));
    }
}
