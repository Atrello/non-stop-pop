// SPDX-License-Identifier: GPL-3.0-or-later
#include "check.h"
#include "library.h"
#include <sstream>

namespace {
station::Library parse(const std::string& text) {
    std::istringstream in(text);
    return station::parseLibrary(in, "/library");
}
bool rejected(const std::string& text) {
    try { parse(text); } catch (const station::LibraryError&) { return true; }
    return false;
}
}

int main() {
    const auto library = parse(
        "# kind\tfile\ttitle\tartist\tsong\n"
        "\n"
        "song\tsongs/a.ogg\tSong A\tArtist A\ta\r\n"
        "intro\tdj/a1.ogg\t\tCara\ta\n"
        "intro\tdj/a2.ogg\t\tCara\ta\n"
        "song\tsongs/b.ogg\tSong B\tArtist B\n"
        "chatter\tdj/c.ogg\n"
        "ident\tids/i.ogg\n"
        "advert\tads/x.ogg\tAdvert\n");
    CHECK(library.songs.size() == 2);
    CHECK(library.songs[0].clip.file == "/library/songs/a.ogg");
    CHECK(library.songs[0].clip.artist == "Artist A");
    CHECK(library.songs[0].intros.size() == 2);
    CHECK(library.songs[0].intros[1].file == "/library/dj/a2.ogg");
    CHECK(library.songs[1].intros.empty());
    CHECK(library.chatter.size() == 1 && library.idents.size() == 1 && library.adverts.size() == 1);

    // The manifest cannot point outside its own folder.
    CHECK(rejected("song\t/etc/passwd\tX\n"));
    CHECK(rejected("song\t../outside.ogg\tX\n"));
    CHECK(rejected("song\tsongs/../../outside.ogg\tX\n"));
    CHECK(rejected("song\t\tX\n"));

    CHECK(rejected("jingle\tj.ogg\n"));
    CHECK(rejected("song\ta.ogg\t\n"));
    CHECK(rejected("intro\tdj/a.ogg\t\t\ta\nsong\ta.ogg\tA\t\ta\n"));
    CHECK(rejected("song\ta.ogg\tA\t\tsame\nsong\tb.ogg\tB\t\tsame\n"));
    CHECK(rejected("ident\ti.ogg\n"));
    CHECK(rejected(""));
}
