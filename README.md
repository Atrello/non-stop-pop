<p align="center"><img src="docs/logo.png" alt="Non-Stop-Pop FM" height="72"></p>

GTA V's Non-Stop-Pop FM on the GTA VI radio wheel, as a PengVIn mod. Private copy.

> [!WARNING]
> This is a native mod: it runs inside the game process with your user rights and patches the game's radio list in memory. It only works with title build 1794606036 and refuses to load on any other.

## Install

Build the mod:

```bash
cargo build --release
```

Copy it and the private mod files into PengVIn's mods folder:

```bash
mkdir -p ~/.local/share/PengVIn/mods/non-stop-pop
```

```bash
cp private/mod/mod.toml private/mod/icon.png target/release/libnon_stop_pop.so ~/.local/share/PengVIn/mods/non-stop-pop/
```

Copy the station (songs, DJ, idents and wheel logo):

```bash
mkdir -p ~/.local/share/PengVIn/mods/.pengvin/data/non-stop-pop && cp -r private/library ~/.local/share/PengVIn/mods/.pengvin/data/non-stop-pop/
```

## Usage

Switch it on in **PengVIn Launcher → Mods**. Non-Stop-Pop then appears with the other stations on the radio wheel. **L** or **B (Circle)** on the wheel skips to the next clip. Keep Spotify Radio off, since both use the same wheel slot.

## Licence and credits

GPL-3.0-or-later, see [LICENSE](LICENSE). Copyright Atrello. The game adapter and wheel code come from PengVIn's Spotify Radio mod (Dot) and LARP-SpotifyRadio (Alex Guale Muñoz, SardineCat). Non-Stop-Pop FM, its music, DJ recordings and logo belong to Rockstar Games and the rights holders.
