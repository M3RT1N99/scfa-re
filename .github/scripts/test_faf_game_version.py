import tempfile
import unittest
from pathlib import Path

import faf_game_version as check

HEADER = """#pragma once

#define SCFA_FAF_GAME_VERSION_OLDEST 3835
#define SCFA_FAF_GAME_VERSION_LATEST 3841
"""

MOD_INFO = """name = "Forged Alliance Forever"
uid = "faf"
version = {version}          -- needs to be an integer as it is parsed as a short (16 bit integer)
copyright = "Forged Alliance Forever Community"
"""


class ReadTests(unittest.TestCase):
    def test_supported_range(self):
        self.assertEqual(check.read_supported_range(HEADER), (3835, 3841))

    def test_missing_define_names_it(self):
        with self.assertRaisesRegex(ValueError, "SCFA_FAF_GAME_VERSION_LATEST"):
            check.read_supported_range("#define SCFA_FAF_GAME_VERSION_OLDEST 3835\n")

    def test_mod_version(self):
        self.assertEqual(check.read_mod_version(MOD_INFO.format(version=3841)), 3841)

    def test_mod_version_ignores_other_version_fields(self):
        text = 'name = "x"\n  -- version = 1\nui_version = 7\nversion = 3842\n'
        self.assertEqual(check.read_mod_version(text), 3842)

    def test_mod_version_missing(self):
        self.assertIsNone(check.read_mod_version('name = "x"\n'))


class CheckTests(unittest.TestCase):
    def test_same_or_older_passes(self):
        self.assertEqual(check.check(3841, {"develop": 3841, "deploy/faf": 3840, "deploy/fafbeta": None}), [])

    def test_newer_fails_with_what_to_raise(self):
        problems = check.check(3841, {"develop": 3842, "deploy/faf": 3841})
        self.assertEqual(len(problems), 1)
        self.assertIn("develop is at game version 3842", problems[0])
        self.assertIn("SCFA_FAF_GAME_VERSION_LATEST", problems[0])


class MainTests(unittest.TestCase):
    def run_main(self, versions):
        with tempfile.TemporaryDirectory() as root:
            header = Path(root) / check.HEADER
            header.parent.mkdir(parents=True)
            header.write_text(HEADER, encoding="utf-8")
            args = ["--root", root]
            for branch, version in versions.items():
                path = Path(root) / f"{branch.replace('/', '_')}.lua"
                path.write_text(MOD_INFO.format(version=version), encoding="utf-8")
                args += ["--file", f"{branch}={path}"]
            return check.main(args)

    def test_passes_today(self):
        self.assertEqual(self.run_main({"develop": 3841, "deploy/faf": 3841}), 0)

    def test_fails_on_3842(self):
        self.assertEqual(self.run_main({"develop": 3842, "deploy/faf": 3841}), 1)


if __name__ == "__main__":
    unittest.main()
