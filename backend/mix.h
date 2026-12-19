// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "non_stop_pop.h"
#include "SpatialMix.h"
#include <ctime>
namespace station {
inline uint64_t monotonicNs() noexcept {
    timespec ts{}; clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint64_t(ts.tv_sec)*1000000000ull + uint64_t(ts.tv_nsec);
}
struct MixState {
    StereoGain gain{};
    int32_t mode{};
    bool hardMute{true};
    float volume{1};
};
// Interior and headphone states are refreshed less often than street audio.
inline uint64_t stateLifetime(uint32_t flags) {
    return flags & (NSP_INTERIOR | NSP_HEADPHONES) ? 2500000000ull : 400000000ull;
}
inline bool fresh(const nsp_state& state, uint64_t now) {
    return (state.flags & NSP_VALID) && state.timestamp_ns <= now && now-state.timestamp_ns <= stateLifetime(state.flags);
}
inline MixState mixState(const nsp_state& s, uint64_t now) {
    MixState m; m.volume = s.radio_volume;
    const auto f = s.flags;
    m.hardMute = !fresh(s, now) || !(f & NSP_SELECTED) || !(f & NSP_POWERED) || (f & NSP_PAUSED) || s.radio_volume == 0;
    m.mode = ((f & (NSP_INTERIOR | NSP_HEADPHONES)) ? 1 : 0) | ((f & NSP_DIALOGUE) ? 2 : 0) | ((f & NSP_CINEMATIC) ? 4 : 0);
    if (m.hardMute) return m;
    const auto pos = [](nsp_vec3 p) { return Position{p.x,p.y,p.z}; };
    m.gain = spatialGain(pos(s.source), pos(s.listener), pos(s.camera), pos(s.camera_right),
        f & (NSP_INTERIOR | NSP_HEADPHONES), true, 35.f);
    m.gain.left *= s.receiver_volume; m.gain.right *= s.receiver_volume;
    return m;
}
}
