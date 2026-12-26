// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
//
// The linters and formatters (cmake/launch/lint.cmake) look at each file that git tracks, with fixed programs, and no
// setting takes away a check that finds hidden failures. What they find is their own matter: `scfa check`
// and .github/workflows/script-lint.yml run them.
#include "Rules.h"

namespace
{
  using namespace rules;

  constexpr const char* kLint = "cmake/launch/lint.cmake";
  constexpr const char* kCheck = "cmake/launch/commands/check.cmake";
  constexpr const char* kPins = "cmake/launch/linters/requirements.txt";
  constexpr const char* kWorkflow = ".github/workflows/script-lint.yml";
  constexpr const char* kSection = "docs/rules/every-script-passes-its-linter.md says how a check is switched off";

  const std::vector<Need> kNeeds{
    {kLint,
     "_scfa_lint_sort",
     "scfa_git",
     {"tracked", "ls-files", "--cached", "--others", ":(exclude,attr:linguist-vendored)"},
     "a file on no list would never be looked at, and nobody would know"},
    {kLint,
     "_scfa_lint_sort",
     "foreach",
     {"settings", "cmake/launch/lint.cmake", "${SCFA_LINTERS}/${kind}.cmake"},
     "after a change to a setting or a version the files that did not change would have findings that nobody sees"},
    {kLint, "scfa_lint", "if", {"unsettled"}, "a new language would come in without anybody deciding who looks at it"},
    {kLint,
     "scfa_lint",
     "if",
     {"NOT", "status", "EQUAL", "0", "AND", "NOT", "with"},
     "a linter that crashes would count as one that found nothing"},
    {kLint,
     "scfa_lint",
     "if",
     {"NOT", "status", "EQUAL", "0", "AND", "NOT", "different"},
     "a formatter that crashes would count as one that found nothing"},
    {kLint,
     "scfa_lint",
     "string",
     {"APPEND", "lacking", "${kind}: ${lacks}*"},
     "a linter that is missing would count as passed"},
    {kLint,
     "_scfa_lint_has_no_empty_word",
     "if",
     {"IN_LIST", "ARGN"},
     "CMake leaves an empty word out, and the program takes the next one for it: actionlint read no workflow at all"},
    {kLint, "scfa_lint_check", "_scfa_lint_has_no_empty_word", {"${of_COMMAND}"}, "a linter would miss a word"},
    {kLint,
     "scfa_lint_format",
     "_scfa_lint_has_no_empty_word",
     {"${of_LIST};${of_TEXT}"},
     "a formatter would miss a word"},
    {kCheck, "scfa_check_lint", "scfa_check_left_out", {"${left_out}"}, "`check` would say that all of it ran"},
    {kCheck, "scfa_check_lint", "if", {"NOT", "right"}, "`check` would say \"passed\" with findings"},
    {"cmake/launch/commands/test/scripts.cmake",
     "scfa_test_scripts",
     "if",
     {"left_out", "OR", "NOT", "right"},
     "`test` would say \"passed\" with findings, or without a linter that is missing"},
    {kLint,
     "_scfa_lint_look_at_list",
     "list",
     {"REMOVE_ITEM", "now", "${before}"},
     "a file with new findings could be put on the list of those that are not clean"},
    {kLint,
     "scfa_lint",
     "_scfa_lint_wrong",
     {"*first take this line out of*"},
     "nobody would know how to format a file that cannot be formatted in part"},
  };

  TEST(
    LintRules,
    NothingIsLeftOutWithoutAWord
  )
  {
    ExpectKept([](const Texts& texts) {
      return Missing(texts, kNeeds);
    });
  }

  TEST(
    LintRules,
    NothingIsLeftOutWithoutAWord_FindsEachWord
  )
  {
    ExpectEveryWordCounts(kNeeds);
  }

  /** What a settings file switches off for all files, beyond what was decided. */
  Breaches ChecksThatAreOffEverywhere(
    const Texts& texts
  )
  {
    struct Settings
    {
      const char* file;
      std::regex off;     ///< group 1 is the check
      std::regex decided; ///< the checks that may be off: only another way to write the same, or without a subject here
    };
    static const std::vector<Settings> settings{
      {".shellcheckrc", std::regex(R"((SC[0-9]+))"), std::regex("SC2250|SC2292")},
      {"ruff.toml",
       std::regex(R"('([A-Z]+[0-9]*)')"),
       std::regex(
         "ALL|COM812|D|D206|D300|E11[147]|ISC002|Q|W191|EM|FBT|N818|PTH|TRY003|UP031|PERF203|CPY001|C901|PLR09|"
         "PLR2004|ANN|INP001|PLC0415|T20|S101|S404|S603|S607|SLF001|PT"
       )},
      {".github/zizmor.yml", std::regex(R"(^  ([a-z-]+):)"), std::regex("anonymous-definition")},
      {"cmake/launch/linters/PSScriptAnalyzerSettings.psd1",
       std::regex(R"('(PS[A-Za-z]+)')"),
       std::regex("PSAvoidUsingWriteHost")},
    };
    Breaches breaches;
    for (const Settings& each : settings) {
      for (const auto& [number, line] : Lines(texts.at(each.file))) {
        if (line.find_first_not_of(' ') != std::string::npos && line[line.find_first_not_of(' ')] == '#') {
          continue;
        }
        for (auto it = std::sregex_iterator(line.begin(), line.end(), each.off); it != std::sregex_iterator(); ++it) {
          if (!std::regex_match((*it)[1].str(), each.decided)) {
            breaches.push_back(
              {each.file,
               number,
               (*it)[1].str() + " is off for all files",
               "nobody learns any more of a fault that it finds: hidden failures, wrong quotes, a status that nobody "
               "reads and actions without a digest reached this project through such gaps",
               std::string("Correct the place, or switch it off there with the reason. ") + kSection}
            );
          }
        }
      }
    }
    return breaches;
  }

  TEST(
    LintRules,
    NoCheckIsSwitchedOffForAllFiles
  )
  {
    ExpectKept(ChecksThatAreOffEverywhere);
  }

  TEST(
    LintRules,
    NoCheckIsSwitchedOffForAllFiles_FindsEachSetting
  )
  {
    const auto plant = [](const std::string& file, const std::string& from, const std::string& to) {
      ExpectFound(ChecksThatAreOffEverywhere, Planted(Checkout(), file, from, to), file, "is off for all files");
    };
    plant(".shellcheckrc", "disable=SC2250", "disable=SC2250,SC2312");
    plant("ruff.toml", "'S603', ", "'S603', 'S602', ");
    plant(".github/zizmor.yml", "rules:\n", "rules:\n  unpinned-uses:\n    disable: true\n");
    plant(
      "cmake/launch/linters/PSScriptAnalyzerSettings.psd1",
      "'PSAvoidUsingWriteHost'",
      "'PSAvoidUsingWriteHost', 'PSAvoidUsingEmptyCatchBlock'"
    );
  }

  /** Checks that are switched off at one place without a word why. */
  Breaches ChecksThatAreOffWithoutAReason(
    const Texts& texts
  )
  {
    static const std::regex off(R"(# *(shellcheck disable=|noqa|zizmor: *ignore)[^#]*(#.*)?$)");
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      for (const auto& [number, line] : Lines(text)) {
        std::smatch found;
        if (std::regex_search(line, found, off) && found[2].length() < 10) {
          breaches.push_back(
            {file,
             number,
             "a check is switched off here without the reason",
             "the next reader cannot tell a decision from a way around a finding",
             std::string("Put it behind another #. ") + kSection}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    LintRules,
    EachCheckThatIsOffHasItsReason
  )
  {
    ExpectKept(ChecksThatAreOffWithoutAReason);
  }

  TEST(
    LintRules,
    EachCheckThatIsOffHasItsReason_FindsEachKind
  )
  {
    ExpectFound(
      ChecksThatAreOffWithoutAReason,
      Planted(Checkout(), "tools/perf/perf.sh", "", "# shellcheck disable=SC2086\n"),
      "tools/perf/perf.sh",
      "without the reason"
    );
    ExpectFound(
      ChecksThatAreOffWithoutAReason,
      Planted(Checkout(), kWorkflow, "", "      # zizmor: ignore[unpinned-uses]\n"),
      kWorkflow,
      "without the reason"
    );
  }

  /** Programs that are fetched without a digest, so that somebody else decides what runs here. */
  Breaches ProgramsWithoutADigest(
    const Texts& texts
  )
  {
    static const std::string why = "whoever changes the file at its source then runs code on each developer's computer";
    Breaches breaches;
    const std::string& tools = texts.at("cmake/settings/tools.cmake");
    for (const char* const pins : {kPins}) {
      for (const auto& [number, line] : Lines(texts.at(pins))) {
        if (
          !line.empty() && line[0] != '#' && line[0] != ' ' &&
          !std::regex_search(line, std::regex(R"(==\S+ (; [^\\]+ )?\\$)"))
        ) {
          breaches.push_back(
            {pins, number, line + " has no digest", why, "Make the file again as its first lines say"}
          );
        }
      }
    }
    for (const auto& [file, text] : texts) {
      if (!file.starts_with("cmake/launch/linters/") || !file.ends_with(".cmake")) {
        continue;
      }
      for (const Command& command : ReadCMake(file, text)) {
        if (command.name != "scfa_lint_archive") {
          continue;
        }
        for (std::size_t i = 3; i < command.words.size(); i += 2) { // <name> URL <url>, then <system> <file>
          const std::string row = "scfa_tool(ALL " + command.At(0) + " ";
          const std::size_t begin = tools.find(row);
          const std::string own =
            begin == std::string::npos ? "" : tools.substr(begin, tools.find("\n\n", begin) - begin);
          const std::string end = own.substr(0, own.find("\nscfa_tool(", 1));
          if (!std::regex_search(end, std::regex("SHA256 " + command.At(i) + " [0-9a-f]{64}"))) {
            breaches.push_back(
              {file,
               command.line,
               command.At(i + 1) + " has no SHA-256",
               why,
               "Write it as SHA256 " + command.At(i) + " into the row ALL " + command.At(0) +
                 " of cmake/settings/tools.cmake"}
            );
          }
        }
      }
    }
    return breaches;
  }

  TEST(
    LintRules,
    EachProgramHasItsDigest
  )
  {
    ExpectKept(ProgramsWithoutADigest);
  }

  TEST(
    LintRules,
    EachProgramHasItsDigest_FindsEachMistake
  )
  {
    for (const char* const pins : {kPins}) {
      ExpectFound(ProgramsWithoutADigest, Planted(Checkout(), pins, "", "black==26.1.0\n"), pins, "no digest");
    }
    const std::string file = "cmake/launch/linters/workflows.cmake";
    ExpectFound(
      ProgramsWithoutADigest,
      Planted(Checkout(), "cmake/settings/tools.cmake", "SHA256 linux-arm64 3", "SHA256 linux-arm64 latest"),
      file,
      "has no SHA-256"
    );
  }

  /** What would let the workflow look at other files than `check` does. */
  Breaches SecondLists(
    const Texts& texts
  )
  {
    Breaches breaches;
    const std::string text = std::regex_replace(texts.at(kWorkflow), std::regex(R"((^|\n) *#[^\n]*)"), "$1");
    for (const auto& [number, line] : Lines(text)) {
      if (std::regex_search(line, std::regex(R"(^ +paths(-ignore)?:)"))) {
        breaches.push_back(
          {kWorkflow,
           number,
           "`paths` is a second list of the files that linters look at",
           "a new kind of file would be missing in one of the two, and a script without an ending in both",
           "Leave it out: the first job asks `scfa check --kinds`. "
           "docs/rules/every-fact-has-one-source-of-truth.md"}
        );
      }
    }
    for (const char* command : {"scfa check --kinds", "scfa check script-lint"}) {
      if (!text.contains(command)) {
        breaches.push_back(
          {kWorkflow,
           1,
           std::string("does not run `") + command + "`",
           "GitHub would look at other files, or in another way, than a developer's `check`",
           "Run the command; what it does belongs into cmake/launch/lint.cmake"}
        );
      }
    }
    return breaches;
  }

  TEST(
    LintRules,
    TheWorkflowHasNoListOfItsOwn
  )
  {
    ExpectKept(SecondLists);
  }

  TEST(
    LintRules,
    TheWorkflowHasNoListOfItsOwn_FindsEachMistake
  )
  {
    ExpectFound(
      SecondLists,
      Planted(Checkout(), kWorkflow, "  pull_request:\n", "  pull_request:\n    paths: ['**.sh']\n"),
      kWorkflow,
      "second list"
    );
    ExpectFound(SecondLists, Planted(Checkout(), kWorkflow, "check --kinds", "check"), kWorkflow, "--kinds");
    ExpectFound(
      SecondLists,
      Planted(Checkout(), kWorkflow, "run: sh ./scfa check script-lint", "run: true"),
      kWorkflow,
      "script-lint"
    );
  }
} // namespace
