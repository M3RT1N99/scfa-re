// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
//
// The commands of scfa-re: each one is documented, has its file to double-click and its row in README.md, and
// does what its name says. CONTRIBUTING.md, "Naming", has the rules for the names.
#include "Rules.h"

#include <array>

namespace
{
  using namespace rules;

  constexpr const char* kFolder = "cmake/launch/commands/";
  constexpr const char* kEntry = "cmake/launch/scfa.cmake";
  constexpr const char* kSteps = "cmake/launch/steps.cmake";
  constexpr const char* kCheck = "cmake/launch/commands/check.cmake";

  /** The commands by their files: "test races" is cmake/launch/commands/test/races.cmake. */
  std::map<std::string, std::string> CommandFiles(
    const Texts& texts
  )
  {
    std::map<std::string, std::string> commands;
    for (const auto& [file, text] : texts) {
      if (file.starts_with(kFolder) && file.ends_with(".cmake")) {
        std::string name = file.substr(std::strlen(kFolder));
        name.resize(name.size() - std::strlen(".cmake"));
        std::ranges::replace(name, '/', ' ');
        commands[name] = file;
      }
    }
    return commands;
  }

  /// The words of a command as one types them, for a regular expression. A file in commands/test/ is a way to test, as
  /// `test races`, or a part, which stands behind the way: `test release replays`.
  std::string Typed(
    const std::string& command
  )
  {
    static const std::regex part("test (?!memory$|races$|coverage$)([a-z]+)");
    return std::regex_replace(command, part, "test (?:<how>|[a-z|]+) $1");
  }

  std::set<std::string> Systems(
    const Texts& texts
  )
  {
    static const std::regex file(R"(cmake/launch/systems/([^/]+)\.cmake)");
    std::set<std::string> systems;
    for (const auto& [name, text] : texts) {
      if (std::smatch match; std::regex_match(name, match, file)) {
        systems.insert(match[1].str());
      }
    }
    return systems;
  }

  /** `scfa help <command>` prints the comment at the head of the command's file. */
  Breaches CommandsWithoutHelp(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const auto& [name, file] : CommandFiles(texts)) {
      const std::string& text = texts.at(file);
      const std::string head = text.substr(0, text.find("\n\n"));
      if (!std::regex_search(head, std::regex("^# " + Typed(name) + R"(( [^\n:]+)?: \S)"))) {
        breaches.push_back(
          {file,
           1,
           "the first line is not \"# " + name + " [arguments]: <what it does>\"",
           "`scfa help` lists the commands with these lines",
           "Begin the file with this line"}
        );
      }
      for (const char* const part : {"For", "Runs", "Arguments", "Example", "Time", "Results", "Exit"}) {
        if (!std::regex_search(head, std::regex(std::string("\n# ") + part + R"(: +\S)"))) {
          breaches.push_back(
            {file,
             1,
             std::string("its help has no \"") + part + ":\"",
             "`scfa help " + name +
               "` is where people read what the command does to their "
               "computer",
             "Add the line to the comment at the head, as the other commands have it"}
          );
        }
      }
      if (
        head.find("\n# Example:") != std::string::npos && !std::regex_search(head, std::regex("scfa " + Typed(name)))
      ) {
        breaches.push_back(
          {file,
           1,
           "its example does not start the command",
           "people copy the example",
           "Write `scfa " + name + "` there"}
        );
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    EachHasItsHelp
  )
  {
    ASSERT_TRUE(CommandFiles(Checkout()).contains("test races"));
    ExpectKept(CommandsWithoutHelp);
  }

  TEST(
    CommandRules,
    EachHasItsHelp_FindsWhatIsMissing
  )
  {
    const std::string file = "cmake/launch/commands/test/races.cmake";
    const auto plant = [&](const std::string& from, const std::string& to, const std::string& part) {
      ExpectFound(CommandsWithoutHelp, Planted(Checkout(), file, from, to), file, part);
    };
    plant("# test races [<part>...] [ctest options]: ", "# test race: ", "the first line");
    plant("\n# Exit:", "\n# Ends:", "\"Exit:\"");
    plant("# Example:   scfa test races", "# Example:   ctest", "example");
  }

  /**
   * The groups of the commands: the line `Group:` of each command decides, and the tables of the guides follow. In
   * docs/development/COMMANDS.md the text beside a command is that of `help`.
   */
  Breaches CommandsInAnotherGroup(
    const Texts& texts
  )
  {
    constexpr const char* kStart = "cmake/launch/help.cmake";
    constexpr const char* kGuide = "docs/development/COMMANDS.md";
    Breaches breaches;
    std::vector<std::string> groups;
    for (const Command& command : ReadCMake(kStart, texts.at(kStart))) {
      if (command.name == "set" && command.At(0) == "SCFA_GROUPS") {
        for (std::size_t i = 1; i < command.words.size(); ++i) {
          groups.push_back(command.At(i));
        }
      }
    }
    struct Named
    {
      std::string group;
      std::string does;
    };
    std::map<std::string, Named> named;
    for (const auto& [name, file] : CommandFiles(texts)) {
      const std::string& text = texts.at(file);
      const std::string head = text.substr(0, text.find("\n\n"));
      std::smatch group;
      std::regex_search(head, group, std::regex(R"(\n# Group: +([^\n]+))"));
      const std::string first = head.substr(0, head.find('\n'));
      named[name] = {group.empty() ? "" : group[1].str(), first.substr(std::min(first.size(), first.find(": ") + 2))};
      if (std::ranges::find(groups, named[name].group) == groups.end()) {
        breaches.push_back(
          {file,
           1,
           "it stands in no group of SCFA_GROUPS",
           "`scfa help` leaves the command out",
           std::string("Add the line `# Group:     <one of SCFA_GROUPS in ") + kStart + ">`"}
        );
      }
    }
    static const std::regex title(R"(\| \*\*([^*|]+)\*\* \|[ |]*)");
    static const std::regex row(
      R"(\| `scfa ([a-z]+)(?: (?:dev|release|debug|<how>))?( [a-z]+)?`(?:, `[^`]+`)* \| (.*?) \|.*)"
    );
    for (const char* const guide : {"README.md", kGuide}) {
      const auto wrong = [&](int line, const std::string& what) {
        breaches.push_back(
          {guide,
           line,
           what,
           "somebody who looks for a command finds it in one place here and in another one in `help`",
           "Do as the head of the command's file in cmake/launch/commands says"}
        );
      };
      std::vector<std::string> titles;
      std::set<std::string> rows;
      for (const auto& [number, line] : Lines(texts.at(guide))) {
        std::smatch match;
        if (std::regex_match(line, match, title) && std::ranges::find(groups, match[1].str()) != groups.end()) {
          titles.push_back(match[1].str());
        } else if (std::regex_match(line, match, row) && !titles.empty()) {
          const auto command = named.find(match[1].str() + match[2].str());
          if (command == named.end()) {
            continue; // GuideRules.EachCommandInAGuideExists
          }
          rows.insert(command->first);
          if (command->second.group != titles.back()) {
            wrong(number, command->first + " stands under another group than its own, " + command->second.group);
          }
          if (
            guide == std::string(kGuide) &&
            match[3].str() != std::regex_replace(command->second.does, std::regex("\\|"), "/")
          ) {
            wrong(number, "says of " + command->first + " something else than `help`");
          }
        }
      }
      if (titles != groups) {
        wrong(1, "its table has not the groups of SCFA_GROUPS in their order");
      }
      for (const auto& [name, command] : named) {
        const std::size_t part = name.find(' '); // several parts may share a row
        const bool named_there =
          part != std::string::npos && texts.at(guide).contains("`scfa test release" + name.substr(part) + "`");
        if (!rows.contains(name) && !named_there) {
          wrong(1, "its table has no row for " + name);
        }
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    EachStandsInItsGroup
  )
  {
    ExpectKept(CommandsInAnotherGroup);
  }

  TEST(
    CommandRules,
    EachStandsInItsGroup_FindsEachOtherPlace
  )
  {
    const auto finds =
      [](const std::string& file, const std::string& from, const std::string& to, const std::string& what) {
      ExpectFound(CommandsInAnotherGroup, Planted(Checkout(), file, from, to), file, what);
    };
    const std::string update = "cmake/launch/commands/update.cmake";
    finds(update, "\n# Group:     Get the newest version", "", "in no group");
    finds(update, "Group:     Get the newest version", "Group:     Games", "in no group");
    ExpectFound(
      CommandsInAnotherGroup,
      Planted(Checkout(), update, "Group:     Get the newest version", "Group:     Play"),
      "README.md",
      "update stands under another group"
    );
    finds("README.md", "| **Play** | | |\n", "", "not the groups");
    finds(
      "docs/development/COMMANDS.md",
      "| `scfa play release` | builds",
      "| `scfa play release` | makes",
      "something else"
    );
    finds("docs/development/COMMANDS.md", "| `scfa path` |", "| `path` |", "no row for path");
  }

  /**
   * The forms of a stretch of a recorded game: `stretch.cmake` prints them when it refuses one, and the help and the
   * guide list the same, one in a line or a row, and no other.
   */
  Breaches StretchFormsThatDiffer(
    const Texts& texts
  )
  {
    constexpr const char* kParser = "cmake/launch/stretch.cmake";
    std::multiset<std::string> forms;
    for (const Command& command : ReadCMake(kParser, texts.at(kParser))) {
      if (command.name == "set" && command.At(0) == "SCFA_STRETCH_FORMS") {
        for (std::size_t i = 1; i < command.words.size(); ++i) {
          forms.insert(command.At(i));
        }
      }
    }
    Breaches breaches;
    if (forms.empty()) {
      breaches.push_back(
        {kParser, 1, "SCFA_STRETCH_FORMS lists no form", "a refusal shows them", "List the forms that it reads"}
      );
    }
    static const std::regex help(R"(\n# +(--(from|to|around) <\w+>( --\w+ <\w+>)?) )");
    static const std::regex guide(R"(\n\| `(--(from|to|around) <\w+>( --\w+ <\w+>)?)` \|)");
    for (const auto& [file, form] :
         {std::pair{"cmake/launch/commands/test/replays.cmake", &help},
          std::pair{"docs/development/COMMANDS.md", &guide}}) {
      const std::string& text = texts.at(file);
      std::multiset<std::string> listed;
      for (std::sregex_iterator it(text.begin(), text.end(), *form), end; it != end; ++it) {
        listed.insert((*it)[1].str());
      }
      if (listed != forms) {
        breaches.push_back(
          {file,
           1,
           "its forms of a stretch are not those of SCFA_STRETCH_FORMS",
           "somebody types a form that is refused, or never learns of one",
           std::string("List each form of ") + kParser + " once, in a line or a row of its own"}
        );
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    HelpAndGuideListEachFormOfAStretch
  )
  {
    ExpectKept(StretchFormsThatDiffer);
  }

  TEST(
    CommandRules,
    HelpAndGuideListEachFormOfAStretch_FindsEachDifference
  )
  {
    const std::string parser = "cmake/launch/stretch.cmake";
    const std::string help = "cmake/launch/commands/test/replays.cmake";
    const std::string guide = "docs/development/COMMANDS.md";
    const auto finds =
      [](const std::string& file, const std::string& from, const std::string& to, const std::string& at) {
      ExpectFound(StretchFormsThatDiffer, Planted(Checkout(), file, from, to), at, "forms of a stretch");
    };
    finds(help, "--to <point> --for <length>", "--to <point> --with <length>", help);
    finds(guide, "| `--around <point>` |", "| `--near <point>` |", guide);
    finds(parser, "\n  \"--to <point>\"", "", help);
    finds(parser, "\n  \"--to <point>\"", "", guide);
    ExpectFound(StretchFormsThatDiffer, Planted(Checkout(), parser, "SCFA_STRETCH_FORMS", "OTHER"), parser, "no form");
  }

  /** The ways to build that a command asks for, as its first line names them: "release|debug". Most ask for none. */
  std::vector<std::string> KindsOf(
    const std::string& command,
    const std::string& text
  )
  {
    std::vector<std::string> kinds;
    std::smatch match;
    const std::string verb = command.substr(0, command.find(' '));
    const std::string part = command.substr(verb.size());
    if (std::regex_search(text, match, std::regex("^# " + verb + R"( ([a-z]+(?:\|[a-z]+)+))" + part + "[ :]"))) {
      std::istringstream words(match[1]);
      for (std::string kind; std::getline(words, kind, '|');) {
        kinds.push_back(kind);
      }
    }
    return kinds;
  }

  /** Each command has a file to double-click for each system, one for each way to build, and its row in README.md. */
  Breaches CommandsWithoutTheirFiles(
    const Texts& texts
  )
  {
    static const std::regex name("[a-z0-9]+( [a-z0-9]+)?");
    static const std::regex system("macos|linux|windows|android");
    // The files of a system: how their names end, and their text for <command>, documented in <file>.
    const auto shell = [](const std::string& who) {
      return "#!/bin/sh\n# " + who +
        ": `scfa <command>`, documented in <file>.\n"
        "file=$(readlink -f \"$0\") || exit\nexec sh \"${file%/*}/../double-click.sh\" <command> \"$@\"\n";
    };
    static const std::map<std::string, std::pair<std::string, std::string>> kinds{
      {"macos", {".command", shell("Double-click in Finder")}},
      {"linux", {".sh", shell("For a file manager that runs scripts")}},
      {"windows",
       {".cmd",
        "@rem Double-click in Explorer: `scfa <command>`, documented in <file>.\n"
        "@\"%~dp0..\\double-click.cmd\" <command> %*\n"}},
    };
    const auto commands = CommandFiles(texts);
    Breaches breaches;
    std::set<std::string> expected;
    for (const auto& [command, file] : commands) {
      if (!std::regex_match(command, name)) {
        breaches.push_back(
          {file,
           1,
           "the name \"" + command + "\"",
           "CONTRIBUTING.md, \"Naming\": one plain word in lower "
           "case, and a second one for a narrower kind",
           "Give the file a name of that kind"}
        );
      }
      if (command.contains(' ') && !commands.contains(command.substr(0, command.find(' ')))) {
        breaches.push_back(
          {file,
           1,
           "there is no command \"" + command.substr(0, command.find(' ')) + "\"",
           "the second word names a narrower kind of the first",
           "Add that command, or use one word"}
        );
      }
      for (const std::string& os : Systems(texts)) {
        if (!std::regex_match(os, system)) {
          breaches.push_back(
            {"cmake/launch/systems/" + os + ".cmake",
             1,
             "the name of a system " + os,
             "scfa.cmake finds the file by the name it makes of the host",
             "Use macos, linux, windows or android"}
          );
        }
        const auto kind = kinds.find(os);
        if (kind == kinds.end() || command == "path") { // which is about the terminal
          continue;
        }
        // One that the system cannot do has no file there: it would only show why.
        std::string variable = "SCFA_NOT_HERE_" + command;
        std::ranges::replace(variable, ' ', '_');
        if (texts.at("cmake/launch/systems/" + os + ".cmake").contains("set(" + variable + ' ')) {
          continue;
        }
        // A double click has no words behind it, so each way to build has a file of its own.
        std::vector<std::string> forms;
        for (const std::string& build : KindsOf(command, texts.at(file))) {
          const std::size_t part = std::min(command.find(' '), command.size());
          forms.push_back(command.substr(0, part) + " " + build + command.substr(part));
        }
        if (texts.at(file).starts_with("# " + command.substr(0, command.find(' ')) + " <how>")) {
          continue; // a part that runs with all others: it needs no file of its own
        }
        if (forms.empty()) {
          forms.push_back(command);
        }
        for (const std::string& form : forms) {
          std::string dashes = form;
          std::ranges::replace(dashes, ' ', '-');
          const std::string starter = "launch/" + os + "/" + dashes + kind->second.first;
          std::string text = std::regex_replace(kind->second.second, std::regex("<command>"), form);
          text = std::regex_replace(text, std::regex("<file>"), file);
          expected.insert(starter);
          if (const auto found = texts.find(starter); found == texts.end() || found->second != text) {
            breaches.push_back(
              {starter,
               1,
               found == texts.end() ? "is missing" : "is not as the other ones are",
               "whoever does not use a terminal has no other way to `scfa " + form + "`",
               "Give it this text (and `chmod +x` but on Windows):\n" + text}
            );
          }
          if (
            const auto readme = texts.find("README.md"); readme == texts.end() ||
            !readme->second.contains("](" + starter + ")") || !readme->second.contains("`scfa " + form)
          ) {
            breaches.push_back(
              {"README.md",
               1,
               "nothing about " + starter + " and `scfa " + form + "`",
               "people look there for what they can start",
               "Add a row to the table of the commands"}
            );
          }
        }
      }
    }
    for (const auto& [file, text] : texts) {
      static const std::regex starter("launch/[a-z]+/.*");
      if (std::regex_match(file, starter) && !expected.contains(file)) {
        breaches.push_back(
          {file,
           1,
           "starts no command",
           "a double click on it would only show an error",
           "Delete it, or add cmake/launch/commands/<command>.cmake"}
        );
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    EachHasItsFileAndItsRow
  )
  {
    ExpectKept(CommandsWithoutTheirFiles);
  }

  TEST(
    CommandRules,
    EachHasItsFileAndItsRow_FindsEachMistake
  )
  {
    Texts planted = Checkout();
    planted.erase("launch/linux/test-races.sh");
    ExpectFound(CommandsWithoutTheirFiles, planted, "launch/linux/test-races.sh", "is missing");
    ExpectFound(
      CommandsWithoutTheirFiles,
      Planted(Checkout(), "launch/windows/test-debug-replays.cmd", "test debug replays %*", "test replays %*"),
      "launch/windows/test-debug-replays.cmd",
      "is not as"
    );
    const std::string starter = "launch/macos/test-races.command";
    planted = Checkout();
    planted.erase(starter);
    ExpectFound(CommandsWithoutTheirFiles, planted, starter, "is missing");
    ExpectFound(
      CommandsWithoutTheirFiles, Planted(Checkout(), starter, "test races \"$@\"", "test"), starter, "is not as"
    );
    ExpectFound(
      CommandsWithoutTheirFiles, Planted(Checkout(), "README.md", "](" + starter + ")", ""), "README.md", starter
    );
    planted = Checkout();
    planted["launch/macos/old.command"];
    planted["cmake/launch/commands/Do-It.cmake"];
    planted["cmake/launch/commands/make/it.cmake"];
    planted["cmake/launch/systems/osx.cmake"];
    ExpectFound(CommandsWithoutTheirFiles, planted, "launch/macos/old.command", "starts no command");
    ExpectFound(CommandsWithoutTheirFiles, planted, "cmake/launch/commands/Do-It.cmake", "Do-It");
    ExpectFound(CommandsWithoutTheirFiles, planted, "cmake/launch/commands/make/it.cmake", "no command \"make\"");
    ExpectFound(CommandsWithoutTheirFiles, planted, "cmake/launch/systems/osx.cmake", "osx");
  }

#if !SCFA_PLATFORM_WINDOWS // Windows has no such bit; Git keeps it
  TEST(
    CommandRules,
    WhatPeopleStartIsExecutable
  )
  {
    for (const auto& [file, text] : Checkout()) {
      if (
        file == "scfa" || (file.starts_with("launch/") && file.ends_with(".command")) ||
        file == "cmake/ScfaCompile.sh" || file == "cmake/ScfaPreprocess.sh"
      ) {
        const auto rights = std::filesystem::status(kSource / file).permissions();
        EXPECT_NE(rights & std::filesystem::perms::owner_exec, std::filesystem::perms::none)
          << file << ": macOS then says that the file cannot be opened. Run `chmod +x " << file << "` and commit that";
      }
    }
  }
#endif

  const std::vector<Never> kNevers{
    {R"(cmake/launch/.*\.cmake)",
     ".*",
     R"(\b(macos|darwin|linux|windows|android|WIN32|APPLE|brew|xcrun|xcode-select|apt|lldb|gdb)\b)",
     // scfa.cmake finds out which system it is; a check says for which one its workflow builds, a linter for which
     // one its authors have a file; and the game for each system is packed in its own way, on whatever system
     R"(cmake/launch/(systems/.*|scfa\.cmake|checks/.*|check-files\.cmake|linters/.*|release/.*) \w*)",
     "a command is the same on every system. What differs is in cmake/launch/systems/<system>.cmake",
     "Put the program or the path into a variable there",
     "scfa_run(\"\" xcrun lldb)"},
    {R"(cmake/launch/commands/health\.cmake)",
     ".*",
     R"((^|[^0-9.])[0-9]+\.[0-9]+(\.[0-9]+)*($|[^0-9]))",
     "",
     "a version that is written twice is wrong after the next update",
     "Read it from the file that decides it",
     "set(needed 4.2)"},
    {R"(cmake/launch/commands/health\.cmake)",
     "execute_process|scfa_run|scfa_try",
     "(^| )(install|--install|upgrade)( |$)",
     "",
     "`health` only looks. Whoever runs it has not agreed to have something installed",
     "Print the command for people to type",
     "execute_process(COMMAND xcode-select --install)"},
    {R"(cmake/launch/commands/(play|debug|perf)\.cmake)",
     "scfa_run|scfa_try|execute_process",
     "scfa_client|SCFA_GAME",
     "",
     "scfa_start_game gives the game FAF's files and a log of its own, and finds its crash report. Started another way "
     "it plays other rules than the other players",
     "Call scfa_start_game (cmake/launch/steps.cmake)",
     "scfa_run(\"\" build/x/scfa_client)"},
    {R"(cmake/launch/commands/(play|debug|perf)\.cmake)",
     "scfa_start_game",
     "(^| )/[a-z]+",
     "",
     "the game would not do what these options say, and people compare what they see with other players",
     "Add no option of the game to those that were typed",
     "scfa_start_game(play x \"\" /nosound ${ARGV})"},
    {R"(cmake/launch/steps\.cmake)",
     "list|set",
     "(^| )/(?!log( |$))[a-z]+( |$)",
     "",
     "of an option given twice the game reads the first, so one that is added here replaces the player's",
     "Leave it to the player. An option that every game needs must be marked \"safe alone\" in "
     "docs/reference/SWITCHES.md, "
     "\"Options "
     "in a network game\"",
     "list(PREPEND options /nosound)"},
  };

  TEST(
    CommandRules,
    NoneDoesWhatItsNameDoesNotSay
  )
  {
    ExpectKept([](const Texts& texts) {
      return Found(texts, kNevers);
    });
  }

  TEST(
    CommandRules,
    NoneDoesWhatItsNameDoesNotSay_FindsEach
  )
  {
    ExpectEachIsFound({kNevers[0]}, "cmake/launch/change.cmake");
    ExpectEachIsFound({kNevers[1], kNevers[2]}, "cmake/launch/commands/health.cmake");
    ExpectEachIsFound({kNevers[3], kNevers[4]}, "cmake/launch/commands/play.cmake");
    ExpectEachIsFound({kNevers[5]}, kSteps);
  }

  // --shutdown ends every Linux on the computer, --terminate everything in one, and --unregister deletes it with its
  // files. What the person runs there, or Docker, would go with it.
  std::vector<Breach> WslThatIsTakenFromItsOwner(
    const Texts& texts
  )
  {
    static const std::regex ends(R"(--(shutdown|unregister)\b|\bwsl[^\n]*\s(--terminate|-t)\b)");
    static const std::regex sets(R"((file\(|>|tee|Set-Content|Add-Content)[^\n]*(\.wslconfig|wsl\.conf))");
    std::vector<Breach> breaches;
    for (const auto& [file, text] : texts) {
      if (file.starts_with("docs/") || file.starts_with("tests/") || file.ends_with(".md")) {
        continue;
      }
      for (const std::regex& wrong : {ends, sets}) {
        for (std::sregex_iterator at(text.begin(), text.end(), wrong), end; at != end; ++at) {
          breaches.push_back(
            {file,
             LineAt(text, static_cast<std::size_t>(at->position())),
             at->str(),
             "WSL is the person's: this ends or changes what others run in it",
             "End only what has our mark, with cmake/launch/systems/wsl-programs.sh. WSL stops by itself"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    WslStaysItsOwners
  )
  {
    ExpectKept(WslThatIsTakenFromItsOwner);
  }

  TEST(
    CommandRules,
    WslStaysItsOwners_FindsEach
  )
  {
    const char* const file = "cmake/launch/wsl.cmake";
    for (const char* const line :
         {"execute_process(COMMAND wsl.exe --shutdown)",
          "execute_process(COMMAND wsl.exe --terminate Ubuntu)",
          "execute_process(COMMAND wsl.exe -t Ubuntu)",
          "execute_process(COMMAND wsl.exe --unregister Ubuntu)",
          "file(WRITE \"$ENV{USERPROFILE}/.wslconfig\" x)"}) {
      ExpectFound(WslThatIsTakenFromItsOwner, Planted(Checkout(), file, "", std::string("\n") + line + "\n"), file, "");
    }
  }

  const std::vector<Need> kNeeds{
    {"cmake/ScfaPosix.cmake",
     "",
     "if",
     {"EXISTS", "${PROJECT_SOURCE_DIR}/cmakelists.TXT"},
     "in WSL, on a disk of Windows, `test races` would stop at <windows.h>, which finds Windows.h there"},
    {"cmake/ScfaPosixClient.cmake",
     "",
     "if",
     {"SCFA_DISK_IGNORES_CASE"},
     "in WSL, on a disk of Windows, `test races` would stop at <windows.h>, which finds Windows.h there"},
    {"cmake/launch/commands/test.cmake",
     "scfa_test",
     "list",
     {"APPEND", "it_LEFT", "*${lacks}*"},
     "`test dev changed` would pass without a word about `test races`, which did not run"},
    {"cmake/launch/commands/test.cmake",
     "scfa_test",
     "scfa_say_what_is_left",
     {"${it_LEFT}"},
     "`test dev changed` would pass without a word about `test races`, which did not run"},
    {kSteps,
     "scfa_start_game",
     "set",
     {"command", "${launcher}", "--program", "${game}", "${options}"},
     "the game would start without FAF's files, which hold the rules that the other players have"},
    {"tools/release/windows/scfa-launch.cmake",
     "",
     "set",
     {"command", R"(${under} \"\${program}\" /init \"\${init}/bin/init_faf.lua\")"},
     "FAF's client writes its fa_path.lua anew when it starts another game, whose folders this one would then have"},
    {"cmake/launch/systems/windows.cmake",
     "scfa_system_health",
     "if",
     {"$ENV{TEMP}$ENV{TMP}", "MATCHES", "%"},
     "a build fails with \"Unable to create temp file\" for a user with a % in the name, and nothing tells the reason"},
    {"cmake/launch/replays.cmake",
     "scfa_play_replays",
     "if",
     {"NOT", "verdict", "MATCHES", "^(pass|expected-.*)$"},
     "a game that differs from its recording, or was never compared, would count as one that passed"},
    {"cmake/launch/replays.cmake",
     "scfa_play_replays",
     "set",
     {"results", "${work}/${kind}/stretch"},
     "a look at a few beats would stand in the place of the results of whole games, and count as one"},
    {"cmake/launch/stretch.cmake",
     "scfa_end_stretch",
     "if",
     {"NOT", "verdict", "STREQUAL", "stretch"},
     "a game that differs in the stretch, or was never compared, would count as one that matches"},
    {"cmake/launch/replays.cmake",
     "scfa_play_replays",
     "file",
     {"SHA256", "${file}", "digest"},
     "the recorded games would be played on old files of the game: a changed one can keep its size and its second"},
    {"tools/coverage/report.sh",
     "",
     "sh",
     {"merge", "-sparse", "-input-files=$OUT/profiles.txt"},
     "every test leaves a file of counters, and Windows starts no program with more than 32,767 characters"},
    {"tools/coverage/report.sh",
     "",
     "sh",
     {"report", "@$OUT/objects.txt"},
     "with some more test programs LLVM would not start on Windows"},
    {"tools/coverage/report.sh",
     "",
     "sh",
     {"export", "@$OUT/objects.txt"},
     "with some more test programs LLVM would not start on Windows"},
    {"tools/coverage/report.sh",
     "",
     "sh",
     {"show", "@$OUT/objects.txt"},
     "with some more test programs LLVM would not start on Windows"},
    {"cmake/launch/systems/windows.cmake",
     "scfa_system_health",
     "if",
     {"length", "GREATER", "125"},
     "in a checkout with a longer path CMake's own trials of the compiler fail, and nothing tells the reason"},
    {"cmake/launch/systems/windows.cmake",
     "scfa_system_health",
     "if",
     {"largest", "STREQUAL", "2147483647"},
     "`perf` builds the game for minutes and only then says that it needs a 64-bit Python"},
    {"tools/release/windows/scfa-launch.cmake",
     "",
     "string",
     {"APPEND", "command", R"( \"\${option_${number}}\")"},
     "the game would start without the options that were typed, or with one that is empty or has a ; as others"},
    {"tools/release/windows/scfa-launch.cmake",
     "",
     "set",
     {"runs", R"(dofile(\"${data}/bin/<name>\")\n)"},
     "the game installs updates of FAF's files and starts again: a copy of the old init file would then run on the new "
     "game data, with other rules than the other players"},
    {"cmake/launch/systems/windows.cmake",
     "",
     "set",
     {"SCFA_PROGRAM_${_name}", "${_git}/bin/${_name}.exe"},
     "a script of `coverage` finds sed, find and wc only when Git's shell for other programs starts it"},
    {kSteps,
     "scfa_start_game",
     "list",
     {"PREPEND", "options", "/log", "${SCFA_ROOT}/${log}"},
     "without a log nobody can say what went wrong in a game"},
    {"tools/release/linux/scfa-launch",
     "",
     "sh",
     {"$program", "/init", "$init/bin/init_faf.lua", "$@"},
     "the game would start without FAF's files, which hold the rules that the other players have"},
    {"tools/release/linux/scfa-launch",
     "",
     "sh",
     {"/*)", "folder=$XDG_DATA_HOME/scfa-re/init", "folder=$HOME/.local/share/scfa-re/init"},
     "with a path from the current folder each folder that somebody starts the game in gets files"},
    {"cmake/launch/commands/profile.cmake",
     "_scfa_profile_record",
     "if",
     {"expected", "GREATER", "SCFA_PROFILE_BYTES"},
     "the counts of the games would take any space on the drive"},
    {"cmake/launch/commands/profile.cmake",
     "_scfa_profile_add",
     "scfa_remove",
     {"${raw}"},
     "the counts of every game would stay until the last one, and be merged twice"},
    {"cmake/launch/commands/profile.cmake",
     "_scfa_profile_record",
     "scfa_play_replays",
     {"extended", "${game}", "1"},
     "two games at once disturb each other, and a computer with little memory cannot hold them with counters"},
    {"cmake/ScfaCache.cmake",
     "scfa_cache_entries",
     "if",
     {"NOT", "entry", "MATCHES", "-profile-"},
     "`clean unused` would delete what took hours to record, as soon as the checkout that recorded it is gone"},
    {"cmake/ScfaPgoShare.cmake",
     "",
     "string",
     {"MATCHALL", "!prof ![0-9]+( ![A-Za-z]+ ![0-9]+)* {*", "found"},
     "the functions that only their own file sees would not be counted, half of all in some files"},
    {"cmake/launch/commands/package.cmake",
     "scfa_release_package",
     "scfa_profile_of_release",
     {"${build}"},
     "people would download a game that a profile of old code makes slower, and nobody would be told"},
    {kSteps,
     "scfa_configure",
     "scfa_profile_fits",
     {"fits", "${folder}", "${used}"},
     "a profile of code that is long gone would be used without a word"},
    {kSteps,
     "scfa_configure",
     "scfa_space_in_path",
     {"why"},
     "in such a folder FFmpeg fails after many minutes, with words that do not name the reason"},
    {kSteps,
     "scfa_configure",
     "scfa_program_in",
     {"${SCFA_ROOT}/${folder}", "who", "BUILDS"},
     "when only a command was killed, its Ninja goes on without the lock, and a second one writes the same files"},
    {"cmake/launch/systems/macos.cmake",
     "scfa_system_health",
     "if",
     {"mode", "MATCHES", "disabled"},
     "a program that did not start says nothing, and `health` would call that a developer mode that is off"},
    {"cmake/launch/systems/macos.cmake",
     "",
     "message",
     {"*this terminal runs under Rosetta*"},
     "whoever has the right CMake and a terminal under Rosetta would install CMake again and again"},
    {"cmake/launch/systems/linux.cmake",
     "",
     "set",
     {"SCFA_FILE_STATUS", "stat"},
     "NixOS has no /usr/bin/stat, and every size would be 0"},
    {"tools/release/linux/scfa-launch",
     "",
     "sh",
     {"key=$(printf*", "$paths", "cksum"},
     "a second start with other folders would change the files that the first game is about to read"},
    {"tools/release/linux/scfa-launch",
     "",
     "sh",
     {"while", "!", "has_all", "$init*"},
     "a start would take a folder whose files are not the ones that FAF has now"},
    {"tools/release/linux/scfa-launch",
     "",
     "sh",
     {"mv", "$new", "$init*"},
     "a folder that a running game reads would change under it. A new one is made whole, and then gets its name"},
    {"tools/perf/perf.sh",
     "",
     "sh",
     {"perf", "record", "--output", "-"},
     "the samples would go into a file that grows as long as the game runs"},
    {"cmake/launch/commands/perf.cmake",
     "scfa_perf",
     "string",
     {"JOIN", "profiler", "${SCFA_PROFILER}", "*${start}-${letters}.txt"},
     "two runs at once would write the same report"},
    {"cmake/launch/change.cmake",
     "scfa_changed_for_extended_replays",
     "if",
     {"*legacy/math*"},
     "how shared math rounds decides the simulation's numbers, and only the extended games are many enough to show it"},
    {"cmake/launch/commands/play.cmake",
     "",
     "scfa_start_game",
     {"${profile}", "${SCFA_LAUNCHER}", "${options}"},
     "the game would start without FAF's files, or without the options that were typed"},
    {kCheck,
     "scfa_check_part",
     "scfa_unlock",
     {},
     "two checks whose parts have another order would each wait for a build folder of the other, for good"},
    {kCheck,
     "scfa_check_needs",
     "scfa_android_ndk_revision",
     {"revision", "${ndk}"},
     "with another release of the NDK the build would start and fail, instead of saying how to install the pinned one"},
    {"cmake/toolchains/android-common.cmake",
     "",
     "scfa_android_ndk_revision",
     {"_scfa_ndk_revision", "${SCFA_ANDROID_NDK}"},
     "the toolchain and `check` would each decide in their own way which release is the pinned one"},
    {kCheck,
     "scfa_check",
     "cmake_path",
     {"ABSOLUTE_PATH", "file", "BASE_DIRECTORY", "${SCFA_ROOT}"},
     "the file of --body would be another one for each program that reads it from its own folder"},
    {kCheck,
     "scfa_check",
     "list",
     {"APPEND", "again", "--body", "${SCFA_CHECK_TEXT}"},
     "the command that repeats what failed would not find the text of the pull request"},
    {kCheck, "", "scfa_check_command", {"test", "release"}, "a pull request would go out without its tests"},
    {kCheck,
     "",
     "scfa_check_command",
     {"test", "replays", "release"},
     "only recorded games show that the simulation still computes the same"},
    {kCheck,
     "",
     "scfa_check_command",
     {"test", "replays", "release", "extended"},
     "CONTRIBUTING.md asks for the larger set after a change to pathfinding, formations, x87 math, the AI or the "
     "simulation's threads"},
  };

  TEST(
    CommandRules,
    TheyStartWhatTheySay
  )
  {
    ExpectKept([](const Texts& texts) {
      return Missing(texts, kNeeds);
    });
  }

  TEST(
    CommandRules,
    TheyStartWhatTheySay_FindsEachWord
  )
  {
    ExpectEveryWordCounts(kNeeds);
  }

  /** The builds that look for errors have what they look with. */
  Breaches PresetsThatFindNothing(
    const Texts& texts
  )
  {
    struct Setting
    {
      const char* profile;
      const char* what; ///< a switch of cmake/settings/modes.cmake
      const char* why;
    };
    static const Setting settings[]{
      {"races", "TSAN", "`test races` would pass whatever the threads do"},
      {"races", "LINE_TABLES", "a report would name no line of the source"},
      {"memory", "ASAN", "`test memory` would pass whatever the code reads and writes"},
      {"memory", "LINE_TABLES", "a report would name no line of the source"},
      {"coverage", "LINE_COUNTS", "`coverage` would show no line as reached"},
      {"test", "ORDER_CHECK", "the tests of sim_WorkerOrderCheck would be left out, and nothing would say so"},
      {"races", "ORDER_CHECK", "the tests of sim_WorkerOrderCheck would be left out, and nothing would say so"},
      {"memory", "ORDER_CHECK", "the tests of sim_WorkerOrderCheck would be left out, and nothing would say so"},
    };
    const Presets presets(texts);
    Breaches breaches;
    for (const std::string& name : presets.launch) {
      for (const Setting& setting : settings) {
        if (name.ends_with(std::string("-") + setting.profile) && !presets.On(name, setting.what)) {
          breaches.push_back(
            {kPresets,
             presets.LineOf(name),
             name + " has no " + setting.what,
             setting.why,
             std::string("Give its mode ") + setting.what + " in " + kModes}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    TheBuildsThatLookForErrorsFindThem
  )
  {
    ASSERT_TRUE(Presets(Checkout()).launch.contains("macos-arm64-races"));
    ExpectKept(PresetsThatFindNothing);
  }

  TEST(
    CommandRules,
    TheBuildsThatLookForErrorsFindThem_FindsEachThatDoesNot
  )
  {
    for (const std::string what : {"TSAN", "ASAN", "LINE_COUNTS", "LINE_TABLES", "ORDER_CHECK"}) {
      Texts planted = Checkout();
      std::string& text = planted[kModes];
      text = std::regex_replace(text, std::regex("(\nscfa_mode[^\n]*) " + what + "\\b"), "$1");
      ExpectFound(PresetsThatFindNothing, planted, kPresets, what);
    }
    struct Mode
    {
      const char* name;
      const char* preset;
      std::size_t presets; ///< with this mode
    };
    for (const Mode& mode : {Mode{"TEST", "-test", 4u}, Mode{"RACES", "-races", 3u}, Mode{"MEMORY", "-memory", 4u}}) {
      Texts planted = Checkout();
      std::string& text = planted[kModes];
      const std::string row = std::string(R"((\nscfa_mode\()") + mode.name + R"( [^\n]*) ORDER_CHECK\b)";
      text = std::regex_replace(text, std::regex(row), "$1");
      ExpectFound(PresetsThatFindNothing, planted, kPresets, std::string(mode.preset) + " has no ORDER_CHECK");
      EXPECT_EQ(PresetsThatFindNothing(planted).size(), mode.presets) << mode.name << " alone lost it";
    }
  }

  /** `check` reads the files of these two labels and those of the simulation from the scripts of the workflows. */
  Breaches ListsThatCheckCannotRead(
    const Texts& texts
  )
  {
    struct List
    {
      const char* file;
      const char* name;
      const char* pattern;
    };
    static const List lists[]{
      {".github/scripts/pr-labels.js", "area: net", R"('area: net': \[/\^[^\n]*\],)"},
      {".github/scripts/pr-labels.js", "area: replay", R"('area: replay': \[/\^[^\n]*\],)"},
      {".github/scripts/pr-sim-impact.js", "SIM_PATHS", R"(\nconst SIM_PATHS = \[[^\]]*/\^[^\]]*\])"},
    };
    Breaches breaches;
    for (const List& list : lists) {
      const auto text = texts.find(list.file);
      if (text == texts.end() || !std::regex_search(text->second, std::regex(list.pattern))) {
        breaches.push_back(
          {list.file,
           1,
           std::string("has no list ") + list.name + " that `check` can read",
           "`scfa check` ends with an error, because it does not know when to play the recorded games",
           "Change scfa_changed_for_label or scfa_changed_simulation in cmake/launch/change.cmake with it"}
        );
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    CheckReadsWhenToPlayGames
  )
  {
    ExpectKept(ListsThatCheckCannotRead);
  }

  TEST(
    CommandRules,
    CheckReadsWhenToPlayGames_FindsAListThatIsGone
  )
  {
    const std::string labels = ".github/scripts/pr-labels.js";
    ExpectFound(ListsThatCheckCannotRead, Planted(Checkout(), labels, "'area: net'", "'net'"), labels, "area: net");
    const std::string sim = ".github/scripts/pr-sim-impact.js";
    ExpectFound(ListsThatCheckCannotRead, Planted(Checkout(), sim, "const SIM_PATHS", "const PATHS"), sim, "SIM_PATHS");
    const Texts more = Planted(Checkout(), labels, "'area: net': [", "'area: net': [/^src\\/new\\//, ");
    EXPECT_TRUE(ListsThatCheckCannotRead(more).empty()) << "a folder that somebody adds";
  }

  // ---- They run: only what reads and prints ----

  /** What `scfa <arguments>` prints. */
  std::string Says(
    const std::string& arguments
  )
  {
    return Prints("-P \"" + (kSource / kEntry).generic_string() + "\" -- " + arguments);
  }

  constexpr const char* kReference = "docs/reference/COMMAND-REFERENCE.md";

  /** The comment at the head of a command's file, as `help` prints it. */
  std::string HelpOf(
    const std::string& text
  )
  {
    std::string help;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line) && line.starts_with('#');) {
      help += line.substr(std::min<std::size_t>(line.starts_with("# ") ? 2 : 1, line.size())) + "\n";
    }
    return help;
  }

  /** Commands that docs/reference/COMMAND-REFERENCE.md lacks or says otherwise than `help`, and those that are gone. */
  Breaches ReferenceThatIsNotTheHelp(
    const Texts& texts
  )
  {
    const std::string why = "who reads the guide would type an option that is gone, or never hear of a new one";
    const std::string what =
      "Change the comment at the head of the command's file, then run cmake -P cmake/launch/reference.cmake";
    Breaches breaches;
    const auto page = texts.find(kReference);
    if (page == texts.end()) {
      return {{kReference, 1, "it is gone", why, what}};
    }
    const auto commands = CommandFiles(texts);
    for (const auto& [name, file] : commands) {
      std::string systems = "Systems: ";
      for (const std::string& system : Systems(texts)) {
        const std::string& of = texts.at("cmake/launch/systems/" + system + ".cmake");
        std::string variable = name;
        std::ranges::replace(variable, ' ', '_');
        std::smatch title;
        std::regex_search(of, title, std::regex("SCFA_SYSTEM_TITLE \"([^\"]+)\""));
        systems += systems.ends_with(": ") ? "" : ", ";
        systems += (of.contains("set(SCFA_NOT_HERE_" + variable + " ") ? "not on " : "") + title[1].str();
        systems += of.contains("set(SCFA_IN_WSL_" + variable + " ") ? " (in WSL, with the build of Linux)" : "";
      }
      const std::string entry = "\n### " + name + "\n\n" + systems + "\n\n```text\n" + HelpOf(texts.at(file)) + "```\n";
      if (!page->second.contains(entry)) {
        const std::size_t at = page->second.find("\n### " + name + "\n");
        breaches.push_back(
          {kReference,
           at == std::string::npos ? 1 : LineAt(page->second, at + 1),
           "it does not say of `" + name + "` what `help " + name + "` says",
           why,
           what}
        );
      }
    }
    static const std::regex heading(R"(\n### ([^\n]+))");
    for (std::sregex_iterator it(page->second.begin(), page->second.end(), heading), end; it != end; ++it) {
      if (!commands.contains((*it)[1].str())) {
        breaches.push_back(
          {kReference,
           LineAt(page->second, static_cast<std::size_t>(it->position()) + 1),
           "it has the command `" + (*it)[1].str() + "`, which is gone",
           why,
           what}
        );
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    TheReferenceIsTheHelp
  )
  {
    ExpectKept(ReferenceThatIsNotTheHelp);
  }

  TEST(
    CommandRules,
    TheReferenceIsTheHelp_FindsEachDifference
  )
  {
    const std::string play = "cmake/launch/commands/play.cmake";
    ExpectFound(
      ReferenceThatIsNotTheHelp,
      Planted(Checkout(), play, "# Arguments: ", "# Arguments: --new, "),
      kReference,
      "of `play`"
    );
    ExpectFound(
      ReferenceThatIsNotTheHelp,
      Planted(Checkout(), "cmake/launch/systems/windows.cmake", "set(SCFA_IN_WSL_test_races ", "set(SCFA_ANOTHER "),
      kReference,
      "of `test races`"
    );
    ExpectFound(
      ReferenceThatIsNotTheHelp,
      Planted(Checkout(), kReference, "", "\n### sing\n"),
      kReference,
      "the command `sing`, which is gone"
    );
    Texts texts = Checkout();
    texts.erase(kReference);
    ExpectFound(ReferenceThatIsNotTheHelp, texts, kReference, "it is gone");
  }

  /** Options that a command takes and its help does not name, and those that it names and nothing reads. */
  Breaches OptionsThatHelpDoesNotName(
    const Texts& texts
  )
  {
    // Right after every command: scfa.cmake takes them away before the command sees them.
    static const std::set<std::string> general{"--dry-run", "--quiet", "--verbose", "--target"};
    // Handed on as they are, so nothing here reads them.
    static const std::map<std::string, std::string> others{
      {"--rerun-failed", "ctest"},
    };
    static const std::regex read(
      R"re((STREQUAL|MATCHES) "\^?--(\(?[a-z][a-z|-]*\)?)\$?"|"--([a-z][a-z-]*)" IN_LIST)re"
    );
    static const std::regex told(R"((^|[^\w-])(--[a-z][a-z-]*))");
    static const std::regex include(R"re(include\("\$\{SCFA_ROOT\}/(cmake/launch/[a-z-]+\.cmake)"\))re");
    // What a shared file reads belongs to the commands that call it, not to each that has it.
    const auto calls = [](const std::string& command, const std::string& shared) {
      static const std::regex function(R"((^|\n)function\((scfa_\w+))");
      for (std::sregex_iterator it(shared.begin(), shared.end(), function), end; it != end; ++it) {
        if (command.contains((*it)[2].str() + "(")) {
          return true;
        }
      }
      return false;
    };
    Breaches breaches;
    for (const auto& [name, file] : CommandFiles(texts)) {
      std::set<std::string> accepted;
      std::set<std::string> seen;
      std::vector<std::string> open{file};
      while (!open.empty()) {
        const std::string each = open.back();
        open.pop_back();
        if (!seen.insert(each).second || !texts.contains(each)) {
          continue;
        }
        for (const auto& [number, line] : Lines(texts.at(each))) {
          if (std::smatch match; std::regex_search(line, match, include)) {
            open.push_back(match[1]);
          }
          if (
            line.starts_with('#') || (!line.contains("\"--") && !line.contains("^--")) ||
            (each != file && !calls(texts.at(file), texts.at(each)))
          ) {
            continue;
          }
          for (std::sregex_iterator it(line.begin(), line.end(), read), end; it != end; ++it) {
            std::string words = (*it)[2].matched ? (*it)[2].str() : (*it)[3].str();
            std::erase_if(words, [](const char letter) {
              return letter == '(' || letter == ')';
            });
            std::istringstream each_word(words);
            for (std::string word; std::getline(each_word, word, '|');) {
              accepted.insert("--" + word);
            }
          }
        }
      }
      const std::string help = HelpOf(texts.at(file));
      const std::size_t start = help.find("\nArguments:");
      const std::string arguments = help.substr(start, help.find("\nExample:") - start);
      std::set<std::string> named;
      for (std::sregex_iterator it(arguments.begin(), arguments.end(), told), end; it != end; ++it) {
        named.insert((*it)[2]);
      }
      for (const std::string& option : accepted) {
        if (!named.contains(option) && !general.contains(option)) {
          breaches.push_back(
            {file,
             1,
             "it takes " + option + ", and its help does not name it",
             "nobody finds an option that only the code knows",
             "Explain it in the paragraph `Arguments:` at the head of the file"}
          );
        }
      }
      for (const std::string& option : named) {
        if (!accepted.contains(option) && !general.contains(option) && !others.contains(option)) {
          breaches.push_back(
            {file,
             1,
             "its help names " + option + ", and nothing reads it",
             "who types it gets an error, or thinks that it did something",
             "Take it out of the help, or let the command read it"}
          );
        }
      }
    }
    return breaches;
  }

  /** Ways to build that `build` and `clean` take, as CMakePresets.json has them, and their help does not name. */
  Breaches ProfilesThatHelpDoesNotName(
    const Texts& texts
  )
  {
    static const std::regex preset(
      R"re("name": "(?:linux-x64|linux-arm64|macos-arm64|windows-x64)-([a-z]+)", "configurePreset")re"
    );
    const std::string& presets = texts.at("CMakePresets.json");
    std::set<std::string> profiles;
    for (std::sregex_iterator it(presets.begin(), presets.end(), preset), end; it != end; ++it) {
      profiles.insert((*it)[1]);
    }
    Breaches breaches;
    for (const char* const file : {"cmake/launch/commands/clean.cmake"}) { // the words of `build` are the table's
      const std::string help = HelpOf(texts.at(file));
      const std::size_t start = help.find("\nArguments:");
      const std::string arguments = help.substr(start, help.find("\nExample:") - start);
      for (const std::string& profile : profiles) {
        if (!std::regex_search(arguments, std::regex("\\b" + profile + "\\b"))) {
          breaches.push_back(
            {file,
             1,
             "it takes " + profile + ", and its help does not name it",
             "nobody finds a build that only CMakePresets.json knows",
             "Name it in the paragraph `Arguments:` at the head of the file"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    EachOptionIsInTheHelp
  )
  {
    ExpectKept(OptionsThatHelpDoesNotName);
    ExpectKept(ProfilesThatHelpDoesNotName);
  }

  TEST(
    CommandRules,
    EachOptionIsInTheHelp_FindsEachThatIsNot
  )
  {
    const std::string path = "cmake/launch/commands/path.cmake";
    const std::string replays = "cmake/launch/commands/test/replays.cmake";
    ExpectFound(
      OptionsThatHelpDoesNotName, Planted(Checkout(), path, "--remove  ", "remove  "), path, "takes --remove"
    );
    ExpectFound(
      OptionsThatHelpDoesNotName,
      Planted(Checkout(), path, "# Arguments: ", "# Arguments: --undo, "),
      path,
      "names --undo"
    );
    ExpectFound(
      ProfilesThatHelpDoesNotName,
      Planted(
        Checkout(),
        "CMakePresets.json",
        "\"macos-arm64-coverage\", \"configurePreset",
        "\"macos-arm64-size\", \"configurePreset"
      ),
      "cmake/launch/commands/clean.cmake",
      "takes size"
    );
    Texts texts = Checkout();
    std::string& text = texts.at("cmake/launch/stretch.cmake");
    const std::string all = "(from|to|for|around)";
    ASSERT_TRUE(text.contains(all));
    text.replace(text.find(all), all.size(), "(from|to|for|around|last)");
    ExpectFound(OptionsThatHelpDoesNotName, texts, replays, "takes --last");
  }

  TEST(
    CommandRules,
    HelpNamesEachCommand
  )
  {
    const std::string help = Says("help");
    for (const auto& [command, file] : CommandFiles(Checkout())) {
      // A verb of the table stands in its first line; a part or a way to test, and each other command, has its own.
      // `clean all` is in the help of `clean`.
      const std::string word = command.starts_with("test ") ? command.substr(5) : command.substr(0, command.find(' '));
      const std::regex line("\n(do  .* " + word + "\\b.*|  " + word + "  +\\S.*)\n");
      EXPECT_TRUE(std::regex_search(help, line)) << command << " in\n" << help;
    }
    EXPECT_TRUE(Says("help test races").starts_with("test races [<part>...] [ctest options]: "));
    EXPECT_TRUE(Says("help tset").contains("There is no command \"tset\""));
  }

#if !SCFA_PLATFORM_ANDROID // its commands are its host's
#if SCFA_PLATFORM_WINDOWS
#define SCFA_TEST_SYSTEM "windows"
#elif SCFA_PLATFORM_MACOS // the commands have a file for it, cmake/launch/systems/macos.cmake
#define SCFA_TEST_SYSTEM "macos"
#else
#define SCFA_TEST_SYSTEM "linux"
#endif
  TEST(
    CommandRules,
    EachIsMadeOfStepsThatExist
  )
  {
    // A name that is wrong shows only when CMake comes to it. --dry-run goes through a command and starts nothing.
    std::vector<std::string> lines;
    for (const auto& [command, file] : CommandFiles(Checkout())) {
      if (command == "health" || command == "update") {
        continue; // one runs the toolchain file and git, so it is no dry run; the other asks upstream and FAF's server
      }
      std::string variable = "set(SCFA_NOT_HERE_" + command + ' ';
      std::ranges::replace(variable, ' ', '_');
      variable.back() = ' ';
      if (Checkout().at("cmake/launch/systems/" SCFA_TEST_SYSTEM ".cmake").contains(variable)) {
        continue; // this system cannot do it, and the command says so
      }
      // Without the way these only ask for it, and none of their steps would run. It stands behind the verb.
      static const std::set<std::string> needHow{"build", "play", "debug", "test", "test replays", "test scripts"};
      static const std::vector<std::string> ways{" dev", " release", " debug"};
      const std::size_t verb = std::min(command.find(' '), command.size());
      for (const std::string& way : needHow.contains(command) ? ways : std::vector<std::string>{""}) {
        lines.push_back(command.substr(0, verb) + way + command.substr(verb));
      }
    }
    const std::vector<std::string> texts = AskedAtOnce(lines, [](const std::string& typed) {
      return Says("--dry-run " + typed);
    });
    for (std::size_t at = 0; at < lines.size(); ++at) {
      const std::string& typed = lines[at];
      const std::string& text = texts[at];
      EXPECT_FALSE(text.empty()) << typed;
      for (const char* const refusal : {"needs to know how", "How comes before what", "There is no command"}) {
        EXPECT_FALSE(text.contains(refusal)) << typed << " did not come to its steps:\n" << text;
      }
      // A command that ends on purpose, such as `clean` while this build is in use, is no mistake. A CMake before
      // 3.29 calls that an error too (scfa_exit).
      static const std::regex end(R"(CMake Error at [^\n]*steps\.cmake:\d+ \(message\):\s+exit status \d+)");
      EXPECT_FALSE(std::regex_replace(text, end, "").contains("CMake Error")) << typed << ":\n" << text;
    }
  }
#endif

  constexpr const char* kGuide = "docs/development/COMMANDS.md";
  constexpr const char* kSupport = "cmake/settings/support.cmake";

  /** A system and a processor's architecture, as cmake/settings/support.cmake has them. */
  struct Pair
  {
    std::string system; ///< WINDOWS
    std::string arch;   ///< X64
    std::string preset; ///< windows-x64
    std::string shown;  ///< Windows x64, as people read it
    std::string reason; ///< why there is no build, or ""
    bool legacy = false;
  };

  std::string InLowerCase(
    std::string text
  )
  {
    std::ranges::transform(text, text.begin(), [](const unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });
    return text;
  }

  std::vector<Pair> PairsOf(
    const Texts& texts
  )
  {
    const std::map<std::string, std::string> names{
      {"WINDOWS", "Windows"},
      {"LINUX", "Linux"},
      {"MACOS", "macOS"},
      {"ANDROID", "Android"},
      {"X86", "x86"},
      {"X64", "x64"}
    };
    const auto shown = [&](const std::string& name) {
      const auto found = names.find(name);
      return found == names.end() ? name : found->second;
    };
    std::vector<Pair> pairs;
    for (const Command& row : CommandsOf(texts, R"(cmake/settings/support\.cmake)")) {
      if (row.name == "scfa_support") {
        const std::string system = row.At(0);
        const std::string arch = row.At(1);
        Pair pair{system, arch, InLowerCase(system + "-" + arch), shown(system) + " " + shown(arch), "", false};
        pair.reason = row.At(2).starts_with("-- ") ? row.At(2).substr(3) : "";
        pair.legacy = std::ranges::any_of(row.words, [](const Word& word) {
          return word.text == "LEGACY";
        });
        pairs.push_back(std::move(pair));
      }
    }
    return pairs;
  }

  /**
   * The systems whose builds come to each call of `command` in `files`, under the call's first word: by the conditions
   * around it, and by those before it that end the function or the file for one system. Without `inFunctions` only the
   * calls that stand in no function.
   */
  std::map<std::string, std::set<std::string>> SystemsOfCalls(
    const Texts& texts,
    const std::set<std::string>& systems,
    const std::string& command,
    const std::string& files = R"((CMakeLists\.txt|cmake/[^/]*\.cmake))",
    const bool inFunctions = false
  )
  {
    struct Branch
    {
      std::set<std::string> now;  ///< the systems that read these lines
      std::set<std::string> left; ///< those that a later elseif or else can still have
      bool exact = true;          ///< nothing but the system decides
    };
    const auto enter = [](const Command& condition, const std::set<std::string>& left) {
      static const std::regex platform("SCFA_PLATFORM_([A-Z]+)");
      const bool isNot = condition.At(0) == "NOT";
      // `NOT X` is told apart only alone. With more words behind it any system may read these lines.
      const std::string text =
        condition.name == "else" || (isNot && condition.words.size() != 2) ? "" : Line(condition);
      std::smatch named;
      std::string system;
      if (std::regex_search(text, named, platform)) {
        system = named[1];
      } else if (text.contains("WIN32")) {
        system = "WINDOWS";
      } else { // names no system: any may read these lines, and also the next ones
        return Branch{left, left, condition.name == "else"};
      }
      Branch branch{{}, left, condition.words.size() == (isNot ? 2U : 1U)};
      if (branch.left.erase(system) != 0) {
        branch.now.insert(system);
      }
      if (isNot) {
        std::swap(branch.now, branch.left);
      }
      return branch;
    };
    std::map<std::string, std::set<std::string>> calls;
    std::string file;
    std::string function;
    std::vector<Branch> around;
    std::set<std::string> gone; // the systems that do not come to these lines, because an earlier one ended for them
    for (const Command& at : CommandsOf(texts, files)) {
      if (at.file != file) {
        file = at.file;
        around.clear();
        gone.clear();
      }
      if (at.function != function) {
        function = at.function;
        gone.clear();
      }
      const auto reads = [&](const std::string& system) {
        return !gone.contains(system) && std::ranges::all_of(around, [&](const Branch& branch) {
          return branch.now.contains(system);
        });
      };
      if (at.name == "if") {
        around.push_back(enter(at, systems));
      } else if ((at.name == "else" || at.name == "elseif") && !around.empty()) {
        around.back() = enter(at, around.back().left);
      } else if (at.name == "endif" && !around.empty()) {
        around.pop_back();
      } else if (at.name == "return" || at.name == "scfa_refuse" || at.name == "scfa_exit") {
        if (std::ranges::all_of(around, &Branch::exact)) {
          for (const std::string& system : systems) {
            if (reads(system)) {
              gone.insert(system);
            }
          }
        }
      } else if (at.name == command && (inFunctions || at.function.empty())) {
        std::set<std::string>& there = calls[at.At(0)];
        for (const std::string& system : systems) {
          // The files of the client of the other systems, which Windows does not read.
          const bool read = system != "WINDOWS" || !file.contains("Posix");
          if (read && reads(system)) {
            there.insert(system);
          }
        }
      }
    }
    return calls;
  }

  /** The builds behind the kinds of each command that asks for one, by cmake/launch/parts.cmake: "play" to "dev"... */
  std::map<std::string, std::vector<std::string>> BuildsOfTheKinds(
    const Texts& texts
  )
  {
    // scfa_build_of in cmake/launch/parts.cmake: a set() for each way of a program, then one for each way of the tests.
    static const std::regex entry(R"(\n +set\(of_[a-z]+ ([a-z-]+)\))");
    const std::string& reader = texts.at("cmake/launch/parts.cmake");
    std::vector<std::string> names;
    for (std::sregex_iterator it(reader.begin(), reader.end(), entry), end; it != end; ++it) {
      names.push_back((*it)[1]);
    }
    std::map<std::string, std::vector<std::string>> builds;
    const auto middle = names.begin() + static_cast<std::ptrdiff_t>(names.size() / 2);
    for (const char* const command : {"build", "play", "debug", "test replays"}) {
      builds[command].assign(names.begin(), middle);
    }
    builds["test"].assign(middle, names.end());
    return builds;
  }

  /** The options that the setting `name` of cmake/settings gives `system`, in one line. */
  std::string OptionsOf(
    const Texts& texts,
    const std::string& name,
    const std::string& system
  )
  {
    std::string options;
    for (const Command& row : CommandsOf(texts, R"(cmake/settings/\w+\.cmake)")) {
      if (row.name != "scfa_setting" || row.At(0) != name) {
        continue;
      }
      bool its = false;
      for (const Word& word : row.words) {
        if (std::ranges::contains(std::array{"WINDOWS", "LINUX", "MACOS", "ANDROID"}, word.text)) {
          its = word.text == system;
        } else if (its) {
          options += word.text + " ";
        }
      }
    }
    return options;
  }

  /** Whether the build `preset` for `pair` takes its compiled code from the cache, as the build decides it. */
  bool CompilesThroughTheCache(
    const Texts& texts,
    const Presets& presets,
    const Pair& pair,
    const std::string& preset
  )
  {
    if (presets.Value(preset, "SCFA_COMPILER_CACHE") != "ON") {
      return false;
    }
    const std::string mode = presets.Value(preset, "SCFA_MODE");
    if (pair.system == "WINDOWS") {
      const auto its = texts.find("cmake/ScfaCompilerCacheWindows.cmake");
      const std::regex leftOut("SCFA_MODE (STREQUAL|MATCHES) \"[^\"\n]*\\b" + (mode.empty() ? "NONE" : mode) + "\\b");
      return its != texts.end() && !std::regex_search(its->second, leftOut);
    }
    if (mode == "COVERAGE") {
      const auto its = texts.find("cmake/ScfaCompile.sh");
      return its != texts.end() && !its->second.contains("-fcoverage-mapping");
    }
    // Where counts are written ccache asks for the folder, unless an option names another one.
    return mode != "RECORD" || OptionsOf(texts, "record", pair.system).contains("-fcoverage-compilation-dir=. ");
  }

  /** What each pair has of the commands and caches, by name: "yes", "no", or "-" where no command builds for it. */
  std::map<std::string, std::vector<std::string>> WhatEachPairHas(
    const Texts& texts,
    const std::vector<Pair>& pairs
  )
  {
    const Presets presets(texts);
    std::map<std::string, std::vector<std::string>> has;
    const auto yes = [](const bool there) {
      return std::string(there ? "yes" : "no");
    };

    // A command serves a pair that has the preset it builds with: two have their own, the others take the one of
    // `play`.
    // One that needs to know how needs the build of each way.
    const auto kinds = BuildsOfTheKinds(texts);
    std::set<std::string> buildPresets;
    if (const auto* const all = presets.json.Get("buildPresets")) {
      for (const auto& preset : all->items) {
        buildPresets.insert(preset.String("name"));
      }
    }
    const std::regex commands(R"(cmake/launch/commands/(\w+)(/(\w+))?\.cmake)");
    for (const auto& [file, text] : texts) {
      std::smatch name;
      if (!std::regex_match(file, name, commands)) {
        continue;
      }
      const std::string command = name[1];
      const std::string part = name[3];
      std::vector<std::string>& row = has["`" + command + (part.empty() ? "" : " " + part) + "`"];
      for (const Pair& pair : pairs) {
        std::string preset = pair.preset + "-play";
        if (command == "package") {
          preset = "release-" + pair.preset;
        } else if (command == "profile") {
          preset = pair.preset + "-profile";
        }
        const auto own = texts.find("cmake/launch/systems/" + InLowerCase(pair.system) + ".cmake");
        const std::string lacks = "set(SCFA_NOT_HERE_" + command;
        const bool named = own != texts.end() &&
          (own->second.contains(lacks + " ") || (!part.empty() && own->second.contains(lacks + "_" + part + " ")));
        const auto builds = kinds.find(command + (part.empty() ? "" : " " + part));
        const bool whole = builds == kinds.end() || std::ranges::all_of(builds->second, [&](const std::string& build) {
          return buildPresets.contains(pair.preset + "-" + build);
        });
        row.push_back(presets.byName.contains(preset) ? yes(!named && whole) : "-");
      }
    }

    std::set<std::string> cached; // the modes whose links use the cache
    for (const Command& mode : CommandsOf(texts, R"(cmake/settings/modes\.cmake)")) {
      const bool uses = std::ranges::any_of(mode.words, [](const Word& word) {
        return word.text == "LINKER_CACHE";
      });
      if (mode.name == "scfa_mode" && uses) {
        cached.insert(mode.At(0));
      }
    }
    std::set<std::string> systems;
    for (const Pair& pair : pairs) {
      const std::string preset = pair.preset + "-play";
      const bool there = presets.byName.contains(preset);
      // Each build of the commands, not only the one of `play`. The two whose mode writes counts have rows of their
      // own.
      const auto builds = [&](const std::string& wanted) {
        return !there ? "-" : yes(std::ranges::all_of(presets.launch, [&](const std::string& each) {
          const std::string mode = presets.Value(each, "SCFA_MODE");
          const std::string its = mode == "COVERAGE" || mode == "RECORD" ? mode : "";
          return !each.starts_with(pair.preset + "-") || its != wanted ||
            CompilesThroughTheCache(texts, presets, pair, each);
        }));
      };
      has["compiler cache"].push_back(builds(""));
      has["compiler cache of `test coverage`"].push_back(builds("COVERAGE"));
      has["compiler cache of `profile`"].push_back(builds("RECORD"));
      has["linker cache"].push_back(there ? yes(cached.contains(presets.Value(preset, "SCFA_MODE"))) : "-");
      has["downloads"].push_back("yes"); // scfa_download has no other way
      systems.insert(pair.system);
    }

    // What the shared cache holds besides. A step that somebody adds has no name here and is asked for by its target's.
    const std::map<std::string, std::string> names{
      {"scfa_ffmpeg_build", "FFmpeg"}, {"scfa_dxc_build", "DXC"}, {"scfa_ui_archive", "interface pictures"}
    };
    for (const auto& [target, where] : SystemsOfCalls(texts, systems, "scfa_build_once")) {
      const auto name = names.find(target);
      std::vector<std::string>& row = has[name == names.end() ? "`" + target + "`" : name->second];
      for (const Pair& pair : pairs) {
        row.push_back(yes(where.contains(pair.system)));
      }
    }
    // FFmpeg's own make gets the launcher of the compiler cache where no shared step makes the library.
    for (const auto& [out, where] : SystemsOfCalls(texts, systems, "scfa_launcher_for_make")) {
      for (std::size_t i = 0; i < pairs.size() && out.contains("ffmpeg") && has.contains("FFmpeg"); ++i) {
        if (where.contains(pairs[i].system)) {
          has["FFmpeg"][i] = "yes";
        }
      }
    }

    // All that is in the shared cache is asked for with scfa_cache_use. A file that does so is known here with the row
    // that answers for it; one that somebody adds gets a row by its own name, which the table does not have.
    const std::map<std::string, std::string> rowsOfFiles{
      {"cmake/ScfaBringTools.cmake", "downloads"},
      {"cmake/ScfaBuildOnceRun.cmake", "each step above"},
      {"cmake/ScfaDependencies.cmake", "downloads"},
      {"cmake/ScfaDownloads.cmake", "downloads"},
      {"cmake/ScfaKnownChecks.cmake", "configure checks"},
      {"cmake/ScfaLinkCache.cmake", "linker cache"},
      {"cmake/launch/profiles.cmake", "recorded profile"},
      {"cmake/launch/stretch.cmake", "saved points"}
    };
    // These two are kept by a command, so they serve the systems that have the command and come to the line that keeps.
    const std::map<std::string, std::string> commandsOfRows{
      {"recorded profile", "`profile`"}, {"saved points", "`test replays`"}
    };
    std::set<std::string> files;
    for (const Command& at : CommandsOf(texts, R"(cmake/(.*/)?\w+\.cmake)")) {
      if (at.name == "scfa_cache_use") {
        files.insert(at.file);
      }
    }
    for (const std::string& file : files) {
      const auto known = rowsOfFiles.find(file);
      const std::string row = known == rowsOfFiles.end() ? "the entries of " + file : known->second;
      const auto command = commandsOfRows.find(row);
      if (known != rowsOfFiles.end() && command == commandsOfRows.end()) {
        continue;
      }
      std::set<std::string> kept;
      for (const auto& [entry, where] : SystemsOfCalls(texts, systems, "scfa_cache_store", file, true)) {
        kept.insert(where.begin(), where.end());
      }
      for (std::size_t i = 0; i < pairs.size(); ++i) {
        const std::string serves = command == commandsOfRows.end() ? "yes" : has[command->second][i];
        has[row].push_back(serves == "yes" ? yes(kept.contains(pairs[i].system)) : serves);
      }
    }
    if (!SystemsOfCalls(texts, systems, "scfa_keep_checks").empty()) {
      for (const Pair& pair : pairs) { // kept only with Apple's SDK: cmake/ScfaKnownChecks.cmake
        has["configure checks"].push_back(yes(pair.system == "MACOS"));
      }
    }
    return has;
  }

  /** The cells of a row of a Markdown table, without the spaces around them. */
  std::vector<std::string> CellsOf(
    const std::string& row
  )
  {
    std::vector<std::string> cells;
    std::istringstream line(row);
    std::string cell;
    std::getline(line, cell, '|'); // nothing stands before the first one
    while (std::getline(line, cell, '|')) {
      const std::size_t from = cell.find_first_not_of(' ');
      cells.push_back(from == std::string::npos ? "" : cell.substr(from, cell.find_last_not_of(' ') + 1 - from));
    }
    return cells;
  }

  /** The names in a cell, which commas part. */
  std::vector<std::string> NamesIn(
    const std::string& cell
  )
  {
    std::vector<std::string> names;
    std::istringstream list(cell);
    for (std::string name; std::getline(list >> std::ws, name, ',');) {
      names.push_back(name);
    }
    return names;
  }

  /**
   * The table "On each system" in the guide against the build: command by system by processor. Names with equal rows
   * stand in one row, and the processors of a system that have the same in one column.
   */
  Breaches SystemsThatDiffer(
    const Texts& texts
  )
  {
    const std::string why =
      "nobody can tell a system that does without something on purpose from one that was forgotten";
    const std::string table = "Add it to the table \"On each system\"";
    std::vector<Pair> built;
    std::vector<Pair> others;
    for (const Pair& pair : PairsOf(texts)) {
      (pair.reason.empty() ? built : others).push_back(pair);
    }
    Breaches breaches;
    const std::string& guide = texts.at(kGuide);
    const std::size_t begin = guide.find("\n## On each system\n");
    const std::size_t end = begin == std::string::npos ? begin : guide.find("\n## ", begin + 1);
    if (built.empty() || end == std::string::npos) {
      breaches.push_back({kGuide, 1, "no section \"On each system\", or no pair in support.cmake", why, "Put it back"});
      return breaches;
    }

    // ---- What the tables say ----
    std::map<std::string, std::vector<std::string>> rows; // by each name in the first cell
    std::map<std::string, int> places;
    std::map<std::string, std::size_t> columns; // by the pair as people read it
    std::istringstream lines(guide.substr(begin, end - begin));
    int number = LineAt(guide, begin) - 1;
    for (std::string line; std::getline(lines, line);) {
      ++number;
      const std::vector<std::string> cells = CellsOf(line);
      if (!line.starts_with("|") || cells.size() < 2 || cells[1].starts_with("---")) {
        continue;
      }
      if (!columns.empty()) {
        for (const std::string& name : NamesIn(cells[0])) {
          rows[name] = cells;
          places[name] = number;
        }
        continue;
      }
      for (std::size_t i = 1; i < cells.size(); ++i) { // "Android ARM64, x64" or "Windows x86 (legacy)"
        const std::string mark = " (legacy)";
        const bool legacy = cells[i].ends_with(mark);
        const std::string cell = cells[i].substr(0, cells[i].size() - (legacy ? mark.size() : 0));
        const std::size_t space = std::min(cell.find(' '), cell.size());
        for (const std::string& arch : NamesIn(cell.substr(space))) {
          const std::string shown = cell.substr(0, space) + " " + arch;
          columns[shown] = i;
          const auto pair = std::ranges::find(built, shown, &Pair::shown);
          if (pair == built.end() || pair->legacy != legacy) {
            breaches.push_back(
              {kGuide,
               number,
               "the column " + shown + (legacy ? mark : ""),
               "cmake/settings/support.cmake says something else of this pair",
               "Name each pair that is built in the first line of the table, and mark the legacy ones"}
            );
          }
        }
      }
    }

    // ---- What the build says ----
    for (const Pair& pair : built) {
      if (!columns.contains(pair.shown)) {
        breaches.push_back({kGuide, 1, "no column for " + pair.shown, why, table});
      }
    }
    const auto all = WhatEachPairHas(texts, built);
    for (const auto& [name, place] : places) {
      if (!all.contains(name) && rows.at(name).size() > 2) { // the table "Not built" has two cells
        breaches.push_back(
          {kGuide,
           place,
           "a row for " + name + ", and there is no such command or cache",
           "somebody types it, or looks for what it promises",
           "Take it out, or write it as the command is called"}
        );
      }
    }
    for (const auto& [what, has] : all) {
      const auto row = rows.find(what);
      if (row == rows.end()) {
        breaches.push_back({kGuide, 1, "no row for " + what, why, table});
        continue;
      }
      for (std::size_t i = 0; i < built.size(); ++i) {
        const auto column = columns.find(built[i].shown);
        if (column == columns.end()) {
          continue;
        }
        const std::string cell = column->second < row->second.size() ? row->second[column->second] : "";
        const bool right = has[i] == "no" ? cell.starts_with("no: ") && cell.size() > 15 : cell == has[i];
        // Words alone are no reason: "Chrome does not tell its version" stood here while each build folder drew all
        // pictures anew, and nobody had looked whether another way tells it.
        const std::string like = "no: as ";
        const auto other = columns.find(cell.starts_with(like) ? cell.substr(like.size()) : "");
        const std::string its =
          other != columns.end() && other->second < row->second.size() ? row->second[other->second] : cell;
        const bool isProved = its.contains("](") && (!its.contains(" yet") || its.contains("/issues/"));
        if (right && has[i] == "no" && !isProved) {
          breaches.push_back(
            {kGuide,
             places[what],
             what + " on " + built[i].shown + ": the reason has no proof: \"" + cell + "\"",
             "a reason that nobody can look up hides a system that was forgotten",
             "Link what shows it: a page, a file of the build, or the issue when it is only not done yet"}
          );
        }
        if (!right) {
          breaches.push_back(
            {kGuide,
             places[what],
             what + " on " + built[i].shown + ": the table says \"" + cell + "\", and it is \"" + has[i] + "\"",
             why,
             has[i] == "no" ? "Give the system what the others have, or write \"no: <reason>\": "
                              "docs/rules/every-command-serves-every-system-or-says-why.md"
                            : "Write " + has[i]}
          );
        }
      }
    }
    for (const Pair& pair : others) {
      const auto row = rows.find(pair.shown);
      if (row == rows.end() || row->second.size() != 2 || row->second[1].size() < 15) {
        breaches.push_back(
          {kGuide,
           1,
           "no reason for " + pair.shown,
           why,
           "Say in the table \"Not built\" why, as cmake/settings/support.cmake does"}
        );
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    EachSystemHasItOrAReason
  )
  {
    ExpectKept(SystemsThatDiffer);
  }

  TEST(
    CommandRules,
    EachSystemHasItOrAReason_FindsEach
  )
  {
    const auto plant = [](const std::string& file, const std::string& from, const std::string& to, const char* part) {
      ExpectFound(SystemsThatDiffer, Planted(Checkout(), file, from, to), kGuide, part);
    };
    plant(kGuide, "`perf`, `play`, ", "`perf`, `start`, ", "no row for `play`");
    plant(kGuide, "`perf`, `play`, ", "`perf`, `play`, `start`, ", "a row for `start`");
    plant(
      "cmake/launch/systems/windows.cmake",
      "",
      "\nset(SCFA_NOT_HERE_test_races \"nothing\")\n",
      "`test races` on Windows x64"
    );
    plant(kGuide, "([why](../../cmake/ScfaPgoNames.cmake))", "", "`profile` on Windows x64: the reason has no proof");
    plant(
      kGuide, "([why](../../cmake/ScfaKnownChecks.cmake))", "", "configure checks on Linux x64: the reason has no proof"
    );
    plant(
      kGuide,
      "leaves it out, as on the other systems",
      "does not have it yet",
      "`test coverage` on Windows x64: the reason has no proof"
    );
    plant(kGuide, "Windows x86 (legacy)", "Windows x86", "the column Windows x86");
    plant(kGuide, "| Windows ARM64 |", "| Windows on ARM |", "no reason for Windows ARM64");
    plant(
      kSupport,
      "scfa_support(WINDOWS ARM64 \"-- ",
      "scfa_support(WINDOWS ARM64 CLANG_CL \"",
      "no column for Windows ARM64"
    );
    plant(kSupport, "", "\nscfa_support(HAIKU X64 CLANG)\n", "no column for HAIKU x64");
    plant(kPresets, "\"linux-x64-play\"", "\"linux-x64-start\"", "`play` on Linux x64");
    plant("cmake/settings/modes.cmake", " LINKER_CACHE)", ")", "linker cache on Linux x64");
    // A way to build that one system does not have, and the cache left out for one system or one way.
    plant(
      kPresets,
      "\"name\": \"windows-x64-debug-tests\", \"conf",
      "\"name\": \"windows-old\", \"conf",
      "`test` on Windows x64"
    );
    plant(
      kPresets, "\"name\": \"macos-arm64-dev\", \"conf", "\"name\": \"macos-old\", \"conf", "`play` on macOS ARM64"
    );
    for (const auto& [system, shown] : std::map<std::string, std::string>{
           {"windows-x64", "Windows x64"},
           {"linux-x64", "Linux x64"},
           {"linux-arm64", "Linux ARM64"},
           {"macos-arm64", "macOS ARM64"}
         }) {
      Texts off = Checkout();
      std::string& presets = off.at(kPresets);
      const std::string name = "\"name\": \"" + system + "-debug\",";
      ASSERT_TRUE(presets.contains(name));
      presets.insert(presets.find(name) + name.size(), " \"cacheVariables\": { \"SCFA_COMPILER_CACHE\": \"OFF\" },");
      ExpectFound(SystemsThatDiffer, off, kGuide, "compiler cache on " + shown);
    }
    const char* const fast = "cmake/settings/fast.cmake";
    plant(fast, "  LINUX -fprofile-generate -fcov", "  LINUX -fprofile-generate -fold", "`profile` on Linux x64");
    plant(fast, "  MACOS -fprofile-generate -fcov", "  MACOS -fprofile-generate -fold", "`profile` on macOS ARM64");
    // The shared step for some systems only, and something in the cache that nobody has written down.
    const char* const pictures = "cmake/ScfaUiTextures.cmake";
    plant(pictures, "  scfa_build_once(", "  if(NOT WIN32)\n  scfa_build_once(", "interface pictures on Windows x64");
    const char* const points = "cmake/launch/stretch.cmake";
    const std::string start = "function(scfa_store_points folder)\n";
    plant(points, start, start + "  if(CMAKE_HOST_WIN32)\n    return()\n  endif()\n", "saved points on Windows x64");
    Texts kept = Checkout();
    kept["cmake/ScfaShaders.cmake"] = "scfa_cache_use(shaders \"built/shaders\")\n";
    ExpectFound(SystemsThatDiffer, kept, kGuide, "no row for the entries of cmake/ScfaShaders.cmake");
    plant("cmake/launch/systems/linux.cmake", "", "\nset(SCFA_NOT_HERE_perf \"no profiler\")\n", "`perf` on Linux x64");
    const char* const client = "cmake/ScfaPosixClient.cmake";
    plant(client, "", "\nscfa_build_once(scfa_mesa_build NAME mesa)\n", "no row for `scfa_mesa_build`");
    plant(
      client,
      "if(SCFA_PLATFORM_MACOS)\n  set(_scfa_ffmpeg_prefix",
      "if(TRUE)\n  set(_scfa_ffmpeg_prefix",
      "FFmpeg on Android ARM64"
    );
    plant(client, "  scfa_launcher_for_make(_scfa_ffmpeg", "  scfa_no_launcher(_scfa_ffmpeg", "FFmpeg on Linux x64");
    Texts more = Checkout();
    more["cmake/launch/commands/measure.cmake"] = "";
    ExpectFound(SystemsThatDiffer, more, kGuide, "no row for `measure`");
  }

  /** The places in cmake/launch/commands that ask which system this is. The table reads what a system lacks elsewhere.
   */
  Breaches CommandsThatAskForTheSystem(
    const Texts& texts
  )
  {
    static const std::regex system(
      "^(WIN32|APPLE|UNIX|LINUX|CMAKE_(HOST_)?(WIN32|APPLE|UNIX|LINUX|SYSTEM_NAME)|SCFA_HOST)$"
    );
    Breaches breaches;
    for (const Command& at : CommandsOf(texts, R"(cmake/launch/commands/.*\.cmake)")) {
      if ((at.name == "if" || at.name == "elseif") && at.Has(system)) {
        breaches.push_back(
          {at.file,
           at.line,
           "asks for the system: " + Line(at),
           "a command could leave a system out, and the table \"On each system\" would still promise it",
           "Put what differs into cmake/launch/systems/<system>.cmake, or SCFA_NOT_HERE_<command> with the reason"}
        );
      }
    }
    return breaches;
  }

  TEST(
    CommandRules,
    NoCommandAsksForTheSystem
  )
  {
    ExpectKept(CommandsThatAskForTheSystem);
  }

  TEST(
    CommandRules,
    NoCommandAsksForTheSystem_FindsOne
  )
  {
    const std::string perf = "cmake/launch/commands/perf.cmake";
    ExpectFound(
      CommandsThatAskForTheSystem,
      Planted(Checkout(), perf, "", "\nif(CMAKE_HOST_WIN32)\n  scfa_refuse(perf \"not here\")\nendif()\n"),
      perf,
      "asks for the system"
    );
  }
} // namespace
