// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
/**
 * `scfa <do> <how> <what>` guesses nothing and says little.
 *
 * What the commands can do stands in one table, cmake/settings/parts.cmake. These rules look at the whole table, at
 * every command that a guide shows, and at how much a command prints when no person watches: each line there costs
 * whoever reads it, and an assistant pays for it again with every further step.
 *
 * docs/rules/a-command-says-what-it-does-and-guesses-nothing.md, docs/rules/a-program-prints-only-what-one-acts-on.md
 */

#include "Rules.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{
  std::string Script(
    const std::string& name
  )
  {
    return "-P \"" + (rules::kSource / "tests/launch" / name).generic_string() + "\"";
  }

  /// A folder for one test's files, outside the checkout.
  std::string Work(
    const std::string& name
  )
  {
    return rules::WorkFolder(name).generic_string();
  }

  std::ptrdiff_t Lines(
    const std::string& text
  )
  {
    return std::ranges::count(text, '\n');
  }

  /// The commands that a text shows as code: `scfa build dev`, without those that hold a placeholder.
  std::set<std::string> CommandsIn(
    const std::string& text
  )
  {
    static const std::regex shown(R"re(`(?:\./|sh \./)?scfa(?:\.cmd)? ([a-z][^`<>\n]*)`)re");
    std::set<std::string> found;
    for (std::sregex_iterator at(text.begin(), text.end(), shown), end; at != end; ++at) {
      std::string words = (*at)[1];
      if (const std::size_t dry = words.find("--dry-run"); dry != std::string::npos) {
        words.erase(dry, std::string_view("--dry-run").size());
      }
      // Which code a line is about is read before its other words: LineRules has that.
      words = std::regex_replace(words, std::regex(" with( [0-9]+)+| --trust=[a-z,]+"), "");
      if (!words.contains("...")) {
        found.insert(words.substr(0, words.find(" #")));
      }
    }
    return found;
  }

  /// The commands that a script tells somebody to type: `${SCFA_COMMAND} test dev`, without those it puts together.
  std::set<std::string> CommandsInMessages(
    const std::string& text
  )
  {
    static const std::regex shown(
      R"re(\$\{SCFA_COMMAND\} ((?:build|test|play|debug|perf|package)(?: -{0,2}[a-z][a-z-]*)*)(?=[^ $a-z-]| [^$a-z-]))re"
    );
    std::set<std::string> found;
    for (std::sregex_iterator at(text.begin(), text.end(), shown), end; at != end; ++at) {
      found.insert(std::regex_replace((*at)[1].str(), std::regex(" with$"), "")); // its numbers are no words
    }
    return found;
  }

  /// What `scfa` answers to <words> on one of the systems, or "" when one of them runs it.
  std::string Refused(
    const std::string& words
  )
  {
    std::string said;
    for (const std::string host : {"macos-arm64", "windows-x64"}) {
      said = rules::Prints("-DHOST=" + host + " " + Script("words.cmake") + " -- " + words);
      if (!said.contains("Write: ") && !said.contains("There is no")) {
        return "";
      }
    }
    return said.substr(0, said.find("\n(it ended with a failure)"));
  }
} // namespace

TEST(
  PartRules,
  EachCombinationRunsOrSaysWhy
)
{
  const std::string said = rules::Prints(Script("table.cmake"));
  EXPECT_TRUE(std::regex_match(said, std::regex(R"(\n?[1-9][0-9]{3} combinations\n)")))
    << said
    << "\nGive each a row in cmake/settings/parts.cmake: what is built, `yes`, or \"-- <reason>\". Why: "
       "docs/rules/a-command-says-what-it-does-and-guesses-nothing.md";
}

TEST(
  PartRules,
  EachCombinationRunsOrSaysWhy_FindsEachWay
)
{
  const auto planted = [](const std::string& code) {
    return rules::Prints("\"-DPLANT=" + code + "\" " + Script("table.cmake"));
  };
  EXPECT_TRUE(planted("scfa_part(moon x)").contains("no cell: build dev moon"));
  EXPECT_TRUE(planted("scfa_how(slow x)").contains("no cell: test slow game"));
  EXPECT_TRUE(planted("scfa_cells(build game HOW dev ELSE yes)").contains("two cells: build dev game"));
  EXPECT_TRUE(planted("scfa_cells(build moon HOW dev ELSE yes)").contains("no part moon"));
}

TEST(
  PartRules,
  EachWrittenCommandRuns
)
{
  std::set<std::string> commands;
  std::vector<std::filesystem::path> guides{rules::kSource / "README.md", rules::kSource / "CONTRIBUTING.md"};
  for (const auto& entry : std::filesystem::recursive_directory_iterator(rules::kSource / "docs")) {
    if (entry.path().extension() == ".md") {
      guides.push_back(entry.path());
    }
  }
  for (const std::filesystem::path& guide : guides) {
    std::ifstream file(guide);
    const std::string text(std::istreambuf_iterator<char>(file), {});
    commands.merge(CommandsIn(text));
  }
  for (const auto& entry : std::filesystem::recursive_directory_iterator(rules::kSource / "cmake" / "launch")) {
    if (entry.path().extension() == ".cmake") {
      std::ifstream file(entry.path());
      const std::string text(std::istreambuf_iterator<char>(file), {});
      commands.merge(CommandsInMessages(text));
    }
  }
  EXPECT_GT(commands.size(), 40U);
  // Each is a program that only reads: as many at a time as this computer has threads.
  std::vector<std::pair<std::string, std::future<std::string>>> running;
  const std::size_t threads = std::max(1U, std::thread::hardware_concurrency());
  const auto end = [&] {
    EXPECT_EQ(running.front().second.get(), "") << "A guide shows `scfa " << running.front().first << "`.";
    running.erase(running.begin());
  };
  for (const std::string& words : commands) {
    if (running.size() >= threads) {
      end();
    }
    running.emplace_back(words, std::async(std::launch::async, Refused, words));
  }
  while (!running.empty()) {
    end();
  }
}

TEST(
  PartRules,
  EachWrittenCommandRuns_FindsOneThatDoesNot
)
{
  EXPECT_EQ(
    CommandsIn("`scfa build <how>`, `./scfa test dev server # x` and `scfa.cmd play --dry-run dev`").size(), 2U
  );
  EXPECT_EQ(
    CommandsInMessages("\"${SCFA_COMMAND} test replays dev\" ${SCFA_COMMAND} test ${how} ${SCFA_COMMAND} play dev."),
    (std::set<std::string>{"test replays dev", "play dev"})
  );
  EXPECT_NE(Refused("test replays dev"), "");
  EXPECT_NE(Refused("perf release"), "");
  EXPECT_NE(Refused("build dev moon"), "");
  EXPECT_NE(Refused("fly"), "");
  EXPECT_EQ(Refused("test dev server -R x"), "");
  // A match on a server of one's own (issue #977).
  EXPECT_EQ(Refused("play dev server --ais 0"), "");
  EXPECT_EQ(Refused("play dev server --ais 15 --map scmp_009"), "");
}

// "Only these again: ..." stands under a build that failed, so it has to be a line that runs and makes the same build.
TEST(
  PartRules,
  ABuildThatFailedNamesALineThatRuns
)
{
  for (const std::string host : {"macos-arm64", "linux-x64", "linux-arm64", "windows-x64"}) {
    const std::string said = rules::Prints("-DHOST=" + host + " " + Script("again.cmake"));
    EXPECT_TRUE(said.contains("memory: test memory -N\n") && !said.contains("(it ended with a failure)"))
      << host << "\n"
      << said;
  }
}

TEST(
  PartRules,
  OnlyListingTheTestsKeepsTheCountsOfCoverage
)
{
  const std::string script =
    "-DSCFA_HOST=linux-x64 " + Script("../../cmake/launch/scfa.cmake") + " -- --dry-run test coverage";
  EXPECT_TRUE(rules::Prints(script).contains("tmp/coverage/raw"));
  for (const std::string lists : {" -N", " --show-only=json-v1"}) {
    const std::string said = rules::Prints(script + lists);
    EXPECT_TRUE(said.contains("ctest") && !said.contains("tmp/coverage")) << lists << ": " << said;
  }
}

// `package app` alone is Android's: it is the part that says so, and not a value that is called the same.
TEST(
  PartRules,
  OnlyThePartAppMeansAndroid
)
{
  const std::string script =
    "-DSCFA_HOST=linux-x64 " + Script("../../cmake/launch/scfa.cmake") + " -- --dry-run package ";
  EXPECT_TRUE(rules::Prints(script + "app").contains("android-arm64"));
  const std::string value = rules::Prints(script + "--fa-lua app");
  EXPECT_TRUE(value.contains("There is no folder") && !value.contains("android-arm64")) << value;
}

// Whoever types a command as it was called before reads what it is called now, and nothing starts.
TEST(
  PartRules,
  AnOldSpellingIsAnsweredWithTheNewOne
)
{
  for (const auto& [old, now] :
       {std::pair{"coverage", "test coverage"},
        std::pair{"test replays dev", "test dev replays"},
        std::pair{"build test", "test dev -N"},
        std::pair{"build headless", "build dev headless"},
        std::pair{"package linux-x64", "package game --target linux-x64"},
        std::pair{"debug", "debug debug game"},
        std::pair{"debug /windowed 1920 1080", "debug debug game"},
        std::pair{"test", "test dev all"}}) {
    const std::string said = rules::Prints(
      "-DSCFA_HOST=macos-arm64 -P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() +
      "\" -- --dry-run " + old
    );
    EXPECT_TRUE(said.contains(" " + std::string(now) + "\n")) << old << ": " << said;
    EXPECT_FALSE(said.contains("> ")) << old << " starts something: " << said;
  }
}

// A part that is asked for alone starts its own tests and no others, in each way.
TEST(
  PartRules,
  EachPartStartsOnlyItsOwnTests
)
{
  struct Case
  {
    const char* words;
    const char* starts;
    const char* never;
  };
  for (const auto& [words, starts, never] :
       {Case{"test dev server", "ctest", "go test"},
        Case{"test races server", "ctest", "go test"},
        Case{"test races tools", "ctest", "unittest"},
        Case{"test dev replays", "headless", "ctest"}}) {
    const std::string said = rules::Prints(
      "-DSCFA_HOST=linux-x64 -P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() +
      "\" -- --dry-run " + words
    );
    EXPECT_TRUE(said.contains(starts) && !said.contains(never)) << words << ": " << said;
  }
}

// A selection that leaves nothing to run, or that would drop a part somebody named, ends the command before it starts.
TEST(
  PartRules,
  WhatWasNamedRunsOrIsRefused
)
{
  for (const std::string words :
       {"test dev game --no-cpp",
        "test memory server --no-cpp",
        "test dev game scripts -R lua",
        "test dev changed -R lua",
        "build dev game --target linux-x64 --target linux-x64",
        "package --list game"}) {
    const std::string said = rules::Prints(
      "-DSCFA_HOST=linux-x64 -P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() +
      "\" -- --dry-run " + words
    );
    EXPECT_TRUE(said.contains("(it ended with a failure)") && !said.contains("> ")) << words << ": " << said;
  }
}

// ctest before 3.29 reads no names from a file, so it gets them as a pattern.
TEST(
  PartRules,
  AnOlderCtestGetsTheSameTests
)
{
  EXPECT_EQ(
    rules::Prints("\"-DWORK=" + Work("pattern") + "\" " + Script("pattern.cmake")),
    "^(lua|net\\+core)$ -V\n^(lua|net\\+core|a\\.b)$\nlua a.b \n"
  );
}

// ctest's own --rerun-failed passes over the parts and over -R, and runs every test when none failed.
TEST(
  PartRules,
  OnlyWhatFailedAndWasAskedForRunsAgain
)
{
  const std::string work = Work("rerun");
  const auto again = [&](const std::string& asked) {
    return rules::Prints("\"-DWORK=" + work + "\" \"-DASKED=" + asked + "\" " + Script("rerun.cmake"));
  };
  EXPECT_EQ(again("server;online"), "again: server\n\n");
  EXPECT_EQ(again(""), "again: server\nlua\n\n");
  EXPECT_TRUE(again("online").contains("nothing to run again"));
}

// ctest lists a test without its program when that is not built. Left out of the chosen parts, it would count as
// passed.
TEST(
  PartRules,
  ATestWhoseProgramDidNotBuildIsNamed
)
{
  const std::string work = Work("unbuilt");
  EXPECT_EQ(
    rules::Prints("\"-DWORK=" + work + "\" " + Script("unbuilt.cmake")),
    "one;/b/one_tests;two;/b/two_tests;three;/b/three_tests;four;/b/four_tests;five;/b/five_tests\n"
  );
}

// The log of a workflow is all that one can read of it: tmp/logs is gone with the machine.
TEST(
  PartRules,
  AWorkflowShowsWhatFailed
)
{
  const std::string said = rules::Prints(
    "\"-DWORK=" + Work("workflow-output") + "\" -DWORKFLOW=ON -DFAILED=1 " + Script("short-output.cmake")
  );
  EXPECT_TRUE(said.contains("Expected equality of these values:") && said.contains("Which is: 6")) << said;
}

// Without a terminal: what a script or an assistant reads.
TEST(
  PartRules,
  OutputIsShort
)
{
  const std::string work = Work("short-output");
  const auto step = [&](int failed) {
    return rules::Prints(std::format("\"-DWORK={}\" -DFAILED={} {}", work, failed, Script("short-output.cmake")));
  };
  const std::string good = step(0);
  EXPECT_LE(Lines(good), 1) << good;
  EXPECT_LE(good.size(), 100U) << good;
  const auto after = [&](const std::string& words, int failed = 0) {
    return rules::Prints(
      std::format("\"-DWORK={}\" \"-DSAYS={}\" -DFAILED={} {}", work, words, failed, Script("short-output.cmake"))
    );
  };
  const std::string old = "NOTE: The game's profile: 49 % are found.";
  EXPECT_TRUE(after(old).contains(old)) << "a build with a profile that no longer fits says nothing of it";
  EXPECT_TRUE(after(old, 1).contains(old)) << "it is said once for a commit, so a build that fails has to say it too";
  EXPECT_EQ(Lines(after("NOTE: of something else")), Lines(good));
  const std::string one = step(1);
  EXPECT_LE(Lines(one), 2) << one;
  EXPECT_TRUE(one.contains("test_1") && one.contains("Suite.Case1") && one.contains("tmp/logs/")) << one;
  const std::string forty = step(40);
  EXPECT_LE(Lines(forty), 15) << forty;
  EXPECT_LE(forty.size(), 1536U) << forty << "See docs/rules/a-program-prints-only-what-one-acts-on.md";
  EXPECT_TRUE(forty.contains("40 of 134") && forty.contains("30 more")) << forty;

  for (const std::string words :
       {"build foo", "test dev moon", "perf release", "play dev editor", "test replays dev"}) {
    const std::string said = Refused(words);
    EXPECT_LE(Lines(said), 3) << said;
    EXPECT_LE(said.size(), 400U) << said;
  }

  const std::string scfa = "-P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() + "\" -- ";
  const std::string help = rules::Prints(scfa + "help");
  EXPECT_LE(Lines(help), 45) << help;
  EXPECT_LE(help.size(), 2560U) << help;
  EXPECT_LE(rules::Prints(scfa + "help --json").size(), 16384U);
}

namespace
{
  /** What makes ctest fail a program of GoogleTest that ran nothing. */
  const std::vector<rules::Need> kEmptyFails{
    {"cmake/ScfaTests.cmake",
     "_scfa_tests_fail_when_empty",
     "file",
     {"CONFIGURE", "*GTEST_FAIL_IF_NO_TEST_LINKED} 1*", "*GTEST_FAIL_IF_NO_TEST_SELECTED} 1*"},
     "a test whose file is no longer linked, or that a filter no longer finds by its name, passes without having run"},
    {"cmake/ScfaTests.cmake",
     "_scfa_tests_fail_when_empty",
     "set_property",
     {"DIRECTORY", "${CMAKE_SOURCE_DIR}", "TEST_INCLUDE_FILES", "${file}"},
     "ctest never reads the file"},
    {"cmake/ScfaTests.cmake", "scfa_add_tests_target", "_scfa_tests_fail_when_empty", {}, "nobody writes the file"},
  };
} // namespace

TEST(
  PartRules,
  ATestProgramThatRunsNothingFails
)
{
  rules::ExpectKept([](const rules::Texts& texts) {
    return rules::Missing(texts, kEmptyFails);
  });
  rules::ExpectEveryWordCounts(kEmptyFails);
}
