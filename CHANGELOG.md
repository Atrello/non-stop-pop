# Changelog

## 0.2.2

- PengVIn can add the mod by its repository link and build it: the station library and logo icon live in the repository and install with the package, and the mod plays a library from its package folder when none has been extracted.
- The launcher shows the right name, version and description before the mod loads.

## 0.2.1

- New mod icon.
- The extracted radio wheel icon is now transparent around the logo instead of sitting on a black square.
- `tools/package.py` builds a release zip of the mod and the extractor, with no game content and no paths from the build machine.

## 0.2.0

- `tools/extract_station.py` builds the whole station library from a GTA V Enhanced install: all 41 songs with their in-game titles and artists, Cara Delevingne's intros, chatter and monologues, and the idents.
- The radio wheel shows the station's real icon when the library has a `logo.png`, which the extractor copies from the game.

## 0.1.0

- Non-Stop-Pop FM as a new station on the radio wheel, after the 22 stock stations.
- Plays a station library of songs, DJ intros, chatter, idents and adverts listed in `station.tsv`, in a running order like the GTA V stations.
- The station keeps broadcasting while you listen to something else.
- L or B (Circle) on the radio wheel skips to the next clip.
