#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds the release zip: the mod package plus the extractor, with no game content or README."""
import os
import shutil
import subprocess
import tomllib
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FOLDER = "non-stop-pop"
LIBRARY = "build/package/libnon_stop_pop.so"
TARGET = ROOT / "build/package-target"
FILES = [
    "mod.toml",
    "docs/release-icon.svg",
    "CHANGELOG.md",
    "LICENSE",
    LIBRARY,
    "tools/extract_station.py",
    "tools/extract/Extract.csproj",
    "tools/extract/Program.cs",
]


# Files that sit at the package root under another name than in the repository.
RENAMED = {LIBRARY: "libnon_stop_pop.so", "docs/release-icon.svg": "icon.svg"}


def archive_name(path):
    """Where a repository file sits in the zip."""
    return f"{FOLDER}/{RENAMED.get(path, path)}"


def build_library():
    """A release build with no debug info and no paths from this machine, so the zip names nobody."""
    home = Path.home()
    remaps = [f"{ROOT}=.", f"{home}/.cargo=~/.cargo", f"{home}/.rustup=~/.rustup"]
    environment = dict(
        os.environ,
        # The encoded form keeps the space in the project's folder name inside one flag.
        CARGO_ENCODED_RUSTFLAGS="\x1f".join(f"--remap-path-prefix={remap}" for remap in remaps),
        CARGO_PROFILE_RELEASE_DEBUG="false",
        CARGO_PROFILE_RELEASE_STRIP="debuginfo",
    )
    subprocess.run(
        ["cargo", "build", "--release", "--target-dir", str(TARGET)], cwd=ROOT, env=environment, check=True
    )
    (ROOT / LIBRARY).parent.mkdir(parents=True, exist_ok=True)
    shutil.copy(TARGET / "release/libnon_stop_pop.so", ROOT / LIBRARY)


def main():
    build_library()
    version = tomllib.loads((ROOT / "mod.toml").read_text())["version"]
    output = ROOT / "build" / f"non-stop-pop-{version}.zip"
    output.parent.mkdir(exist_ok=True)
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as archive:
        for path in FILES:
            archive.write(ROOT / path, archive_name(path))
    print(output)


if __name__ == "__main__":
    main()
