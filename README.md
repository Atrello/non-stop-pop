<p align="center"><img src="docs/logo.png" alt="Non-Stop-Pop FM" height="72"></p>

A PengVIn mod that adds GTA V's Non-Stop-Pop FM to the GTA VI radio wheel, played from your own copy of GTA V.

> [!WARNING]
> This is a native mod: it runs inside the game process with your user rights and patches the game's radio list in memory. It only works with the title build PengVIn's Spotify Radio supports (image timestamp 1794606036) and refuses to load on any other.

## Screenshots

None yet: they will be added once the station has been run in game with real audio.

## Quick start

1. Build the mod (see [Building](#building)).
2. Extract the station from your GTA V Enhanced install (see [Station library](#station-library)).
3. Copy the package into your PengVIn mods folder and switch it on in **PengVIn Launcher → Mods**.
4. Get in a car and scroll the radio wheel to **Non-Stop-Pop FM**.

## Install

A package folder holds `mod.toml`, `icon.svg`, `README.md` and the built library:

```bash
mkdir -p ~/.local/share/PengVIn/mods/non-stop-pop
```

```bash
cp mod.toml icon.svg README.md target/release/libnon_stop_pop.so ~/.local/share/PengVIn/mods/non-stop-pop/
```

Point PengVIn at that folder in **PengVIn Launcher → Mods** if it is not already your mods folder.

## Station library

No audio ships with this mod. Build the station library from your own GTA V Enhanced install with:

```bash
python3 tools/extract_station.py "/path/to/steamapps/common/Grand Theft Auto V Enhanced"
```

It needs git, the .NET 8 SDK and ffmpeg. The first run clones [CodeWalker](https://github.com/dexyfex/CodeWalker) at a pinned commit into `build/CodeWalker` to read the game's archives (pass `--codewalker` to use a checkout you already have). It reads the game files without changing them and writes 41 songs with their titles and artists from the game's own text, Cara Delevingne's song intros, chatter and monologues, the 17 station idents and the station's radio wheel icon, about 210 MB in all. `--library` picks another folder; an existing library there is replaced. Time-of-day lines and links into adverts or news are left out, because the station has no clock and the library has no adverts or news.

The station plays whatever is listed in

```text
<mods folder>/.pengvin/data/non-stop-pop/library/station.tsv
```

with the audio files beside it. If `station.tsv` is missing the mod stays out of the game and logs where it looked. A `logo.png` in the same folder is painted on the radio wheel tile; without one the mod draws its own.

Each line of `station.tsv` is one clip, with tab-separated fields:

| Field | Meaning |
|---|---|
| kind | `song`, `intro`, `chatter`, `ident` or `advert` |
| file | path relative to the library folder |
| title | shown on the radio wheel (required for songs) |
| artist | shown under the title |
| song key | for a song, its key; for an intro, the key of the song it leads into |

Lines starting with `#` are comments. Intros must come after their song. Audio must be 48 kHz, mono or stereo, in any format libsndfile reads (WAV, FLAC, Ogg Vorbis).

```text
song	songs/kids.ogg	Kids	ROBBIE WILLIAMS & KYLIE MINOGUE	kids
intro	dj/intro/kids_01.ogg		Cara Delevingne	kids
chatter	dj/general/general_01.ogg		Cara Delevingne
ident	ids/id_01.ogg
```

## Usage

The station runs like the stock ones: it keeps playing while you listen to something else, so tuning back in lands mid-song. Between songs you hear idents and DJ chatter, the DJ sometimes talks a song in, and if the library has adverts there is a break every four songs.

With the station selected and the radio wheel open, **L** or **B (Circle)** skips to the next clip. The portable radio and headgear controls from Spotify Radio work the same way.

Spotify Radio and this mod both claim the first free slot on the wheel, so only one of them can be on at a time. The second one to load logs an error and stays off.

## Command-line reference

The mod has no command line of its own. The extractor takes:

| Option | Meaning |
|---|---|
| `GAME` | GTA V Enhanced install folder (the one holding `GTA5_Enhanced.exe`) |
| `--library DIR` | station library to write (default `~/.local/share/PengVIn/mods/.pengvin/data/non-stop-pop/library`) |
| `--codewalker DIR` | CodeWalker checkout to build against (default `build/CodeWalker`, cloned if missing) |

The backend tests run with:

```bash
cmake -S tests/backend -B build/tests && cmake --build build/tests && ctest --test-dir build/tests
```

## Building

Needs Rust 1.100 (pinned in `rust-toolchain.toml`), a C++20 compiler and libsndfile.

```bash
cargo build --release
```

```bash
cargo test --release
```

```bash
python3 -m unittest discover -s tests/tools
```

To build the release zip in `build/` (the mod package and the extractor, with no game content):

```bash
python3 tools/package.py
```

To redraw the wheel logo and the README banner:

```bash
python3 tools/make_logo.py
```

## Licence and credits

GPL-3.0-or-later, see [LICENSE](LICENSE). Copyright Atrello.

- The game adapter, radio wheel, label and portable radio code come from PengVIn's Spotify Radio mod (author Dot), which ports Alex Guale Muñoz's [LARP-SpotifyRadio](https://github.com/alexguale0508/LARP-SpotifyRadio). Portable radio handling is adapted from SardineCat's LARP-SpotifyRadio v1.2.0-alpha.18. All GPL-3.0-or-later.
- `vendor/pengvin-mod/` is PengVIn's legacy mod SDK, GPL-3.0-or-later, kept with its own licence and checksums.
- The extractor builds on [CodeWalker](https://github.com/dexyfex/CodeWalker) by dexyfex and Neodymium (MIT licence) to unlock and read GTA V archives. Its reading of the station's multichannel MP3 blocks follows the layout documented in [vgmstream](https://github.com/vgmstream/vgmstream)'s `awc_streamfile.h` (ISC licence). Neither is included in this repository.
- Non-Stop-Pop FM, its music and DJ recordings belong to Rockstar Games and the respective rights holders. None of it is included; the station plays audio and shows the icon extracted from your own copy of GTA V.
