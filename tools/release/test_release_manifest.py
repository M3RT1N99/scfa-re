"""release.json's channel: a release can be marked for FAF Develop, which FAF's deploy job requires (issue #704)."""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import release_manifest  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


class Channel(unittest.TestCase):
    def test_a_nightly_tag_is_nightly(self):
        self.assertEqual(release_manifest.release_channel("2026.12.010-nightly", ""), "nightly")

    def test_a_release_tag_is_release(self):
        self.assertEqual(release_manifest.release_channel("2026.12.011", ""), "release")

    def test_a_release_can_be_marked_for_faf_develop(self):
        self.assertEqual(release_manifest.release_channel("2026.12.011", "faf-develop"), "faf-develop")

    def test_a_nightly_cannot_be_marked(self):
        with self.assertRaises(SystemExit):
            release_manifest.release_channel("2026.12.010-nightly", "faf-develop")

    def test_an_unknown_mark_is_refused(self):
        with self.assertRaises(SystemExit):
            release_manifest.release_channel("2026.12.011", "faf")

    def test_the_manifest_carries_the_mark(self):
        manifest = release_manifest.build("2026.12.011", "0" * 40, {}, ROOT, None, None, ROOT, "faf-develop")
        self.assertEqual(manifest["channel"], "faf-develop")


if __name__ == "__main__":
    unittest.main()
