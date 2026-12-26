// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
//
// What keeps `scfa` the one way to build, test and start the engine: its two files in the root, `scfa` for sh and
// `scfa.cmd` for cmd and PowerShell, are there and only hand on, nothing else does the same beside them, and no text
// names a place where they are not.
//
// GUARDED(behaviour): each rule here, and the lists, which only get shorter.
//   Why: a second way to build has other settings, and two players with two builds leave each other's game. A command
//   that
//     a guide names and nobody finds ends the first day of a contributor.
//   Guard: .github/scripts/pr-guards.js tells a maintainer about each change of this file.
//   To change it: docs/rules/one-command-does-each-task.md says where a new command, script or file goes.
#include "Rules.h"

namespace
{
  using namespace rules;

  constexpr const char* kRule = "docs/rules/one-command-does-each-task.md";
  constexpr const char* kSh = "scfa";
  constexpr const char* kCmd = "scfa.cmd";

  // ---- The root ----

  /** All that the root holds, and why it cannot be elsewhere. */
  const std::map<std::string, std::string> kRoot{
    {".clang-format", "clang-format looks for it from the source upwards"},
    {".clang-tidy", "clang-tidy looks for it from the source upwards"},
    {".clangd", "clangd reads it in the root of a project"},
    {".git-blame-ignore-revs", "GitHub reads it there"},
    {".gitattributes", "git"},
    {".gitignore", "git"},
    {".gitmodules", "git"},
    {".shellcheckrc", "shellcheck looks for it from the script upwards"},
    {"CMakeLists.txt", "CMake"},
    {"CMakePresets.json", "CMake and editors read it beside CMakeLists.txt"},
    {"CONTRIBUTING.md", "GitHub shows it to whoever opens a pull request"},
    {"LEGAL.md", "whoever takes the code sees it"},
    {"LICENSE", "GitHub reads it there"},
    {"README.md", "GitHub shows it"},
    {"README.ru.md", "README.md in Russian, which links to it beside itself"},
    {"build.ps1", "builds x86, the editor and FAF's folder, which no command does yet"},
    {"ruff.toml", "ruff looks for it from the script upwards"},
    {"run_tracy.bat", "gets the Tracy profiler, which is no part of the project"},
    {kSh, "the command, for sh, bash, zsh, fish and Git Bash"},
    {kCmd, "the command, for cmd and PowerShell"},
  };

  /** The names of all that git tracks, without a text: a file in the root may be of any kind. */
  const Texts& Tracked()
  {
    static const Texts names = [] {
      Texts all;
      std::istringstream lines(
        Output("git -c safe.directory=* -c core.quotePath=off -C \"" + kSource.generic_string() + "\" ls-files")
      );
      for (std::string line; std::getline(lines, line);) {
        all[line] = "";
      }
      return all;
    }();
    return names;
  }

  Breaches FilesThatLitterTheRoot(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.contains('/') && !kRoot.contains(file)) {
        breaches.push_back(
          {file,
           1,
           "a file in the root that nobody listed",
           "the root is the first thing that people see, and what one can start there is taken for the way to start",
           "Put it where its kind is. A command goes into cmake/launch/commands: " + std::string(kRule)}
        );
      }
    }
    for (const auto& [file, why] : kRoot) {
      if (!texts.contains(file)) {
        breaches.push_back({file, 1, "it is gone from the root: " + why, "nobody finds it elsewhere", "Take it back"});
      }
    }
    return breaches;
  }

  TEST(
    EntryRules,
    TheRootHoldsOnlyWhatIsListed
  )
  {
    if (Tracked().empty()) {
      GTEST_SKIP() << "git does not know this checkout";
    }
    const Breaches breaches = FilesThatLitterTheRoot(Tracked());
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
  }

  TEST(
    EntryRules,
    TheRootHoldsOnlyWhatIsListed_FindsEach
  )
  {
    if (Tracked().empty()) {
      GTEST_SKIP() << "git does not know this checkout";
    }
    for (const char* const file : {"build.sh", "run.py", "notes.md", "play.cmd"}) {
      Texts texts = Tracked();
      texts[file] = "";
      ExpectFound(FilesThatLitterTheRoot, texts, file, "nobody listed");
    }
    for (const char* const file : {kSh, kCmd}) {
      Texts texts = Tracked();
      texts.erase(file);
      ExpectFound(FilesThatLitterTheRoot, texts, file, "it is gone");
    }
  }

  // ---- The two files ----

  /** Lines of the two files that do more than to find CMake and to hand on what was typed. */
  Breaches LogicInTheStarters(
    const Texts& texts
  )
  {
    static const std::regex comment(R"(\s*(#|rem\b|::).*)", std::regex::icase);
    static const std::regex command(R"(cmake/launch/commands/([a-z]+)(/.*)?\.cmake)");
    std::set<std::string> commands;
    for (const auto& [file, text] : texts) {
      std::smatch match;
      if (std::regex_match(file, match, command)) {
        commands.insert(match[1]);
      }
    }
    Breaches breaches;
    for (const char* const file : {kSh, kCmd}) {
      const auto found = texts.find(file);
      if (found == texts.end()) {
        breaches.push_back({file, 1, "it is gone", "`scfa` is the one way to start everything", "Take it back"});
        continue;
      }
      bool starts = false;
      std::istringstream lines(found->second);
      int number = 0;
      for (std::string line; std::getline(lines, line);) {
        ++number;
        if (std::regex_match(line, comment)) {
          continue;
        }
        starts = starts || line.contains("cmake/launch/scfa.cmake") || line.contains(R"(cmake\launch\scfa.cmake)");
        static const std::regex word("[A-Za-z][A-Za-z-]*");
        static const std::regex text_of_it(
          R"(echo.*|.*(install=|echo ).*|.*(\\build-tools\\|/build-tools/).*)", std::regex::icase
        );
        if (std::regex_match(line, text_of_it)) {
          continue; // words for people, and the folder of the tools
        }
        for (std::sregex_iterator it(line.begin(), line.end(), word), end; it != end; ++it) {
          const std::string name = it->str();
          // cmd reads a script while it runs, so the one of Windows has to know that `update` may replace it.
          if (!commands.contains(name) || (name == "update" && file == std::string(kCmd)) || name == "path") {
            continue;
          }
          breaches.push_back(
            {file,
             number,
             "it knows the command `" + name + "`",
             "what a command does would then differ between Windows and the others, and no test of the commands sees "
             "it",
             "Write it in cmake/launch/commands/" + name + ".cmake, which all systems read"}
          );
        }
      }
      if (!starts) {
        breaches.push_back(
          {file, 1, "it does not start cmake/launch/scfa.cmake", "the commands are there", "Hand on to that file"}
        );
      }
    }
    return breaches;
  }

  TEST(
    EntryRules,
    TheTwoFilesOnlyHandOn
  )
  {
    ExpectKept(LogicInTheStarters);
  }

  TEST(
    EntryRules,
    TheTwoFilesOnlyHandOn_FindsEach
  )
  {
    for (const char* const file : {kSh, kCmd}) {
      Texts texts = Checkout();
      texts.at(file) += "\nif \"$1\" = play\n";
      ExpectFound(LogicInTheStarters, texts, file, "it knows the command `play`");
      texts = Checkout();
      texts.erase(file);
      ExpectFound(LogicInTheStarters, texts, file, "it is gone");
    }
    Texts texts = Checkout();
    texts.at(kSh) = "#!/bin/sh\n# cmake/launch/scfa.cmake\nexec cmake -P tools/run.cmake -- \"$@\"\n";
    ExpectFound(LogicInTheStarters, texts, kSh, "does not start");
  }

  // ---- No second way ----

  /**
   * What builds or tests with CMake by itself, older than the rule or for a reason that stands beside it. The list only
   * gets shorter.
   */
  const std::map<std::string, std::string> kBuildThemselves{
    {".github/workflows/android-client.yml", "builds for a phone, which no command does"},
    {".github/workflows/android-sim.yml", "builds for a phone, which no command does"},
    {".github/workflows/asan.yml", "master's own"},
    {".github/workflows/check-files.yml", "builds only the rules"},
    {".github/workflows/linux-client.yml",
     "one step for each line of its check, cmake/launch/checks/linux-client.cmake"},
    {".github/workflows/macos-vulkan.yml", "builds only one test"},
    {".github/workflows/net-compat.yml", "one step for each line of its check"},
    {".github/workflows/release-checks.yml", "one step for each line of its check"},
    {".github/workflows/replay-check.yml", "builds the commit that somebody chose"},
    {".github/workflows/replay-parity.yml", "builds the commit that somebody chose"},
    {".github/workflows/windows-commands.yml", "builds only the rules"},
    {"tools/coverage/report.sh", "`scfa coverage` starts it"},
    {"tools/test-lua-arena.sh", "a program of a few files, without the engine"},
  };

  const Texts& Everything()
  {
    static const Texts texts = [] {
      const std::regex kind(
        R"(.*\.(bat|cmd|cmake|command|cpp|gradle|h|js|json|kts|md|ps1|py|sh|toml|txt|ya?ml)|.*(Dockerfile[^/]*|/scfa-launch)|scfa|\.gitattributes)"
      );
      Texts all;
      for (const auto& [file, none] : Tracked()) {
        if (!file.starts_with("data/") && !file.starts_with("dependencies/") && !file.starts_with("src/")) {
          Read(all, file, kind);
        }
      }
      return all;
    }();
    return texts;
  }

  Breaches SecondWays(
    const Texts& texts
  )
  {
    static const std::regex script(R"(.*\.(bat|cmd|command|js|ps1|py|sh|ya?ml))");
    static const std::regex builds(R"((^|[^-\w])(cmake +--build|ctest +-|ninja +-C|msbuild\b))");
    static const std::regex comment(R"(\s*(#|//|rem\b|::).*)", std::regex::icase);
    Breaches breaches;
    std::set<std::string> still;
    for (const auto& [file, text] : texts) {
      if (!std::regex_match(file, script) || file.starts_with("tests/")) {
        continue;
      }
      std::istringstream lines(text);
      int number = 0;
      for (std::string line; std::getline(lines, line);) {
        ++number;
        if (
          !line.contains("cmake") && !line.contains("ctest") && !line.contains("ninja") && !line.contains("msbuild")
        ) {
          continue;
        }
        if (std::regex_match(line, comment) || !std::regex_search(line, builds)) {
          continue;
        }
        still.insert(file);
        if (!kBuildThemselves.contains(file)) {
          breaches.push_back(
            {file,
             number,
             "it builds or tests by itself",
             "it is a second way beside `scfa`, whose settings nobody keeps the same",
             "Call `./scfa build release` or `./scfa test release`, or make it a command: " + std::string(kRule)}
          );
          break;
        }
      }
    }
    for (const auto& [file, why] : kBuildThemselves) {
      if (!still.contains(file)) {
        breaches.push_back(
          {file, 1, "it builds no more", "the list only gets shorter", "Take it out of kBuildThemselves"}
        );
      }
    }
    return breaches;
  }

  TEST(
    EntryRules,
    NothingBuildsBesideTheCommand
  )
  {
    EXPECT_LE(kBuildThemselves.size(), 13U) << "the list only gets shorter: " << kRule;
    ExpectKept([](const Texts&) {
      return SecondWays(Everything());
    });
  }

  TEST(
    EntryRules,
    NothingBuildsBesideTheCommand_FindsEach
  )
  {
    for (const auto& [file, text] : std::map<std::string, std::string>{
           {"scripts/build-all.sh", "cmake --build --preset linux-x64-play\n"},
           {"tools/run/quick.ps1", "ctest --test-dir build/x\n"},
           {"scripts/go.py", "os.system('ninja -C build')\n"},
           {".github/workflows/more.yml", "      - run: cmake --build --preset linux-x64-play\n"},
         }) {
      Texts texts = Everything();
      texts[file] = text;
      ExpectFound(SecondWays, texts, file, "by itself");
    }
    Texts texts = Everything();
    texts.erase("tools/test-lua-arena.sh");
    ExpectFound(SecondWays, texts, "tools/test-lua-arena.sh", "it builds no more");
  }

  // ---- Places ----

  /**
   * Whether <text> holds one of <parts>. An expression takes minutes for all texts on Windows, so a rule asks this
   * first, with parts of which each match of its expression has one.
   */
  bool HasOneOf(
    const std::string& text,
    const std::initializer_list<std::string_view> parts
  )
  {
    return std::ranges::any_of(parts, [&](const std::string_view part) {
      return text.contains(part);
    });
  }

  /** Texts that name the command where it is not, or a file to double-click that is not there. */
  Breaches PlacesThatAreNotThere(
    const Texts& texts
  )
  {
    // The command was launch/scfa-re and then scfa-re, which is the project's name and still stands for the project.
    static const std::regex old(
      R"((cmake(/|\\{1,2}))?\blaunch(/|\\{1,2})scfa(-re)?(\.cmake)?(?![\w-])|)"
      R"(\bscfa-re\.cm(d|ake)\b|)"
      R"(([`"'./\\]|\bsh )scfa-re +(build|check|clean|coverage|debug|format|health|help|path|perf|play|profile|release|test|update)\b)"
    );
    // The one name with a word of a command behind it that is none: the format of a player's profile file, which the
    // game writes and reads (data/scfa/modules/lua/ui/launcher/profilefile.lua). Another one would refuse old files.
    static const std::string format = "format = 'scfa-re profile'";
    static const std::regex starter(
      R"((^|[^/\w-])launch(/|\\{1,2})(linux|macos|windows)(/|\\{1,2})([\w-]+\.(cmd|command|sh)))"
    );
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (
        file.starts_with("tests/launch/") || file == ".github/scripts/pr-guards.js" ||
        file == "cmake/ScfaCommandName.cmake"
      ) {
        continue; // they plant such mistakes, and the last one knows the earlier names
      }
      if (!HasOneOf(text, {"launch/", "launch\\", "scfa-re ", "scfa-re.cm"})) {
        continue;
      }
      for (std::sregex_iterator it(text.begin(), text.end(), old), end; it != end; ++it) {
        if ((*it)[1].matched && !(*it)[4].matched && (*it)[5].matched) {
          continue; // cmake/launch/scfa.cmake, which the two files start
        }
        const auto at = static_cast<std::size_t>(it->position()); // of the quote before the name
        const std::size_t before = format.find('\'');
        if (at >= before && text.compare(at - before, format.size(), format) == 0) {
          continue;
        }
        breaches.push_back(
          {file,
           LineAt(text, at),
           "it names " + it->str() + ", an earlier name or place of the command",
           "whoever follows it gets an error, and a workflow that runs only at a release breaks there",
           "Write `scfa`, and in a script or a workflow ./scfa: " + std::string(kRule)}
        );
      }
      for (std::sregex_iterator it(text.begin(), text.end(), starter), end; it != end; ++it) {
        const std::string path = "launch/" + (*it)[3].str() + "/" + (*it)[5].str();
        if (!texts.contains(path)) {
          breaches.push_back(
            {file,
             LineAt(text, static_cast<std::size_t>(it->position())),
             "it names " + path + ", which is not there",
             "whoever follows it finds nothing to start",
             "Write the file's right name"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    EntryRules,
    NoTextNamesAPlaceThatIsNotThere
  )
  {
    ExpectKept([](const Texts&) {
      return PlacesThatAreNotThere(Everything());
    });
  }

  TEST(
    EntryRules,
    NoTextNamesAPlaceThatIsNotThere_FindsEach
  )
  {
    for (const auto& [file, text] : std::map<std::string, std::string>{
           {".github/workflows/nightly-release.yml", "          sh launch/scfa-re release --list\n"},
           {"docs/development/BUILDING.md", "`launch\\scfa-re play`\n"},
           {"cmake/ScfaCache.cmake", "# launch\\\\scfa.cmd clean\n"},
           {"docs/playing/MACOS.md", "`scfa-re play` starts it\n"},
           {"tools/perf/perf.sh", "./scfa-re build play\n"},
           {"tools/linux/toolchain.sh", "scfa-re.cmd\n"},
           {"README.md", "[play](launch/windows/start.cmd)\n"},
         }) {
      Texts texts{{file, text}};
      ExpectFound(PlacesThatAreNotThere, texts, file, "it names ");
    }
    EXPECT_TRUE(PlacesThatAreNotThere({{"a.md", "cmake/launch/scfa.cmake"},
                                       {"b.md", "a scfa-re release, `scfa-re` and scfa-re-setup"}})
                  .empty());
    // The format of a profile file is no command, and hides none beside it or in another place.
    const std::string file = "tests/lua/LuaLauncherProfileFileTests.cpp";
    const std::string format = "Read({format = 'scfa-re profile', version = 1})";
    EXPECT_TRUE(PlacesThatAreNotThere({{file, format}}).empty());
    EXPECT_EQ(PlacesThatAreNotThere({{file, format + " -- `scfa-re profile`\n" + format}}).size(), 1U);
    EXPECT_EQ(PlacesThatAreNotThere({{file, "run('scfa-re profile')"}}).size(), 1U);
  }

  // ---- Calls ----

  /** Scripts, workflows and guides that call the command by its path with a word that it does not know. */
  Breaches CallsOfNoCommand(
    const Texts& texts
  )
  {
    // `./scfa`, `"$repo/scfa"` or `..\scfa.cmd`, its own options, and up to three words of the call.
    static const std::regex call(
      R"re((?:\.[/\\]|\$\w+[/\\]|\}[/\\])scfa(?:\.cmd)?["']?(?: +--[a-z-]+)* +([a-z][a-z-]*)\b(?: +([^\s"'`|;&)]+))?(?: +([^\s"'`|;&)]+))?)re"
    );
    const std::string commands = "cmake/launch/commands/";
    // The words of the table that the commands read.
    const auto listed = [&](const std::string& row) {
      const std::string& table = texts.at("cmake/settings/parts.cmake");
      const std::regex entry("\n" + row + "\\(([a-z]+) ");
      std::set<std::string> words;
      for (std::sregex_iterator it(table.begin(), table.end(), entry), end; it != end; ++it) {
        words.insert((*it)[1]);
      }
      return words;
    };
    const std::set<std::string> hows = listed("scfa_how");
    const std::set<std::string> parts = listed("scfa_part");
    const std::set<std::string> one_way = listed("scfa_only");
    static const std::set<std::string> verbs{"build", "test", "play", "debug", "perf", "package"};
    // A variable, a place to fill in or `...` stands for a word that this rule cannot know.
    const auto open = [](const std::string& word) {
      return !word.empty() && std::string_view("$%<{[.\\").contains(word.front());
    };
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (file.starts_with("tests/launch/")) {
        continue; // they plant such mistakes
      }
      if (!HasOneOf(text, {"/scfa", "\\scfa"}) || !HasOneOf(text, {"scfa ", "scfa.cmd", "scfa\"", "scfa'"})) {
        continue;
      }
      for (std::sregex_iterator it(text.begin(), text.end(), call), end; it != end; ++it) {
        const std::string command = (*it)[1];
        const std::string second = (*it)[2];
        const std::string third = (*it)[3];
        std::string wrong;
        if (!texts.contains(commands + command + ".cmake")) {
          wrong = "there is no command " + command;
        } else if (verbs.contains(command)) {
          const bool one = one_way.contains(command);
          const std::string& part = one ? second : third;
          if (!one && !hows.contains(second) && !open(second)) {
            wrong = command + " needs to know how";
          } else if (
            !part.empty() && !open(part) && !std::string_view("-/#").contains(part.front()) && !parts.contains(part) &&
            part != "all" && part != "changed"
          ) {
            wrong = "there is no part " + part;
          }
        }
        if (!wrong.empty()) {
          breaches.push_back(
            {file,
             LineAt(text, static_cast<std::size_t>(it->position())),
             "it calls " + it->str() + ": " + wrong,
             "it ends with an error, and what runs only at a release breaks there",
             "Write a call that `scfa help` lists"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    EntryRules,
    EachCallNamesACommand
  )
  {
    ExpectKept([](const Texts&) {
      return CallsOfNoCommand(Everything());
    });
  }

  TEST(
    EntryRules,
    EachCallNamesACommand_FindsEachThatDoesNot
  )
  {
    Texts there; // what says which commands and words there are
    for (const auto& [file, text] : Everything()) {
      if (file.starts_with("cmake/launch/commands/") || file == "cmake/settings/parts.cmake") {
        there[file] = text;
      }
    }
    for (const char* const wrong :
         {"if ! sh \"$repo/scfa\" release macos-arm64 ${settings[@]}; then\n",
          "sh ./scfa release --list\n",
          "./scfa.cmd release $env:PACKAGE\n",
          "./scfa --quiet play\n",
          "./scfa test -R lua\n",
          "./scfa build $(true)\n./scfa build -DX=1\n",
          "./scfa test replays release\n",
          "./scfa test dev moon\n",
          "./scfa perf release\n",
          "./scfa package macos-arm64\n"}) {
      Texts texts = there;
      texts["tools/x.sh"] = wrong;
      ExpectFound(CallsOfNoCommand, texts, "tools/x.sh", "it calls ");
    }
    Texts texts = there;
    texts["tools/x.sh"] =
      "sh \"$repo/scfa\" package game --target macos-arm64\n./scfa --quiet test release -R lua\n./scfa test memory\n"
      "./scfa test release -N\n./scfa test debug replays 28013263\n./scfa play $KIND\n./scfa <command>\n";
    EXPECT_TRUE(CallsOfNoCommand(texts).empty());
  }

  // ---- The workflows ----

  /** Workflows that miss a change of the command, and what the one that types it has lost. */
  Breaches WorkflowsThatMissTheCommand(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.starts_with(".github/workflows/")) {
        continue;
      }
      const std::size_t at = text.find("\"launch/");
      if (at == std::string::npos) {
        continue;
      }
      for (const char* const name : {kSh, kCmd}) {
        if (!text.contains("\"" + std::string(name) + "\"")) {
          breaches.push_back(
            {file,
             LineAt(text, at),
             "it starts for launch/ and not for " + std::string(name),
             "a change of the command itself would go in without it",
             "Add - \"" + std::string(name) + "\" to its paths"}
          );
        }
      }
    }
    const std::string kTyped = ".github/workflows/command.yml";
    const auto typed = texts.find(kTyped);
    const std::string text = typed == texts.end() ? "" : typed->second;
    for (const char* const part :
         {"\n  pull_request:\n", "ubuntu-", "macos-", "windows-", "tests/launch/on-each-system.cmake"}) {
      if (!text.contains(part)) {
        breaches.push_back(
          {kTyped,
           1,
           "it lost " + std::string(part[0] == '\n' ? "its start for each pull request" : part),
           "only it types `scfa` in the shells of macOS, Linux and Windows",
           "Take it back: " + std::string(kRule)}
        );
      }
    }
    if (const std::size_t at = text.find("\n    paths"); at != std::string::npos) {
      breaches.push_back(
        {kTyped,
         LineAt(text, at + 1),
         "it starts for some files only",
         "a change of a file that nobody thought of breaks the command, and the pull request stays green",
         "Leave the list out"}
      );
    }
    return breaches;
  }

  TEST(
    EntryRules,
    EachChangeOfTheCommandIsTyped
  )
  {
    ExpectKept(WorkflowsThatMissTheCommand);
  }

  TEST(
    EntryRules,
    EachChangeOfTheCommandIsTyped_FindsEach
  )
  {
    const std::string windows = ".github/workflows/windows-commands.yml";
    const std::string typed = ".github/workflows/command.yml";
    ExpectFound(
      WorkflowsThatMissTheCommand,
      Planted(Checkout(), windows, "      - \"scfa.cmd\"\n", ""),
      windows,
      "not for scfa.cmd"
    );
    ExpectFound(WorkflowsThatMissTheCommand, Planted(Checkout(), typed, "macos-26, ", ""), typed, "it lost macos-");
    ExpectFound(
      WorkflowsThatMissTheCommand,
      Planted(Checkout(), typed, "  pull_request:\n", "  pull_request:\n    paths: [src/**]\n"),
      typed,
      "for some files only"
    );
    Texts texts = Checkout();
    texts.erase(typed);
    ExpectFound(WorkflowsThatMissTheCommand, texts, typed, "it lost its start");
  }
} // namespace
