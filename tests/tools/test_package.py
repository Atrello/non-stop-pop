# SPDX-License-Identifier: GPL-3.0-or-later
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import package  # noqa: E402

# Anything that could be game audio, art or text must stay out of a published zip.
GAME_CONTENT = {".ogg", ".mp3", ".wav", ".flac", ".awc", ".png", ".dds", ".ytd", ".gxt2", ".rpf", ".tsv"}


class PackageTest(unittest.TestCase):
    def test_release_holds_no_game_content(self):
        for path in package.FILES:
            self.assertNotIn(Path(path).suffix.lower(), GAME_CONTENT, path)

    def test_release_ships_the_extractor_beside_the_mod(self):
        names = {package.archive_name(path) for path in package.FILES}
        self.assertIn("non-stop-pop/libnon_stop_pop.so", names)
        self.assertIn("non-stop-pop/mod.toml", names)
        self.assertIn("non-stop-pop/icon.svg", names)
        self.assertIn("non-stop-pop/tools/extract_station.py", names)


if __name__ == "__main__":
    unittest.main()
