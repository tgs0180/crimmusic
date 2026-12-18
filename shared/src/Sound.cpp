#include "Sound.hpp"
#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>

namespace {
    const float pi = 3.14159265358979f;
}

// ------------------------------------------------------------------ settings
const std::array<float, SoundSettings::bandCount>& SoundSettings::bandFrequencies() {
    static const std::array<float, bandCount> bands = { 31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
    return bands;
}

bool SoundSettings::operator==(const SoundSettings& o) const {
    return bassBoost == o.bassBoost && bass == o.bass && mid == o.mid && treble == o.treble && eq == o.eq && reverb == o.reverb &&
           echo == o.echo && around == o.around && speed == o.speed && keepPitch == o.keepPitch && limiter == o.limiter;
}

bool SoundSettings::isFlat() const {
    SoundSettings flat;
    flat.keepPitch = keepPitch; // these two change nothing by themselves
    flat.limiter = limiter;
    return *this == flat;
}

void SoundSettings::clamp() {
    auto limit = [](float& v, float low, float high, float normal) { v = std::isfinite(v) ? std::clamp(v, low, high) : normal; };
    limit(bassBoost, 0, 1, 0);
    limit(bass, -12, 12, 0);
    limit(mid, -12, 12, 0);
    limit(treble, -12, 12, 0);
    for (float& band : eq) limit(band, -12, 12, 0);
    limit(reverb, 0, 1, 0);
    limit(echo, 0, 1, 0);
    limit(around, 0, 1, 0);
    limit(speed, 0.5f, 2.0f, 1);
}

const std::vector<std::pair<std::string, SoundSettings>>& SoundSettings::builtInPresets() {
    static const std::vector<std::pair<std::string, SoundSettings>> presets = [] {
        std::vector<std::pair<std::string, SoundSettings>> list;
        auto add = [&](const char* name, auto change) {
            SoundSettings s;
            change(s);
            list.emplace_back(name, s);
        };
        using S = SoundSettings;
        add("Normal", [](S&) {});
        add("Bass boost", [](S& s) { s.bassBoost = 0.6f; });
        add("Mega bass", [](S& s) { s.bassBoost = 1.0f; s.bass = 3; });
        add("Slowed + reverb", [](S& s) { s.speed = 0.85f; s.keepPitch = false; s.reverb = 0.45f; s.bassBoost = 0.2f; });
        add("Nightcore", [](S& s) { s.speed = 1.25f; s.keepPitch = false; s.treble = 1.5f; });
        add("8D", [](S& s) { s.around = 0.9f; s.reverb = 0.2f; });
        add("Rock", [](S& s) { s.eq = { 4, 3, 2, 0, -1, -1, 1, 2, 3, 3 }; });
        add("Pop", [](S& s) { s.eq = { -1, 0, 1, 2, 3, 3, 2, 1, 0, 0 }; });
        add("Hip-hop", [](S& s) { s.eq = { 5, 5, 3, 1, -1, -1, 0, 1, 2, 2 }; });
        add("Electronic", [](S& s) { s.eq = { 4, 4, 2, 0, -2, 0, 1, 2, 3, 4 }; });
        add("Vocals", [](S& s) { s.eq = { -4, -3, -2, 0, 2, 4, 4, 2, 0, -1 }; });
        add("Concert hall", [](S& s) { s.reverb = 0.6f; });
        return list;
    }();
    return presets;
}

nlohmann::json soundToJson(const SoundSettings& s) {
    return { {"bassBoost", s.bassBoost}, {"bass", s.bass}, {"mid", s.mid}, {"treble", s.treble}, {"eq", s.eq},
             {"reverb", s.reverb}, {"echo", s.echo}, {"around", s.around}, {"speed", s.speed},
             {"keepPitch", s.keepPitch}, {"limiter", s.limiter} };
}

SoundSettings soundFromJson(const nlohmann::json& j) {
    SoundSettings s;
    if (!j.is_object()) return s;
    auto number = [&](const char* key, float& out) {
        auto it = j.find(key);
        if (it != j.end() && it->is_number()) out = it->get<float>();
    };
    auto boolean = [&](const char* key, bool& out) {
        auto it = j.find(key);
        if (it != j.end() && it->is_boolean()) out = it->get<bool>();
    };
    number("bassBoost", s.bassBoost);
    number("bass", s.bass);
    number("mid", s.mid);
    number("treble", s.treble);
    number("reverb", s.reverb);
    number("echo", s.echo);
    number("around", s.around);
    number("speed", s.speed);
    boolean("keepPitch", s.keepPitch);
    boolean("limiter", s.limiter);
    auto eq = j.find("eq");
    if (eq != j.end() && eq->is_array()) {
        for (std::size_t i = 0; i < eq->size() && i < s.eq.size(); i++) if ((*eq)[i].is_number()) s.eq[i] = (*eq)[i].get<float>();
    }
    s.clamp();
    return s;
}

// ------------------------------------------------------------------ filter
void Biquad::set(Type type, float frequency, float gainDb, float q, float sampleRate) {
    active = std::fabs(gainDb) > 0.01f;
    if (!active) {
        b0 = 1;
        b1 = b2 = a1 = a2 = 0;
        return;
    }
    float A = std::pow(10.0f, gainDb / 40.0f);
    float w = 2.0f * pi * std::min(frequency, sampleRate * 0.45f) / sampleRate;
    float c = std::cos(w);
    float alpha = std::sin(w) / (2.0f * q);
    float root = 2.0f * std::sqrt(A) * alpha;
    float a0 = 1;
    switch (type) {
        case Type::Peak:
            b0 = 1 + alpha * A; b1 = -2 * c; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * c; a2 = 1 - alpha / A;
            break;
        case Type::LowShelf:
            b0 = A * ((A + 1) - (A - 1) * c + root); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - root);
            a0 = (A + 1) + (A - 1) * c + root; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - root;
            break;
        case Type::HighShelf:
            b0 = A * ((A + 1) + (A - 1) * c + root); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - root);
            a0 = (A + 1) - (A - 1) * c + root; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - root;
            break;
    }
    b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
}

void Biquad::process(float* stereo, int frames) {
    if (!active && z[0] == 0 && z[1] == 0 && z[2] == 0 && z[3] == 0) return;
    for (int ch = 0; ch < 2; ch++) {
        float z1 = z[ch * 2], z2 = z[ch * 2 + 1];
        for (int i = 0; i < frames; i++) {
            float in = stereo[i * 2 + ch];
            float out = b0 * in + z1;
            z1 = b1 * in - a1 * out + z2;
            z2 = b2 * in - a2 * out;
            stereo[i * 2 + ch] = out;
        }
        if (std::fabs(z1) < 1e-12f) z1 = 0;
        if (std::fabs(z2) < 1e-12f) z2 = 0;
        z[ch * 2] = z1;
        z[ch * 2 + 1] = z2;
    }
}

// ------------------------------------------------------------------ effects
Effects::Effects(float sampleRate) : rate(sampleRate) {
    // The classic "Freeverb" delay lengths, tuned for 44.1 kHz.
    const int combLengths[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
    const int allPassLengths[4] = { 556, 441, 341, 225 };
    for (int ch = 0; ch < 2; ch++) {
        for (int i = 0; i < 8; i++) combs[ch][i].buffer.assign(static_cast<std::size_t>((combLengths[i] + ch * 23) * rate / 44100.0f), 0.0f);
        for (int i = 0; i < 4; i++) allPasses[ch][i].buffer.assign(static_cast<std::size_t>((allPassLengths[i] + ch * 23) * rate / 44100.0f), 0.0f);
    }
    echoBuffer.assign(static_cast<std::size_t>(rate * 0.34f) * 2, 0.0f);
    aroundBuffer.assign(128 * 2, 0.0f);
    int look = static_cast<int>(rate * 0.005f);
    limitBuffer.assign(look * 2, 0.0f);
    limitPeaks.assign(look, 0.0f);
}

void Effects::set(const SoundSettings& wanted) {
    target = wanted;
    target.clamp();
}

void Effects::process(float* stereo, int frames) {
    while (frames > 0) {
        int n = std::min(frames, 128);
        processBlock(stereo, n);
        stereo += n * 2;
        frames -= n;
    }
}

void Effects::updateFilters() {
    int f = 0;
    const auto& bands = SoundSettings::bandFrequencies();
    for (int i = 0; i < SoundSettings::bandCount; i++) filters[f++].set(Biquad::Type::Peak, bands[i], now.eq[i], 1.1f, rate);
    filters[f++].set(Biquad::Type::LowShelf, 85.0f, now.bassBoost * 13.0f, 0.8f, rate);
    filters[f++].set(Biquad::Type::Peak, 52.0f, now.bassBoost * 3.0f, 1.0f, rate);
    filters[f++].set(Biquad::Type::LowShelf, 180.0f, now.bass, 0.7f, rate);
    filters[f++].set(Biquad::Type::Peak, 1000.0f, now.mid, 0.6f, rate);
    filters[f++].set(Biquad::Type::HighShelf, 5000.0f, now.treble, 0.7f, rate);
}

void Effects::processBlock(float* stereo, int frames) {
    // Move every knob a bit closer to where it should be.
    bool moved = filtersDirty;
    auto glide = [&](float& value, float goal) {
        if (value == goal) return false;
        value += (goal - value) * 0.12f;
        if (std::fabs(goal - value) < 0.002f) value = goal;
        return true;
    };
    moved |= glide(now.bassBoost, target.bassBoost);
    moved |= glide(now.bass, target.bass);
    moved |= glide(now.mid, target.mid);
    moved |= glide(now.treble, target.treble);
    for (int i = 0; i < SoundSettings::bandCount; i++) moved |= glide(now.eq[i], target.eq[i]);
    glide(now.reverb, target.reverb);
    glide(now.echo, target.echo);
    glide(now.around, target.around);
    glide(limitOn, target.limiter ? 1.0f : 0.0f);
    if (moved) {
        updateFilters();
        filtersDirty = false;
    }

    for (Biquad& filter : filters) filter.process(stereo, frames);
    runEcho(stereo, frames);
    runReverb(stereo, frames);
    runAround(stereo, frames);
    runLimiter(stereo, frames);
}

void Effects::runReverb(float* stereo, int frames) {
    if (now.reverb <= 0.0f && target.reverb <= 0.0f) {
        // (clear the tail once, so old sound doesn't pop up when it's turned on again)
        if (combs[0][0].low != 0.0f) {
            for (auto& side : combs) for (Comb& c : side) { std::fill(c.buffer.begin(), c.buffer.end(), 0.0f); c.low = 0; }
            for (auto& side : allPasses) for (AllPass& a : side) std::fill(a.buffer.begin(), a.buffer.end(), 0.0f);
        }
        return;
    }
    const float room = 0.76f + 0.19f * now.reverb;
    const float damp = 0.35f;
    const float wet = now.reverb * 0.95f;
    const float dry = 1.0f - 0.35f * now.reverb;
    for (int i = 0; i < frames; i++) {
        float in = (stereo[i * 2] + stereo[i * 2 + 1]) * 0.015f;
        float out[2];
        for (int ch = 0; ch < 2; ch++) {
            float sum = 0;
            for (Comb& c : combs[ch]) {
                float y = c.buffer[c.at];
                c.low = y * (1 - damp) + c.low * damp + 1e-18f;
                c.buffer[c.at] = in + c.low * room;
                if (++c.at == static_cast<int>(c.buffer.size())) c.at = 0;
                sum += y;
            }
            for (AllPass& a : allPasses[ch]) {
                float y = a.buffer[a.at];
                a.buffer[a.at] = sum + y * 0.5f;
                if (++a.at == static_cast<int>(a.buffer.size())) a.at = 0;
                sum = y - sum;
            }
            out[ch] = sum;
        }
        stereo[i * 2] = stereo[i * 2] * dry + (out[0] * 0.85f + out[1] * 0.15f) * wet * 2.0f;
        stereo[i * 2 + 1] = stereo[i * 2 + 1] * dry + (out[1] * 0.85f + out[0] * 0.15f) * wet * 2.0f;
    }
}

void Effects::runEcho(float* stereo, int frames) {
    int length = static_cast<int>(echoBuffer.size() / 2);
    bool on = now.echo > 0.0f || target.echo > 0.0f;
    for (int i = 0; i < frames; i++) {
        float* spot = &echoBuffer[echoAt * 2];
        if (on) {
            float l = spot[0], r = spot[1];
            // left echoes come back on the right and the other way round
            spot[0] = stereo[i * 2] * 0.8f + r * now.echo * 0.6f;
            spot[1] = stereo[i * 2 + 1] * 0.8f + l * now.echo * 0.6f;
            stereo[i * 2] += l * now.echo * 0.6f;
            stereo[i * 2 + 1] += r * now.echo * 0.6f;
        }
        else spot[0] = spot[1] = 0.0f;
        if (++echoAt == length) echoAt = 0;
    }
}

// "8D": the music slowly circles around your head. The ear that's further away
// hears it a little quieter, duller and up to 0.6 ms later, like in real life.
void Effects::runAround(float* stereo, int frames) {
    bool on = now.around > 0.0f || target.around > 0.0f;
    const int size = 128;
    for (int i = 0; i < frames; i++) {
        aroundBuffer[aroundAt * 2] = stereo[i * 2];
        aroundBuffer[aroundAt * 2 + 1] = stereo[i * 2 + 1];
        if (on) {
            float pan = static_cast<float>(std::sin(aroundPhase)); // -1 = left, 1 = right
            float front = static_cast<float>(std::cos(aroundPhase));
            aroundPhase += 2.0 * pi / (rate * 9.0); // once around in 9 seconds
            if (aroundPhase > 2.0 * pi) aroundPhase -= 2.0 * pi;
            float out[2];
            for (int ch = 0; ch < 2; ch++) {
                float away = ch == 0 ? pan : -pan;          // 1 = the sound is on the other side
                float delay = std::max(0.0f, away) * 0.0006f * rate;
                int whole = static_cast<int>(delay);
                float part = delay - whole;
                auto at = [&](int back, int side) { return aroundBuffer[((aroundAt - back + size) % size) * 2 + side]; };
                auto mixed = [&](int back) { return at(back, ch) * 0.35f + (at(back, 0) + at(back, 1)) * 0.325f; };
                float sample = mixed(whole) * (1 - part) + mixed(whole + 1) * part;
                float dull = std::max(0.0f, away) * 0.55f + std::max(0.0f, -front) * 0.15f;
                aroundLow[ch] += (sample - aroundLow[ch]) * 0.18f;
                sample = sample * (1 - dull) + aroundLow[ch] * dull;
                out[ch] = sample * (1.0f - 0.62f * (0.5f + 0.5f * away)) * 1.3f;
            }
            for (int ch = 0; ch < 2; ch++) stereo[i * 2 + ch] = stereo[i * 2 + ch] * (1 - now.around) + out[ch] * now.around;
        }
        if (++aroundAt == size) aroundAt = 0;
    }
}

void Effects::runLimiter(float* stereo, int frames) {
    const float ceiling = 0.97f;
    const int look = static_cast<int>(limitPeaks.size());
    const float release = 1.0f - std::exp(-1.0f / (rate * 0.12f));
    for (int i = 0; i < frames; i++) {
        float l = stereo[i * 2], r = stereo[i * 2 + 1];
        limitPeaks[limitAt] = std::max(std::fabs(l), std::fabs(r));
        float outL = limitBuffer[limitAt * 2], outR = limitBuffer[limitAt * 2 + 1];
        limitBuffer[limitAt * 2] = l;
        limitBuffer[limitAt * 2 + 1] = r;
        if (++limitAt == look) limitAt = 0;

        // For every peak that's coming up: how fast must we turn down to be in time?
        float peak = limitPeaks[(limitAt + look - 1) % look];
        if (peak > ceiling) {
            float wanted = ceiling / peak;
            if (wanted < limitTarget) {
                limitTarget = wanted;
                limitStep = std::max(limitStep, (limitGain - wanted) / (look - 1));
            }
            limitHold = look + static_cast<int>(rate * 0.01f);
        }
        if (limitGain > limitTarget) limitGain = std::max(limitTarget, limitGain - limitStep);
        else if (limitHold > 0) limitHold--;
        else {
            limitStep = 0;
            limitTarget = 1.0f;
            limitGain += (1.0f - limitGain) * release;
        }
        float gain = 1.0f + (limitGain - 1.0f) * limitOn;
        float bound = limitOn > 0.5f ? ceiling + 0.03f : 4.0f;
        stereo[i * 2] = std::clamp(outL * gain, -bound, bound);
        stereo[i * 2 + 1] = std::clamp(outR * gain, -bound, bound);
    }
}
