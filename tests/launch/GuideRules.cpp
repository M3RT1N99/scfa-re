// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Engine addition: https://github.com/Draiget/scfa-re/issues/610
//
// The rules of the project, docs/rules: their names, their form, and that something guards each. The files are read
// from the folder, so a new one is held to all of this without a change here.
#include "Rules.h"

#include <set>

namespace
{
  using namespace rules;

  constexpr const char* kRules = "docs/rules/";
  constexpr const char* kContributing = "CONTRIBUTING.md";
  constexpr const char* kNames = "docs/rules/a-rule-file-is-named-by-its-rule.md says how";
  constexpr const char* kForm = "docs/rules/a-rule-is-short-structured-and-linked.md says how";

  // The largest file, a table of links, has 2.2 KB. One that needs more says something twice, or holds two rules.
  constexpr std::size_t kBytes = 2400;

  const std::vector<std::string> kParts{"Why", "How", "Example", "Guard", "Exception"};

  const Texts& Guides()
  {
    static const Texts texts = [] {
      Texts all = Checkout();
      Read(all, "docs", std::regex(R"(.*\.md)"));
      Read(all, kContributing);
      Read(all, ".github/scripts", std::regex(R"(.*\.(js|py))"));
      Read(all, "tests/launch", std::regex(R"(.*\.(cpp|h))"));
      Read(all, "tests", std::regex(R"(.*/CMakeLists\.txt)"));
      return all;
    }();
    return texts;
  }

  /** The files of docs/rules in `texts`, by the name without folder and ending. */
  std::map<std::string, std::string> RuleFiles(
    const Texts& texts
  )
  {
    std::map<std::string, std::string> rules;
    for (const auto& [file, text] : texts) {
      if (file.starts_with(kRules)) {
        const std::string name = file.substr(std::string(kRules).size());
        rules[name.substr(0, name.rfind(".md"))] = text;
      }
    }
    return rules;
  }

  /** `text` in lower case, each run of anything but letters and digits as one hyphen. */
  std::string Hyphened(
    const std::string& text
  )
  {
    std::string out;
    for (const char c : text) {
      if (std::isalnum(static_cast<unsigned char>(c))) {
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      } else if (!out.empty() && out.back() != '-') {
        out += '-';
      }
    }
    return out.substr(0, out.find_last_not_of('-') + 1);
  }

  /** The anchor that GitHub gives a heading: lower case, spaces as hyphens, without other marks. */
  std::string Anchor(
    const std::string& heading
  )
  {
    std::string out;
    for (const char c : heading) {
      if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') {
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      } else if (c == ' ') {
        out += '-';
      }
    }
    return out;
  }

  struct Heading
  {
    std::string text;
    int line;
  };

  /** `text` with each block of code as empty lines, so that the numbers of the others stay. */
  std::string WithoutCode(
    const std::string& text
  )
  {
    std::istringstream lines(text);
    std::string out;
    bool code = false;
    for (std::string line; std::getline(lines, line);) {
      const bool fence = line.find("```") == line.find_first_not_of(' ') && line.contains("```");
      out += (code || fence ? "" : line) + "\n";
      code = code != fence;
    }
    return out;
  }

  std::vector<Heading> Headings(
    const std::string& text,
    const std::regex& level
  )
  {
    std::vector<Heading> all;
    std::istringstream lines(WithoutCode(text));
    int number = 0;
    std::smatch match;
    for (std::string line; std::getline(lines, line);) {
      ++number;
      if (std::regex_match(line, match, level)) {
        all.push_back({match[1], number});
      }
    }
    return all;
  }

  struct Link
  {
    std::string text;
    std::string target;
    int line;
  };

  std::vector<Link> Links(
    const std::string& text
  )
  {
    static const std::regex link(R"(\[([^\]]+)\]\(([^)\s]+)\))");
    std::vector<Link> all;
    const std::string prose = WithoutCode(text);
    for (std::sregex_iterator at(prose.begin(), prose.end(), link), end; at != end; ++at) {
      all.push_back({(*at)[1], (*at)[2], LineAt(prose, static_cast<std::size_t>(at->position()))});
    }
    return all;
  }

  /** The file, from the root of the checkout, that `target` in `from` leads to. */
  std::string Leads(
    const std::string& from,
    const std::string& target
  )
  {
    const std::string path = target.substr(0, target.find('#'));
    if (path.empty()) {
      return from;
    }
    return (std::filesystem::path(from).parent_path() / path).lexically_normal().generic_string();
  }

  bool IsThere(
    const Texts& texts,
    const std::string& path
  )
  {
    return texts.contains(path) || std::filesystem::exists(kSource / path);
  }

  // ---- The name ----

  /** Whether one of the words is a verb that a rule states something with. */
  bool HasVerb(
    const std::string& name
  )
  {
    // English does not mark its verbs, so they are named: a new one joins them with the first rule that needs it.
    static const std::set<std::string> verbs{"is",      "are",    "has",     "have",   "may",    "must",
                                             "stands",  "stand",  "stops",   "take",   "takes",  "needs",
                                             "need",    "passes", "serves",  "says",   "counts", "comes",
                                             "stays",   "goes",   "runs",    "names",  "ends",   "waits",
                                             "changes", "does",   "deletes", "prints", "fails",  "brings"};
    std::istringstream words(name);
    for (std::string word; std::getline(words, word, '-');) {
      if (verbs.contains(word)) {
        return true;
      }
    }
    return false;
  }

  Breaches NamesThatAreNoRule(
    const Texts& texts
  )
  {
    static const std::regex drawer(
      R"((^|.*-)(misc|general|guidelines?|polic(y|ies)|rules?-(for|about|of)|etc)(-.*|$))"
    );
    static const std::regex form("[a-z]+(-[a-z]+)*");
    static const std::regex title("# (.+)");
    const std::string why = "people, searches and AI assistants see the name of a rule first, and often nothing else";
    std::set<std::string> linked;
    for (const Link& link : Links(texts.at(kContributing))) {
      linked.insert(Leads(kContributing, link.target));
    }
    Breaches breaches;
    for (const auto& [name, text] : RuleFiles(texts)) {
      const std::string file = kRules + name + ".md";
      const auto say = [&](const int line, const std::string& what, const std::string& todo) {
        breaches.push_back({file, line, what, why, todo + ". " + kNames});
      };
      if (!std::regex_match(name, form)) {
        say(1, name + " has more than small letters and hyphens", "Write it as a sentence, without numbers");
      }
      if (std::ranges::count(name, '-') < 3) {
        say(1, name + " has fewer than four words", "Write the whole rule");
      }
      if (std::regex_match(name, drawer)) {
        say(1, name + " names a drawer, not a rule", "Say what has to be so");
      }
      if (!HasVerb(name)) {
        say(1, name + " has no verb", "Say who does what. If its verb is not known yet, add it to HasVerb");
      }
      const std::vector<Heading> titles = Headings(text, title);
      if (titles.size() != 1 || titles[0].line != 1 || Hyphened(titles[0].text) != name) {
        say(1, "its title is not its name", "Begin the file with \"# \" and the words of its name");
      }
      if (!linked.contains(file)) {
        say(1, std::string(kContributing) + " has no link to it", "Add its line to the section Rules");
      }
    }
    return breaches;
  }

  TEST(
    GuideRules,
    EachRuleFileIsNamedByItsRule
  )
  {
    ASSERT_FALSE(RuleFiles(Guides()).empty());
    ExpectKept([](const Texts&) {
      return NamesThatAreNoRule(Guides());
    });
  }

  TEST(
    GuideRules,
    EachRuleFileIsNamedByItsRule_FindsEachMistake
  )
  {
    const auto named = [](const std::string& name) {
      Texts texts = Guides();
      texts[kRules + name + ".md"] = "# Another title\n";
      return texts;
    };
    const auto finds = [&](const std::string& name, const std::string& part) {
      ExpectFound(NamesThatAreNoRule, named(name), kRules + name + ".md", part);
    };
    finds("a-warning-stops-7-builds", "small letters");
    finds("A-warning-stops-the-build", "small letters");
    finds("a-warning-stops", "fewer than four words");
    finds("a-build-has-general-guidelines", "a drawer");
    finds("warnings-in-the-build", "no verb");
    finds("a-warning-stops-every-build", "its title is not its name");
    finds("a-warning-stops-every-build", "no link to it");
  }

  // ---- The guard ----

  /** `text` without the lines that are comments: what a guard only says there, nobody reads who breaks the rule. */
  std::string WithoutComments(
    const std::string& text
  )
  {
    static const std::regex comment(R"(\s*(//|#|\*|/\*).*)");
    std::istringstream lines(text);
    std::string out;
    for (std::string line; std::getline(lines, line);) {
      if (!std::regex_match(line, comment)) {
        out += line + "\n";
      }
    }
    return out;
  }

  Breaches RulesWithoutAGuard(
    const Texts& texts
  )
  {
    static const std::regex test(R"(`(\w+)\.(\w+)`)");
    Breaches breaches;
    for (const auto& [name, text] : RuleFiles(texts)) {
      const std::string file = kRules + name + ".md";
      const std::size_t at = text.find("\n## Guard\n");
      if (at == std::string::npos) {
        continue; // the rule on the form says so
      }
      const std::size_t end = text.find("\n## ", at + 1);
      bool named = false;
      int guards = 0;
      for (const Link& link : Links(text.substr(at, end == std::string::npos ? end : end - at))) {
        const std::string path = Leads(file, link.target);
        const int line = LineAt(text, at) + link.line - 1;
        if (!std::regex_match(path, std::regex(R"(.*\.(cpp|h|cmake|js|py|yml))"))) {
          continue; // a link to a guide or a folder
        }
        ++guards;
        const auto guard = texts.find(path);
        std::smatch parts;
        const bool is_test = std::regex_match(link.text, parts, test) && path.ends_with(".cpp");
        if (
          guard == texts.end() ||
          (is_test &&
           !std::regex_search(
             guard->second, std::regex("TEST\\(\\s*" + parts[1].str() + ",\\s*" + parts[2].str() + "\\s*\\)")
           ))
        ) {
          breaches.push_back(
            {file,
             line,
             "its guard is not there: " + link.text,
             "the rule would stand on paper only",
             "Name the guard that took its place"}
          );
          continue;
        }
        named = named || WithoutComments(guard->second).contains(file);
      }
      if (guards == 0) {
        breaches.push_back(
          {file,
           LineAt(text, at),
           "it links no guard",
           "the rule would stand on paper only",
           std::string("Link the test or check that holds it. ") + kForm}
        );
      } else if (!named) {
        breaches.push_back(
          {file,
           LineAt(text, at),
           "no message of its guards names it",
           "whoever breaks the rule reads what is wrong, and not why it matters",
           "Write " + file + " into the message of one of them"}
        );
      }
    }
    return breaches;
  }

  /**
   * What the guides start and is not there: a command, a part of `test`, `clean` or `check`, a build, a test. Somebody
   * who has never built the project can only copy the line.
   */
  Breaches CommandsThatAreNotThere(
    const Texts& texts
  )
  {
    static const std::regex line(
      R"re(`scfa +(?:help +)?([a-z]+)(?: +([a-z][a-z-]*))?(?:[^\n`]*? -R +["']?\^?([A-Za-z_]+))?)re"
    );
    static const std::regex test(R"re(NAME +"?([A-Za-z0-9_]+))re");
    static const std::set<std::string> folders{"play", "dev", "debug", "test", "races", "memory"}; // that `clean` takes
    std::string tests;
    for (const auto& [file, text] : texts) {
      if (file.ends_with("CMakeLists.txt") || file.ends_with(".cmake")) {
        for (std::sregex_iterator it(text.begin(), text.end(), test), end; it != end; ++it) {
          tests += (*it)[1].str() + "\n";
        }
      }
    }
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.ends_with(".md")) {
        continue;
      }
      for (std::sregex_iterator it(text.begin(), text.end(), line), end; it != end; ++it) {
        const std::string command = (*it)[1].str();
        const std::string part = (*it)[2].str();
        const std::string name = (*it)[3].str();
        const std::string folder = "cmake/launch/commands/" + command;
        std::string gone;
        if (command != "help" && !texts.contains(folder + ".cmake")) {
          gone = command;
        } else if (part.empty() || (command == "clean" && part == "all")) {
          gone = "";
        } else if (command == "check" && part != "test" && !texts.contains("cmake/launch/checks/" + part + ".cmake")) {
          gone = "check " + part;
        } else if (command == "clean" && !texts.contains(folder + "/" + part + ".cmake") && !folders.contains(part)) {
          gone = command + " " + part;
        } // the words of build, test and the other verbs: PartRules.EachWrittenCommandRuns
        if (gone.empty() && !name.empty() && !tests.contains(name)) {
          gone = "test -R " + name;
        }
        if (!gone.empty()) {
          breaches.push_back(
            {file,
             LineAt(text, static_cast<std::size_t>(it->position())),
             "names `" + gone + "`, which is not there",
             "whoever follows the guide for the first time gets an error and does not know the right word",
             "`scfa help` lists the commands, `scfa test release -N` the tests"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    GuideRules,
    EachCommandInAGuideExists
  )
  {
    ExpectKept([](const Texts&) {
      return CommandsThatAreNotThere(Guides());
    });
  }

  TEST(
    GuideRules,
    EachCommandInAGuideExists_FindsEachThatDoesNot
  )
  {
    const std::string file = "docs/development/DEVELOPING.md";
    for (const auto& [from, to] : std::map<std::string, std::string>{
           {"scfa format", "scfa beautify"},
           {"scfa check check-files", "scfa check all-files"},
           {"scfa clean unused", "scfa clean old"},
           {"scfa test dev -R lua", "scfa test dev -R moon"},
         }) {
      ExpectFound(CommandsThatAreNotThere, Planted(Guides(), file, from, to), file, "is not there");
    }
  }

  /**
   * Comments in the blocks that people paste. zsh, the shell of a Mac, takes `#` for a word when it is typed, so the
   * command gets the comment as its arguments, and an apostrophe in it leaves the shell waiting for the second one.
   * Lines behind `sudo` in the same block: it gives the program a terminal of its own and hands it what is typed, so a
   * shell that does not take a paste as one piece loses them
   * (https://github.com/SergiusDu/scfa-re/actions/runs/51269971867).
   */
  Breaches LinesThatDoNotRunWhenPasted(
    const Texts& texts
  )
  {
    static const std::regex fence(R"(\s*```(\w*).*)");
    static const std::regex comment(R"((^|.*\s)#.*)");
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.ends_with(".md")) {
        continue;
      }
      bool inside = false;
      bool pasted = false;
      bool behind = false;
      int number = 0;
      std::istringstream lines(text);
      for (std::string line; std::getline(lines, line);) {
        ++number;
        std::smatch match;
        if (std::regex_match(line, match, fence)) {
          inside = !inside;
          pasted = inside && (match[1] == "sh" || match[1] == "bat");
          behind = false;
        } else if (pasted && behind) {
          breaches.push_back(
            {file,
             number,
             "a line behind `sudo` in a block that people paste",
             "sudo hands what is pasted behind it to its own program, and the line never runs",
             "End the block with the line of `sudo`, and begin another one"}
          );
          behind = false;
        } else if (pasted && std::regex_match(line, comment)) {
          breaches.push_back(
            {file,
             number,
             "a comment in a block that people paste",
             "a Mac's shell takes `#` for a word, and an apostrophe after it leaves the shell waiting",
             "Say it in the text above the block, or mark the block `bash` when it is a script and not to be pasted"}
          );
        }
        behind = behind || (pasted && line.contains("sudo "));
      }
    }
    return breaches;
  }

  TEST(
    GuideRules,
    ABlockToPasteRunsAsItStands
  )
  {
    ExpectKept([](const Texts&) {
      return LinesThatDoNotRunWhenPasted(Guides());
    });
  }

  TEST(
    GuideRules,
    ABlockToPasteRunsAsItStands_FindsEach
  )
  {
    const std::string file = "docs/development/DEVELOPING.md";
    const auto finds = [&](const std::string& where, const std::string& from, const std::string& to) {
      ExpectFound(LinesThatDoNotRunWhenPasted, Planted(Guides(), where, from, to), where, "a comment in a block");
    };
    finds(file, "scfa health\n", "scfa health   # changes nothing\n");
    finds(file, "scfa health\n", "scfa health # changes nothing\n");
    finds(file, "   git switch -c my-topic\n", "   # your topic\n   git switch -c my-topic\n");
    finds("README.md", "brew install cmake ninja", "# the build\nbrew install cmake ninja");
    ExpectFound(
      LinesThatDoNotRunWhenPasted,
      Planted(Guides(), "README.md", "sudo apt-get install -y git\n", "sudo apt-get install -y git\ngit status\n"),
      "README.md",
      "a line behind `sudo`"
    );
  }

  TEST(
    GuideRules,
    EachRuleHasItsGuard
  )
  {
    ExpectKept([](const Texts&) {
      return RulesWithoutAGuard(Guides());
    });
  }

  TEST(
    GuideRules,
    EachRuleHasItsGuard_FindsOneWithout
  )
  {
    const std::string file = "docs/rules/a-rule-is-short-structured-and-linked.md";
    const std::string guard = "tests/launch/GuideRules.cpp";
    const auto finds = [&](const std::string& from, const std::string& to, const std::string& part) {
      ExpectFound(RulesWithoutAGuard, Planted(Guides(), file, from, to), file, part);
    };
    finds("GuideRules.EachRuleFileIs", "GuideRules.NoRuleFileIs", "is not there");
    finds("(../../tests/launch/GuideRules.cpp)", "(../../tests/launch/Gone.cpp)", "is not there");
    finds("## Guard\n\n", "## Guard\n\nThe reviewer.\n\n## Exception\n\n", "links no guard");
    Texts silent = Guides();
    silent[guard] = std::regex_replace(silent[guard], std::regex(file), "a rule");
    ExpectFound(RulesWithoutAGuard, silent, file, "names it");
  }

  // ---- The form ----

  Breaches RulesOutOfForm(
    const Texts& texts
  )
  {
    static const std::regex second("## (.+)");
    static const std::regex any("#+ (.+)");
    static const std::regex version(
      R"(\b[vV]?\d+\.\d+(\.\d+)*\b|\b(clang|clang-cl|CMake|Ninja|NDK|Xcode|Python|SDK|LLVM) \d+)"
    );
    static const std::regex path(R"([\w.-]+(/[\w.-]+)+|[\w-]+\.(cmake|cpp|h|md|json|js|py|sh|txt|toml|yml)\b)");
    static const std::regex linked(R"(\[[^\]]+\]\([^)]+\))");
    Breaches breaches;
    for (const auto& [name, text] : RuleFiles(texts)) {
      const std::string file = kRules + name + ".md";
      const auto say = [&](const int line, const std::string& what, const std::string& why, const std::string& todo) {
        breaches.push_back({file, line, what, why, todo + ". " + kForm});
      };
      if (text.size() > kBytes) {
        say(
          1,
          "it has " + std::to_string(text.size()) + " bytes, more than " + std::to_string(kBytes),
          "nobody reads to the condition that counts",
          "Compress it, or make two rules of it"
        );
      }
      if (!std::regex_search(text, std::regex(R"(^# [^\n]+\n\n> [^\n]+\n)"))) {
        say(
          3,
          "the rule itself is no quote below the title",
          "it is what everybody looks for first",
          "Write it there, behind \"> \""
        );
      }
      std::vector<std::string> parts;
      for (const Heading& heading : Headings(text, second)) {
        parts.push_back(heading.text);
      }
      if (parts != kParts) {
        say(
          1,
          "its parts are not Why, How, Example, Guard, Exception",
          "a reader finds a part by its place",
          "Write each, in this order"
        );
      }
      const std::string prose = WithoutCode(text);
      for (const Link& link : Links(text)) {
        if (link.target.contains("://")) {
          continue;
        }
        const std::string to = Leads(file, link.target);
        const std::size_t mark = link.target.find('#');
        if (!IsThere(texts, to)) {
          say(
            link.line,
            "a link to nothing: " + link.target,
            "the reader is left without the rest",
            "Link what took its place"
          );
        } else if (mark != std::string::npos && texts.contains(to)) {
          const std::vector<Heading> all = Headings(texts.at(to), any);
          const std::string anchor = link.target.substr(mark + 1);
          if (
            std::ranges::none_of(
              all,
              [&](const Heading& one) {
            return Anchor(one.text) == anchor;
          }
            ) &&
            !texts.at(to).contains("<a id=\"" + anchor + "\">")
          ) {
            say(
              link.line,
              "a link to a heading that is not there: " + link.target,
              "the reader lands at the top of a long page",
              "Link the heading that took its place"
            );
          }
        }
      }
      std::istringstream lines(prose);
      int number = 0;
      for (std::string line; std::getline(lines, line);) {
        ++number;
        if (line.starts_with("# ")) { // the title is the name of the file
          continue;
        }
        const std::string bare = std::regex_replace(line, linked, " ");
        for (std::sregex_iterator at(bare.begin(), bare.end(), path), end; at != end; ++at) {
          const std::string found = at->str().substr(0, at->str().find_last_not_of('.') + 1); // it can end a sentence
          if (found != "scfa" && IsThere(texts, found)) { // the command is typed, not opened
            say(number, "a path without a link: " + found, "the reader has to look for it", "Link it");
          }
        }
        std::smatch match;
        if (std::regex_search(bare, match, version)) {
          say(number, "a version: " + match.str(), "it is wrong after the next one", "Link the file that has it");
        }
      }
    }
    return breaches;
  }

  TEST(
    GuideRules,
    EachRuleFileIsShortStructuredAndLinked
  )
  {
    ExpectKept([](const Texts&) {
      return RulesOutOfForm(Guides());
    });
  }

  TEST(
    GuideRules,
    EachRuleFileIsShortStructuredAndLinked_FindsEachMistake
  )
  {
    const std::string file = "docs/rules/a-warning-stops-the-build.md";
    const auto finds = [&](const std::string& from, const std::string& to, const std::string& part) {
      ExpectFound(RulesOutOfForm, Planted(Guides(), file, from, to), file, part);
    };
    std::string words;
    while (words.size() < kBytes) {
      words += "one more word ";
    }
    finds("", words, "bytes, more than");
    finds("> A warning", "A warning", "no quote");
    finds("## Why", "## Because", "its parts are not");
    finds("## Exception", "### Exception", "its parts are not");
    finds("(a-change-to-a-check-needs-a-maintainer.md)", "(gone.md)", "a link to nothing");
    finds(
      "(a-change-to-a-check-needs-a-maintainer.md)", "(../development/BUILDING.md#gone)", "a heading that is not there"
    );
    finds("Correct the code.", "Correct the code, as in tests/launch.", "a path without a link: tests/launch");
    finds(
      "Correct the code.", "Correct the code, as in CMakePresets.json.", "a path without a link: CMakePresets.json"
    );
    finds("Correct the code.", "Correct the code for 22.1.7.", "a version: 22.1.7");
    finds("Correct the code.", "Correct the code for clang 18.", "a version: clang 18");
  }

  // ---- The tests of the rules themselves ----

  /** Tests that expect a rule to be kept, and neither they nor their _Finds.. plant a fault. */
  Breaches RulesNeverSeenFailing(
    const Texts& texts
  )
  {
    static const std::regex test(R"(\n *TEST\(\s*(\w+),\s*(\w+)\s*\))");
    static const std::regex kept(R"(\bExpectKept\(|EXPECT_TRUE\(breaches\.empty\(\)\))");
    static const std::regex plants(R"(\bExpect(Found\w*|EveryWordCounts|EveryOrderCounts|EachIsFound)\()");
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.starts_with("tests/launch/") || !file.ends_with(".cpp")) {
        continue;
      }
      struct One
      {
        std::string name;
        std::string body;
        int line;
      };
      std::vector<One> all;
      for (std::sregex_iterator at(text.begin(), text.end(), test), end; at != end;) {
        const std::size_t begin = static_cast<std::size_t>(at->position() + at->length());
        One one{(*at)[2], "", LineAt(text, begin)};
        ++at;
        one.body = text.substr(begin, at == end ? std::string::npos : static_cast<std::size_t>(at->position()) - begin);
        all.push_back(std::move(one));
      }
      for (const One& one : all) {
        if (!std::regex_search(one.body, kept)) {
          continue;
        }
        const bool seen = std::ranges::any_of(all, [&](const One& other) {
          return (other.name == one.name || other.name.starts_with(one.name + "_")) &&
            std::regex_search(other.body, plants);
        });
        if (!seen) {
          breaches.push_back(
            {file,
             one.line,
             one.name + " plants no fault",
             "a rule that reads the wrong file, or none, passes too",
             "Add " + one.name + "_Finds.. with ExpectFound: docs/rules/a-test-is-seen-failing-before-it-counts.md"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    GuideRules,
    EachRuleIsSeenFailing
  )
  {
    ExpectKept([](const Texts&) {
      return RulesNeverSeenFailing(Guides());
    });
  }

  TEST(
    GuideRules,
    EachRuleIsSeenFailing_FindsOneThatPlantsNothing
  )
  {
    const std::string file = "tests/launch/LinuxRules.cpp";
    ExpectFound(
      RulesNeverSeenFailing,
      Planted(Guides(), file, "", "\n  TEST(\n    LinuxRules,\n    IsNew\n  )\n  {\n    ExpectKept(New);\n  }\n"),
      file,
      "IsNew plants no fault"
    );
  }
} // namespace
