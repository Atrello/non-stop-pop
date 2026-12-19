// SPDX-License-Identifier: GPL-3.0-or-later
#include "check.h"
#include "mix.h"
#include "non_stop_pop.h"
#include <sndfile.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace {
void tone(const fs::path& path, int rate, double seconds, double hertz) {
    SF_INFO info{};
    info.samplerate = rate; info.channels = 1; info.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
    SNDFILE* file = sf_open(path.c_str(), SFM_WRITE, &info);
    CHECK(file);
    std::vector<short> samples(size_t(rate * seconds));
    for (size_t i = 0; i < samples.size(); ++i) samples[i] = short(8000 * std::sin(2 * M_PI * hertz * double(i) / rate));
    sf_writef_short(file, samples.data(), sf_count_t(samples.size()));
    sf_close(file);
}

// Plays back at real time, as the host's stream does.
struct FakeOutput {
    std::mutex mutex;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
    size_t written = 0, flushes = 0;
    double pending = 0;
    float peak = 0;
    size_t queued() {
        const auto now = std::chrono::steady_clock::now();
        pending = std::max(0., pending - std::chrono::duration<double>(now - last).count() * 48000);
        last = now;
        return size_t(pending);
    }
    static size_t write(void* context, const float* data, size_t count) {
        auto& self = *static_cast<FakeOutput*>(context);
        std::lock_guard lock(self.mutex);
        self.queued();
        for (size_t i = 0; i < count; ++i) self.peak = std::max(self.peak, std::abs(data[i]));
        self.written += count / 2;
        self.pending += double(count / 2);
        return count;
    }
    static void flush(void* context) {
        auto& self = *static_cast<FakeOutput*>(context);
        std::lock_guard lock(self.mutex);
        self.pending = 0;
        ++self.flushes;
    }
    static size_t queuedFrames(void* context) {
        auto& self = *static_cast<FakeOutput*>(context);
        std::lock_guard lock(self.mutex);
        return self.queued();
    }
    size_t writtenFrames() { std::lock_guard lock(mutex); return written; }
    size_t flushCount() { std::lock_guard lock(mutex); return flushes; }
    float loudest() { std::lock_guard lock(mutex); return peak; }
    nsp_output output() { return {this, write, flush, queuedFrames}; }
};

nsp_state state(uint32_t flags) {
    nsp_state s{};
    s.size = sizeof s; s.abi = NSP_ABI; s.flags = flags;
    s.timestamp_ns = station::monotonicNs();
    s.receiver_volume = 1; s.radio_volume = 1;
    return s;
}

nsp_info info(nsp_runtime* runtime) {
    nsp_info out{};
    out.size = sizeof out; out.abi = NSP_ABI;
    while (non_stop_pop_info(runtime, &out) == -2) std::this_thread::yield();
    return out;
}

// Keeps the game state fresh for a while, as the title adapter does each tick.
void hold(nsp_runtime* runtime, uint32_t flags, int milliseconds) {
    for (int elapsed = 0; elapsed < milliseconds; elapsed += 10) {
        const auto snapshot = state(flags);
        CHECK(non_stop_pop_publish(runtime, &snapshot) == 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void manifest(const fs::path& root, const std::string& text) {
    std::ofstream(root / "station.tsv") << text;
}
}

int main() {
    const auto root = fs::temp_directory_path() / ("non-stop-pop-test-" + std::to_string(getpid()));
    fs::create_directories(root / "songs");
    struct Cleanup { fs::path path; ~Cleanup() { fs::remove_all(path); } } cleanup{root};
    tone(root / "songs/a.wav", 48000, 2, 440);
    tone(root / "songs/b.wav", 48000, 2, 660);
    tone(root / "ident.wav", 48000, .3, 880);
    tone(root / "slow.wav", 44100, 1, 440);
    char error[256];

    {
        FakeOutput fake;
        const auto output = fake.output();
        CHECK(!non_stop_pop_create(root.c_str(), &output, error, sizeof error));
        CHECK(std::string(error).find("station.tsv") != std::string::npos);
        manifest(root, "song\tsongs/missing.wav\tGone\n");
        CHECK(!non_stop_pop_create(root.c_str(), &output, error, sizeof error));
        CHECK(std::string(error).find("Missing audio file") != std::string::npos);
        const nsp_output incomplete{&fake, FakeOutput::write, FakeOutput::flush, nullptr};
        manifest(root, "song\tsongs/a.wav\tSong A\tArtist A\n");
        CHECK(!non_stop_pop_create(root.c_str(), &incomplete, error, sizeof error));
    }
    manifest(root,
        "song\tsongs/a.wav\tSong A\tArtist A\n"
        "song\tsongs/b.wav\tSong B\tArtist B\n"
        "ident\tident.wav\n");
    {
        FakeOutput fake;
        const auto output = fake.output();
        auto* runtime = non_stop_pop_create(root.c_str(), &output, error, sizeof error);
        CHECK(runtime);
        // Only one runtime per process, like one station on the wheel.
        CHECK(!non_stop_pop_create(root.c_str(), &output, error, sizeof error));

        // Tuned to another station: nothing reaches the game but time moves on.
        hold(runtime, NSP_VALID | NSP_POWERED | NSP_INTERIOR, 300);
        auto now = info(runtime);
        CHECK(fake.writtenFrames() == 0);
        CHECK(now.skipped_frames > 48000 / 10);
        CHECK(!now.playing);
        CHECK(std::string(now.status) == "On air, not tuned in");

        hold(runtime, NSP_VALID | NSP_SELECTED | NSP_POWERED | NSP_INTERIOR, 600);
        now = info(runtime);
        CHECK(now.playing);
        CHECK(std::string(now.status) == "On air");
        // Real time is kept: roughly 600 ms of audio, never far ahead of playback.
        CHECK(fake.writtenFrames() > 48000 * 4 / 10 && fake.writtenFrames() < 48000 * 8 / 10);
        CHECK(FakeOutput::queuedFrames(&fake) <= 960 + 480);
        CHECK(fake.loudest() > .01f);
        const std::string title = now.title;
        CHECK(title == "Song A" || title == "Song B" || title == "Non-Stop-Pop FM");

        // Pausing the game cuts the audio straight away.
        const auto flushes = fake.flushCount();
        non_stop_pop_set_pause(runtime, 1);
        CHECK(fake.flushCount() == flushes + 1);
        const auto written = fake.writtenFrames();
        hold(runtime, NSP_VALID | NSP_SELECTED | NSP_POWERED | NSP_INTERIOR, 100);
        CHECK(fake.writtenFrames() == written);
        non_stop_pop_set_pause(runtime, 0);

        // A stale snapshot from the game also mutes the station.
        std::this_thread::sleep_for(std::chrono::milliseconds(2700));
        const auto quiet = fake.writtenFrames();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        CHECK(fake.writtenFrames() == quiet);
        CHECK(std::string(info(runtime).status) == "Waiting for game state");

        CHECK(non_stop_pop_command(runtime, 0) == -1);
        CHECK(non_stop_pop_command(runtime, NSP_NEXT) == 0);
        nsp_state bad = state(NSP_VALID);
        bad.radio_volume = 2;
        CHECK(non_stop_pop_publish(runtime, &bad) == -1);
        non_stop_pop_destroy(runtime);
        // The process slot is released with the runtime.
        runtime = non_stop_pop_create(root.c_str(), &output, error, sizeof error);
        CHECK(runtime);
        non_stop_pop_destroy(runtime);
    }
    {
        // Audio at the wrong rate is never played; the status says why.
        manifest(root, "song\tslow.wav\tSlow\n");
        FakeOutput fake;
        const auto output = fake.output();
        auto* runtime = non_stop_pop_create(root.c_str(), &output, error, sizeof error);
        CHECK(runtime);
        hold(runtime, NSP_VALID | NSP_SELECTED | NSP_POWERED | NSP_INTERIOR, 100);
        CHECK(fake.writtenFrames() == 0);
        CHECK(std::string(info(runtime).status).find("No playable audio") != std::string::npos);
        non_stop_pop_destroy(runtime);
    }
}
