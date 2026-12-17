"""The changelog draft for players: each commit's Player-Note under a heading by its type and scope, the next release tag,
and the notes' fallback to the draft when a release has no changelog committed."""

import datetime
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import changelog_draft as draft  # noqa: E402


class Headings(unittest.TestCase):
    def test_perf_is_speed_whatever_its_scope(self):
        self.assertEqual(draft.heading_for("perf(ui): icons draw in one call"), "Speed")

    def test_scope_picks_the_heading(self):
        self.assertEqual(draft.heading_for("feat(launcher): a sound for a found match"), "Launcher")
        self.assertEqual(draft.heading_for("fix(sim): units stop at the edge"), "Gameplay")
        self.assertEqual(draft.heading_for("fix(diagnostics,android): a crash leaves where"), "Crash and desync reports")

    def test_unknown_scope_or_no_type_is_other(self):
        self.assertEqual(draft.heading_for("fix(weird): something"), draft.OTHER)
        self.assertEqual(draft.heading_for("Merge pull request #1"), draft.OTHER)


class Notes(unittest.TestCase):
    def test_none_is_left_out_and_repeats_listed_once(self):
        messages = [
            "perf(sim): a\n\nbody\n\nPlayer-Note: Big games run faster.",
            "fix(ui): b\n\nPlayer-Note: none",
            "perf(path): c\n\nPlayer-Note: Big games run faster.",
            "feat(launcher): d\n\nPlayer-Note: The launcher shows the servers.",
        ]
        grouped = draft.notes_by_heading(messages)
        self.assertEqual(grouped, {"Speed": ["Big games run faster."], "Launcher": ["The launcher shows the servers."]})

    def test_render_orders_the_headings_and_names_the_previous_release(self):
        text = draft.render("2026.12.003", {"Launcher": ["L."], "Speed": ["S."]})
        self.assertTrue(text.startswith("## What changed since 2026.12.003\n"))
        self.assertLess(text.index("### Speed"), text.index("### Launcher"))
        self.assertIn("- S.\n", text)

    def test_render_without_notes_says_so(self):
        self.assertIn("No player-facing changes.", draft.render("2026.12.003", {}))


class NextTag(unittest.TestCase):
    def test_counts_releases_and_nightlies_of_the_month(self):
        today = datetime.datetime(2026, 12, 17, tzinfo=datetime.timezone.utc)
        tags = ["2026.12.003", "2026.12.004-nightly", "2026.11.016", "2026.12.17.001"]
        self.assertEqual(draft.next_tag(tags, today), "2026.12.005")

    def test_first_of_the_month(self):
        today = datetime.datetime(2027, 1, 2, tzinfo=datetime.timezone.utc)
        self.assertEqual(draft.next_tag(["2026.12.005"], today), "2027.01.001")


if __name__ == "__main__":
    unittest.main()
