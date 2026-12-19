#include "Deck.hpp"
#include <algorithm>
#include <cmath>

// ------------------------------------------------------------------ stretcher
void Stretcher::reset() {
    in.clear();
    out.clear();
    tail.clear();
    outAt = 0;
    skipRest = 0;
    started = false;
}

// How much sound one step uses. (At high speeds it jumps further than one piece.)
int Stretcher::needed(double tempo) {
    return std::max(sequence + search, static_cast<int>(tempo * (sequence - overlap)) + 2);
}

int Stretcher::missing(double tempo) const {
    return std::max(0, needed(tempo) - waitingIn());
}

void Stretcher::process(double tempo) {
    if (outAt > 48000) {
        out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(outAt * 2));
        outAt = 0;
    }
    while (waitingIn() >= needed(tempo)) {
        int offset = 0;
        if (started) {
            // Where does the next piece fit best onto the end of the last one?
            auto score = [&](int at) {
                double match = 0, energy = 1e-9;
                for (int i = 0; i < overlap; i += 3) {
                    double a = tail[i * 2] + tail[i * 2 + 1];
                    double b = in[(at + i) * 2] + in[(at + i) * 2 + 1];
                    match += a * b;
                    energy += b * b;
                }
                return match / std::sqrt(energy);
            };
            double best = -1e30;
            for (int at = 0; at < search; at += 6) {
                double s = score(at);
                if (s > best) { best = s; offset = at; }
            }
            for (int at = std::max(0, offset - 5); at < std::min(search, offset + 6); at++) {
                double s = score(at);
                if (s > best) { best = s; offset = at; }
            }
            for (int i = 0; i < overlap; i++) {
                float t = static_cast<float>(i) / overlap;
                for (int ch = 0; ch < 2; ch++) out.push_back(tail[i * 2 + ch] * (1 - t) + in[(offset + i) * 2 + ch] * t);
            }
            out.insert(out.end(), in.begin() + (offset + overlap) * 2, in.begin() + (offset + sequence - overlap) * 2);
        }
        else {
            out.insert(out.end(), in.begin(), in.begin() + (sequence - overlap) * 2);
            started = true;
        }
        tail.assign(in.begin() + (offset + sequence - overlap) * 2, in.begin() + (offset + sequence) * 2);
        double skip = tempo * (sequence - overlap) + skipRest;
        int whole = static_cast<int>(skip);
        skipRest = skip - whole;
        in.erase(in.begin(), in.begin() + std::min<std::ptrdiff_t>(whole * 2, static_cast<std::ptrdiff_t>(in.size())));
    }
}

int Stretcher::pull(float* stereo, int frames) {
    int n = std::min(frames, waitingOut());
    std::copy_n(out.begin() + static_cast<std::ptrdiff_t>(outAt * 2), n * 2, stereo);
    outAt += static_cast<std::size_t>(n);
    return n;
}

// ------------------------------------------------------------------ deck
Deck::~Deck() {
    if (ready) ma_decoder_uninit(&decoder);
}

bool Deck::open(const std::filesystem::path& file) {
    auto start = [&](ma_uint32 rate) {
        ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 2, rate);
        config.seekPointCount = 200; // jump quickly to any place in an MP3
#ifdef _WIN32
        ready = ma_decoder_init_file_w(file.c_str(), &config, &decoder) == MA_SUCCESS;
#else
        ready = ma_decoder_init_file(file.c_str(), &config, &decoder) == MA_SUCCESS;
#endif
        return ready;
    };
    if (!start(0)) return false; // 0 = the rate of the file itself
    if (decoder.outputSampleRate != audioRate && !converter.set(static_cast<int>(decoder.outputSampleRate), audioRate)) {
        // A very unusual rate: miniaudio can convert everything, only less nicely.
        ma_decoder_uninit(&decoder);
        if (!start(audioRate)) return false;
    }
    path = file;
    ma_uint64 frames = 0;
    ma_decoder_get_length_in_pcm_frames(&decoder, &frames);
    total = converter.used() ? static_cast<std::uint64_t>(converter.converted(static_cast<std::int64_t>(frames))) : frames;
    return true;
}

int Deck::decode(float* stereo, int frames) {
    ma_uint64 got = 0;
    if (!converter.used()) {
        ma_decoder_read_pcm_frames(&decoder, stereo, static_cast<ma_uint64>(frames), &got);
        return static_cast<int>(got);
    }
    int made = 0;
    while (true) {
        made += converter.pull(stereo + made * 2, frames - made);
        if (made == frames || converter.finished()) return made;
        float block[1024 * 2];
        ma_decoder_read_pcm_frames(&decoder, block, 1024, &got);
        converter.push(block, static_cast<int>(got));
        if (got < 1024) converter.finish();
    }
}

bool Deck::fill(int frames) {
    if (rawAt > 8192) {
        raw.erase(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(rawAt * 2));
        rawAt = 0;
    }
    while (!sourceEnded && static_cast<int>(raw.size() / 2 - rawAt) < frames) {
        const int chunk = 2048;
        std::size_t old = raw.size();
        raw.resize(old + chunk * 2);
        int got = decode(raw.data() + old, chunk);
        raw.resize(old + static_cast<std::size_t>(got) * 2);
        readAt += static_cast<std::uint64_t>(got);
        if (got < chunk) sourceEnded = true;
    }
    return static_cast<int>(raw.size() / 2 - rawAt) >= frames;
}

int Deck::resample(float* stereo, int frames, double ratio) {
    if (ratio == 1.0 && part == 0.0) {
        fill(frames);
        int n = std::min(frames, static_cast<int>(raw.size() / 2 - rawAt));
        std::copy_n(raw.begin() + static_cast<std::ptrdiff_t>(rawAt * 2), n * 2, stereo);
        rawAt += static_cast<std::size_t>(n);
        return n;
    }
    fill(static_cast<int>(frames * ratio) + 4);
    int have = static_cast<int>(raw.size() / 2 - rawAt);
    int made = 0;
    double at = part;
    const float* source = raw.data() + rawAt * 2;
    for (; made < frames; made++) {
        int i = static_cast<int>(at);
        if (i >= have) break;
        float t = static_cast<float>(at - i);
        for (int ch = 0; ch < 2; ch++) {
            // a smooth curve through four neighbouring samples
            auto sample = [&](int k) { return source[std::clamp(k, 0, have - 1) * 2 + ch]; };
            float y0 = sample(i - 1), y1 = sample(i), y2 = sample(i + 1), y3 = sample(i + 2);
            float a = 0.5f * (y2 - y0);
            float b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            float c = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            stereo[made * 2 + ch] = ((c * t + b) * t + a) * t + y1;
        }
        at += ratio;
    }
    int whole = std::min(static_cast<int>(at), have);
    part = ratio == 1.0 ? 0.0 : at - whole;
    rawAt += static_cast<std::size_t>(whole);
    return made;
}

int Deck::read(float* stereo, int frames, double speed, bool keepPitch) {
    if (done) return 0;
    double ratio = keepPitch ? 1.0 : speed;
    double tempo = (keepPitch ? speed : 1.0) * match;
    lastRatio = ratio;
    lastTempo = tempo;

    int made = 0;
    if (tempo == 1.0 && !stretcher.used()) made = resample(stereo, frames, ratio);
    else {
        float block[1024 * 2];
        bool flushed = false;
        while (made < frames) {
            made += stretcher.pull(stereo + made * 2, frames - made);
            if (made == frames) break;
            int need = stretcher.missing(tempo);
            while (need > 0) {
                int got = resample(block, std::min(need, 1024), ratio);
                if (got == 0) break;
                stretcher.push(block, got);
                need -= got;
            }
            if (need > 0) {
                // The song is over: push silence to get the last bit out.
                if (stretcher.waitingIn() == 0 || flushed) break;
                flushed = true;
                std::vector<float> silence(static_cast<std::size_t>(need) * 2, 0.0f);
                stretcher.push(silence.data(), need);
                stretcher.process(tempo);
                made += stretcher.pull(stereo + made * 2, frames - made);
                done = true;
                break;
            }
            stretcher.process(tempo);
        }
    }
    if (made < frames) done = true;
    shape(stereo, made);

    if (matchHold > 0) matchHold -= made;
    else if (match != 1.0) {
        match += matchStep * made;
        if ((matchStep > 0) == (match > 1.0)) { match = 1.0; matchStep = 0; }
    }
    return made;
}

void Deck::shape(float* stereo, int frames) {
    if (bassNow != bassGoal || bassNow != 0) {
        if (bassWait > 0) bassWait -= frames;
        else if (bassNow != bassGoal) {
            float step = bassStep * frames;
            bassNow = std::fabs(bassGoal - bassNow) <= std::fabs(step) ? bassGoal : bassNow + step;
        }
        bass.set(Biquad::Type::LowShelf, 200.0f, bassNow, 0.7f, audioRate);
        bass.process(stereo, frames);
    }
    if (gain == 1.0f && fadeStep == 0.0f) return;
    for (int i = 0; i < frames; i++) {
        gain = std::clamp(gain + fadeStep, 0.0f, 1.0f);
        float g = std::sin(gain * 1.5707963f); // equal power: two songs fading over each other stay equally loud
        stereo[i * 2] *= g;
        stereo[i * 2 + 1] *= g;
    }
    if (gain == 1.0f) fadeStep = 0;
    if (fadedOut()) done = true;
}

void Deck::seek(double seconds) {
    auto frame = static_cast<ma_uint64>(std::max(0.0, seconds) * audioRate);
    if (total > 0) frame = std::min<ma_uint64>(frame, total);
    ma_decoder_seek_to_pcm_frame(&decoder, converter.used() ? static_cast<ma_uint64>(converter.start(static_cast<std::int64_t>(frame))) : frame);
    readAt = frame;
    raw.clear();
    rawAt = 0;
    part = 0;
    stretcher.reset();
    sourceEnded = false;
    done = false;
}

void Deck::skipQuietStart(double most) {
    const float quiet = 0.003f; // about -50 dB
    const int limit = static_cast<int>(most * audioRate);
    int skipped = 0;
    while (skipped < limit) {
        if (!fill(480)) return;
        for (int i = 0; i < 480; i++) {
            const float* s = raw.data() + (rawAt + i) * 2;
            if (std::fabs(s[0]) > quiet || std::fabs(s[1]) > quiet) {
                rawAt += static_cast<std::size_t>(std::max(0, i - 48));
                return;
            }
        }
        rawAt += 480;
        skipped += 480;
    }
}

double Deck::position() const {
    double waiting = static_cast<double>(raw.size() / 2 - rawAt);
    waiting += stretcher.waitingIn() * lastRatio + stretcher.waitingOut() * lastRatio * lastTempo;
    return std::max(0.0, (static_cast<double>(readAt) - waiting) / audioRate);
}

void Deck::fadeIn(double seconds) {
    gain = 0;
    fadeStep = static_cast<float>(1.0 / std::max(1.0, seconds * audioRate));
}

void Deck::fadeOut(double seconds) {
    fadeStep = static_cast<float>(-1.0 / std::max(1.0, seconds * audioRate));
}

void Deck::matchTempo(double factor, double holdSeconds, double backSeconds) {
    match = factor;
    matchHold = static_cast<std::int64_t>(holdSeconds * audioRate);
    matchStep = (1.0 - factor) / std::max(1.0, backSeconds * audioRate);
}

void Deck::bassTo(float decibels, double seconds, double waitSeconds) {
    bassGoal = decibels;
    bassStep = static_cast<float>((decibels - bassNow) / std::max(1.0, seconds * audioRate));
    bassWait = static_cast<std::int64_t>(waitSeconds * audioRate);
}
