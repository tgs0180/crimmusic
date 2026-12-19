#include "Converter.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
    const double pi = 3.14159265358979323846;

    // Bessel function, needed for the "Kaiser" window below.
    double bessel(double x) {
        double sum = 1, term = 1;
        for (int k = 1; k < 40; k++) {
            term *= (x / (2 * k)) * (x / (2 * k));
            sum += term;
        }
        return sum;
    }
}

bool Converter::set(int fromRate, int toRate) {
    table.clear();
    if (fromRate <= 0 || toRate <= 0 || fromRate == toRate) return false;
    int same = std::gcd(fromRate, toRate);
    up = toRate / same;
    down = fromRate / same;
    if (up > 1000 || fromRate > toRate * 8) return false; // the table would get huge

    // Going down, tones that don't fit in the new rate have to be filtered out,
    // which takes more samples.
    double keep = std::min(1.0, static_cast<double>(toRate) / fromRate);
    int half = static_cast<int>(std::ceil(32 / keep));
    taps = half * 2;
    table.resize(static_cast<std::size_t>(up) * taps);
    const double sharpness = 9.0;
    for (int p = 0; p < up; p++) {
        float* weights = &table[static_cast<std::size_t>(p) * taps];
        double sum = 0;
        std::vector<double> exact(taps);
        for (int i = 0; i < taps; i++) {
            double x = i - (half - 1) - static_cast<double>(p) / up; // distance to the new sample
            double wave = x == 0 ? 1.0 : std::sin(pi * x * keep) / (pi * x * keep);
            double edge = x / half;
            double window = std::fabs(edge) >= 1 ? 0.0 : bessel(sharpness * std::sqrt(1 - edge * edge)) / bessel(sharpness);
            exact[i] = wave * window;
            sum += exact[i];
        }
        for (int i = 0; i < taps; i++) weights[i] = static_cast<float>(exact[i] / sum); // exactly as loud as before
    }
    start(0);
    return true;
}

std::int64_t Converter::converted(std::int64_t sourceFrames) const {
    return (sourceFrames * up + down - 1) / down;
}

std::int64_t Converter::start(std::int64_t frame) {
    std::int64_t middle = frame * down / up;
    phase = static_cast<int>(frame * down % up);
    std::int64_t first = middle - (taps / 2 - 1);
    in.clear();
    inAt = 0;
    if (first < 0) in.assign(static_cast<std::size_t>(-first) * 2, 0.0f); // silence before the song
    pushed = std::max<std::int64_t>(0, first);
    made = frame;
    left = -1;
    return pushed;
}

void Converter::push(const float* stereo, int frames) {
    if (inAt > 8192) {
        in.erase(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(inAt * 2));
        inAt = 0;
    }
    in.insert(in.end(), stereo, stereo + frames * 2);
    pushed += frames;
}

void Converter::finish() {
    if (left >= 0) return;
    left = std::max<std::int64_t>(0, converted(pushed) - made);
    in.insert(in.end(), static_cast<std::size_t>(taps) * 2, 0.0f); // silence after the song
}

int Converter::pull(float* stereo, int frames) {
    int n = 0;
    for (; n < frames && left != 0; n++) {
        if (in.size() / 2 < inAt + static_cast<std::size_t>(taps)) break;
        const float* weights = &table[static_cast<std::size_t>(phase) * taps];
        const float* source = &in[inAt * 2];
        float l = 0, r = 0;
        for (int i = 0; i < taps; i++) {
            l += source[i * 2] * weights[i];
            r += source[i * 2 + 1] * weights[i];
        }
        stereo[n * 2] = l;
        stereo[n * 2 + 1] = r;
        phase += down;
        inAt += static_cast<std::size_t>(phase / up);
        phase %= up;
        made++;
        if (left > 0) left--;
    }
    return n;
}
