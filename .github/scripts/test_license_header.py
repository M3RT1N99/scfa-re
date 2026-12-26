"""Tests for license_header.py: python -m unittest discover -s .github/scripts -p "test_license_header.py"."""

import unittest

import license_header as checker

FIRST = "// scfa-re: Supreme Commander: Forged Alliance engine reconstruction."


class HasLine(unittest.TestCase):
    def test_the_usual_header_passes(self):
        self.assertTrue(checker.has_line(f"{FIRST}\n{checker.LINE}\n#pragma once\n"))

    def test_windows_line_ends_and_a_byte_order_mark_pass(self):
        self.assertTrue(checker.has_line(f"\ufeff{FIRST}\r\n{checker.LINE}\r\n#pragma once\r\n"))

    def test_the_line_alone_passes(self):
        self.assertTrue(checker.has_line(checker.LINE + "\n"))

    def test_other_years_and_older_licenses_are_refused(self):
        for line in (
            "// Copyright (c) 2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later",
            "// Copyright (c) 2025-2026 Draiget and contributors. No license is granted; see LEGAL.md.",
            "// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.",
            checker.LINE + " ",
        ):
            self.assertFalse(checker.has_line(f"{FIRST}\n{line}\n"), line)

    def test_a_file_without_a_header_is_refused(self):
        self.assertFalse(checker.has_line("#pragma once\n\n#include <vector>\n"))
        self.assertFalse(checker.has_line(""))

    def test_the_line_far_down_the_file_is_refused(self):
        self.assertFalse(checker.has_line("\n" * checker.HEAD_LINES + checker.LINE + "\n"))


class IsChecked(unittest.TestCase):
    def test_the_projects_own_files_are_checked(self):
        for path in (
            "src/moho/sim/Sim.cpp",
            "src/moho/sim/Sim.h",
            "tests/server/SeatTests.cpp",
            "src/platform/posix/NtfsUpcaseTable.inc",
            "cmake/deps/libplum/scfa_plum_names.h",
            "src/lua/luaplus/include/lua.h",
            "src/lua/luaplus/LuaLink.h",
            "src/legacy/math/Libm.h",
            "src/legacy/math/Libm.cpp",
            "scripts/stackdump.cpp",
        ):
            self.assertTrue(checker.is_checked(path), path)

    def test_other_peoples_files_and_other_languages_are_not(self):
        for path in (
            "dependencies/zlib/zlib.h",
            "tools/replay_test.py",
            "CMakeLists.txt",
            "docs/reference/SWITCHES.md",
        ):
            self.assertFalse(checker.is_checked(path), path)


if __name__ == "__main__":
    unittest.main()
