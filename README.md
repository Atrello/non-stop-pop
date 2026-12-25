<p align="center"><img src="icon.png" alt="Non-Stop-Pop" height="96"></p>

GTA V's Non-Stop-Pop FM on the GTA VI radio wheel, as a PengVIn mod. Private copy.

> [!WARNING]
> This is a native mod: it runs inside the game process with your user rights and patches the game's radio list in memory. It only works with title build 1794606036 and refuses to load on any other.

## Install

In **PengVIn Launcher → Mods → Mod Browser**, add this repository by its link (`https://github.com/Atrello/non-stop-pop`) and install **Non-Stop-Pop**. PengVIn builds it and installs it with the station's audio and logo from `library/`.

To install by hand instead:

```bash
cargo build --release
```

```bash
mkdir -p ~/.local/share/PengVIn/mods/non-stop-pop && cp -r mod.toml icon.png library target/release/libnon_stop_pop.so ~/.local/share/PengVIn/mods/non-stop-pop/
```

## Usage

Switch it on in **PengVIn Launcher → Mods**. Non-Stop-Pop then appears with the other stations on the radio wheel. **L** or **B (Circle)** on the wheel skips to the next clip. Non-Stop-Pop appends dynamically to the live radio table, but mods that expect a fixed station count (including upstream Spotify Radio, PengFM, VISE radio stations, and Custom Radio) still conflict until they also handle dynamic station counts.

## Licence and credits

GPL-3.0-or-later, see [LICENSE](LICENSE). Copyright Atrello. The game adapter and wheel code come from PengVIn's Spotify Radio mod (Dot) and LARP-SpotifyRadio (Alex Guale Muñoz, SardineCat). Non-Stop-Pop FM, its music, DJ recordings and logo belong to Rockstar Games and the rights holders.
