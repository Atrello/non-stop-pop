# SPDX-License-Identifier: GPL-3.0-or-later
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import extract_station  # noqa: E402


class ExtractStationTest(unittest.TestCase):
    def test_joaat_matches_the_game_hash(self):
        # The game's own hash of the vehicle model name "adder".
        self.assertEqual(extract_station.joaat("adder"), 0xB779A091)
        self.assertEqual(extract_station.joaat("ADDER"), 0xB779A091)

    def test_refuses_to_replace_a_folder_that_is_not_a_library(self):
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder)
            (target / "keep.txt").write_text("not a station")
            with self.assertRaises(SystemExit):
                extract_station.check_library_target(target)
            self.assertTrue((target / "keep.txt").exists())

    def test_accepts_an_existing_library_or_a_new_folder(self):
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder)
            extract_station.check_library_target(target / "new")
            (target / "station.tsv").write_text("")
            extract_station.check_library_target(target)


if __name__ == "__main__":
    unittest.main()
