// SPDX-License-Identifier: GPL-3.0-or-later
#include "non_stop_pop.h"
#include "library.h"
#include "mix.h"
#include "queue.h"
#include "schedule.h"
#include "SpatialProcessor.h"
#include <sndfile.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

namespace {
constexpr uint32_t sampleRate = 48000;
constexpr uint32_t chunkFrames = 480;
// Keep about 20 ms in the host stream: enough to ride out a late wake, short
// enough that a skip or a detune is heard at once.
constexpr size_t targetQueuedFrames = 960;
constexpr const char* stationName = "Non-Stop-Pop FM";
std::atomic<bool> claimed{};

void text(char *out, size_t size, const std::string& source) {
    if (!out || !size) return;
    size_t n=std::min(size-1,source.size());
    // Do not split a multibyte UTF-8 sequence at the fixed ABI buffer boundary.
    if (n<source.size()) while (n && (static_cast<unsigned char>(source[n])&0xc0)==0x80) --n;
    std::memcpy(out,source.data(),n); out[n]=0;
}

station::SpatialParameters spatialParameters() {
    station::SpatialParameters spatial;
    // Only the game's slider controls cabin and headphone gain. Normalize to
    // the native stations' measured programme level before the slider.
    spatial.interior=1.f; spatial.exterior=.55f/.65f;
    spatial.targetRms=.05f; spatial.minNormalizationGain=.1f;
    return spatial;
}

station::Library loadLibrary(const std::filesystem::path& root) {
    std::ifstream manifest(root/"station.tsv");
    if (!manifest) throw station::LibraryError("No station.tsv in " + root.string());
    auto library=station::parseLibrary(manifest,root);
    const auto check=[](const station::Clip& clip) {
        if (!std::filesystem::is_regular_file(clip.file)) throw station::LibraryError("Missing audio file " + clip.file.string());
    };
    for (const auto& song:library.songs) { check(song.clip); for (const auto& intro:song.intros) check(intro); }
    for (const auto* clips:{&library.chatter,&library.idents,&library.adverts}) for (const auto& clip:*clips) check(clip);
    return library;
}

// Library audio is 48 kHz so no resampler sits between the file and the game.
class Decoder {
    struct Close { void operator()(SNDFILE* file) const { sf_close(file); } };
    std::unique_ptr<SNDFILE,Close> file_;
    SF_INFO info_{};
    std::vector<short> buffer_;
public:
    explicit Decoder(const std::filesystem::path& path) {
        file_.reset(sf_open(path.c_str(),SFM_READ,&info_));
        if (!file_) throw station::LibraryError("Cannot open " + path.string() + ": " + sf_strerror(nullptr));
        if (info_.samplerate!=int(sampleRate) || info_.channels<1 || info_.channels>2)
            throw station::LibraryError(path.string() + " must be 48 kHz mono or stereo");
    }
    sf_count_t frames() const { return info_.frames; }
    // Reads up to count frames as interleaved stereo; returns frames read.
    uint32_t read(short* stereo, uint32_t count) {
        buffer_.resize(size_t(count)*info_.channels);
        const auto got=uint32_t(std::max<sf_count_t>(0,sf_readf_short(file_.get(),buffer_.data(),count)));
        for (uint32_t i=0;i<got;++i) {
            stereo[2*i]=buffer_[size_t(i)*info_.channels];
            stereo[2*i+1]=buffer_[size_t(i)*info_.channels+info_.channels-1];
        }
        return got;
    }
    void seek(sf_count_t frame) { sf_seek(file_.get(),std::clamp<sf_count_t>(frame,0,info_.frames),SEEK_SET); }
    sf_count_t position() { return sf_seek(file_.get(),0,SEEK_CUR); }
};

// The broadcast keeps running while nobody listens, so tuning back in lands
// wherever the station has got to, like the stock stations.
class Broadcast {
    station::Schedule schedule_;
    station::Segment segment_{};
    std::unique_ptr<Decoder> decoder_;
    uint64_t segments_{};
public:
    Broadcast(const station::Library& library, uint32_t seed) : schedule_(library,seed) {
        advance();
        // Start somewhere inside the first song rather than at its first bar.
        while (segment_.kind!=station::Kind::Song) advance();
        std::mt19937 random(seed);
        decoder_->seek(std::uniform_int_distribution<sf_count_t>(0,decoder_->frames()*4/5)(random));
    }
    void advance() {
        // A clip that will not decode is skipped; the manifest check already
        // proved each file exists, so this only guards corrupt audio.
        for (int attempt=0; attempt<64; ++attempt) {
            segment_=schedule_.next(); ++segments_;
            try { decoder_=std::make_unique<Decoder>(segment_.clip->file); return; }
            catch (const station::LibraryError&) {}
        }
        throw station::LibraryError("No playable audio in the station library");
    }
    void read(short* stereo, uint32_t count) {
        while (count) {
            const auto got=decoder_->read(stereo,count);
            stereo+=2*got; count-=got;
            if (count) advance();
        }
    }
    void skip(uint64_t frames) {
        while (frames) {
            const auto left=uint64_t(std::max<sf_count_t>(0,decoder_->frames()-decoder_->position()));
            if (frames<left) { decoder_->seek(decoder_->position()+sf_count_t(frames)); return; }
            frames-=left; advance();
        }
    }
    const station::Segment& segment() const { return segment_; }
    uint64_t segments() const { return segments_; }
};
}

struct nsp_runtime {
    station::Library library;
    nsp_output output;
    station::Queue<nsp_state,128> states;
    struct Command { uint32_t value; uint64_t at; };
    station::Queue<Command,32> commands;
    std::mutex infoMutex, waitMutex;
    std::condition_variable wake;
    nsp_info info{};
    std::atomic<bool> stop{};
    std::atomic<bool> emergencyMute{true};
    std::atomic<bool> hostPaused{};
    std::thread worker;

    nsp_runtime(station::Library lib, nsp_output out) : library(std::move(lib)), output(out) {
        info.size=sizeof info; info.abi=NSP_ABI;
        worker=std::thread([this] { run(); });
    }
    ~nsp_runtime() { stop.store(true); wake.notify_all(); if (worker.joinable()) worker.join(); }

    void publishInfo(const Broadcast& broadcast, bool playing, const std::string& status) {
        const auto& segment=broadcast.segment();
        std::lock_guard lock(infoMutex);
        const bool named=!segment.clip->title.empty();
        text(info.title,sizeof info.title,named ? segment.clip->title : stationName);
        text(info.artist,sizeof info.artist,segment.clip->artist);
        text(info.status,sizeof info.status,status);
        info.segments=uint32_t(broadcast.segments()); info.playing=playing;
    }
    void run() noexcept {
        try {
            Broadcast broadcast(library,std::random_device{}());
            station::SpatialProcessor dsp(spatialParameters(),sampleRate);
            std::array<short,chunkFrames*2> decoded{}, processed{};
            std::array<float,chunkFrames*2> samples{};
            nsp_state state{};
            uint64_t last=station::monotonicNs();
            double owedFrames=0;
            bool listening=false;
            while (!stop.load()) {
                nsp_state next;
                while (states.pop(next)) state=next;
                auto effective=state;
                if (hostPaused.load()) effective.flags|=NSP_PAUSED;
                const auto now=station::monotonicNs();
                owedFrames+=double(now-last)*sampleRate/1e9; last=now;
                const auto mix=station::mixState(effective,now);
                const bool audible=!mix.hardMute && !emergencyMute.load();

                Command command;
                while (commands.pop(command)) {
                    const auto f=effective.flags;
                    const bool fromWheel=(f&(NSP_FOCUSED|NSP_SELECTED|NSP_POWERED|NSP_WHEEL))==(NSP_FOCUSED|NSP_SELECTED|NSP_POWERED|NSP_WHEEL);
                    if (command.value==NSP_NEXT && fromWheel && now>=command.at && now-command.at<=250000000ull) {
                        broadcast.advance(); output.flush(output.context);
                    }
                }

                if (audible) {
                    // Position follows what the game actually plays.
                    owedFrames=0;
                    if (listening && output.queued(output.context)==0) { std::lock_guard lock(infoMutex); ++info.underruns; }
                    while (output.queued(output.context)<targetQueuedFrames) {
                        broadcast.read(decoded.data(),chunkFrames);
                        dsp.setRadioVolume(mix.volume);
                        if (!dsp.render(decoded.data(),processed.data(),chunkFrames,mix.gain,mix.mode)) processed.fill(0);
                        for (size_t i=0;i<samples.size();++i) samples[i]=processed[i]/32768.f;
                        const auto written=output.write(output.context,samples.data(),samples.size());
                        std::lock_guard lock(infoMutex);
                        info.rendered_frames+=written/2;
                        if (written<samples.size()) { info.overruns+=(samples.size()-written)/2; break; }
                    }
                } else {
                    if (listening) { output.flush(output.context); dsp=station::SpatialProcessor(spatialParameters(),sampleRate); }
                    const auto frames=uint64_t(owedFrames);
                    owedFrames-=double(frames);
                    broadcast.skip(frames);
                    std::lock_guard lock(infoMutex); info.skipped_frames+=frames;
                }
                listening=audible;
                publishInfo(broadcast,audible,audible ? "On air" : (station::fresh(state,now) ? "On air, not tuned in" : "Waiting for game state"));
                std::unique_lock lock(waitMutex);
                wake.wait_for(lock,std::chrono::milliseconds(5),[this]{return stop.load();});
            }
        } catch (const std::exception& error) {
            std::lock_guard lock(infoMutex);
            text(info.status,sizeof info.status,error.what()); info.playing=0;
        } catch (...) {
            // Nothing may escape a thread entry.
        }
        output.flush(output.context);
    }
};

#define NSP_EXPORT extern "C" __attribute__((visibility("default")))
NSP_EXPORT nsp_runtime *non_stop_pop_create(const char *libraryDir,const nsp_output *output,char *error,uint32_t size) {
    if (error && size) error[0]=0;
    if (!libraryDir || !*libraryDir) { text(error,size,"Library directory is required"); return nullptr; }
    if (!output || !output->write || !output->flush || !output->queued) { text(error,size,"Game audio output is required"); return nullptr; }
    bool expected=false;
    if (!claimed.compare_exchange_strong(expected,true)) { text(error,size,"Non-Stop-Pop is already active in this process"); return nullptr; }
    try {
        return new nsp_runtime(loadLibrary(libraryDir),*output);
    } catch (const std::exception& e) { text(error,size,e.what()); }
      catch (...) { text(error,size,"Cannot create the Non-Stop-Pop runtime"); }
    claimed.store(false); return nullptr;
}
NSP_EXPORT uint64_t non_stop_pop_now() { return station::monotonicNs(); }
NSP_EXPORT void non_stop_pop_set_pause(nsp_runtime *runtime,int32_t paused) {
    if (runtime && runtime->hostPaused.exchange(paused!=0)!=(paused!=0) && paused)
        runtime->output.flush(runtime->output.context);
}
NSP_EXPORT int32_t non_stop_pop_publish(nsp_runtime *runtime,const nsp_state *state) {
    if (!runtime || !state || state->size<sizeof(nsp_state) || state->abi!=NSP_ABI) return -1;
    auto finite=[](nsp_vec3 p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); };
    if (!finite(state->source)||!finite(state->listener)||!finite(state->camera)||!finite(state->camera_right)||
        !std::isfinite(state->receiver_volume)||state->receiver_volume<0||state->receiver_volume>1 || !std::isfinite(state->radio_volume)||state->radio_volume<0||state->radio_volume>1) return -1;
    const bool mute=!(state->flags&NSP_VALID) || !(state->flags&NSP_POWERED) || (state->flags&NSP_PAUSED) || state->radio_volume==0;
    if (mute && !runtime->emergencyMute.exchange(true)) runtime->output.flush(runtime->output.context);
    if (!runtime->states.push(*state)) return -2;
    if (!mute) runtime->emergencyMute.store(false);
    return 0;
}
NSP_EXPORT int32_t non_stop_pop_command(nsp_runtime *runtime,uint32_t command) {
    if (!runtime || command<NSP_NEXT || command>NSP_TOGGLE) return -1;
    return runtime->commands.push({command,station::monotonicNs()}) ? 0 : -2;
}
NSP_EXPORT int32_t non_stop_pop_info(nsp_runtime *runtime,nsp_info *info) {
    if (!runtime || !info || info->size<sizeof(nsp_info) || info->abi!=NSP_ABI) return -1;
    try {
        std::unique_lock lock(runtime->infoMutex,std::try_to_lock);
        if (!lock.owns_lock()) return -2;
        *info=runtime->info; return 0;
    } catch (...) { return -1; }
}
NSP_EXPORT void non_stop_pop_destroy(nsp_runtime *runtime) {
    if (runtime) { delete runtime; claimed.store(false); }
}
