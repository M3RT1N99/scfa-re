// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
/**
 * What keeps GitHub's cache for the entries that are read: it has 10 GB for the whole repository, and what was not read
 * for longest goes first, also when it is what each build needs.
 *
 * GUARDED(performance): one action saves, for the default branch alone, and one content has one name.
 *   Why: an entry of another branch is read by that branch only, and takes the place of one that all read. So does a
 *   second entry of one content.
 * GUARDED(parity): no built program is stored.
 *   Why: the replay check played with a stored `headless`, whose name left out a file that its sources are made from. A
 *   change of that file was checked with the program of before it.
 *   To change it: docs/development/COMMANDS.md, "GitHub's cache".
 */

#include "Rules.h"

#include <algorithm>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{
  using rules::Breaches;
  using rules::Checkout;
  using rules::ExpectFound;
  using rules::ExpectKept;
  using rules::Planted;
  using rules::Texts;

  constexpr const char* kSave = ".github/actions/save-cache/action.yml";
  constexpr const char* kAndroid = ".github/workflows/android-client.yml";
  constexpr const char* kFills = ".github/workflows/cache-downloads.yml";
  constexpr const char* kWhy = "the cache of 10 GB fills with what nobody reads, and what each build reads goes first";

  /** A step that reads or saves an entry: what it uses, its key and its paths, one behind the other. */
  struct Entry
  {
    std::string file;
    int line = 0;
    std::string uses;
    std::string key;
    std::string paths;
  };

  std::vector<Entry> Entries(
    const Texts& checkout
  )
  {
    static const std::regex value(R"re(^ +(?:- )?(uses|key|path): *["']?([^"'#]*[^"'# ])?)re");
    static const std::regex item(R"(^ +- [a-z-]+:)");
    std::vector<Entry> all;
    for (const auto& [file, text] : checkout) {
      if (!file.starts_with(".github/") || !file.ends_with(".yml") || file == kSave) {
        continue;
      }
      std::istringstream lines(text);
      Entry step{file};
      std::string::size_type paths_at = std::string::npos; // the column of `path: |`, while its lines go on
      int number = 0;
      const auto end = [&] {
        if (step.uses.contains("actions/cache") || step.uses.contains("actions/save-cache")) {
          all.push_back(step);
        }
        step = {file};
      };
      for (std::string line; std::getline(lines, line);) {
        ++number;
        const std::string::size_type column = line.find_first_not_of(' ');
        if (paths_at != std::string::npos && column != std::string::npos && column > paths_at) {
          step.paths += line.substr(column) + "\n";
          continue;
        }
        paths_at = std::string::npos;
        if (std::regex_search(line, item)) {
          end();
        }
        std::smatch found;
        if (!std::regex_search(line, found, value)) {
          continue;
        }
        if (found[1] == "uses") {
          step.uses = found[2];
          step.line = number;
        } else if (found[1] == "key") {
          // The expressions of a key hold quotes themselves.
          step.key = line.substr(line.find("key:") + 4);
          step.key.erase(0, step.key.find_first_not_of(" \""));
        } else if (found[2] == "|" || found[2] == ">" || found[2] == ">-") {
          paths_at = column;
        } else {
          step.paths = found[2].str() + "\n";
        }
      }
      end();
    }
    return all;
  }

  /**
   * A key with the last name of each value in place of where the value comes from, which differs between workflows.
   */
  std::string Formula(
    const std::string& key
  )
  {
    static const std::regex value(R"(\$\{\{ *(?:[A-Za-z0-9_-]+\.)+([A-Za-z0-9_-]+) *\}\})");
    static const std::regex llvm(R"(<LLVM_VERSION>)"); // what windows-build/action.yml and the nightly call it
    return std::regex_replace(std::regex_replace(key, value, "<$1>"), llvm, "<windows-llvm>");
  }

  Breaches PlacesThatSaveThemselves(
    const Texts& checkout
  )
  {
    static const std::regex saves(R"(^actions/cache(/save)?@)");
    static const std::regex off(R"(\n +cache: false\b)");
    static const std::regex built(R"re((^|\n)(\./|\$\{\{ *github\.workspace *\}\}/)?build(/|\n|$))re");
    Breaches breaches;
    for (const auto& [file, text] : checkout) {
      if (!file.starts_with(".github/")) {
        continue;
      }
      constexpr const char* kGo = "actions/setup-go@"; // the one of our tools that saves unless told not to
      for (std::size_t at = text.find(kGo); at != std::string::npos; at = text.find(kGo, at + 1)) {
        if (!std::regex_search(text.substr(at, text.find("uses:", at) - at), off)) {
          const int line = 1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<long>(at), '\n'));
          breaches.push_back({file, line, "actions/setup-go saves in the cache itself", kWhy, "Give it cache: false."});
        }
      }
    }
    std::map<std::string, Entry> kinds; // of each kind the first step that names it
    for (const Entry& entry : Entries(checkout)) {
      const auto tell = [&](const std::string& what, const std::string& why, const std::string& instead) {
        breaches.push_back({entry.file, entry.line, what, why, instead});
      };
      if (std::regex_search(entry.uses, saves)) {
        tell(
          "it saves in the cache itself", kWhy, "Take $/.github/actions/save-cache, and actions/cache/restore to read."
        );
      }
      if (std::regex_search(entry.paths, built)) {
        tell(
          "it stores what the build made",
          "a check could run the program of another commit",
          "Build it in the run that tests it."
        );
      }
      const std::string kind = entry.key.substr(0, entry.key.find("${{"));
      const auto [known, fresh] = kinds.try_emplace(kind, entry);
      if (fresh) {
        continue;
      }
      const std::string there = " in " + known->second.file;
      if (entry.paths != known->second.paths) {
        tell(
          "the paths of " + kind + " are not those" + there,
          "GitHub makes them a part of the name, so the one never finds what the other saved",
          "Write the same paths in the same order."
        );
      }
      if (entry.key.contains("hashFiles(") && Formula(entry.key) != Formula(known->second.key)) {
        tell(
          "the key of " + kind + " is " + Formula(entry.key) + ", and" + there + " " + Formula(known->second.key),
          kWhy,
          "One content has one key: write the same formula."
        );
      }
    }
    // The job that deletes what was replaced keeps the entries whose keys it names; by an old formula it keeps no room.
    if (const auto fills = checkout.find(kFills); fills != checkout.end()) {
      static const std::regex kept(R"((?:^|\n) {12}([a-z-]+-) (\1.+))");
      const std::string& text = fills->second;
      int named = 0;
      for (std::sregex_iterator it(text.begin(), text.end(), kept), end; it != end; ++it, ++named) {
        const std::string key = (*it)[2];
        const auto known = kinds.find(key.substr(0, key.find("${{")));
        if (known == kinds.end() || Formula(key) != Formula(known->second.key)) {
          breaches.push_back(
            {kFills, 0, "it keeps " + key + ", which no step saves", kWhy, "Write the key as the step does."}
          );
        }
        // Windows saves this one, and the job runs on Linux: only a file with the same line ends there gives one name.
        static const std::regex files(R"('([^'*]+)')");
        const auto attributes = checkout.find(".gitattributes");
        const std::string ends = attributes == checkout.end() ? "" : attributes->second;
        for (std::sregex_iterator file(key.begin(), key.end(), files); key.starts_with("windows-") && file != end;
             ++file) {
          const std::string path = (*file)[1];
          if (!ends.contains("\n" + path + " text eol=lf")) {
            breaches.push_back(
              {".gitattributes",
               0,
               path + " has other line ends on Windows",
               "the name of " + key.substr(0, key.find("${{")) + " is another one on Linux, so no old entry is deleted",
               "Add the line `" + path + " text eol=lf`."}
            );
          }
        }
      }
      if (named < 4) {
        breaches.push_back({kFills, 0, "this rule no longer sees which entries it keeps", kWhy, "Mend this rule."});
      }
    }
    if (kinds.size() < 5) {
      breaches.push_back({kSave, 0, "this rule no longer sees the entries of the cache", kWhy, "Mend this rule."});
    }
    // Whether each step of the one action asks for the default branch.
    const auto action = checkout.find(kSave);
    const std::string text = action == checkout.end() ? "" : action->second;
    const auto count = [&](const std::string& part) {
      int times = 0;
      for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) {
        ++times;
      }
      return times;
    };
    const int steps = count("\n      uses: ") + count("\n      shell: ");
    if (
      steps == 0 ||
      steps !=
        count("github.ref == format('refs/heads/{0}', github.event.repository.default_branch) &&\n        contains(")
    ) {
      breaches.push_back(
        {kSave, 0, "a step runs on another branch than the default one", kWhy, "Give it that condition."}
      );
    }
    return breaches;
  }

  /** The mode of each workflow: `read` where a job touches the cache, `none` where none does, and `write` only in a job
   * that saves through the one saving action, takes the commit of its run and is started by an event that nobody from
   * outside can cause on the default branch. It reads the one form in which the workflows are written, and refuses
   * another. What the modes allow:
   * https://docs.github.com/en/actions/reference/workflows-and-actions/dependency-caching */
  Breaches CacheModes(
    const Texts& checkout
  )
  {
    struct Job
    {
      std::string id;
      int line = 0;
      std::string mode;
      bool reads = false;
      bool saves = false;
      bool other = false;
    };
    static const std::regex mode_of(R"(^( {4})?cache-mode: *([^#]*[^# ])? *(#.*)?$)");
    static const std::regex head(R"(^  ([A-Za-z0-9_-]+): *(#.*)?$)");
    static const std::regex event(R"(^  ([a-z_]+): *(\[.*\] *)?(#.*)?$)");
    static const std::regex below(R"(^(    | *#))");
    static const std::regex uses(R"(^ +(- )?uses: *["']?([^"' ]+))");
    static const std::regex saves(R"(^ +(- )?uses: *["']?\$/\.github/actions/save-cache)");
    static const std::regex ref(R"(^ +ref:)");
    static const std::set<std::string> ours = {"push", "pull_request", "schedule", "workflow_dispatch"};
    static const std::set<std::string> modes = {"read", "write", "none"};
    const auto restores = [&](const std::string& used) { // itself, or an action of ours that does
      if (!used.starts_with("$/")) {
        return used.starts_with("actions/cache/restore@");
      }
      const auto action = checkout.find(used.substr(2) + "/action.yml");
      return action != checkout.end() && action->second.contains("uses: actions/cache/restore@");
    };
    Breaches breaches;
    for (const auto& [file, text] : checkout) {
      if (!file.starts_with(".github/workflows/") || !(file.ends_with(".yml") || file.ends_with(".yaml"))) {
        continue;
      }
      const auto tell = [&](int line, const std::string& what, const std::string& todo) {
        breaches.push_back({file, line, what, kWhy, todo});
      };
      std::string top;
      int top_line = 0;
      std::string foreign; // an event that is not one of ours
      bool events = false;
      std::vector<Job> jobs;
      std::string part; // the key of the first column that the line belongs to
      int number = 0;
      std::istringstream lines(text);
      for (std::string line; std::getline(lines, line);) {
        ++number;
        if (line.empty() || line.starts_with('#')) {
          continue;
        }
        std::smatch found;
        if (line.front() != ' ') {
          part = line.substr(0, line.find(':'));
        }
        if (std::regex_match(line, found, mode_of)) {
          const std::string mode = found[2].str();
          if (!modes.contains(mode)) {
            tell(number, "it has the cache mode \"" + mode + "\"", "Write read, write or none, without quotes.");
          }
          if (found[1].matched && !jobs.empty()) {
            jobs.back().mode = mode;
          } else {
            top = mode;
            top_line = number;
          }
        } else if (part == "on" && line.front() == ' ' && !std::regex_search(line, below)) {
          events = true;
          const bool plain = std::regex_match(line, found, event);
          if (!plain || !ours.contains(found[1].str())) {
            foreign = plain ? found[1].str() : "an event that this rule cannot read";
          }
        } else if (part == "jobs" && std::regex_match(line, found, head)) {
          jobs.push_back({found[1].str(), number});
        } else if (part == "jobs" && !jobs.empty()) {
          Job& job = jobs.back();
          job.reads = job.reads || (std::regex_search(line, found, uses) && restores(found[2].str()));
          job.saves = job.saves || std::regex_search(line, saves);
          job.other = job.other || std::regex_search(line, ref);
        }
      }
      if (!events) {
        foreign = "an event that this rule cannot read";
      }
      if (jobs.empty()) {
        tell(0, "its jobs stand in a form that this rule cannot read", "Write jobs: and each job as the others do.");
      }
      const bool touches = std::ranges::any_of(jobs, [](const Job& job) {
        return job.reads || job.saves;
      });
      if (top.empty()) {
        tell(0, "it states no cache mode", "Write cache-mode: read, or none where no job touches the cache.");
      } else if (top == "write") {
        tell(top_line, "it lets every job write the cache", "Write cache-mode: read at the top.");
      } else if (top != (touches ? "read" : "none")) {
        tell(top_line, "its cache mode does not fit its jobs", "Match cache-mode to what its jobs do.");
      }
      for (const Job& job : jobs) {
        const std::string& mode = job.mode.empty() ? top : job.mode;
        const std::string name = "job " + job.id;
        if (job.saves && mode != "write") {
          tell(job.line, name + " saves in the cache without the right to", "Give it cache-mode: write.");
        }
        if (job.reads && mode == "none") {
          tell(job.line, name + " reads the cache without the right to", "Give it cache-mode: read.");
        }
        if (mode != "write") {
          continue;
        }
        if (!job.saves) {
          tell(job.line, name + " may write the cache and does not save", "Take cache-mode: write away from it.");
        }
        if (job.other) {
          tell(job.line, name + " may write the cache and names a commit", "Let it take the commit of its run.");
        }
        if (!foreign.empty()) {
          tell(
            job.line, name + " may write the cache in a run by " + foreign, "Save in a run by a push or a schedule."
          );
        }
      }
    }
    return breaches;
  }

  /** The lists behind `paths:` of a workflow, one for each event that has its own, and whether a form stands there that
   * this rule cannot read. */
  std::pair<std::vector<std::vector<std::string>>, bool> Filters(
    const std::string& text
  )
  {
    static const std::regex entry(R"re(^      - +["']?([^"'#\s]+))re");
    static const std::regex quoted(R"re('([^']+)'|"([^"]+)")re");
    static const std::regex key(R"re(^\s*(?:[\s{,][^#\n]*)?paths(-ignore)?:)re");
    static const std::regex form(R"re(^    paths:(?: &paths| \*paths| \[.*\])?(?: +#.*)?$)re");
    std::vector<std::vector<std::string>> filters;
    std::istringstream lines(text);
    bool inside = false;
    bool badForm = false;
    for (std::string line; std::getline(lines, line) && !line.starts_with("jobs:");) {
      badForm = badForm || (std::regex_search(line, key) && !std::regex_match(line, form));
      std::smatch found;
      if (line.starts_with("    paths: *")) { // the list of the event above
        inside = false;
      } else if (line.starts_with("    paths:")) {
        filters.emplace_back();
        inside = !line.contains('[');
        const std::string one = line.contains('[') ? line.substr(0, line.find(']') + 1) : line;
        for (std::sregex_iterator it(one.begin(), one.end(), quoted), end; it != end; ++it) {
          filters.back().push_back((*it)[1].matched ? (*it)[1] : (*it)[2]);
        }
      } else if (inside && std::regex_search(line, found, entry)) {
        filters.back().push_back(found[1]);
      } else if (inside && line.find_first_not_of(' ') < 6 && !line.contains(" #")) {
        inside = false;
      }
    }
    return {filters, badForm};
  }

  /**
   * As GitHub does it: `**` takes folders too and `*` does not, and the last pattern that fits decides, where one with
   * `!` takes out.
   */
  bool Covers(
    const std::vector<std::string>& filter,
    const std::string& path
  )
  {
    bool covered = false;
    for (const std::string& pattern : filter) {
      const bool out = pattern.starts_with('!');
      std::string text;
      for (std::size_t at = out ? 1 : 0; at < pattern.size(); ++at) {
        const std::string rest = pattern.substr(at);
        if (rest.starts_with("**/")) {
          text += "(.*/)?";
          at += 2;
        } else if (rest.starts_with("**")) {
          text += ".*";
          ++at;
        } else if (rest[0] == '*') {
          text += "[^/]*";
        } else if (std::string(".+()?").contains(rest[0])) {
          text += std::string("\\") + rest[0];
        } else {
          text += rest[0];
        }
      }
      if (std::regex_match(path, std::regex(text))) {
        covered = !out;
      }
    }
    return covered;
  }

  /**
   * A build that reads a file which its filter leaves out goes unchecked when that file changes.
   *
   * CMake files include one another, so a list of single ones forgets the next. Each workflow that configures names
   * the whole of cmake/, one that uses our actions the whole of theirs, and nothing is taken out of these folders.
   */
  Breaches ReadAndNotNamed(
    const Texts& checkout
  )
  {
    constexpr const char* kUnseen = "a change of that file is checked by nobody";
    // What the build reads from docs: outside src, so whoever lists the folders of the sources forgets it.
    static const std::regex read(R"(\}/(docs/[^"\s)]+))");
    std::set<std::string> docs;
    for (const auto& [file, text] : checkout) {
      if (
        file == "CMakeLists.txt" ||
        (file.starts_with("cmake/") && !file.contains("/launch/") && file.ends_with(".cmake"))
      ) {
        for (std::sregex_iterator it(text.begin(), text.end(), read), end; it != end; ++it) {
          docs.insert((*it)[1]);
        }
      }
    }
    Breaches breaches;
    if (!docs.contains("docs/reference/SWITCHES.md")) {
      breaches.push_back({"cmake/ScfaBuildInfo.cmake", 0, "this rule no longer sees SWITCHES.md", kUnseen, "Mend it."});
    }
    for (const auto& [file, text] : checkout) {
      if (!file.starts_with(".github/workflows/")) {
        continue;
      }
      const auto [filters, badForm] = Filters(text);
      const auto miss = [&](const std::string& what, const std::string& cure) {
        breaches.push_back({file, 0, what, kUnseen, cure});
      };
      if (badForm) {
        miss("it filters in a form that this rule cannot read", "List what starts it under `paths:`, one in a line.");
      }
      static const std::regex configures(
        R"(\bcmake +--preset |ScfaCheckPresets\.cmake|\bscfa(\.cmd)? ((build|test)\b|check (?!script-lint|check-files|--)))"
      );
      const bool builds = std::regex_search(text, configures);
      std::set<std::string> folders;
      // x87-reference.yml names each file that its three programs are made of, and scfa_x87_workflow_tests, which it
      // runs first, compares that list with the build's own (cmake/ScfaX87.cmake).
      if (builds && file != ".github/workflows/x87-reference.yml") {
        folders.insert("cmake/");
      }
      if (std::regex_search(text, std::regex(R"re(uses: *["']?\$/.github/actions/)re"))) {
        folders.insert(".github/actions/");
      }
      for (const std::vector<std::string>& filter : filters) {
        if (!folders.empty() && std::ranges::any_of(filter, [](const std::string& entry) {
          return entry.starts_with('!');
        })) {
          miss("it takes files out again", "Remove every `!` entry: name what starts it, and nothing taken out.");
        }
        for (const std::string& folder : folders) {
          if (!std::ranges::contains(filter, folder + "**")) {
            miss("its filter leaves out a part of " + folder, "Add `" + folder + "**` under `paths:`, without `!`.");
          }
        }
      }
      if (!builds || file.ends_with("/build-settings.yml")) { // that one: below
        continue;
      }
      // Two libraries with their tests: it names their patches and what brings them, and nothing of the others.
      const bool of_libraries = file == ".github/workflows/net-compat.yml";
      std::set<std::string> wanted{"CMakeLists.txt", "CMakePresets.json"};
      if (!of_libraries) {
        wanted.insert(docs.begin(), docs.end()); // cmake/ScfaBuildInfo.cmake, a step of nearly every program
        wanted.insert({".gitmodules", "dependencies/zlib", "dependencies/patches/x.patch"});
      }
      if (text.contains("runs-on: windows")) {
        wanted.insert("tests/CMakeLists.txt"); // cmake/ScfaPosix.cmake has the tests of the other systems
      }
      if (file.ends_with("/macos-vulkan.yml") || file.ends_with("/windows-commands.yml")) {
        wanted.erase("docs/reference/SWITCHES.md"); // their few programs do without the step
      }
      if (!text.contains("-DSCFA_LINUX_CLIENT=ON") && !file.ends_with("/android-client.yml")) {
        wanted.erase("docs/images/logo.png"); // the icon of these two clients
      }
      for (const std::vector<std::string>& filter : filters) {
        for (const std::string& path : wanted) {
          if (!Covers(filter, path)) {
            breaches.push_back({file, 0, "its filter leaves out " + path, kUnseen, "Add it under `paths:`."});
          }
        }
      }
    }
    // It configures every preset by a script of its own and builds nothing.
    if (const auto settings = checkout.find(".github/workflows/build-settings.yml"); settings != checkout.end()) {
      for (const std::vector<std::string>& filter : Filters(settings->second).first) {
        for (const auto& [file, text] : checkout) {
          if (file.ends_with("CMakeLists.txt") && !Covers(filter, file)) {
            breaches.push_back(
              {settings->first, 0, "its filter leaves out " + file, kUnseen, "Add it under `paths:`."}
            );
          }
        }
      }
    }
    return breaches;
  }
} // namespace

TEST(
  ActionsCacheRules,
  OneActionSavesAndOneKeyIsForOneContent
)
{
  ExpectKept(PlacesThatSaveThemselves);
}

TEST(
  ActionsCacheRules,
  OneActionSavesAndOneKeyIsForOneContent_FindsEachWay
)
{
  const auto expect = [](const char* file, const std::string& from, const std::string& to, const std::string& part) {
    SCOPED_TRACE(to);
    ExpectFound(PlacesThatSaveThemselves, Planted(Checkout(), file, from, to), file, part);
  };
  expect(kAndroid, "$/.github/actions/save-cache", "actions/cache/save@x", "it saves in the cache itself");
  expect(kAndroid, "$/.github/actions/save-cache", "actions/cache@x", "it saves in the cache itself");
  expect(
    kAndroid, "          path: dependencies/.downloads\n", "          path: build/a\n", "it stores what the build made"
  );
  expect(kSave, "default_branch)", "other_branch)", "another branch than the default one");
  expect(
    ".github/workflows/game-hosting.yml", "          cache: false", "          x: false", "setup-go saves in the cache"
  );
  expect(
    ".github/workflows/replay-check.yml",
    "key: deps-${{ hashFiles('cmake/settings/tools.cmake') }}",
    "key: deps-${{ hashFiles('cmake/settings/tools.cmake', 'x') }}",
    "the key of deps- is "
  );
  expect(
    ".gitattributes",
    "cmake/settings/tools.cmake text eol=lf",
    "cmake/settings/tools.cmake text",
    "has other line ends on Windows"
  );
  expect(kFills, "gradle-caches-${{ hashFiles(", "gradle-caches-${{ hashFiles('x', ", "it keeps gradle-caches-");
  expect(
    kFills, "path: dependencies/.downloads\n", "path: \"build/linux-x64/headless\"\n", "it stores what the build made"
  );
  expect(
    kFills, "path: dependencies/.downloads\n", "path: ${{ github.workspace }}/build\n", "it stores what the build"
  );
  expect(
    kFills, "            llvm-installer\n", "            llvm\n", "the paths of windows-downloads- are not those in"
  );
  expect(
    kFills, "outputs.windows-llvm }}-${{ hash", "outputs.windows-cmake }}-${{ hash", "the key of windows-downloads- is "
  );
}

TEST(
  ActionsCacheRules,
  CacheModeOfEachWorkflow
)
{
  ExpectKept(CacheModes);
}

TEST(
  ActionsCacheRules,
  CacheModeOfEachWorkflow_FindsEach
)
{
  const auto expect = [](const char* file, const std::string& from, const std::string& to, const std::string& part) {
    SCOPED_TRACE(to);
    ExpectFound(CacheModes, Planted(Checkout(), file, from, to), file, part);
  };
  constexpr const char* kFills = ".github/workflows/cache-downloads.yml";
  constexpr const char* kPlain = ".github/workflows/commit-lint.yml";
  constexpr const char* kReads = ".github/workflows/check-files.yml";
  expect(kAndroid, "cache-mode: read\n", "", "it states no cache mode");
  expect(kFills, "cache-mode: read\n", "cache-mode: write\n", "it lets every job write the cache");
  expect(kFills, "cache-mode: read\n", "cache-mode: read all\n", "it has the cache mode \"read all\"");
  expect(kFills, "    cache-mode: write\n", "    cache-mode: 'write'\n", "it has the cache mode \"'write'\"");
  expect(kFills, "    cache-mode: write\n", "    cache-mode: write-only\n", "it has the cache mode \"write-only\"");
  expect(kPlain, "cache-mode: none\n", "cache-mode: read\n", "its cache mode does not fit its jobs");
  expect(kReads, "cache-mode: read\n", "cache-mode: none\n", "reads the cache without the right to");
  expect(kFills, "    cache-mode: write\n", "", "saves in the cache without the right to");
  expect(kReads, "    runs-on: ", "    cache-mode: write\n    runs-on: ", "may write the cache and does not save");
  expect(
    kFills,
    "          persist-credentials: false\n",
    "          persist-credentials: false\n          ref: refs/heads/other\n",
    "may write the cache and names a commit"
  );
  expect(
    kFills, "  workflow_dispatch:\n", "  workflow_dispatch:\n  issues:\n", "may write the cache in a run by issues"
  );
  expect(kFills, "\non:\n", "\n\"on\":\n", "in a run by an event that this rule cannot read");
  expect(kFills, "  workflow_dispatch:\n", "  'issues':\n", "in a run by an event that this rule cannot read");
  expect(kFills, "\njobs:\n", "\n\"jobs\":\n", "its jobs stand in a form that this rule cannot read");
}

TEST(
  ActionsCacheRules,
  WhatABuildReadsIsInItsFilter
)
{
  ExpectKept(ReadAndNotNamed);
}

TEST(
  ActionsCacheRules,
  WhatABuildReadsIsInItsFilter_FindsEach
)
{
  constexpr const char* kNarrow = ".github/workflows/net-compat.yml";
  const auto expect = [](const char* file, const std::string& from, const std::string& to, const std::string& part) {
    SCOPED_TRACE(file + (" without " + from));
    ExpectFound(ReadAndNotNamed, Planted(Checkout(), file, from, to), file, part);
  };
  // A folder that is named in part, for one event only, or taken out again, and a form that nobody reads.
  for (const char* folder : {"cmake/", ".github/actions/"}) {
    const std::string all = std::string("      - \"") + folder + "**\"\n";
    const std::string part = std::string("leaves out a part of ") + folder;
    expect(kNarrow, all, "", part);
    expect(kNarrow, all, std::string("      - \"") + folder + "a.cmake\"\n", part);
    expect(kNarrow, all, all + "      - \"!" + folder + "a.cmake\"\n", "takes files out again");
    expect(kNarrow, "    paths: *paths\n", "    paths:\n      - \"src/**\"\n", part);
  }
  expect(kNarrow, "    paths: *paths\n", "    paths-ignore: [docs]\n", "a form that this rule cannot read");
  expect(kNarrow, "    paths: *paths\n", "    paths: *refs\n", "a form that this rule cannot read");
  expect(kNarrow, "    paths: *paths\n", "      paths: *paths\n", "a form that this rule cannot read");
  expect(kNarrow, "    paths: *paths\n", "    paths: ['src/**'] # 'cmake/**'\n", "leaves out a part of cmake/");
  expect(
    kNarrow, "      - \"cmake/**\"\n", "      - \"cmake/**\"\n      - \"!*/ScfaTools.cmake\"\n", "takes files out again"
  );
  ExpectFound(
    ReadAndNotNamed,
    Planted(
      Planted(Checkout(), kNarrow, "      - \".github/actions/**\"\n", ""),
      kNarrow,
      "uses: $/.github/actions/",
      "uses: \"$/.github/actions/"
    ),
    kNarrow,
    "leaves out a part of .github/actions/"
  );
  expect(
    kAndroid,
    "      - \"docs/reference/SWITCHES.md\"",
    "      - \"docs/x.md\"",
    "its filter leaves out docs/reference/SWITCHES.md"
  );
  // A star takes no folders below it, and one of these files is none of the other.
  expect(
    kAndroid,
    "      - \"docs/reference/SWITCHES.md\"",
    "      - \"docs/*/other.md\"",
    "its filter leaves out docs/reference/SWITCHES.md"
  );
  expect(kAndroid, "      - \"dependencies/**\"\n", "      - \"dependencies/*\"\n", "leaves out dependencies/patches");
  expect(
    kAndroid, "      - \"dependencies/**\"\n", "      - \"dependencies/patches/**\"\n", "leaves out dependencies/zlib"
  );
  // The last pattern that fits decides, and a list may stand in one line.
  constexpr const char* kMemory = ".github/workflows/asan.yml";
  expect(kMemory, "      - 'docs/reference/SWITCHES.md'\n", "", "its filter leaves out docs/reference/SWITCHES.md");
  expect(
    ".github/workflows/windows-commands.yml",
    "      - \"tests/CMakeLists.txt\"\n",
    "",
    "leaves out tests/CMakeLists.txt"
  );
  expect(
    ".github/workflows/build-settings.yml",
    "\"**/CMakeLists.txt\"",
    "\"*/CMakeLists.txt\"",
    "leaves out tests/setup/CMakeLists.txt"
  );
  expect(".github/workflows/net-compat.yml", "      - \"CMakePresets.json\"\n", "", "leaves out CMakePresets.json");
}
