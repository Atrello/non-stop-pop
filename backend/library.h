// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <istream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
namespace station {
struct Clip {
    std::filesystem::path file;
    std::string title, artist;
};
struct Song {
    Clip clip;
    std::vector<Clip> intros;
};
struct Library {
    std::vector<Song> songs;
    std::vector<Clip> chatter, idents, adverts;
};
class LibraryError : public std::runtime_error {
public:
    LibraryError(size_t line, const std::string& message)
        : std::runtime_error("station.tsv line " + std::to_string(line) + ": " + message) {}
    explicit LibraryError(const std::string& message) : std::runtime_error(message) {}
};
inline std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> out;
    std::string field;
    std::istringstream stream(line);
    while (std::getline(stream, field, '\t')) out.push_back(field);
    return out;
}
// Paths stay inside the library folder: the manifest may come from anywhere.
inline bool contained(const std::filesystem::path& file) {
    if (file.empty() || file.is_absolute()) return false;
    for (const auto& part : file)
        if (part == "..") return false;
    return true;
}
// One clip per line: kind, file, title, artist, song key. Intros name the song
// key of the song they lead into, so they must follow that song's line.
inline Library parseLibrary(std::istream& in, const std::filesystem::path& root) {
    Library library;
    std::map<std::string, size_t> songsByKey;
    std::string line;
    for (size_t number = 1; std::getline(in, line); ++number) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        auto parts = fields(line);
        parts.resize(5);
        const std::string& kind = parts[0];
        const std::string& file = parts[1];
        const std::string& title = parts[2];
        const std::string& artist = parts[3];
        const std::string& key = parts[4];
        if (!contained(file)) throw LibraryError(number, "file must be a relative path inside the library");
        Clip clip{root / file, title, artist};
        if (kind == "song") {
            if (title.empty()) throw LibraryError(number, "a song needs a title");
            if (!key.empty() && !songsByKey.emplace(key, library.songs.size()).second)
                throw LibraryError(number, "song key '" + key + "' is used twice");
            library.songs.push_back({std::move(clip), {}});
        } else if (kind == "intro") {
            const auto song = songsByKey.find(key);
            if (song == songsByKey.end()) throw LibraryError(number, "intro names unknown song '" + key + "'");
            library.songs[song->second].intros.push_back(std::move(clip));
        } else if (kind == "chatter") {
            library.chatter.push_back(std::move(clip));
        } else if (kind == "ident") {
            library.idents.push_back(std::move(clip));
        } else if (kind == "advert") {
            library.adverts.push_back(std::move(clip));
        } else {
            throw LibraryError(number, "unknown kind '" + kind + "'");
        }
    }
    if (library.songs.empty()) throw LibraryError("station.tsv lists no songs");
    return library;
}
}
