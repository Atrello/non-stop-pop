#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds the Non-Stop-Pop FM station library from a GTA V Enhanced install."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CODEWALKER_URL = "https://github.com/dexyfex/CodeWalker.git"
CODEWALKER_COMMIT = "485d56b"
DEFAULT_LIBRARY = Path.home() / ".local/share/PengVIn/mods/.pengvin/data/non-stop-pop/library"
DJ = "Cara Delevingne"

# Each song's container name and its track id in the game's trackid text table.
SONGS = {
    "adult_education": 1001,
    "alright": 1574,
    "anthem": 1343,
    "applause": 1497,
    "bad_girls": 1493,
    "cooler_than_me": 1406,
    "days_go_by": 1575,
    "dont_wanna_fall_in_love": 1258,
    "everything_she_wants": 1232,
    "feel_good_inc": 1490,
    "gimme_more": 1018,
    "glamorous": 1019,
    "i_want_it_that_way": 1489,
    "kids": 1409,
    "lady_hear_me_tonight": 1287,
    "lets_go_all_the_way": 1571,
    "living_in_a_box": 1589,
    "me_and_you": 1411,
    "meet_me_halfway": 1590,
    "midnight_city": 1495,
    "moves_like_jagger": 1491,
    "music_sounds_better_with_you": 1263,
    "new_sensation": 1485,
    "on_our_own": 1487,
    "one_thing": 1023,
    "only_girl_in_the_world": 1235,
    "promises_promises": 1608,
    "pure_shores": 1234,
    "rythm_of_the_night": 1242,
    "scandalous": 1107,
    "send_me_an_angel": 1570,
    "six_underground": 1410,
    "smalltown_boy": 1607,
    "something_got_me_started_remix": 1488,
    "tape_loop": 1408,
    "tell_to_my_heart": 1604,
    "tennis_court": 1496,
    "wait": 1482,
    "west_end_girls": 1043,
    "with_every_heartbeat": 1026,
    "work": 1257,
}

# Cell of the Non-Stop-Pop icon in the 512 px radio icon atlas: x, y, size.
ICON_CELL = (0, 128, 128)


def joaat(text):
    """Jenkins one-at-a-time hash of the lower-cased text, as the game hashes text labels."""
    value = 0
    for byte in text.lower().encode():
        value = (value + byte) & 0xFFFFFFFF
        value = (value + (value << 10)) & 0xFFFFFFFF
        value ^= value >> 6
    value = (value + (value << 3)) & 0xFFFFFFFF
    value ^= value >> 11
    return (value + (value << 15)) & 0xFFFFFFFF


def prepare_codewalker(folder):
    if (folder / "CodeWalker.Core").is_dir():
        return
    subprocess.run(["git", "clone", "--quiet", CODEWALKER_URL, str(folder)], check=True)
    subprocess.run(["git", "-C", str(folder), "checkout", "--quiet", CODEWALKER_COMMIT], check=True)


def build_extractor(codewalker):
    output = ROOT / "build/extract"
    subprocess.run(
        ["dotnet", "build", str(ROOT / "tools/extract"), "-c", "Release", "--nologo", "-v", "quiet",
         "-o", str(output), f"-p:CodeWalkerDir={codewalker}"],
        check=True,
    )
    return output / "Extract.dll"


def read_streams(work):
    streams = {}
    for line in (work / "streams/streams.tsv").read_text().splitlines():
        container, name, samples, file = line.split("\t")
        streams.setdefault(container, []).append((name, int(samples), work / "streams" / file))
    return streams


def track_names(work):
    text = {}
    for line in (work / "trackid.tsv").read_text().splitlines():
        label, value = line.split("\t", 1)
        text[int(label, 16)] = value
    return {key: (text[joaat(f"{id}S")], text[joaat(f"{id}A")]) for key, id in SONGS.items()}


def encode(inputs, samples, target, stereo):
    command = ["ffmpeg", "-v", "error", "-y"]
    for source in inputs:
        command += ["-i", str(source)]
    # The header's sample count is exact; the MP3 decoder adds a frame or two of padding.
    trim = f"atrim=end_sample={samples}"
    graph = f"[0:a][1:a]join=inputs=2:channel_layout=stereo,{trim}" if stereo else trim
    command += ["-filter_complex", graph, "-ar", "48000", "-c:a", "libvorbis", "-q:a", "6", str(target)]
    subprocess.run(command, check=True)


def build_library(work, library):
    streams = read_streams(work)
    names = track_names(work)
    jobs = []
    rows = []

    def clip(kind, inputs, samples, file, title="", artist="", key="", stereo=False):
        jobs.append((inputs, samples, library / file, stereo))
        rows.append("\t".join((kind, file, title, artist, key)))

    def stereo_pair(container):
        channels = {name.rsplit("_", 1)[1]: (samples, path) for name, samples, path in streams[container]}
        left, right = channels["left"], channels["right"]
        return [left[1], right[1]], left[0]

    intros = {name: (samples, path) for name, samples, path in streams["intro"]}
    for key in SONGS:
        inputs, samples = stereo_pair(key)
        title, artist = names[key]
        clip("song", inputs, samples, f"songs/{key}.ogg", title, artist, key, stereo=True)
        for name in sorted(intro for intro in intros if intro.rsplit("_", 1)[0] == key):
            samples, path = intros[name]
            clip("intro", [path], samples, f"dj/intro/{name}.ogg", artist=DJ, key=key)

    for name, samples, path in streams["general"]:
        clip("chatter", [path], samples, f"dj/general/{name}.ogg", artist=DJ)
    # Monologues hold one hashed stream each, so they keep their container's name.
    for container in sorted(c for c in streams if c.startswith("mono_solo_")):
        (_, samples, path), = streams[container]
        clip("chatter", [path], samples, f"dj/solo/{container}.ogg", artist=DJ)
    # Time-of-day lines and links into adverts or news are left out: the station has no
    # clock and the extracted library has no adverts or news to lead into.

    for container in sorted(c for c in streams if c.startswith("id_")):
        inputs, samples = stereo_pair(container)
        clip("ident", inputs, samples, f"ids/{container}.ogg", stereo=True)

    for folder in {target.parent for _, _, target, _ in jobs}:
        folder.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        list(pool.map(lambda job: encode(*job), jobs))

    x, y, size = ICON_CELL
    subprocess.run(
        # The atlas is opaque white on black and the game uses brightness as coverage, so turn
        # brightness into alpha over solid white to get a transparent icon.
        ["ffmpeg", "-v", "error", "-y", "-i", str(work / "radio_icons.dds"), "-filter_complex",
         f"[0:v]crop={size}:{size}:{x}:{y},format=gray[mask];color=c=white:s={size}x{size}[base];"
         "[base][mask]alphamerge,format=rgba", "-frames:v", "1", str(library / "logo.png")],
        check=True,
    )
    header = "# Extracted from GTA V Enhanced by tools/extract_station.py\n"
    (library / "station.tsv").write_text(header + "\n".join(rows) + "\n")
    return len(SONGS), len(rows)


def check_library_target(library):
    """Refuses a folder that exists but is not a station library, since it gets replaced whole."""
    if library.exists() and not (library / "station.tsv").is_file():
        sys.exit(f"{library} exists but holds no station.tsv; refusing to replace it")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="GTA V Enhanced install folder")
    parser.add_argument("--library", type=Path, default=DEFAULT_LIBRARY,
                        help=f"station library folder to write (default {DEFAULT_LIBRARY})")
    parser.add_argument("--codewalker", type=Path, default=ROOT / "build/CodeWalker",
                        help="CodeWalker checkout; cloned at a pinned commit if missing")
    args = parser.parse_args()

    if not (args.game / "GTA5_Enhanced.exe").is_file():
        sys.exit(f"{args.game} has no GTA5_Enhanced.exe")
    check_library_target(args.library)

    prepare_codewalker(args.codewalker.resolve())
    extractor = build_extractor(args.codewalker.resolve())
    args.library.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temporary:
        work = Path(temporary) / "work"
        staged = Path(tempfile.mkdtemp(prefix=".library-", dir=args.library.parent))
        try:
            subprocess.run(["dotnet", str(extractor), str(args.game), str(work)], check=True)
            songs, clips = build_library(work, staged)
        except BaseException:
            shutil.rmtree(staged)
            raise
    if args.library.exists():
        shutil.rmtree(args.library)
    staged.rename(args.library)
    print(f"Wrote {clips} clips ({songs} songs) to {args.library}")


if __name__ == "__main__":
    main()
