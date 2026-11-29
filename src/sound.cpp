#include "sound.hpp"

#include "config.hpp"

#include <dlfcn.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace knockthru {
namespace {

namespace fs = std::filesystem;

// Indexed by Sound.
constexpr const char* kFiles[] = {"deck_ui_misc_10.wav", "confirmation_positive.wav",
    "confirmation_negative.wav", "deck_ui_achievement_toast.wav"};
constexpr int kSounds = static_cast<int>(std::size(kFiles));
constexpr float kGain = 0.25f;

// SteamVR's copy of a sound, or Steam's copy of the same file.
fs::path sound_file(Sound sound) {
    const char* name = kFiles[static_cast<int>(sound)];
    std::vector<fs::path> candidates = {"/opt/steamvr/resources/webinterface/dashboard/sounds"};
    if (const auto home = home_directory(); !home.empty())
        for (const char* steam : {".local/share/Steam", ".steam/steam"})
            candidates.push_back(home / steam / "steamui" / "sounds");
    for (const auto& directory : candidates) {
        std::error_code error;
        if (fs::is_regular_file(directory / name, error)) return directory / name;
    }
    return {};
}

struct Clip {
    uint32_t rate = 0;
    uint8_t channels = 0;
    std::vector<char> samples; // signed 16-bit little endian
};

uint32_t read_u32(const char* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
uint16_t read_u16(const char* p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}

// Reads a 16-bit PCM WAV file. Returns nothing for any other format.
std::optional<Clip> load_clip(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (file.size() < 12 || std::memcmp(file.data(), "RIFF", 4) || std::memcmp(file.data() + 8, "WAVE", 4))
        return {};
    Clip clip;
    bool pcm16 = false;
    for (size_t at = 12; at + 8 <= file.size();) {
        const char* chunk = file.data() + at;
        const size_t size = read_u32(chunk + 4);
        if (at + 8 + size > file.size()) break;
        if (!std::memcmp(chunk, "fmt ", 4) && size >= 16) {
            pcm16 = read_u16(chunk + 8) == 1 && read_u16(chunk + 22) == 16;
            clip.channels = static_cast<uint8_t>(read_u16(chunk + 10));
            clip.rate = read_u32(chunk + 12);
        } else if (!std::memcmp(chunk, "data", 4)) {
            clip.samples.assign(chunk + 8, chunk + 8 + size);
        }
        at += 8 + size + (size & 1);
    }
    if (!pcm16 || clip.samples.empty()) return {};
    // Steam's UI plays its sounds at a quarter of full gain on the Frame.
    for (size_t at = 0; at + 2 <= clip.samples.size(); at += 2) {
        int16_t sample;
        std::memcpy(&sample, clip.samples.data() + at, 2);
        sample = static_cast<int16_t>(sample * kGain);
        std::memcpy(clip.samples.data() + at, &sample, 2);
    }
    return clip;
}

// The parts of libpulse-simple the player uses, loaded at run time so the
// build needs no PulseAudio headers.
struct PulseSimple {
    struct SampleSpec {
        int format;
        uint32_t rate;
        uint8_t channels;
    };
    struct BufferAttr {
        uint32_t maxlength, tlength, prebuf, minreq, fragsize;
    };
    static constexpr int kS16LE = 3, kPlayback = 1;

    void* (*open)(const char*, const char*, int, const char*, const char*, const SampleSpec*, const void*,
        const BufferAttr*, int*) = nullptr;
    int (*write)(void*, const void*, size_t, int*) = nullptr;
    void (*close)(void*) = nullptr;

    bool load() {
        void* library = ::dlopen("libpulse-simple.so.0", RTLD_NOW);
        if (!library) return false;
        open = reinterpret_cast<decltype(open)>(::dlsym(library, "pa_simple_new"));
        write = reinterpret_cast<decltype(write)>(::dlsym(library, "pa_simple_write"));
        close = reinterpret_cast<decltype(close)>(::dlsym(library, "pa_simple_free"));
        return open && write && close;
    }
};

class Player {
public:
    Player() {
        std::thread([this] { run(); }).detach();
    }

    void prepare() {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            wanted_ = true;
        }
        wake_.notify_one();
    }

    void play(Sound sound) {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            wanted_ = true;
            if (pending_.size() < 3) pending_.push_back(sound); // a burst of presses plays at most 3 more
        }
        wake_.notify_one();
    }

private:
    static constexpr auto kIdleClose = std::chrono::seconds(10); // the delay Steam's UI uses

    void run() {
        PulseSimple pulse;
        std::array<std::optional<Clip>, kSounds> clips;
        for (int i = 0; i < kSounds; ++i) clips[i] = load_clip(sound_file(static_cast<Sound>(i)));
        if (!pulse.load()) {
            silent_ = true;
            return;
        }
        const auto& click = clips[static_cast<int>(Sound::Click)];
        // The stream opens for the first sound waiting, or for the click when it opens ahead. A sound in
        // another format reopens it.
        const Clip* format = nullptr;
        void* stream = nullptr;
        const auto open = [&](const Clip& clip) {
            const PulseSimple::SampleSpec spec{PulseSimple::kS16LE, clip.rate, clip.channels};
            // A 20 ms target buffer keeps the click close to the press.
            const PulseSimple::BufferAttr attr{~0u, clip.rate / 50 * 2u * clip.channels, ~0u, ~0u, ~0u};
            format = &clip;
            return pulse.open(nullptr, "KnockThru", PulseSimple::kPlayback, nullptr, "Click", &spec, nullptr,
                &attr, nullptr);
        };
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            if (!stream) {
                wake_.wait(lock, [this] { return wanted_; });
                wanted_ = false;
                // A sound whose file is missing never opens a stream, so a renamed click costs no battery.
                while (!pending_.empty() && !clips[static_cast<int>(pending_.front())]) pending_.pop_front();
                const Clip* next = !pending_.empty() ? &*clips[static_cast<int>(pending_.front())]
                    : click                          ? &*click
                                                     : nullptr;
                if (!next) continue;
                lock.unlock();
                stream = open(*next);
                lock.lock();
                silent_ = !stream;
                if (!stream) pending_.clear(); // no sound server. The next sound tries again.
                continue;
            }
            if (!wake_.wait_for(lock, kIdleClose, [this] { return !pending_.empty() || wanted_; })) {
                pulse.close(stream);
                stream = nullptr;
                continue;
            }
            wanted_ = false;
            if (pending_.empty()) continue;
            const auto& clip = clips[static_cast<int>(pending_.front())];
            if (!clip) {
                pending_.pop_front();
                continue;
            }
            if (clip->rate != format->rate || clip->channels != format->channels) {
                lock.unlock();
                pulse.close(stream);
                stream = open(*clip);
                lock.lock();
                silent_ = !stream;
                if (!stream) {
                    pending_.clear();
                    continue;
                }
            }
            pending_.pop_front();
            lock.unlock();
            const bool written =
                pulse.write(stream, clip->samples.data(), clip->samples.size(), nullptr) >= 0;
            if (!written) {
                pulse.close(stream); // the server restarted. Reopen for the next sound.
                stream = nullptr;
            }
            lock.lock();
            if (!written) pending_.clear(); // sounds queued behind this one would play late
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    bool wanted_ = false; // a caller asked for an open stream
    std::deque<Sound> pending_;

public:
    // No libpulse, or the last open failed, so sounds go unheard. Read by the main loop.
    std::atomic<bool> silent_{false};
};

// Never destroyed, because its thread runs until the process exits.
Player& player() {
    static Player* const instance = new Player;
    return *instance;
}

} // namespace

void prepare_click() { player().prepare(); }
void play_click() { player().play(Sound::Click); }

bool sound_available(Sound sound) {
    // Checked once per sound, on the calling thread, which is always the main loop.
    static std::array<std::optional<bool>, kSounds> found;
    auto& known = found[static_cast<int>(sound)];
    if (!known) known = load_clip(sound_file(sound)).has_value();
    return *known && !player().silent_;
}

bool play_sound(Sound sound) {
    if (!sound_available(sound)) return false;
    player().play(sound);
    return true;
}

} // namespace knockthru
