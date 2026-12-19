// SPDX-License-Identifier: GPL-3.0-or-later
#include "check.h"
#include "schedule.h"
#include <algorithm>

using station::Kind;

namespace {
station::Library library(size_t songs, bool extras) {
    station::Library out;
    for (size_t i = 0; i < songs; ++i) {
        station::Song song{{"song" + std::to_string(i), "Song " + std::to_string(i), ""}, {}};
        if (extras && i % 2 == 0) song.intros.push_back({"intro" + std::to_string(i), "", ""});
        out.songs.push_back(song);
    }
    if (extras) {
        out.chatter.push_back({"chatter", "", ""});
        out.idents.push_back({"ident", "", ""});
        out.adverts.push_back({"advert", "", ""});
    }
    return out;
}
const station::Song* owner(const station::Library& library, const station::Clip* intro) {
    for (const auto& song : library.songs)
        for (const auto& candidate : song.intros)
            if (&candidate == intro) return &song;
    return nullptr;
}
}

int main() {
    {
        const auto full = library(12, true);
        station::Schedule schedule(full, 7);
        std::vector<const station::Clip*> songs;
        unsigned songsSinceAdverts = 0, adverts = 0, intros = 0;
        station::Segment previous{Kind::Song, nullptr};
        for (int i = 0; i < 5000; ++i) {
            const auto segment = schedule.next();
            // An intro always leads straight into its own song.
            if (previous.kind == Kind::Intro) {
                CHECK(segment.kind == Kind::Song);
                CHECK(&owner(full, previous.clip)->clip == segment.clip);
                ++intros;
            }
            if (segment.kind == Kind::Song) {
                // No song comes back until eight others have aired.
                const auto start = songs.size() > 8 ? songs.end() - 8 : songs.begin();
                CHECK(std::find(start, songs.end(), segment.clip) == songs.end());
                songs.push_back(segment.clip);
                ++songsSinceAdverts;
            }
            if (segment.kind == Kind::Advert && previous.kind != Kind::Advert) {
                CHECK(songsSinceAdverts >= 4);
                songsSinceAdverts = 0;
                ++adverts;
            }
            CHECK(songsSinceAdverts <= 4);
            previous = segment;
        }
        CHECK(intros > 100 && adverts > 100);
    }
    {
        // A library of one song with nothing else still plays forever.
        const auto single = library(1, false);
        station::Schedule schedule(single, 1);
        for (int i = 0; i < 100; ++i) CHECK(schedule.next().kind == Kind::Song);
    }
    {
        // Without adverts there is never an advert break.
        auto plain = library(5, true);
        plain.adverts.clear();
        station::Schedule schedule(plain, 3);
        for (int i = 0; i < 2000; ++i) CHECK(schedule.next().kind != Kind::Advert);
    }
}
