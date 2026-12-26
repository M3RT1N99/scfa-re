// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
//
// What holds for every script of the launch commands and of the caches: it does the same with every CMake, uses the
// whole computer, and never gives up because of the time.
#include "Rules.h"

#include <array>

namespace
{
  using namespace rules;

  constexpr const char* kSteps = "cmake/launch/steps.cmake";
  constexpr const char* kShared = "cmake/ScfaCache.cmake";

  const std::string kOurScripts =
    R"((launch|cmake/launch)/.*|cmake/Scfa(Cache\w*|Downloads|Dependencies|KnownChecks|Lock|WriteFile|BuildOnce\w*|)"
    R"(Compil\w*|FindCcache|LongLists|Network|Preprocess)\.(cmake|sh))";

  /** The scripts that something starts with `cmake -P`, and all that they include. */
  std::map<std::string, std::string> StartedAlone(
    const Texts& texts
  )
  {
    static const std::regex name(R"(([A-Za-z-]+\.cmake)$)");
    std::map<std::string, std::string> by; // script, who starts or includes it
    std::vector<std::string> next;
    const auto add = [&](const Command& command, const std::string& word) {
      std::smatch match;
      if (!std::regex_search(word, match, name)) {
        return;
      }
      for (const char* const folder : {"cmake/", "cmake/launch/"}) {
        if (const std::string file = folder + match[1].str(); texts.contains(file) && !by.contains(file)) {
          by[file] = command.file;
          next.push_back(file);
        }
      }
    };
    for (const Command& command :
         CommandsOf(texts, R"((cmake|launch)/.*(\.cmake|CMakeLists\.txt|\.sh)|scfa|CMakeLists\.txt)")) {
      for (std::size_t index = 0; index + 1 < command.words.size(); ++index) {
        if (command.words[index].text == "-P") {
          add(command, command.words[index + 1].text);
        }
      }
    }
    for (const auto& [file, text] : texts) {
      if (file.ends_with(".cmake") && text.contains("CMAKE_SCRIPT_MODE_FILE") && !by.contains(file)) {
        by[file] = "somebody"; // it asks whether it was started alone, so somebody does that
        next.push_back(file);
      }
    }
    for (const auto& [file, text] : texts) { // scfa.cmake includes a command by the name that somebody typed
      if (file.starts_with("cmake/launch/") && file.ends_with(".cmake") && !by.contains(file)) {
        by[file] = "cmake/launch/scfa.cmake";
        next.push_back(file);
      }
    }
    while (!next.empty()) {
      const std::string file = next.back();
      next.pop_back();
      for (const Command& command : CommandsOf({*texts.find(file)}, ".*")) {
        if (command.name == "include") {
          add(command, command.At(0));
        }
      }
    }
    return by;
  }

  /**
   * A project says in its first line for which CMake it is written. A script that `cmake -P` starts has to say it
   * itself, and so has every file that others include: a function has the policies of the place where it is defined.
   */
  Breaches ScriptsWithoutPolicies(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const auto& [file, by] : StartedAlone(texts)) {
      if (file.starts_with("cmake/launch/") && by == "cmake/launch/scfa.cmake") {
        continue; // scfa.cmake includes these, after its own ScfaPolicy.cmake
      }
      const Commands commands = CommandsOf({*texts.find(file)}, ".*");
      // A file without functions has the policies of the script that includes it.
      if (!by.ends_with(".sh") && std::ranges::none_of(commands, [](const Command& command) {
        return command.name == "function" || command.name == "macro";
      })) {
        continue;
      }
      const Command* first = nullptr;
      bool says = false;
      for (const Command& command : commands) {
        const std::string& name = command.name;
        if (name == "include" && command.At(0).ends_with("/ScfaPolicy.cmake") && command.At(1) == "NO_POLICY_SCOPE") {
          says = true;
          break;
        }
        if (name != "include_guard" && name != "if" && name != "endif") {
          first = &command;
          break;
        }
      }
      if (!says && first != nullptr) {
        breaches.push_back(
          {file,
           first->line,
           first->name + "(...) before the file says for which CMake it is written",
           by +
             " starts or includes it with `cmake -P`, where no project has said so. A CMake before 4 "
             "then behaves like one from 2009: if(... IN_LIST ...) is an error or never true",
           "Begin the file with include(<the folder cmake>/ScfaPolicy.cmake NO_POLICY_SCOPE)"}
        );
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    EachSaysForWhichCMakeItIsWritten
  )
  {
    const auto scripts = StartedAlone(Checkout());
    for (const char* const file : {kShared, "cmake/ScfaDownloads.cmake", kSteps}) {
      EXPECT_TRUE(scripts.contains(file)) << file << " is started or included by a script";
    }
    ExpectKept(ScriptsWithoutPolicies);
  }

  TEST(
    ScriptRules,
    EachSaysForWhichCMakeItIsWritten_FindsOneThatDoesNot
  )
  {
    const auto plant = [](const std::string& file, const std::string& to) {
      const std::regex version(R"(include\("[^"]*/ScfaPolicy\.cmake" NO_POLICY_SCOPE\))");
      Texts planted = Checkout();
      planted[file] = std::regex_replace(planted[file], version, to);
      ExpectFound(ScriptsWithoutPolicies, planted, file, "before the file says");
    };
    plant(kShared, "");
    plant(kShared, "function(f)\nendfunction()\ninclude(\"x/ScfaPolicy.cmake\" NO_POLICY_SCOPE)"); // too late for f
    plant("cmake/launch/scfa.cmake", "");
  }

  const std::vector<Never> kNevers{
    {R"(cmake/launch/.*\.cmake)",
     "execute_process|scfa_run|scfa_try",
     "-E (cmake_)?echo( |$)",
     "",
     "a text of more than 32,767 characters, as a long list is, would not be printed on Windows, without a word",
     "Print it with scfa_print",
     "execute_process(COMMAND \"${CMAKE_COMMAND}\" -E echo \"${text}\")"},
    {kOurScripts.c_str(),
     ".*",
     R"((^| )(g?timeout|TIMEOUT|--(test-)?timeout|--stop-time|--max-time)( (?!(0|1000000000)( |$))|$))",
     "",
     "a slow computer, a cold cache or a sanitizer needs many times as long, and work that was nearly done is lost",
     "Leave the time out. Show progress instead, so that people see whether it still works",
     "execute_process(COMMAND x TIMEOUT 600)"},
    // A server's silence is no work that takes long: nothing arrives. That one limit has one value, in one place.
    {kOurScripts.c_str(),
     ".*",
     R"((^| )INACTIVITY_TIMEOUT(?! \$\{SCFA_SILENCE\}( |$))|low_?speed|^SCFA_SILENCE )",
     R"(cmake/ScfaNetwork\.cmake .*)",
     "a shorter silence than the one of cmake/ScfaNetwork.cmake ends a download that only waits for a slow server",
     "Use SCFA_SILENCE and SCFA_GIT_SILENCE as they are",
     "file(DOWNLOAD x INACTIVITY_TIMEOUT 5)"},
    {kOurScripts.c_str(),
     ".*",
     "(^| )(--stop-on-failure|--fail-fast|--gtest_fail_fast|--failfast)( |$)",
     "",
     "a developer then sees one failure for each run instead of all of them",
     "Let all of it run",
     "scfa_run(\"\" ctest --stop-on-failure)"},
    {kOurScripts.c_str(),
     ".*",
     R"((^| )((-j|--jobs|--parallel)[ =]*[0-9]+|-j)( |$))",
     "",
     "a fixed number leaves threads of a large computer idle and overloads a small one",
     "Take the number of scfa_jobs (cmake/launch/steps.cmake), which reads the machine",
     "scfa_run(\"\" cmake --build x --parallel 8)"},
    {R"(cmake/launch/.*)",
     "cmake_host_system_information",
     "NUMBER_OF_(LOGICAL|PHYSICAL)_CORES",
     // The system's file corrects what CMake says of a container.
     R"(cmake/launch/(steps\.cmake \w+|systems/\w+\.cmake scfa_machine_limits))",
     "one function decides how many jobs run, from the threads and the memory. A second one forgets one of them",
     "Take the number of scfa_jobs (cmake/launch/steps.cmake)",
     "cmake_host_system_information(RESULT n QUERY NUMBER_OF_LOGICAL_CORES)"},
    {kOurScripts.c_str(),
     ".*",
     "(^| )(taskpolicy|cpulimit|nice|renice)( |$)",
     "",
     "a Mac runs such a program on its slow cores only",
     "Start the program as it is",
     "scfa_run(\"\" nice cmake)"},
  };

  // The words of a script stand in one line here, so each program is asked for right before its options.
  const std::vector<Never> kGivesUp{
    {R"(.*\.(sh|ya?ml|psm?1))",
     "sh",
     // A call with an option, an address, a variable or a line's end after it; else `curl` is the name of a package.
     // One of this computer's own servers has nothing to do with a network.
     R"((^| |/)curl(\.exe)? (?!--retry [1-9][0-9]* --retry-all-errors )(?!.{0,80}//127\.0\.0\.1)(-|\\|"?(https?:|\$))\S*)",
     "",
     "one answer of an overloaded server, as GitHub's 504, stops a build that has nothing wrong",
     "Write `curl --retry 5 --retry-all-errors` and the other options after it. There is no limit on the time",
     "curl -fsSL -o x https://a.b/c"},
    {R"(.*\.(ya?ml|psm?1))",
     "sh",
     R"((^| )([Ii]nvoke-([Ww]eb[Rr]equest|[Rr]est[Mm]ethod)|iwr|irm) \S+)",
     "",
     "it does not ask again when the connection breaks, and one break stops a build that has nothing wrong",
     "Write `curl.exe --retry 5 --retry-all-errors -fsSL -o <file> <url>` and look at $LASTEXITCODE",
     "Invoke-WebRequest https://a.b/c -OutFile x"},
  };

  TEST(
    ScriptRules,
    ARefusedDownloadIsAskedForAgain
  )
  {
    ExpectKept([](const Texts& texts) {
      return Found(texts, kGivesUp);
    });
  }

  TEST(
    ScriptRules,
    ARefusedDownloadIsAskedForAgain_FindsEachThatGivesUp
  )
  {
    ExpectEachIsFound(kGivesUp, ".github/workflows/parity-prewarm.yml");
    ExpectFound(
      [](const Texts& texts) {
      return Found(texts, kGivesUp);
    },
      Planted(Checkout(), "tools/linux/toolchain.sh", " --retry 5 --retry-all-errors", ""),
      "tools/linux/toolchain.sh",
      "curl"
    );
    ExpectFound(
      [](const Texts& texts) {
      return Found(texts, kGivesUp);
    },
      Planted(Checkout(), ".github/actions/windows-build/get-llvm.ps1", " --retry 5 --retry-all-errors", ""),
      ".github/actions/windows-build/get-llvm.ps1",
      "curl"
    );
  }

  TEST(
    ScriptRules,
    NoTimeLimitAndNoFixedNumberOfJobs
  )
  {
    ExpectKept([](const Texts& texts) {
      return Found(texts, kNevers);
    });
  }

  TEST(
    ScriptRules,
    NoTimeLimitAndNoFixedNumberOfJobs_FindsEach
  )
  {
    ExpectEachIsFound(kNevers, "cmake/launch/change.cmake");
  }

  const std::vector<Need> kNeeds{
    {kSteps,
     "",
     "cmake_host_system_information",
     {"NUMBER_OF_LOGICAL_CORES"},
     "a build runs one job for each hardware thread, and one core can have two"},
    {kSteps, "", "scfa_jobs", {"build"}, "the build would get another number of jobs than the memory allows"},
    {kSteps, "", "scfa_jobs", {"test"}, "the tests would run one after the other"},
    {kSteps, "", "set", {"tests", "ctest", "--parallel", "${jobs}"}, "the tests would run one after the other"},
    {"cmake/launch/commands/test/coverage.cmake",
     "",
     "scfa_test_command",
     {"tests", "coverage"},
     "the tests would run one after the other"},
  };

  TEST(
    ScriptRules,
    TheMachineDecidesTheNumberOfJobs
  )
  {
    ExpectKept([](const Texts& texts) {
      return Missing(texts, kNeeds);
    });
  }

  TEST(
    ScriptRules,
    TheMachineDecidesTheNumberOfJobs_FindsEachWord
  )
  {
    ExpectEveryWordCounts(kNeeds);
  }

  /** The presets of the commands: no fixed number of jobs, no end after a time or after the first failure. */
  Breaches PresetsThatGiveUp(
    const Texts& texts
  )
  {
    const Presets presets(texts);
    static const std::regex ours(kOurPresets);
    Breaches breaches;
    for (const char* const kind : {"buildPresets", "testPresets"}) {
      const auto* const all = presets.json.Get(kind);
      for (const auto& preset : all == nullptr ? decltype(presets.json.items){} : all->items) {
        const std::string name = preset.String("name");
        if (!std::regex_match(name, ours)) {
          continue;
        }
        const auto breach = [&](const std::string& what, const std::string& why, const std::string& todo) {
          breaches.push_back({kPresets, presets.LineOf(name), name + ": " + what, why, todo});
        };
        const auto* const execution = preset.Get("execution");
        if (preset.Get("jobs") != nullptr || (execution != nullptr && execution->Get("jobs") != nullptr)) {
          breach(
            "a fixed number of jobs",
            "it leaves threads of a large computer idle and overloads a small one",
            "Leave it out: scfa_jobs (cmake/launch/steps.cmake) reads the machine"
          );
        }
        if (execution != nullptr && execution->Get("stopOnFailure") != nullptr) {
          breach(
            "stopOnFailure", "a developer then sees one failure for each run instead of all of them", "Leave it out"
          );
        }
        // Without a value of its own a test ends after 1500 s: ctest has no way to say "never".
        const auto* const limit = execution == nullptr ? nullptr : execution->Get("timeout");
        if (
          std::string(kind) == "testPresets" && preset.Get("inherits") == nullptr &&
          (limit == nullptr || std::strtod(limit->text.c_str(), nullptr) < 1e9)
        ) {
          breach(
            "no timeout of 1000000000 s",
            "ctest ends a test after 1500 s unless the preset says otherwise, and a "
            "test with a sanitizer on a slow computer takes longer",
            "Keep \"timeout\": 1000000000 in \"execution\""
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    NoPresetGivesUp
  )
  {
    ExpectKept(PresetsThatGiveUp);
  }

  TEST(
    ScriptRules,
    NoPresetGivesUp_FindsEachWay
  )
  {
    const std::string kept = "\"timeout\": 1000000000";
    const std::vector<std::pair<std::string, std::string>> plants{
      {"\"timeout\": 600", "timeout"},
      {kept + ", \"jobs\": 8", "jobs"},
      {kept + ", \"stopOnFailure\": true", "stopOnFailure"}
    };
    for (const auto& [to, part] : plants) {
      ExpectFound(PresetsThatGiveUp, Planted(Checkout(), kPresets, kept, to), kPresets, part);
    }
  }

  /** Each file that a shell reads has Unix line ends in every checkout. In .gitattributes the last pattern counts. */
  Breaches ShellFilesWithWindowsLineEnds(
    const Texts& texts
  )
  {
    std::vector<std::pair<std::regex, std::string>> patterns;
    if (const auto attributes = texts.find(".gitattributes"); attributes != texts.end()) {
      std::istringstream lines(attributes->second);
      for (std::string line; std::getline(lines, line);) {
        const std::size_t space = line.find(' ');
        if (line.starts_with('#') || space == std::string::npos) {
          continue;
        }
        // A pattern with a slash holds from the root, and one at its start says nothing else.
        const std::size_t start = line.starts_with('/') ? 1 : 0;
        std::string pattern;
        for (const char letter : line.substr(start, space - start)) {
          pattern += letter == '*' ? "[^/]*" : letter == '.' ? "\\." : std::string(1, letter);
        }
        if (!line.substr(0, space).contains('/')) {
          pattern = "(.*/)?" + pattern; // such a pattern holds in every folder
        }
        patterns.emplace_back(std::regex(pattern), line.substr(space));
      }
    }
    static const std::regex shell(R"(^#!\s*/\S*(/env +|/)(ba|da|z)?sh\b)");
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.ends_with(".sh") && !std::regex_search(text.substr(0, text.find('\n')), shell)) {
        continue;
      }
      std::string last;
      for (const auto& [pattern, attributes] : patterns) {
        if (std::regex_match(file, pattern)) {
          last = attributes;
        }
      }
      if (!last.contains(" eol=lf")) {
        breaches.push_back(
          {file,
           1,
           "gets Windows line ends in a checkout made on Windows",
           "in WSL a shell takes the carriage returns for a part of its commands",
           "End its name with .sh, or add `" + file +
             " text eol=lf` to .gitattributes, with a / in front of a name in the root"}
        );
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    AShellCanReadItsFilesInEveryCheckout
  )
  {
    ExpectKept(ShellFilesWithWindowsLineEnds);
  }

  TEST(
    ScriptRules,
    AShellCanReadItsFilesInEveryCheckout_FindsEachMistake
  )
  {
    ExpectFound(
      ShellFilesWithWindowsLineEnds,
      Planted(Checkout(), ".gitattributes", "*.sh text eol=lf", "*.sh text"),
      "tools/perf/perf.sh",
      "Windows line ends"
    );
    ExpectFound(
      ShellFilesWithWindowsLineEnds,
      Planted(Checkout(), ".gitattributes", "/scfa text eol=lf\n", ""),
      "scfa",
      "Windows line ends"
    );
  }

  /** What is wrong with the line ends of <file>, whose first line is <line> and to which .gitattributes gives <given>.
   */
  std::string WrongLineEnds(
    const std::string& file,
    const std::string& line,
    const std::string& given
  )
  {
    if (line.starts_with("#!") && !given.contains(" eol=lf")) {
      return file + " starts with #!, and Linux finds no program whose name ends with a carriage return";
    }
    if ((file.ends_with(".cmd") || file.ends_with(".bat")) && !given.contains(" eol=crlf")) {
      return file + " is read by cmd, which finds the labels of a script reliably only with Windows line ends";
    }
    return "";
  }

  /** What git says about this checkout. It belongs to another user where a container has it from outside. */
  std::string Git(
    const std::string& arguments
  )
  {
    return Output("git -c safe.directory=* -c core.quotePath=off -C \"" + kSource.generic_string() + "\" " + arguments);
  }

  TEST(
    ScriptRules,
    EachProgramHasItsLineEndsInEveryCheckout
  )
  {
    std::istringstream files(Git("ls-files --eol"));
    std::size_t programs = 0;
    for (std::string line; std::getline(files, line);) { // i/lf    w/lf    attr/text eol=lf<tab><file>
      const std::size_t tab = line.find('\t');
      if (!line.starts_with("i/") || tab == std::string::npos) {
        GTEST_SKIP() << "git does not know this checkout: " << line;
      }
      const std::string file = line.substr(tab + 1);
      const std::string given = line.substr(0, tab) + " ";
      std::string first(2, ' ');
      std::ifstream(kSource / file, std::ios::binary).read(first.data(), 2);
      programs += first == "#!";
      EXPECT_EQ(WrongLineEnds(file, first, given), "") << "Add its kind to .gitattributes, as in `*.py text eol=lf`";
    }
    EXPECT_GT(programs, 0U);
  }

  TEST(
    ScriptRules,
    EachProgramHasItsLineEndsInEveryCheckout_FindsEachMistake
  )
  {
    EXPECT_NE(WrongLineEnds("tools/a", "#!", "i/lf w/lf attr/text "), "");
    EXPECT_NE(WrongLineEnds("tools/a", "#!", "i/lf w/lf attr/text eol=crlf "), "");
    EXPECT_NE(WrongLineEnds("a.bat", "@e", "i/lf w/lf attr/ "), "");
    EXPECT_EQ(WrongLineEnds("a.cmd", "@e", "i/lf w/crlf attr/text eol=crlf "), "");
    EXPECT_EQ(WrongLineEnds("a.py", "#!", "i/lf w/lf attr/text eol=lf "), "");
  }

  TEST(
    ScriptRules,
    NoFileOfTheProjectIsIgnored
  )
  {
    // git goes on with a file that it knows, but whoever makes it anew, or another of its kind, gets it into no commit.
    EXPECT_EQ(Git("ls-files --cached --ignored --exclude-per-directory=.gitignore"), "")
      << "Take these files out of what .gitignore names";
  }

  /** Regular expressions of string(REGEX) that match a text without a character. CMake calls that an error before 4. */
  Breaches EmptyMatches(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.ends_with(".cmake")) {
        continue;
      }
      for (const Command& command : ReadCMake(file, text)) {
        if (command.name != "string" || command.At(0) != "REGEX" || command.At(2).contains("${")) {
          continue;
        }
        const std::string pattern = std::regex_replace(command.At(2), std::regex(R"(\\(.))"), "$1");
        bool empty = false;
        try {
          empty = std::regex_search(std::string(), std::regex(pattern));
        } catch (const std::regex_error&) { // of a form that only CMake knows
          continue;
        }
        if (empty) {
          breaches.push_back(
            {file,
             command.line,
             "string(REGEX " + command.At(1) + " \"" + command.At(2) + "\") can match no character at all",
             "a CMake before 4 stops there with an error: GitHub's machines have one, and so do many developers",
             "Write `+` in place of `*`: without a match the result is empty as well"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    AnOlderCMakeCanRunEachRegularExpression
  )
  {
    ExpectKept(EmptyMatches);
  }

  TEST(
    ScriptRules,
    AnOlderCMakeCanRunEachRegularExpression_FindsOneThatMatchesNothing
  )
  {
    ExpectFound(
      EmptyMatches,
      Planted(Checkout(), "cmake/launch/disk.cmake", "REGEX MATCH \"^[^ ]+\" number", "REGEX MATCH \"^[^ ]*\" number"),
      "cmake/launch/disk.cmake",
      "no character"
    );
  }

  /** Conditions that read what a MATCHES of theirs found: CMake puts the variables in before it compares anything. */
  Breaches MatchesReadTooEarly(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.ends_with(".cmake") && !file.ends_with("CMakeLists.txt")) {
        continue;
      }
      for (const Command& command : ReadCMake(file, text)) {
        if (command.name != "if" && command.name != "elseif" && command.name != "while") {
          continue;
        }
        for (std::size_t word = 0, matched = 0; word < command.words.size(); ++word) {
          if (matched != 0 && word > matched + 1 && command.At(word).contains("${CMAKE_MATCH_")) {
            breaches.push_back(
              {file,
               command.line,
               command.name + "(... MATCHES ... " + command.At(word) + ")",
               "the variable still holds what an earlier command found, so the condition decides about another text",
               "Write a second if() inside the first one"}
            );
            break;
          }
          if (matched == 0 && command.At(word) == "MATCHES") {
            matched = word;
          }
        }
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    NoConditionReadsAMatchTooEarly
  )
  {
    ExpectKept(MatchesReadTooEarly);
  }

  TEST(
    ScriptRules,
    NoConditionReadsAMatchTooEarly_FindsOne
  )
  {
    ExpectFound(
      MatchesReadTooEarly,
      {{"cmake/planted.cmake", "if(entry MATCHES \"^a (.+)$\" AND NOT EXISTS \"${CMAKE_MATCH_1}\")\nendif()\n"}},
      "cmake/planted.cmake",
      "MATCHES"
    );
    // The expression itself may come from an earlier match, and a name without ${} is read when its turn comes.
    for (const std::string line :
         {"if(file MATCHES \"^${CMAKE_MATCH_1}$\")",
          "if(entry MATCHES \"^a (.+)$\" AND CMAKE_MATCH_1 STREQUAL from)"}) {
      EXPECT_TRUE(MatchesReadTooEarly({{"cmake/planted.cmake", line + "\nendif()\n"}}).empty()) << line;
    }
  }

  /** What Windows would still read from its starters after `update` has replaced them. */
  Breaches LinesReadAfterAnUpdate(
    const Texts& texts
  )
  {
    // Each ends with the line that starts the next one, or CMake. That line leaves the file for good, except for the
    // one of CMake, which therefore says itself what comes next.
    const std::pair<const char*, std::regex> ends[] = {
      {"scfa.cmd",
       std::regex(
         R"(\n:update\n(rem [^\n]*\n)?set scfa_words=%\*\nsetlocal EnableDelayedExpansion\n"!scfa_cmake!" [^\n]* & [^\n]* & exit /b !scfa_status!\n$)"
       )},
      {"launch/double-click.cmd", std::regex(R"(\n"%~dp0\.\.\\scfa\.cmd" %\*\n$)")},
    };
    Breaches breaches;
    // Options may stand before the command's name. As many words are looked at as cmd can name.
    const std::string start = R"(for %%W in ("%~1" "%~2" "%~3" "%~4" "%~5" "%~6" "%~7" "%~8" "%~9") do )"
                              R"(if /i "%%~W"=="update" goto update)";
    if (!texts.at("scfa.cmd").contains(start)) {
      breaches.push_back(
        {"scfa.cmd",
         1,
         "does not look for `update` in all nine words",
         "with a few options before it, `update` would run from a line that has more lines after it",
         "Keep %~1 to %~9 in that line"}
      );
    }
    for (const auto& [file, end] : ends) {
      const std::string& text = texts.at(file);
      if (!std::regex_search(text, end)) {
        breaches.push_back(
          {file,
           LineAt(text, text.size() - 1),
           "does not end with the one line that runs `update`",
           "`update` replaces this file, and cmd goes on at the same byte of the new one: it would run a piece of a "
           "line",
           "Put what comes after `update` into the line that starts it, behind &"}
        );
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    AnUpdateCanReplaceTheStartersOfWindows
  )
  {
    ExpectKept(LinesReadAfterAnUpdate);
  }

  TEST(
    ScriptRules,
    AnUpdateCanReplaceTheStartersOfWindows_FindsALineAfterIt
  )
  {
    ExpectFound(LinesReadAfterAnUpdate, Planted(Checkout(), "scfa.cmd", " \"%~4\"", ""), "scfa.cmd", "nine words");
    ExpectFound(
      LinesReadAfterAnUpdate,
      Planted(Checkout(), "scfa.cmd", " & exit /b !scfa_status!\n", "\nexit /b !scfa_status!\n"),
      "scfa.cmd",
      "does not end"
    );
    ExpectFound(
      LinesReadAfterAnUpdate,
      Planted(
        Checkout(), "launch/double-click.cmd", "\"%~dp0..\\scfa.cmd\" %*\n", "call \"%~dp0..\\scfa.cmd\" %*\npause\n"
      ),
      "launch/double-click.cmd",
      "does not end"
    );
  }

  /** Lists of files whose folder goes into the pattern as it is: one with a bracket in its path finds nothing. */
  Breaches GlobsOfUnknownFolders(
    const Texts& texts
  )
  {
    const std::regex variable(R"(^\$\{(\w+)\})");
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.starts_with("cmake/") && file != "CMakeLists.txt") {
        continue;
      }
      std::set<std::string> patterns;
      for (const Command& command : ReadCMake(file, text)) {
        if (command.name == "scfa_glob_pattern") {
          patterns.insert(command.At(0));
        }
        if (command.name != "file" || !command.At(0).starts_with("GLOB")) {
          continue;
        }
        for (std::size_t word = 2; word < command.words.size(); ++word) {
          std::smatch found;
          const std::string path = command.At(word);
          if (
            command.At(word - 1) != "RELATIVE" && std::regex_search(path, found, variable) &&
            !patterns.contains(found[1])
          ) {
            breaches.push_back(
              {file,
               command.line,
               "file(" + command.At(0) + ") takes " + path + " as it is",
               "in a folder with [, ? or * in its path it finds nothing and says nothing",
               "scfa_glob_pattern(pattern \"${" + found[1].str() + "}\") before it, and ${pattern} in it"}
            );
          }
        }
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    EachGlobKnowsItsFolder
  )
  {
    ExpectKept(GlobsOfUnknownFolders);
  }

  TEST(
    ScriptRules,
    EachGlobKnowsItsFolder_FindsOneThatDoesNot
  )
  {
    const char* const file = "cmake/launch/commands/check.cmake";
    ExpectFound(
      GlobsOfUnknownFolders,
      Planted(Checkout(), file, "\"${pattern}/*.cmake\"", "\"${SCFA_CHECKS}/*.cmake\""),
      file,
      "as it is"
    );
  }

  /** Starts of ctest that are green when there is no test. A preset says it for all that use it. */
  Breaches TestsThatMayBeNone(
    const Texts& texts
  )
  {
    const std::regex start(R"((^|[ (])ctest (?=-))");
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.starts_with(".github/") && !file.starts_with("cmake/launch/checks/")) {
        continue;
      }
      std::string all = std::regex_replace(text, std::regex(R"(\n  +--)"), " --"); // the next line of the same call
      std::istringstream lines(all);
      for (std::string line; std::getline(lines, line);) {
        if (
          std::regex_search(line, start) && !line.contains("--no-tests=error") && !line.contains("--preset") &&
          line.find_first_not_of(' ') != line.find('#')
        ) {
          breaches.push_back(
            {file,
             LineAt(text, text.find("ctest --")),
             "ctest without --no-tests=error",
             "when a mistake leaves out all tests, it says that all of them passed",
             "Add --no-tests=error"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    NoTestIsNoSuccess
  )
  {
    ExpectKept(TestsThatMayBeNone);
  }

  TEST(
    ScriptRules,
    NoTestIsNoSuccess_FindsOneWithout
  )
  {
    const char* const file = ".github/workflows/linux-client.yml";
    ExpectFound(TestsThatMayBeNone, Planted(Checkout(), file, " --no-tests=error", ""), file, "no-tests");
  }

  /** Warnings of our own in the build files. CMake cannot make an error of one, so the build goes on. */
  Breaches WarningsThatOnlyScrollBy(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.ends_with(".cmake") && !file.ends_with("CMakeLists.txt")) {
        continue;
      }
      for (const Command& command : ReadCMake(file, text)) {
        if ((command.name == "message" || command.name == "set") && command.Has(std::regex("^WARNING$"))) {
          breaches.push_back(
            {file,
             command.line,
             "a warning that stops nothing",
             "it scrolls by among hundreds of lines, and the build goes on as if it were right",
             "Stop with FATAL_ERROR. When the build is right without it, say what was chosen: message(NOTICE \"NOTE: "
             "...\"), "
             "which the commands repeat at the end"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    NoWarningOfOursStopsNothing
  )
  {
    ExpectKept(WarningsThatOnlyScrollBy);
  }

  TEST(
    ScriptRules,
    NoWarningOfOursStopsNothing_FindsEach
  )
  {
    ExpectFound(
      WarningsThatOnlyScrollBy,
      Planted(Checkout(), "src/CMakeLists.txt", "message(NOTICE \"NOTE: Linking", "message(WARNING \"Linking"),
      "src/CMakeLists.txt",
      "stops nothing"
    );
    ExpectFound(
      WarningsThatOnlyScrollBy,
      Planted(Checkout(), "cmake/ScfaApplySettings.cmake", "set(_scfa_stops NOTICE)", "set(_scfa_stops WARNING)"),
      "cmake/ScfaApplySettings.cmake",
      "stops nothing"
    );
  }

  /** Files in the root that build or start the game: a second way beside launch/. */
  Breaches StartFilesInTheRoot(
    const Texts& texts
  )
  {
    const std::regex starts(
      R"(build\.ps1|\b(cmake|ninja|msbuild|scfa|scfa-launch|scfa_client|ForgedAlliance)\b|\bmain(_x64|_x86)?\.exe)",
      std::regex::icase
    );
    const std::regex root(R"([^/]+\.(bat|cmd|command|ps1|sh))");
    // What is said and not done, and the one script that only fetches a program that is no part of the project.
    const std::regex harmless(
      R"(^ *(rem|echo) .*|where cmake\b|\bcmake -P "%~dp0cmake\\ScfaTracyProfiler\.cmake")", std::regex::icase
    );
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (file == "build.ps1" || file == "scfa.cmd" || !std::regex_match(file, root)) {
        continue;
      }
      for (const auto& [number, line] : Lines(text)) {
        std::smatch found;
        const std::string code = std::regex_replace(line, harmless, "");
        if (!std::regex_search(code, found, starts)) {
          continue;
        }
        breaches.push_back(
          {file,
           number,
           "a file in the root that starts a build or the game: " + found.str(),
           "it is a second way beside `scfa`, whose settings nobody keeps the same",
           "Make it a command in cmake/launch/commands, or an option of build.ps1: docs/development/COMMANDS.md says "
           "which may stay"}
        );
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    NothingInTheRootStartsABuildOrTheGame
  )
  {
    ExpectKept(StartFilesInTheRoot);
  }

  TEST(
    ScriptRules,
    NothingInTheRootStartsABuildOrTheGame_FindsEachWay
  )
  {
    for (const std::string text :
         {"powershell -File \"%~dp0build.ps1\" -Profile",
          "cmake --build --preset windows-x64-play",
          "start main_x64.exe"}) {
      Texts texts = Checkout();
      texts["play.bat"] = "@echo off\n" + text + "\n";
      ExpectFound(StartFilesInTheRoot, texts, "play.bat", "in the root");
    }
    EXPECT_TRUE(Checkout().contains("run_tracy.bat")) << "the rule looks at no file of the root";
  }

  /** Builds of the tests in which the linker optimizes the engine again for each test program. */
  Breaches TestsOptimizedAtTheLink(
    const Texts& texts
  )
  {
    const Presets presets(texts);
    Breaches breaches;
    const auto* const builds = presets.json.Get("buildPresets");
    if (builds == nullptr) {
      return breaches;
    }
    for (const auto& build : builds->items) {
      const std::string configure = build.String("configurePreset");
      const auto* const targets = build.Get("targets");
      const bool tests = targets != nullptr && std::ranges::any_of(targets->items, [](const auto& target) {
        return target.text == "scfa_tests";
      });
      if (!tests || !presets.launch.contains(configure) || !presets.On(configure, "THINLTO")) {
        continue;
      }
      breaches.push_back(
        {kPresets,
         presets.LineOf(configure),
         configure + " builds the tests with ThinLTO",
         "the linker would optimize the engine again in each of the many test programs, which takes hours",
         "Give the tests a preset with \"SCFA_MODE\": \"TEST\""}
      );
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    NoTestProgramIsOptimizedAtItsLink
  )
  {
    ExpectKept(TestsOptimizedAtTheLink);
  }

  TEST(
    ScriptRules,
    NoTestProgramIsOptimizedAtItsLink_FindsThePresetThatDoes
  )
  {
    ExpectFound(
      TestsOptimizedAtTheLink,
      Planted(
        Checkout(), kPresets, "\"configurePreset\": \"macos-arm64-test\"", "\"configurePreset\": \"macos-arm64-play\""
      ),
      kPresets,
      "ThinLTO"
    );
  }

  // Lists that look as if they grew, and do not. A function that only hands its arguments on is here too: its callers
  // are looked at themselves.
  const std::regex kShortLists{
    R"(cmake/ScfaBuildOnceRun\.cmake run_recipe (environment|ARGN))" // the few variables that a recipe names
    R"(|cmake/ScfaApplySettings\.cmake _scfa_try_processor options)" // a processor's, and three rows of exact.cmake
    R"(|cmake/ScfaTrySettings\.cmake _scfa_try_run commands)"        // four small files with the options of the rows
    R"(|cmake/ScfaSubmoduleState\.cmake  what)"                      // one command of git
    R"(|cmake/ScfaBringTools\.cmake _scfa_load_from_beside options)" // the few libraries that one program loads
    R"(|cmake/ScfaCheckPresets\.cmake  programs)"                    // one for each processor, with four words
    R"(|cmake/launch/scfa\.cmake  typed)"                            // what somebody typed
    R"(|cmake/ScfaCache\.cmake _scfa_cache_who_writes folders)"      // five of the cache, or those above it
    R"(|cmake/ScfaDependencies\.cmake (_scfa_git ARGN|_scfa_dependencies_at_once commands))" // one program for each
    R"(|cmake/ScfaFindCcache\.cmake _scfa_ask_ccache ARGN)"
    R"(|cmake/launch/change\.cmake scfa_(git|ask_git|new_files|changed_files) ARGN)" // folders that a check names
    R"(|cmake/launch/disk\.cmake scfa_ask_git_there ARGN)"                           // one command of git
    R"(|cmake/launch/with\.cmake (_scfa_with_merge who|scfa_start_with line))" // six variables; what somebody typed
    R"(|cmake/launch/lint\.cmake _scfa_lint_apply parts)" // the lines of one file, and its last one
    R"(|cmake/launch/plan\.cmake _scfa_plan_ask ARGN)" // the planner and its files: a snapshot for each configuration
    R"(|cmake/launch/commands/package\.cmake scfa_release_package ARGN)" // the settings that somebody typed
    R"(|cmake/launch/commands/update\.cmake scfa_print_versions master)"
    R"(|cmake/launch/disk\.cmake scfa_clean_listed (files|ccache))"    // a folder for each preset, and five of tmp/
    R"(|cmake/ScfaPgoShare\.cmake scfa_pgo_matches batch)"             // each of its programs has a line of its own
    R"(|cmake/launch/commands/profile\.cmake _scfa_profile_add files)" // one for each process of one game
    R"(|cmake/launch/steps\.cmake scfa_(try|run|run_logged|configure|build_profile|run_tests) ARGN)"
  };

  /** Lists that grow with what is on the disk, and go to a program on one command line. */
  Breaches LongCommandLines(
    const Texts& texts
  )
  {
    static const std::regex starts("execute_process|scfa_(run|try|ask|git)\\w*");
    static const std::regex whole(R"(\$\{(\w+)\})");
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.ends_with(".cmake")) {
        continue;
      }
      std::map<std::string, std::set<std::string>> growing; // of each function
      int loops = 0;
      for (const Command& command : ReadCMake(file, text)) {
        auto& here = growing[command.function];
        loops += command.name == "foreach" || command.name == "while";
        loops -= command.name == "endforeach" || command.name == "endwhile";
        if (command.name == "file" && command.At(0).starts_with("GLOB")) {
          here.insert(command.At(1));
        } else if (command.name == "list" && command.At(0) == "APPEND" && loops > 0) {
          here.insert(command.At(1));
        } else if (command.name == "string" && command.At(0) == "REGEX" && command.At(1) == "MATCHALL") {
          here.insert(command.At(3));
        } else if (command.name == "string" && command.At(0) == "REGEX" && command.At(3).ends_with(';')) {
          here.insert(command.At(4));
        } else if (command.name == "_scfa_cache_list" || command.name == "get_property") {
          here.insert(command.At(0));
        } else if (command.name == "scfa_take_part") {
          here.erase(command.At(0));
        } else if (std::regex_match(command.name, starts)) {
          for (const Word& word : command.words) {
            std::smatch name;
            if (
              text[word.begin] == '"' || !std::regex_match(word.text, name, whole) ||
              (name[1] != "ARGN" && !here.contains(name[1])) ||
              std::regex_match(file + " " + command.function + " " + name[1].str(), kShortLists)
            ) {
              continue;
            }
            breaches.push_back(
              {file,
               command.line,
               command.function + " gives a program all of " + word.text + " at once",
               "Windows starts no program with more than 32,767 characters on its command line, and says so only in "
               "the "
               "RESULT_VARIABLE",
               "Give it in parts, with scfa_take_part, or add the list to kShortLists with what keeps it short"}
            );
          }
        }
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    NoListOutgrowsACommandLine
  )
  {
    ExpectKept(LongCommandLines);
  }

  TEST(
    ScriptRules,
    NoListOutgrowsACommandLine_FindsEachThatDoes
  )
  {
    const std::string part = "    scfa_take_part(part rest)\n";
    for (const char* const file : {"cmake/ScfaCache.cmake", "cmake/launch/disk.cmake"}) {
      ExpectFound(LongCommandLines, Planted(Checkout(), file, part, "    file(GLOB part *)\n"), file, "${part}");
    }
    ExpectFound(
      LongCommandLines,
      Planted(Checkout(), "cmake/launch/disk.cmake", "\"${du}\" -sk ${part}", "\"${du}\" -sk ${ARGN}"),
      "cmake/launch/disk.cmake",
      "${ARGN}"
    );
  }

  /** Calls to a server that would wait for good when it says nothing more. */
  Breaches EndlessWaitsForAServer(
    const Texts& texts
  )
  {
    static const std::regex git(" (fetch|ls-remote|clone|pull|submodule .*update) ");
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!std::regex_match(file, std::regex(kOurScripts)) || !file.ends_with(".cmake")) {
        continue;
      }
      for (const Command& command : ReadCMake(file, text)) {
        const std::string line = " " + Line(command) + " ";
        const bool download = command.name == "file" && command.At(0) == "DOWNLOAD";
        const bool asks = (command.name == "execute_process" || command.name == "set") &&
          line.contains("${SCFA_GIT}") && std::regex_search(line, git);
        if (
          (download && !line.contains(" INACTIVITY_TIMEOUT ${SCFA_SILENCE} ")) ||
          (asks && !line.contains(" ${SCFA_GIT_SILENCE} "))
        ) {
          breaches.push_back(
            {file,
             command.line,
             "waits for good for a server that says nothing",
             "the lock of the cache entry is held meanwhile, and other checkouts wait for it",
             download ? "Add INACTIVITY_TIMEOUT ${SCFA_SILENCE}" : "Add ${SCFA_GIT_SILENCE} right after git"}
          );
        }
      }
    }
    return breaches;
  }

  const std::vector<Need> kSilenceNeeds{
    {"cmake/ScfaNetwork.cmake",
     "",
     "set",
     {"SCFA_SILENCE", "300"},
     "a server may need minutes before the first byte; less would end downloads that work"},
    {"cmake/launch/change.cmake",
     "scfa_ask_git",
     "execute_process",
     {"${SCFA_GIT_SILENCE}"},
     "`update` and `with` would wait for good for a server that says nothing"},
  };

  TEST(
    ScriptRules,
    NoCallWaitsForASilentServer
  )
  {
    ExpectKept(EndlessWaitsForAServer);
    ExpectKept([](const Texts& texts) {
      return Missing(texts, kSilenceNeeds);
    });
  }

  TEST(
    ScriptRules,
    NoCallWaitsForASilentServer_FindsEach
  )
  {
    ExpectEveryWordCounts(kSilenceNeeds);
    for (const auto& [file, there] : {
           std::pair{"cmake/ScfaDownloads.cmake", " INACTIVITY_TIMEOUT ${SCFA_SILENCE}"},
           std::pair{"cmake/ScfaDownloads.cmake", " ${SCFA_GIT_SILENCE}"},
           std::pair{"cmake/ScfaDependencies.cmake", " ${SCFA_GIT_SILENCE}"},
         }) {
      ExpectFound(EndlessWaitsForAServer, Planted(Checkout(), file, there, ""), file, "waits for good");
    }
    // The silence has a limit, and a limit on the duration beside it is still found.
    ExpectFound(
      [](const Texts& texts) {
      return Found(texts, kNevers);
    },
      Planted(Checkout(), "cmake/ScfaDownloads.cmake", "INACTIVITY_TIMEOUT", "TIMEOUT 900 INACTIVITY_TIMEOUT"),
      "cmake/ScfaDownloads.cmake",
      " TIMEOUT "
    );
  }

  /** The guides, the files that explain a rule, and the tests of launch/. */
  const Texts& GuidesAndTests()
  {
    static const Texts texts = [] {
      Texts all;
      for (const char* const part :
           {"docs/development/COMMANDS.md",
            "docs/development/BUILDING.md",
            "docs/reference/SWITCHES.md",
            "docs/development/TOOLCHAINS.md",
            "CONTRIBUTING.md"}) {
        Read(all, part, std::regex(R"(.*\.md)"));
      }
      Read(all, "docs/rules", std::regex(R"(.*\.md)"));
      Read(all, "cmake", std::regex(R"(.*\.cmake)"));
      Read(all, "tests/launch", std::regex(R"(.*\.cpp)"));
      return all;
    }();
    return texts;
  }

  /** Rules that no guide names, and names in a guide that lead to no rule. */
  Breaches RulesWithoutAGuide(
    const Texts& texts
  )
  {
    std::map<std::string, std::pair<std::string, int>> rules;
    std::set<std::string> suites;
    const std::regex test(R"(\bTEST\(\s*(\w+)\s*,\s*(\w+))");
    for (const auto& [file, text] : texts) {
      for (std::sregex_iterator at(text.begin(), text.end(), test), end; at != end; ++at) {
        suites.insert((*at)[1]);
        rules[(*at)[1].str() + "." + (*at)[2].str()] = {file, LineAt(text, static_cast<std::size_t>(at->position()))};
      }
    }
    Breaches breaches;
    std::set<std::string> words;
    const std::regex name(R"((\w+)(\.(\w+))?)");
    for (const auto& [file, text] : texts) {
      if (file.starts_with("tests/")) {
        continue;
      }
      for (std::sregex_iterator at(text.begin(), text.end(), name), end; at != end; ++at) {
        words.insert((*at)[1]);
        words.insert((*at)[3]);
        if (suites.contains((*at)[1]) && (*at)[3].length() > 3 && !rules.contains(at->str())) { // .cpp is a file
          breaches.push_back(
            {file,
             LineAt(text, static_cast<std::size_t>(at->position())),
             "a rule that is not there: " + at->str(),
             "whoever looks for the reason of a decision finds nothing that guards it",
             "Name the rule that took its place, or take the line out"}
          );
        }
      }
    }
    for (const auto& [rule, place] : rules) {
      const std::string own = rule.substr(rule.find('.') + 1);
      if (!own.contains("Finds") && !words.contains(own)) {
        breaches.push_back(
          {place.first,
           place.second,
           "a rule that no guide names: " + rule,
           "whoever meets it, or wants to change what it guards, does not learn why it is there",
           "Add its row to docs/development/COMMANDS.md, or a rule of the tools to docs/development/TOOLCHAINS.md: "
           "what is decided, why, and "
           "what a change needs"}
        );
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    TheGuidesNameEachRule
  )
  {
    const Breaches breaches = RulesWithoutAGuide(GuidesAndTests());
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
  }

  TEST(
    ScriptRules,
    TheGuidesNameEachRule_FindsBoth
  )
  {
    const char* const guide = "docs/development/COMMANDS.md";
    const char* const tests = "tests/launch/ScriptRules.cpp";
    ExpectFound(
      RulesWithoutAGuide,
      Planted(GuidesAndTests(), guide, "`ScriptRules.NoTestIsNoSuccess`", "`ScriptRules.NoTestIsASuccess`"),
      guide,
      "NoTestIsASuccess"
    );
    ExpectFound(
      RulesWithoutAGuide,
      Planted(GuidesAndTests(), guide, "`ScriptRules.NoTestIsNoSuccess`", ""),
      tests,
      "NoTestIsNoSuccess"
    );
  }

  const std::vector<Never> kLauncherNevers{
    {R"(tools/release/windows/scfa-launch\.cmake)",
     "file",
     R"(^GLOB(_RECURSE)? \w+ (RELATIVE \S+ )?\$\{data\})",
     "",
     "a [ or a * in the name of FAF's data folder would find other files, or none",
     "Look with ${pattern}, in which each of them stands for itself",
     "file(GLOB packages \"${data}/gamedata/*.nx2\")"},
    {R"(tools/release/windows/scfa-launch\.cmake)",
     "list",
     R"(^APPEND option)",
     "",
     "a list loses an empty option and splits one at each ;",
     "Keep each option in a variable of its own, option_<number>",
     "list(APPEND options \"${argument}\")"},
  };

  TEST(
    ScriptRules,
    TheLauncherOfWindowsFindsFilesInAnyFolder
  )
  {
    ExpectKept([](const Texts& texts) {
      return Found(texts, kLauncherNevers);
    });
    ExpectEachIsFound(kLauncherNevers, "tools/release/windows/scfa-launch.cmake");
  }

  /** Scripts that start git with the variables of the git that started them. */
  Breaches GitOfAnotherRepository(
    const Texts& texts
  )
  {
    static const std::regex git(R"((^| )(git|\$\{(SCFA_GIT|_?git)\})( |$))");
    const auto clears = [](const Command& command) {
      return command.name == "include" && command.At(0).ends_with("/ScfaGitVariables.cmake");
    };
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.starts_with("cmake/") || !file.ends_with(".cmake")) {
        continue;
      }
      const bool first = file == "cmake/launch/scfa.cmake"; // the others of its folder run in it
      if (file.starts_with("cmake/launch/") && !first && file != "cmake/launch/check-files.cmake") {
        continue;
      }
      const std::vector<Command> commands = ReadCMake(file, text);
      const auto starts = std::find_if(commands.begin(), commands.end(), [&](const Command& command) {
        return first ? command.name == "include" && command.At(0).ends_with("/steps.cmake")
                     : command.name == "execute_process" && std::regex_search(Line(command), git);
      });
      if (starts != commands.end() && std::find_if(commands.begin(), starts, clears) == starts) {
        breaches.push_back(
          {file,
           starts->line,
           "starts git with the variables of the git that started this",
           "in a hook or `git rebase --exec` git then changes the person's repository, not the one of the folder",
           "Include cmake/ScfaGitVariables.cmake before it"}
        );
      }
    }
    return breaches;
  }

  const std::vector<Need> kGitVariableNeeds{
    {"cmake/ScfaGitVariables.cmake",
     "",
     "foreach",
     {"GIT_ALTERNATE_OBJECT_DIRECTORIES",
      "GIT_COMMON_DIR",
      "GIT_DIR",
      "GIT_GRAFT_FILE",
      "GIT_IMPLICIT_WORK_TREE",
      "GIT_INDEX_FILE",
      "GIT_NO_REPLACE_OBJECTS",
      "GIT_OBJECT_DIRECTORY",
      "GIT_PREFIX",
      "GIT_REPLACE_REF_BASE",
      "GIT_SHALLOW_FILE",
      "GIT_WORK_TREE"},
     "git would take this from the repository that started the script"},
    {"cmake/ScfaGitVariables.cmake",
     "",
     "unset",
     {"ENV{${name}}"},
     "git would take the variables from the repository that started the script"},
  };

  TEST(
    ScriptRules,
    GitWorksOnTheRepositoryOfTheFolder
  )
  {
    ExpectKept(GitOfAnotherRepository);
    ExpectKept([](const Texts& texts) {
      return Missing(texts, kGitVariableNeeds);
    });
  }

  TEST(
    ScriptRules,
    GitWorksOnTheRepositoryOfTheFolder_FindsEach
  )
  {
    ExpectEveryWordCounts(kGitVariableNeeds);
    for (const char* const file :
         {"cmake/launch/scfa.cmake",
          "cmake/launch/check-files.cmake",
          "cmake/ScfaDependencies.cmake",
          "cmake/ScfaDownloads.cmake",
          "cmake/ScfaSubmoduleState.cmake",
          "cmake/ScfaBuildInfo.cmake"}) {
      ExpectFound(
        GitOfAnotherRepository,
        Planted(Checkout(), file, "/ScfaGitVariables.cmake\")", "/ScfaCache.cmake\")"),
        file,
        "starts git"
      );
    }
  }

  constexpr const char* kSampler = "scripts/perf/sampler64.py";

  /** The sampler of Windows measures with the clock that nobody sets, and looks at the game in every round. */
  Breaches SamplerThatMissesTheEnd(
    const Texts& texts
  )
  {
    Breaches breaches;
    const std::string& text = texts.at(kSampler);
    if (const std::size_t at = text.find("time.time()"); at != std::string::npos) {
      breaches.push_back(
        {kSampler,
         1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n')),
         "time.time()",
         "when the computer's clock is set back, `perf` goes on for as long after the game has ended",
         "Use time.monotonic()"}
      );
    }
    static const std::regex look(
      R"(\n    while not ended:\n        now = [^\n]*\n        exited = k32\.WaitForSingleObject\(hp, 0\) == 0\n        ended = exited or )"
    );
    if (!std::regex_search(text, look)) {
      breaches.push_back(
        {kSampler,
         1,
         "a round does not begin with a look whether the game has ended",
         "`perf` ends only when something else in the round happens to come",
         "Ask WaitForSingleObject first in each round"}
      );
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    TheSamplerEndsWithTheGame
  )
  {
    ExpectKept(SamplerThatMissesTheEnd);
    ExpectFound(
      SamplerThatMissesTheEnd,
      Planted(Checkout(), kSampler, "now = time.monotonic()", "now = time.time()"),
      kSampler,
      "time.time()"
    );
    ExpectFound(
      SamplerThatMissesTheEnd,
      Planted(Checkout(), kSampler, "ended = exited or ", "ended = "),
      kSampler,
      "a round does not begin"
    );
  }

  // ---- What is left "for now" ----

  /** Older than the rule, by the file and the words behind the mark. The list only gets shorter: no line joins it. */
  const std::vector<std::pair<std::string, std::string>> kStillThere{
    {"CMakeLists.txt", "Temporary: branches written before the gpg -> scfa namespace rename"},
  };

  const Texts& EveryScript()
  {
    static const Texts texts = [] {
      Texts all = Checkout();
      for (const char* const part : {".github", "android", "cmake", "scripts", "tools"}) {
        Read(all, part, std::regex(R"(.*\.(cmake|gradle|js|kts|ps1|py|sh|toml|ya?ml)|.*CMakeLists\.txt)"));
      }
      return all;
    }();
    return texts;
  }

  /** Comments that call something a workaround or unfinished, and link no issue in the same comment. */
  Breaches LeftForNow(
    const Texts& texts
  )
  {
    static const std::regex marks(R"((^|[^\w])(TODO|FIXME|XXX|HACK)([^\w]|$))");
    static const std::regex words(
      R"((^|[\s("'])(work(s|ed|ing)?[ -]?arounds?|for now|temporarily|temporary([:.,;]|$| (fix|cure|solution|measure|hack|patch)))"
      R"(|quick (fix|patch)|kludge|hacks?|stop-?gap)([^\w]|$))",
      std::regex::icase
    );
    static constexpr std::array kParts{
      "around", "for now", "tempor", "todo", "fixme", "xxx", "hack", "quick", "kludge", "gap"
    };
    static const std::regex comment(R"((?:^|.*?\s)(?:#|//|::|REM\s|\*)(.*))");
    static const std::regex whole(R"(\s*(#|//|::|REM\s|\*|/\*).*)");
    static const std::regex issue(R"(https://[^\s)>\]]*/(issues|pull|work_items|merge_requests)/\d+)");
    Breaches breaches;
    std::set<std::string> old;
    for (const auto& [file, text] : texts) {
      if (file.ends_with(".md") || file.ends_with(".json")) {
        continue; // the guides have rules of their own, and JSON has no comments
      }
      std::vector<std::string> lines;
      std::istringstream in(text);
      for (std::string line; std::getline(in, line);) {
        lines.push_back(line);
      }
      for (std::size_t at = 0; at < lines.size(); ++at) {
        // Nearly no line has one of these, and to look for them is hundreds of times faster than the expressions.
        std::string small = lines[at];
        std::ranges::transform(small, small.begin(), [](const unsigned char c) {
          return static_cast<char>(std::tolower(c));
        });
        if (!std::ranges::any_of(kParts, [&](const char* const part) {
          return small.contains(part);
        })) {
          continue;
        }
        std::smatch match;
        if (!std::regex_match(lines[at], match, comment)) {
          continue;
        }
        const std::string said = match[1].str();
        if (!std::regex_search(said, marks) && !std::regex_search(said, words)) {
          continue;
        }
        std::size_t from = at;
        std::size_t to = at + 1;
        while (from > 0 && std::regex_match(lines[from - 1], whole)) {
          --from;
        }
        while (to < lines.size() && std::regex_match(lines[to], whole)) {
          ++to;
        }
        if (
          std::any_of(
            lines.begin() + static_cast<std::ptrdiff_t>(from),
            lines.begin() + static_cast<std::ptrdiff_t>(to),
            [](const std::string& line) {
          return std::regex_search(line, issue);
        }
          )
        ) {
          continue;
        }
        const auto known = std::ranges::find_if(kStillThere, [&](const auto& entry) {
          return entry.first == file && lines[at].contains(entry.second);
        });
        if (known != kStillThere.end()) {
          old.insert(known->second);
          continue;
        }
        breaches.push_back(
          {file,
           static_cast<int>(at) + 1,
           "something is left for later and no issue is named:" + said,
           "nobody looks for it again, and the next change builds on it "
           "(docs/rules/the-best-design-comes-before-a-trade.md)",
           "Cure it, or write the link of its issue into the comment"}
        );
      }
    }
    for (const auto& [file, words_of_it] : kStillThere) {
      if (!old.contains(words_of_it)) {
        breaches.push_back(
          {file,
           1,
           "it is cured: " + words_of_it,
           "the list of old ones only gets shorter",
           "Take it out of kStillThere"}
        );
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    NothingIsLeftForNowWithoutItsIssue
  )
  {
    EXPECT_LE(
      kStillThere.size(), 1U
    ) << "the list only gets shorter: docs/rules/the-best-design-comes-before-a-trade.md";
    ExpectKept([](const Texts&) {
      return LeftForNow(EveryScript());
    });
  }

  TEST(
    ScriptRules,
    NothingIsLeftForNowWithoutItsIssue_FindsEach
  )
  {
    const auto with = [](const std::string& file, const std::string& line) {
      return Texts{
        {"CMakeLists.txt", EveryScript().at("CMakeLists.txt")}, // the older one stands there
        {file, EveryScript().at(file) + "\n" + line + "\n"},
      };
    };
    const std::string script = "cmake/ScfaCache.cmake";
    for (const char* const said :
         {"# A workaround for the linker",
          "set(a b) # off for now",
          "# TODO: the other systems",
          "# Works around a fault of Ninja",
          "# Temporary: until the next release",
          "# A quick fix",
          "# FIXME",
          "# temporarily switched off"}) {
      ExpectFound(LeftForNow, with(script, said), script, "no issue is named");
    }
    ExpectFound(
      LeftForNow, with(".github/workflows/asan.yml", "# a hack"), ".github/workflows/asan.yml", "no issue is named"
    );
    ExpectFound(
      LeftForNow, with("scripts/perf/sampler.py", "x = 1  # for now"), "scripts/perf/sampler.py", "no issue is named"
    );
    for (const char* const said :
         {"# A workaround for https://github.com/llvm/llvm-project/issues/1",
          "# the folder of temporary files",
          "# Off for now.\n# https://github.com/Draiget/scfa-re/issues/1",
          "set(todo \"for now\")"}) {
      EXPECT_TRUE(LeftForNow(with(script, said)).empty()) << said;
    }
    Texts cured{{"CMakeLists.txt", EveryScript().at("CMakeLists.txt")}};
    cured.at("CMakeLists.txt") = std::regex_replace(cured.at("CMakeLists.txt"), std::regex("# Temporary: "), "# ");
    ExpectFound(LeftForNow, cured, "CMakeLists.txt", "it is cured");
  }

  /** Lines that move something to the system's trash. The game does that for what a player deletes, in src. */
  Breaches FillsATrash(
    const Texts& texts
  )
  {
    static const std::regex calls(
      R"(SHFileOperation|IFileOperation|SendToRecycleBin|shell:RecycleBinFolder|\$Recycle\.Bin|Namespace\((10|0xa)\))"
      R"(|trashItem|recycleURLs|\.Trash\b|share/Trash|/Trash/files|gio"?\s+"?trash|gvfs-trash|trash-put|trash:/)"
      R"(|send2trash|\bFinder\b.*\bdelete\b)"
      R"(|(^|[;&|]|\bCOMMAND|\bsudo|\bthen|\bdo)\s*"?([\w./-]*/)?trash"?(\s|$))",
      std::regex::icase
    );
    static const std::regex comment(R"(\s*(#|//|/?\*|::\s|REM\s).*)", std::regex::icase);
    static constexpr std::array kParts{"trash", "recycle", "fileoperation", "namespace(", "finder"};
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (file.ends_with(".md") || file.ends_with(".json")) {
        continue;
      }
      std::istringstream in(text);
      int at = 0;
      for (std::string line; std::getline(in, line);) {
        ++at;
        std::string small = line;
        std::ranges::transform(small, small.begin(), [](const unsigned char c) {
          return static_cast<char>(std::tolower(c));
        });
        if (
          std::ranges::none_of(
            kParts,
            [&](const char* const part) {
          return small.contains(part);
        }
          ) ||
          std::regex_match(line, comment) || !std::regex_search(line, calls)
        ) {
          continue;
        }
        breaches.push_back(
          {file,
           at,
           "it uses the system's trash: " + line,
           "the disk stays full, and the user's trash fills with files that nobody wants back "
           "(docs/rules/a-command-deletes-for-good.md)",
           "Delete with scfa_delete (cmake/ScfaDelete.cmake)"}
        );
      }
    }
    return breaches;
  }

  TEST(
    ScriptRules,
    ACommandDeletesForGood
  )
  {
    ExpectKept([](const Texts&) {
      Texts all = EveryScript();
      Read(all, "tools", std::regex(R"(.*\.(bat|cmd|cpp|h|m|mm))"));
      return FillsATrash(all);
    });
  }

  TEST(
    ScriptRules,
    ACommandDeletesForGood_FindsEach
  )
  {
    const auto with = [](const std::string& file, const std::string& line) {
      return Texts{{file, EveryScript().at(file) + "\n" + line + "\n"}};
    };
    const std::string script = "cmake/ScfaDelete.cmake";
    for (const char* const line :
         {"execute_process(COMMAND trash \"${path}\")",
          "execute_process(COMMAND gio trash \"${path}\")",
          "execute_process(COMMAND \"gio\" \"trash\" \"${path}\")",
          "file(RENAME \"${path}\" \"$ENV{HOME}/.Trash/${name}\")",
          "file(RENAME \"${path}\" \"$ENV{HOME}/.local/share/Trash/files/${name}\")",
          "[Microsoft.VisualBasic.FileIO.FileSystem]::DeleteDirectory($p, 'OnlyErrorDialogs', 'SendToRecycleBin')",
          "(New-Object -ComObject Shell.Application).Namespace(10).MoveHere($p)",
          "osascript -e 'tell application \"Finder\" to delete POSIX file \"/x\"'",
          "trash-put \"$folder\"",
          "execute_process(COMMAND /usr/bin/trash \"${path}\")",
          "gvfs-trash \"$folder\"",
          "gio move \"$folder\" trash:///",
          "mv \"$folder\" \"$XDG_DATA_HOME/Trash/files/$name\"",
          "osascript -l JavaScript -e 'Application(\"Finder\").delete(Path(\"/x\"))'",
          "rm -f a; trash b",
          "from send2trash import send2trash"}) {
      ExpectFound(FillsATrash, with(script, line), script, "the system's trash");
    }
    ExpectFound(
      FillsATrash, with("scripts/perf/sampler.py", "os.system('gio trash x')"), "scripts/perf/sampler.py", "trash"
    );
    for (const char* const line :
         {"# Never call gio trash",
          "set(trash \"${dir}\")",
          "scfa_delete(kept \"${dir}\" \"${path}\")",
          "file(REMOVE_RECURSE \"${path}\")",
          "set(sim_RecyclePose 1)"}) {
      EXPECT_TRUE(FillsATrash(with(script, line)).empty()) << line;
    }
  }
} // namespace
