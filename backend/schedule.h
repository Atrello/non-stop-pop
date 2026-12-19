// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "library.h"
#include <algorithm>
#include <deque>
#include <random>
namespace station {
enum class Kind { Song, Intro, Chatter, Ident, Advert };
struct Segment {
    Kind kind;
    const Clip* clip;
};
// Builds the endless running order the way GTA stations sound: songs with the
// DJ sometimes talking them in, idents and chatter between, and an advert
// break every few songs when the library has adverts.
class Schedule {
public:
    static constexpr unsigned songsPerAdvertBreak = 4;
    static constexpr unsigned advertsPerBreak = 2;

    Schedule(const Library& library, uint32_t seed) : library_(library), random_(seed) {}

    Segment next() {
        if (pending_.empty()) plan();
        const auto segment = pending_.front();
        pending_.pop_front();
        return segment;
    }

private:
    bool chance(double probability) { return std::bernoulli_distribution(probability)(random_); }
    template<class T> const T& pick(const std::vector<T>& items) {
        return items[std::uniform_int_distribution<size_t>(0, items.size() - 1)(random_)];
    }
    void planBreak() {
        if (!library_.adverts.empty() && songsSinceAdverts_ >= songsPerAdvertBreak) {
            songsSinceAdverts_ = 0;
            for (unsigned i = 0; i < advertsPerBreak; ++i) pending_.push_back({Kind::Advert, &pick(library_.adverts)});
            if (!library_.idents.empty()) pending_.push_back({Kind::Ident, &pick(library_.idents)});
            return;
        }
        if (!library_.idents.empty() && chance(.3)) pending_.push_back({Kind::Ident, &pick(library_.idents)});
        else if (!library_.chatter.empty() && chance(.35)) pending_.push_back({Kind::Chatter, &pick(library_.chatter)});
    }
    size_t pickSong() {
        // Keep recently played songs out until most of the playlist has aired.
        const size_t window = std::min<size_t>(library_.songs.size() - 1, 8);
        while (recent_.size() > window) recent_.pop_front();
        std::vector<size_t> candidates;
        for (size_t i = 0; i < library_.songs.size(); ++i)
            if (std::find(recent_.begin(), recent_.end(), i) == recent_.end()) candidates.push_back(i);
        const auto chosen = pick(candidates);
        recent_.push_back(chosen);
        return chosen;
    }
    void plan() {
        if (started_) planBreak();
        started_ = true;
        const auto& song = library_.songs[pickSong()];
        if (!song.intros.empty() && chance(.6)) pending_.push_back({Kind::Intro, &pick(song.intros)});
        pending_.push_back({Kind::Song, &song.clip});
        ++songsSinceAdverts_;
    }

    const Library& library_;
    std::mt19937 random_;
    std::deque<Segment> pending_;
    std::deque<size_t> recent_;
    unsigned songsSinceAdverts_ = 0;
    bool started_ = false;
};
}
