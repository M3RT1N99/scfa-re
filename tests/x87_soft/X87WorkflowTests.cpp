// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Engine addition (#262): .github/workflows/x87-reference.yml compares every result with Intel's, and must start on
// each change that can alter one, and on no other. These hold its path filter equal to what the x87 targets are
// built from (the sources cmake/ScfaX87.cmake lists, what the compiler read for them, and the toolchain files CMake
// read), its jobs to all parts of all sets, the stored digests to the sets there are, and the compared object to the
// one the simulation links. The object's compile options: cmake/ScfaCheckX87Commands.cmake.
//
// The workflow runs them too, with SCFA_X87_CHECKED_BUILD naming the build whose checks it compares with Intel. The
// test of the whole path filter runs only there, and needs `ninja -t deps > x87-deps.txt` in that
// build and of the one these tests are from. The others run with every build's tests.

#include "X87Cases.h"
#include "X87Parts.h"

#include <gtest/gtest-spi.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
  const fs::path kSource = SCFA_SOURCE_DIR;
  constexpr std::string_view kWorkflow = ".github/workflows/x87-reference.yml";
  /// The workflow that builds and runs all tests, these too.
  constexpr std::string_view kAllTestsWorkflow = ".github/workflows/linux-client.yml";

  std::string Read(
    const fs::path& path
  )
  {
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file) << "cannot read " << path;
    return {std::istreambuf_iterator<char>(file), {}};
  }

  std::vector<std::string> Lines(
    const std::string& text
  )
  {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) {
      lines.push_back(line);
    }
    return lines;
  }

  std::string Relative(
    const fs::path& path
  )
  {
    return path.lexically_normal().lexically_relative(kSource).generic_string();
  }

  /// The build whose checks are compared with Intel's results, or this one.
  fs::path CheckedBuild()
  {
    const char* const other = std::getenv("SCFA_X87_CHECKED_BUILD");
    return other != nullptr ? fs::absolute(other).lexically_normal() : fs::path(SCFA_BUILD_DIR);
  }

  /// The files of cmake/toolchains a build was configured with. Ninja's rule for build.ninja names all that CMake read.
  std::set<std::string> ToolchainFiles(
    const fs::path& build
  )
  {
    std::set<std::string> files;
    for (const std::string& line : Lines(Read(build / "build.ninja"))) {
      const std::size_t rule = line.find(": RERUN_CMAKE ");
      if (rule == std::string::npos) {
        continue;
      }
      std::istringstream names(line.substr(rule));
      for (std::string name; names >> name;) {
        const std::string path = Relative(build / name);
        if (path.starts_with("cmake/toolchains/")) {
          files.insert(path);
        }
      }
    }
    EXPECT_FALSE(files.empty()) << build << " names no toolchain file: this function does not know its form";
    return files;
  }

  /// The project's files the checks are built from: those cmake/ScfaX87.cmake names, all the compiler read for them,
  /// and the toolchain files.
  std::set<std::string> BuildInputs()
  {
    std::set<std::string> read;
    // These tests are built for the machine they run on, in a build of their own.
    for (const fs::path& build : {CheckedBuild(), fs::path(SCFA_BUILD_DIR)}) {
      const std::string generated = Relative(build) + "/";
      bool ofTheChecks = false;
      // `ninja -t deps`: a line for each object, and below it the files the compiler read, each behind four spaces.
      for (const std::string& line : Lines(Read(build / "x87-deps.txt"))) {
        if (!line.starts_with("    ")) {
          ofTheChecks = line.starts_with("CMakeFiles/scfa_x87_") && line.ends_with("(VALID)");
        } else if (ofTheChecks) {
          const std::string path = Relative(build / line.substr(4));
          // Not the compiler's headers, what the build generated, or the test framework.
          if (
            !path.starts_with("../") && !path.starts_with(generated) && !path.starts_with("dependencies/googletest/")
          ) {
            read.insert(path);
          }
        }
      }
    }
    std::set<std::string> inputs = read;
    for (const fs::path& build : {CheckedBuild(), fs::path(SCFA_BUILD_DIR)}) {
      inputs.merge(ToolchainFiles(build));
    }
    for (const std::string& line : Lines(Read(fs::path(SCFA_BUILD_DIR) / "x87-inputs.txt"))) {
      const std::string path = Relative(line);
      inputs.insert(path);
      if (path.ends_with(".cpp")) {
        EXPECT_TRUE(read.contains(path)) << "neither build has an object of " << path;
      }
    }
    return inputs;
  }

  // ---- the workflow's text ---------------------------------------------------------------------

  /// A YAML node: a scalar, or a mapping's fields, or a sequence's items.
  struct Node
  {
    std::string value;
    std::vector<std::pair<std::string, Node>> fields{};
    std::vector<Node> items{};

    /// The field of that name, or an empty node.
    [[nodiscard]] const Node& operator[](
      const std::string_view name
    ) const
    {
      static const Node kNone;
      const auto found = std::ranges::find(fields, name, &std::pair<std::string, Node>::first);
      return found == fields.end() ? kNone : found->second;
    }

    [[nodiscard]] std::set<std::string> Keys() const
    {
      std::set<std::string> keys;
      for (const auto& [name, node] : fields) {
        keys.insert(name);
      }
      return keys;
    }

    /// The items' scalars.
    [[nodiscard]] std::vector<std::string> Values() const
    {
      std::vector<std::string> values;
      for (const Node& item : items) {
        values.push_back(item.value);
      }
      return values;
    }
  };

  /**
   * @brief The part of YAML the workflow is written in: block mappings and sequences, plain and `"quoted"` scalars, `|`
   * and `>`, and a sequence written once and named again (`&paths`, `*paths`).
   *
   * What it does not know stays a scalar or an odd key, as `{part: [1/6]}` and `"if"` do. The tests compare whole
   * nodes and complete key sets, so such a text fails them instead of hiding something GitHub reads.
   */
  class YamlReader
  {
  public:
    explicit YamlReader(
      const std::string& text
    )
      : mLines(Lines(text))
    {}

    [[nodiscard]] Node Read()
    {
      Node root = Block(0);
      EXPECT_EQ(mNext, mLines.size()) << kWorkflow << ":" << mNext + 1 << ": this reader does not know that form";
      return root;
    }

  private:
    [[nodiscard]] static std::size_t Indent(
      const std::string& line
    )
    {
      return line.find_first_not_of(' ');
    }

    /// Moves past empty lines and comments. @return The next line's indentation, npos at the end.
    std::size_t Skip()
    {
      while (mNext < mLines.size()) {
        const std::size_t indent = Indent(mLines[mNext]);
        if (indent != std::string::npos && mLines[mNext][indent] != '#') {
          return indent;
        }
        ++mNext;
      }
      return std::string::npos;
    }

    /// Where the key of `key: value` or `key:` ends; npos for another line.
    [[nodiscard]] static std::size_t KeyEnd(
      const std::string_view text
    )
    {
      const std::size_t colon = text.find(": ");
      return colon != std::string_view::npos ? colon : text.ends_with(':') ? text.size() - 1 : colon;
    }

    /// The mapping or sequence whose lines start at `indent`.
    Node Block(
      const std::size_t indent
    )
    {
      Node node;
      while (Skip() == indent) {
        std::string& line = mLines[mNext];
        if (line.compare(indent, 2, "- ") == 0) {
          if (KeyEnd(std::string_view(line).substr(indent + 2)) == std::string::npos) {
            node.items.push_back({.value = Scalar(line.substr(indent + 2))});
            ++mNext;
          } else {
            line[indent] = ' '; // the item is a mapping that starts on this line
            node.items.push_back(Block(indent + 2));
          }
          continue;
        }
        const std::string text = line.substr(indent);
        const std::size_t end = KeyEnd(text);
        if (end == std::string::npos) {
          break;
        }
        ++mNext;
        const std::string key = text.substr(0, end);
        EXPECT_FALSE(node.Keys().contains(key)) << kWorkflow << ":" << mNext << ": a second " << key;
        node.fields.emplace_back(key, Value(indent, Scalar(text.substr(end + 1))));
      }
      return node;
    }

    /// What follows a key at `indent`, whose line goes on with `text`.
    Node Value(
      const std::size_t indent,
      const std::string& text
    )
    {
      if (text == "|" || text == ">") {
        return {.value = Folded(indent, text == ">" ? ' ' : '\n')};
      }
      if (text.starts_with('*')) {
        EXPECT_TRUE(mAnchors.contains(text.substr(1))) << text << " names no list above it";
        return mAnchors[text.substr(1)];
      }
      if (!text.empty() && text[0] != '&') {
        return {.value = text};
      }
      const std::size_t inner = Skip();
      Node node = inner != std::string::npos && inner > indent ? Block(inner) : Node{};
      if (!text.empty()) {
        mAnchors[text.substr(1)] = node;
      }
      return node;
    }

    /// The deeper lines of a block scalar, joined by `separator`.
    std::string Folded(
      const std::size_t indent,
      const char separator
    )
    {
      std::string text;
      for (; mNext < mLines.size(); ++mNext) {
        const std::size_t inner = Indent(mLines[mNext]);
        if (inner == std::string::npos) {
          continue;
        }
        if (inner <= indent) {
          break;
        }
        text += (text.empty() ? "" : std::string(1, separator)) + mLines[mNext].substr(inner);
      }
      return text;
    }

    /// A scalar on one line, without the spaces around it, a comment behind it and its quotes. A text keeps them that
    /// would be something else without: `"[master]"` a list, `"*paths"` another list's name.
    [[nodiscard]] static std::string Scalar(
      std::string text
    )
    {
      text.resize(std::min(text.find(" #"), text.size()));
      const std::size_t start = text.find_first_not_of(' ');
      if (start == std::string::npos) {
        return "";
      }
      text = text.substr(start, text.find_last_not_of(' ') - start + 1);
      const bool quoted = text.size() > 2 && text.front() == '"' && text.find_first_of("\"\\", 1) == text.size() - 1;
      const bool same = quoted && text.find_first_of("[{*&|>", 1) != 1;
      return same ? text.substr(1, text.size() - 2) : text;
    }

    std::vector<std::string> mLines;
    std::size_t mNext = 0;
    std::map<std::string, Node> mAnchors;
  };

  const Node& Workflow()
  {
    static const Node workflow = YamlReader(Read(kSource / kWorkflow)).Read();
    return workflow;
  }

  /// The `on` of a workflow, read alone: the rest of another file may use forms the reader does not know.
  Node Triggers(
    const std::string_view file
  )
  {
    std::string text;
    bool inside = false;
    for (const std::string& line : Lines(Read(kSource / file))) {
      if (!line.empty() && line[0] != ' ' && line[0] != '#') {
        inside = line == "on:";
      }
      if (inside) {
        text += line + '\n';
      }
    }
    return YamlReader(text).Read()["on"];
  }

  using Keys = std::set<std::string>;

  TEST(
    X87Workflow,
    AKeyGivenTwiceIsRefused
  )
  {
    // GitHub refuses such a file, so no check would run.
    EXPECT_NONFATAL_FAILURE((void)YamlReader("on:\n  push:\non:\n  pull_request:\n").Read(), ":3: a second on");
    EXPECT_NONFATAL_FAILURE((void)YamlReader("a:\n  b:\n    name: x\n    name: y\n").Read(), ":4: a second name");
  }

  TEST(
    X87Workflow,
    AQuotedTextIsNoListAndNoOtherName
  )
  {
    // To GitHub each is one pattern, which matches neither master nor a file of the checks, so no check would run.
    const Node on = YamlReader("branches: \"[master]\"\npaths: \"*paths\"\nname: \"src/**\"\n").Read();
    EXPECT_EQ(on["branches"].value, "\"[master]\"");
    EXPECT_EQ(on["paths"].value, "\"*paths\"");
    EXPECT_EQ(on["name"].value, "src/**");
  }

  TEST(
    X87Workflow,
    PathFilterIsExactlyWhatTheChecksAreBuiltFrom
  )
  {
    if (std::getenv("SCFA_X87_CHECKED_BUILD") == nullptr) {
      GTEST_SKIP() << "the workflow runs it, and starts on every change that can alter the list";
    }
    const std::set<std::string> inputs = BuildInputs();
    for (const std::string event : {"push", "pull_request"}) {
      const std::vector<std::string> filter = Workflow()["on"][event]["paths"].Values();
      const std::set<std::string> listed(filter.begin(), filter.end());
      EXPECT_EQ(listed.size(), filter.size()) << event << ": a path is listed twice";
      for (const std::string& path : inputs) {
        EXPECT_TRUE(listed.contains(path)) << "add to " << kWorkflow << ", " << event << ": " << path;
      }
      for (const std::string& path : listed) {
        EXPECT_TRUE(inputs.contains(path))
          << "remove from " << kWorkflow << ", " << event << ", the checks do not use it: " << path;
      }
    }
  }

  /// A change that takes the workflow's own file out of its list does not start it, so the workflow of all tests must
  /// start on that file, and this must run there: in every build.
  TEST(
    X87Workflow,
    AChangeOfItsOwnFileIsChecked
  )
  {
    for (const std::string_view file : {kWorkflow, kAllTestsWorkflow}) {
      const Node on = Triggers(file);
      for (const std::string event : {"push", "pull_request"}) {
        EXPECT_EQ(std::ranges::count(on[event]["paths"].Values(), kWorkflow), 1)
          << "add to " << file << ", " << event << ": " << kWorkflow;
      }
    }
  }

  TEST(
    X87Workflow,
    StartsOnlyOnAChangeOrByHand
  )
  {
    // Another key could keep it from starting on a change to one of its files.
    const Node& on = Workflow()["on"];
    EXPECT_EQ(on.Keys(), (Keys{"push", "pull_request", "workflow_dispatch"}));
    EXPECT_EQ(on["push"].Keys(), (Keys{"branches", "paths"}));
    EXPECT_EQ(on["push"]["branches"].value, "[master]");
    EXPECT_EQ(on["pull_request"].Keys(), Keys{"paths"});
    EXPECT_TRUE(Read(kSource / kWorkflow).contains("\n  workflow_dispatch:\n")) << "GitHub refuses a value there";
    EXPECT_TRUE(on["workflow_dispatch"].fields.empty() && on["workflow_dispatch"].items.empty()) << "and any key below";
  }

  // ---- completeness ----------------------------------------------------------------------------

  /// Only settings that cannot leave a comparison out or hide its failure. `exclude`, `include`, `if`,
  /// `continue-on-error`, `shell`, `defaults` and `env` could. The one condition: `parts` is not empty.
  TEST(
    X87Workflow,
    NothingSkipsAJobOrAStep
  )
  {
    EXPECT_EQ(Workflow().Keys(), (Keys{"name", "on", "permissions", "concurrency", "cache-mode", "jobs"}));
    EXPECT_EQ(Workflow()["cache-mode"].value, "read"); // a refused save keeps no step from running or from failing
    const Node& jobs = Workflow()["jobs"];
    EXPECT_EQ(jobs.Keys(), (Keys{"build", "compare"}));
    EXPECT_EQ(jobs["build"].Keys(), (Keys{"if", "runs-on", "env", "outputs", "steps"}));
    // The folders that `scfa check x87-reference` builds in, and nothing else that every step would see.
    EXPECT_EQ(jobs["build"]["env"].Keys(), (Keys{"X64", "ARM64"}));
    EXPECT_EQ(jobs["build"]["env"]["X64"].value, "build/check-x87-reference");
    EXPECT_EQ(jobs["build"]["env"]["ARM64"].value, "build/check-x87-reference-android-arm64-release");
    EXPECT_EQ(jobs["compare"].Keys(), (Keys{"if", "needs", "runs-on", "strategy", "steps"}));
    EXPECT_EQ(jobs["compare"]["strategy"].Keys(), (Keys{"fail-fast", "matrix"}));
    EXPECT_EQ(jobs["compare"]["strategy"]["matrix"].Keys(), Keys{"part"});
    EXPECT_EQ(jobs["build"]["if"].value, "github.repository == 'Draiget/scfa-re'");
    EXPECT_EQ(
      jobs["compare"]["if"].value, "github.repository == 'Draiget/scfa-re' && needs.build.outputs.parts != '[]'"
    );
    // A push compares only its own change. In a group with others, a later one would cancel it while it waits.
    EXPECT_EQ(
      Workflow()["concurrency"]["group"].value, "x87-reference-${{ github.event.pull_request.number || github.run_id }}"
    );
    EXPECT_EQ(Workflow()["concurrency"]["cancel-in-progress"].value, "${{ github.event_name == 'pull_request' }}");
    const Keys known = {"name", "id", "uses", "with", "env", "run"};
    for (const auto& [name, job] : jobs.fields) {
      EXPECT_FALSE(job["steps"].items.empty()) << name;
      for (std::size_t i = 0; i < job["steps"].items.size(); ++i) {
        const Node& step = job["steps"].items[i];
        EXPECT_NE(step["uses"].value.empty(), step["run"].value.empty())
          << name << ", step " << i + 1 << " must have one of `uses` and `run`";
        for (const std::string& key : step.Keys()) {
          EXPECT_TRUE(known.contains(key))
            << name << ", step " << i + 1 << ": `" << key << "` could keep the step from running or from failing";
        }
      }
    }
  }

  /// The commands of a job, in order.
  std::vector<std::string> Commands(
    const std::string_view job
  )
  {
    std::vector<std::string> commands;
    for (const Node& step : Workflow()["jobs"][job]["steps"].items) {
      if (!step["run"].value.empty()) {
        commands.push_back(step["run"].value);
      }
    }
    return commands;
  }

  TEST(
    X87Workflow,
    ComparesEveryPartTheProgramNames
  )
  {
    const Node& jobs = Workflow()["jobs"];
    // The list goes from the program to a step's output, the job's, and the matrix. It is empty only when the base has
    // the same program, digests and NDK; every failure on the way there leaves the whole list.
    const std::vector<Node>& steps = jobs["build"]["steps"].items;
    ASSERT_FALSE(steps.empty());
    EXPECT_EQ(steps.back()["id"].value, "parts")
      << "it replaces the sources and the build, so it must be the last step";
    EXPECT_EQ(steps.back()["env"]["BEFORE"].value, "${{ github.event.before }}");
    EXPECT_EQ(steps.back()["run"].value, R"sh(parts=$("$X64/scfa_x87_soft_digest" --parts)
ndk() {
cmake "-DTOOL=ANDROID ndk RELEASE" -P cmake/ScfaTools.cmake
cmake "-DTOOL=ANDROID ndk SHA256 linux-x64" -P cmake/ScfaTools.cmake
}
ours=$(ndk)
base=
case "$GITHUB_EVENT_NAME" in
pull_request) git rev-parse --verify HEAD^2 && base=$(git rev-parse --verify HEAD^1) || base= ;;
push) git fetch --depth=1 origin "$BEFORE" && base=$BEFORE || base= ;;
esac
if [ -n "$base" ] &&
git show "$base:tests/x87_reference/digests.txt" | cmp - tests/x87_reference/digests.txt &&
mv "$ARM64" build/head &&
git checkout --force --detach "$base" &&
[ "$(ndk)" = "$ours" ] &&
./scfa check x87-reference &&
cmp "$ARM64/scfa_x87_soft_digest" build/head/scfa_x87_soft_digest
then
parts='[]'
fi
echo "parts=$parts" | tee -a "$GITHUB_OUTPUT")sh");
    EXPECT_EQ(jobs["build"]["outputs"]["parts"].value, "${{ steps.parts.outputs.parts }}");
    EXPECT_EQ(jobs["compare"]["needs"].value, "build");
    EXPECT_EQ(jobs["compare"]["strategy"]["matrix"]["part"].value, "${{ fromJSON(needs.build.outputs.parts) }}");
    EXPECT_EQ(jobs["compare"]["steps"].items.back()["env"]["PART"].value, "${{ matrix.part }}");
    // A set named after the part would leave the others out.
    EXPECT_EQ(
      Commands("compare"),
      std::vector<std::string>{
        "chmod +x bin/*\n"
        "# Both, whatever the first gives: a hard case that fails must not hide which digests differ.\n"
        "failed=0\n"
        "bin/scfa_x87_soft_digest --check tests/x87_reference/digests.txt --part \"$PART\" || failed=1\n"
        "bin/scfa_x87_soft_tests || failed=1\n"
        "exit $failed"
      }
    );
  }

  TEST(
    X87Workflow,
    BuildsTheChecksAndRunsTheseGuards
  )
  {
    const std::vector<std::string> commands = Commands("build");
    for (const std::string_view command :
         {"./scfa check x87-reference",
          "(cd \"$ARM64\" && ninja -t deps > x87-deps.txt)\n"
          "(cd \"$X64\" && ninja -t deps > x87-deps.txt)\n"
          "SCFA_X87_CHECKED_BUILD=\"$ARM64\" \"$X64/scfa_x87_workflow_tests\""}) {
      EXPECT_EQ(std::ranges::count(commands, command), 1) << command;
    }
  }

  TEST(
    X87Workflow,
    ThePartsTakeEveryBlockOnce
  )
  {
    // GitHub runs 20 jobs at a time for an account without a plan; the pull request's other checks need theirs:
    // https://docs.github.com/en/actions/reference/limits#job-concurrency-limits-for-github-hosted-runners
    constexpr std::size_t kMostParts = 12;
    const std::vector<std::string> parts = x87_reference::PartsOf(x87_reference::CaseSets());
    ASSERT_FALSE(parts.empty());
    EXPECT_LE(parts.size(), kMostParts) << "too many jobs at once: raise kCasesPerMachine or make the sets cheaper";
    std::map<std::string, std::uint64_t> cases;
    for (const x87_reference::CaseSet& set : x87_reference::CaseSets()) {
      std::vector<int> taken(set.blocks);
      for (const std::string& text : parts) {
        const std::optional<x87_reference::Part> part = x87_reference::ParsePart(text);
        ASSERT_TRUE(part) << text;
        for (const std::uint32_t block : x87_reference::BlocksOf(set, *part)) {
          ASSERT_LT(block, set.blocks) << set.name << ", part " << text;
          ++taken[block];
          cases[text] += x87_reference::MostCasesOfBlock(set);
        }
      }
      for (std::uint32_t block = 0; block < set.blocks; ++block) {
        ASSERT_EQ(taken[block], 1) << set.name << " block " << block;
      }
    }
    for (const auto& [text, count] : cases) {
      EXPECT_LE(count, x87_reference::kCasesPerMachine) << "part " << text;
    }
  }

  TEST(
    X87Workflow,
    NoBlockGivesMoreCasesThanThePartsCount
  )
  {
    for (x87_reference::CaseSet set : x87_reference::CaseSets()) {
      if (set.IsIndexed()) {
        continue; // one case for each index
      }
      // Fewer indices are enough where each gives its cases alone; SubnormalTies spreads them over the blocks.
      if (set.source != x87_reference::Source::SubnormalTies) {
        set.casesPerBlock = std::min<std::uint64_t>(set.casesPerBlock, 1u << 12);
      }
      for (const std::uint32_t block : {0u, 1u, set.blocks / 2}) {
        std::uint64_t cases = 0;
        set.FormBlock(block, [&](const x87_reference::Inputs&) {
          ++cases;
        });
        EXPECT_LE(cases, x87_reference::MostCasesOfBlock(set)) << set.name << " block " << block;
      }
    }
  }

  /// The fewest parts whose largest share is within a machine's cases.
  TEST(
    X87Workflow,
    ThePartsFollowFromTheNumberOfCases
  )
  {
    x87_reference::CaseSet one;
    one.blocks = 10;
    one.casesPerBlock = 100;
    const x87_reference::CaseSet sets[] = {one, one};
    using Parts = std::vector<std::string>;
    EXPECT_EQ(x87_reference::PartsOf(sets, 2001), Parts{"1/1"});
    EXPECT_EQ(x87_reference::PartsOf(sets, 2000), Parts{"1/1"});
    EXPECT_EQ(x87_reference::PartsOf(sets, 1999), (Parts{"1/2", "2/2"}));
    // Three parts have 667 cases each on average, but the first takes 4 of the 10 blocks of each set.
    EXPECT_EQ(x87_reference::PartsOf(sets, 700), (Parts{"1/4", "2/4", "3/4", "4/4"}));
    EXPECT_EQ(x87_reference::PartsOf(sets, 800), (Parts{"1/3", "2/3", "3/3"}));
    EXPECT_EQ(x87_reference::PartsOf(sets, 1).size(), 10u); // a block of each set is the least
    EXPECT_EQ(x87_reference::PartsOf({}, 700), Parts{});
    // Two cases of each index: a machine with room for 20 million takes one block of 2^23 indices, not two.
    const x87_reference::CaseSet* const pairs = x87_reference::FindCaseSet("fyl2x_log2");
    ASSERT_NE(pairs, nullptr);
    EXPECT_EQ(x87_reference::PartsOf({pairs, 1}, 20'000'000).size(), pairs->blocks);
  }

  TEST(
    X87Workflow,
    DigestsAreStoredForExactlyTheSetsThereAre
  )
  {
    std::string error;
    const auto stored = x87_reference::ParseDigests(Read(kSource / "tests/x87_reference/digests.txt"), error);
    ASSERT_TRUE(stored) << error; // also a set the program does not have, a second copy or a missing block
    std::set<std::string_view> have;
    for (const x87_reference::StoredDigests& digests : *stored) {
      have.insert(digests.set->name);
    }
    for (const x87_reference::CaseSet& set : x87_reference::CaseSets()) {
      EXPECT_TRUE(have.contains(set.name)) << set.name << " has no digests of an Intel CPU";
    }
  }

  // ---- the compiler settings -------------------------------------------------------------------

  /// The compile commands of a file of legacy/math in the checked build, for a target or for all of them.
  std::vector<std::string> CompileCommands(
    const std::string_view file,
    const std::string_view target = {}
  )
  {
    std::vector<std::string> commands;
    const std::string folder = target.empty() ? "" : "/" + std::string(target) + ".dir/";
    for (const std::string& line : Lines(Read(CheckedBuild() / "compile_commands.json"))) {
      if (
        line.find("\"command\"") != std::string::npos &&
        line.find("/legacy/math/" + std::string(file)) != std::string::npos && line.find(folder) != std::string::npos
      ) {
        commands.push_back(line);
      }
    }
    return commands;
  }

  /// The files of the software in the checked build, below legacy/math: those of the library the simulation links.
  std::vector<std::string> SoftwareFiles()
  {
    constexpr std::string_view kFolder = "/legacy/math/";
    std::vector<std::string> files;
    for (const std::string& command : CompileCommands("", "scfa_x87_soft")) {
      const std::string path = command.substr(command.rfind(kFolder) + kFolder.size()); // `-c <path>",` ends it
      files.push_back(path.substr(0, path.find('"')));
    }
    return files;
  }

  TEST(
    X87Workflow,
    TheSimulationRunsTheObjectTheChecksCompare
  )
  {
    const std::vector<std::string> files = SoftwareFiles();
    ASSERT_FALSE(files.empty()) << CheckedBuild();
    for (const std::string& file : files) {
      EXPECT_EQ(CompileCommands(file, "scfa_x87_soft").size(), 1u) << file;
      // A test of link-time optimization, which needs objects of its own.
      const std::size_t copies = CompileCommands(file, "scfa_x87_thinlto_tests").size();
      EXPECT_EQ(CompileCommands(file).size(), 1u + copies)
        << file << " must be compiled once in " << CheckedBuild() << ": a second object would run unchecked";
    }
    // A file of the software outside that library.
    for (const std::string& command : CompileCommands("x87/")) {
      EXPECT_TRUE(
        std::ranges::any_of(files, [&](const std::string& file) {
        return command.find("/legacy/math/" + file) != std::string::npos;
      })
      ) << command;
    }
    if (std::getenv("SCFA_X87_CHECKED_BUILD") != nullptr) {
      EXPECT_TRUE(CompileCommands("X87Math64.S", "scfa_sim").empty())
        << "the simulation of " << CheckedBuild() << " runs the x87 unit, not the software the checks compare";
    }
  }
} // namespace
