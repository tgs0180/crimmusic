#include "Player.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>

namespace {
    const int ringFrames = 8192;  // mixed ahead: about 0.17 seconds
    const int blockFrames = 512;
    const std::size_t tapSize = 32768;
}

bool Player::init() {
    // On iPhone the audio session needs the "playback" category. That makes
    // music keep playing when the screen locks and ignore the silent switch.
    // (Other systems ignore this setting.)
    ma_context_config contextConfig = ma_context_config_init();
    contextConfig.coreaudio.sessionCategory = ma_ios_session_category_playback;
    contextConfig.pulse.pApplicationName = "crimmusic";
    if (ma_context_init(NULL, 0, &contextConfig, &context) != MA_SUCCESS) {
        std::cerr << "ERROR: failed to start audio context\n";
        return false;
    }
    contextReady = true;
    if (ma_pcm_rb_init(ma_format_f32, 2, ringFrames, NULL, NULL, &ring) != MA_SUCCESS) return false;
    ringReady = true;
    effects = std::make_unique<Effects>(static_cast<float>(audioRate));
    tap.assign(tapSize, 0.0f);

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = audioRate;
    config.dataCallback = onAudio;
    config.pUserData = this;
    if (ma_device_init(&context, &config, &device) != MA_SUCCESS) {
        std::cerr << "ERROR: failed to open the audio device\n";
        return false;
    }
    deviceReady = true;
    thread = std::thread(&Player::mixer, this);
    if (ma_device_start(&device) != MA_SUCCESS) {
        std::cerr << "ERROR: failed to start the audio device\n";
        return false;
    }
    return true;
}

Player::~Player() {
    quit = true;
    if (thread.joinable()) thread.join();
    if (deviceReady) ma_device_uninit(&device);
    if (ringReady) ma_pcm_rb_uninit(&ring);
    if (contextReady) ma_context_uninit(&context);
}

// ------------------------------------------------------------------ the sound card asks for audio
void Player::onAudio(ma_device* device, void* output, const void*, ma_uint32 frames) {
    static_cast<Player*>(device->pUserData)->fillOutput(static_cast<float*>(output), static_cast<int>(frames));
}

void Player::fillOutput(float* stereo, int frames) {
    std::fill_n(stereo, frames * 2, 0.0f);
    if (flush.exchange(false)) ma_pcm_rb_seek_read(&ring, ma_pcm_rb_available_read(&ring));

    const bool on = playing;
    const float step = 1.0f / (audioRate * (fades ? 0.22f : 0.008f));
    if (!on && pauseGain <= 0.0f) return; // paused: leave what's in the ring for later

    int made = 0;
    while (made < frames) {
        ma_uint32 count = static_cast<ma_uint32>(frames - made);
        void* data = nullptr;
        if (ma_pcm_rb_acquire_read(&ring, &count, &data) != MA_SUCCESS || count == 0) break;
        const float* source = static_cast<const float*>(data);
        ma_uint32 used = 0;
        for (; used < count; used++) {
            pauseGain = std::clamp(pauseGain + (on ? step : -step), 0.0f, 1.0f);
            if (!on && pauseGain <= 0.0f) break;
            outGain += (loudness * sleepGain - outGain) * 0.002f; // volume changes without crackling
            float gain = pauseGain * pauseGain * outGain;
            stereo[(made + used) * 2] = source[used * 2] * gain;
            stereo[(made + used) * 2 + 1] = source[used * 2 + 1] * gain;
        }
        ma_pcm_rb_commit_read(&ring, used);
        made += static_cast<int>(used);
        if (used < count) break;
    }
}

// ------------------------------------------------------------------ mixing (on our own thread)
void Player::mixer() {
    std::vector<float> block(blockFrames * 2);
    while (!quit) {
        if (ma_pcm_rb_available_write(&ring) < static_cast<ma_uint32>(blockFrames)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(playing ? 8 : 25));
            continue;
        }
        int made = 0;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (main && !ended) made = mix(block.data(), blockFrames);
        }
        if (made == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(playing ? 8 : 25));
            continue;
        }
        for (int done = 0; done < made;) {
            ma_uint32 count = static_cast<ma_uint32>(made - done);
            void* data = nullptr;
            if (ma_pcm_rb_acquire_write(&ring, &count, &data) != MA_SUCCESS || count == 0) break;
            std::copy_n(block.data() + done * 2, count * 2, static_cast<float*>(data));
            ma_pcm_rb_commit_write(&ring, count);
            done += static_cast<int>(count);
        }
    }
}

// Starts the prepared song; the current one fades out or is already over.
void Player::startNext() {
    DeckPtr old = std::move(main);
    main = std::move(nextDeck);
    if (nextPlan.blend > 0 && !old->ended()) {
        // (the fade is counted in what you hear, and the song may play faster)
        double seconds = nextPlan.blend / sound.speed;
        main->fadeIn(seconds);
        old->fadeOut(seconds);
        if (nextPlan.tempo != 1.0) main->matchTempo(nextPlan.tempo, seconds, 8.0);
        if (nextPlan.swapBass) {
            main->bassFrom(-24.0f);
            main->bassTo(0.0f, seconds * 0.15, seconds * 0.45); // the bass moves from the old song to this one
            old->bassTo(-24.0f, seconds * 0.15, seconds * 0.45);
        }
        leaving.push_back(std::move(old));
    }
    nextPlan = NextSong{};
    advanced++;
    totalSeconds = static_cast<float>(main->length());
}

int Player::mix(float* stereo, int frames) {
    std::fill_n(stereo, frames * 2, 0.0f);
    float part[blockFrames * 2];
    int made = 0;
    while (made < frames) {
        int want = frames - made;
        if (nextDeck && nextPlan.startAt >= 0) {
            // Stop exactly where the next song has to start.
            double left = (nextPlan.startAt - main->position()) * audioRate / sound.speed;
            if (left < 1.0) {
                startNext();
                continue;
            }
            want = std::min(want, static_cast<int>(left));
        }
        int got = main->read(part, want, sound.speed, sound.keepPitch);
        for (int i = 0; i < got * 2; i++) stereo[made * 2 + i] += part[i];
        made += got;
        if (main->ended()) {
            if (!nextDeck) break;
            startNext();
        }
    }

    bool more = made > 0;
    for (DeckPtr& deck : leaving) {
        int got = deck->read(part, frames, sound.speed, sound.keepPitch);
        for (int i = 0; i < got * 2; i++) stereo[i] += part[i];
        more |= got > 0;
    }
    leaving.erase(std::remove_if(leaving.begin(), leaving.end(), [](const DeckPtr& d) { return d->ended(); }), leaving.end());

    if (ghostAt < ghost.size()) {
        std::size_t n = std::min(ghost.size() - ghostAt, static_cast<std::size_t>(frames) * 2);
        for (std::size_t i = 0; i < n; i++) stereo[i] += ghost[ghostAt + i] * (1.0f - static_cast<float>(ghostAt + i) / ghost.size());
        ghostAt += n;
    }

    atSecond = static_cast<float>(main->position());
    if (!more) {
        // Nothing left to play; finished once the sound card has played it all.
        if (ma_pcm_rb_available_read(&ring) == 0) ended = true;
        return 0;
    }
    effects->process(stereo, frames);
    {
        std::lock_guard<std::mutex> lock(tapMutex);
        for (int i = 0; i < frames; i++) tap[tapAt++ % tapSize] = (stereo[i * 2] + stereo[i * 2 + 1]) * 0.5f;
    }
    return frames;
}

// ------------------------------------------------------------------ controls
Player::DeckPtr Player::openDeck(const std::filesystem::path& file) const {
    auto deck = std::make_unique<Deck>();
    if (!deck->open(file)) {
        std::cerr << "Failed loading " << file << "\n";
        return nullptr;
    }
    return deck;
}

void Player::wake() {
    // Another app (e.g. TikTok) can interrupt our audio. iOS then stops the
    // whole audio device, so turn it back on. Does nothing if it's running.
    if (deviceReady) ma_device_start(&device);
}

void Player::replaceDeck(DeckPtr deck, bool start) {
    std::lock_guard<std::mutex> lock(mutex);
    leaving.clear();
    if (main && playing && !ended && start) {
        double seconds = fades ? 0.35 : 0.01;
        main->fadeOut(seconds);
        leaving.push_back(std::move(main));
        deck->fadeIn(fades ? 0.12 : 0.005);
    }
    else flush = true;
    nextDeck.reset();
    nextPlan = NextSong{};
    main = std::move(deck);
    ghost.clear();
    ended = false;
    advanced = 0;
    atSecond = static_cast<float>(main->position());
    totalSeconds = static_cast<float>(main->length());
    playing = start;
}

bool Player::play(const std::filesystem::path& file) {
    DeckPtr deck = openDeck(file);
    if (!deck) {
        stop();
        return false;
    }
    if (skipSilence) deck->skipQuietStart(12.0);
    replaceDeck(std::move(deck), true);
    current = file;
    upcoming = NextSong{};
    wake();
    return true;
}

bool Player::load(const std::filesystem::path& file, float position) {
    DeckPtr deck = openDeck(file);
    if (!deck) return false;
    if (position > 0.0f && position < deck->length() - 1.0) deck->seek(position);
    replaceDeck(std::move(deck), false);
    current = file;
    upcoming = NextSong{};
    return true;
}

void Player::stop() {
    std::lock_guard<std::mutex> lock(mutex);
    playing = false;
    main.reset();
    leaving.clear();
    nextDeck.reset();
    nextPlan = NextSong{};
    flush = true;
    ended = false;
    advanced = 0;
    atSecond = totalSeconds = 0.0f;
    current.clear();
    upcoming = NextSong{};
}

bool Player::loaded() const { return !current.empty(); }
bool Player::isFinished() { return loaded() && ended && advanced == 0; }
bool Player::isPlaying() { return loaded() && playing && !ended; }
float Player::length() { return totalSeconds; }
void Player::pause() { playing = false; }

float Player::position() {
    if (!loaded()) return 0.0f;
    // (minus what's mixed but not heard yet)
    float ahead = ringReady && !ended ? ma_pcm_rb_available_read(&ring) / static_cast<float>(audioRate) : 0.0f;
    return std::max(0.0f, atSecond - ahead);
}

void Player::resume() {
    if (!loaded()) return;
    wake();
    playing = true;
}

void Player::togglePause() {
    if (playing) pause();
    else resume();
}

void Player::seek(float seconds) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!main) return;
    if (playing && !ended) {
        // Let the old spot fade out under the new one, so there's no click.
        ghost.assign(960 * 2, 0.0f);
        main->read(ghost.data(), 960, sound.speed, sound.keepPitch);
        ghostAt = 0;
    }
    else flush = true;
    main->seek(seconds);
    main->fadeIn(0.02);
    ended = false;
    atSecond = seconds;
}

void Player::setVolume(float volume) { loudness = std::clamp(volume, 0.0f, 1.0f); }
float Player::volume() { return loudness; }

bool Player::setNext(const NextSong& next) {
    if (upcoming == next) return true;
    if (next.file.empty()) {
        clearNext();
        return true;
    }
    bool sameFile = upcoming.file == next.file && upcoming.skip == next.skip && upcoming.skipQuiet == next.skipQuiet;
    if (sameFile) {
        // Only the timing changed; the file is open already.
        std::lock_guard<std::mutex> lock(mutex);
        if (nextDeck) {
            nextPlan = next;
            upcoming = next;
            return true;
        }
    }
    DeckPtr deck = openDeck(next.file);
    if (!deck) return false;
    if (next.skip > 0) deck->seek(next.skip);
    if (next.skipQuiet) deck->skipQuietStart(12.0);
    std::lock_guard<std::mutex> lock(mutex);
    if (advanced > 0) return false; // the previous "next" just started; plan again later
    nextDeck = std::move(deck);
    nextPlan = next;
    upcoming = next;
    return true;
}

void Player::clearNext() {
    if (upcoming.file.empty()) return;
    std::lock_guard<std::mutex> lock(mutex);
    if (advanced > 0) return; // too late, it's playing
    nextDeck.reset();
    nextPlan = NextSong{};
    upcoming = NextSong{};
}

bool Player::takeAdvanced() {
    if (advanced.exchange(0) == 0) return false;
    current = upcoming.file;
    upcoming = NextSong{};
    return true;
}

void Player::setSound(const SoundSettings& settings) {
    std::lock_guard<std::mutex> lock(mutex);
    sound = settings;
    sound.clamp();
    if (effects) effects->set(sound);
}

void Player::recentAudio(float* out, int count) {
    std::size_t ahead = ringReady ? ma_pcm_rb_available_read(&ring) : 0;
    std::lock_guard<std::mutex> lock(tapMutex);
    std::size_t end = tapAt > ahead ? tapAt - ahead : 0;
    for (int i = 0; i < count; i++) {
        std::size_t back = static_cast<std::size_t>(count - i);
        out[i] = end >= back ? tap[(end - back) % tapSize] : 0.0f;
    }
}
