// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
//
// What the scripts for Linux do so that they harm neither other users of the computer nor a game that runs, and take no
// more of a container than it has.
#include "Rules.h"

namespace
{
  using namespace rules;

  constexpr const char* kLauncher = "tools/release/linux/scfa-launch";
  constexpr const char* kPrograms = "cmake/launch/systems/linux-programs.sh";
  constexpr const char* kLinux = "cmake/launch/systems/linux.cmake";

  const std::vector<Never> kNevers{
    {R"(tools/linux/.*\.sh)",
     ".*",
     "(^|[^A-Za-z0-9_.-])/(var/)?tmp(/|\"|$)",
     "",
     "anyone can make that name first, and then change what root installs from it",
     "Work in the folder of `mktemp -d`, as tools/linux/toolchain.sh does",
     "curl -o /tmp/cmake.tar.gz x"},
  };

  TEST(
    LinuxRules,
    RootInstallsNothingFromAFolderOfEverybody
  )
  {
    ExpectKept([](const Texts& texts) {
      return Found(texts, kNevers);
    });
  }

  TEST(
    LinuxRules,
    RootInstallsNothingFromAFolderOfEverybody_FindsEach
  )
  {
    ExpectEachIsFound(kNevers, "tools/linux/toolchain.sh");
  }

  const std::vector<Need> kNeeds{
    // ---- The launcher's folders of init files ----
    {kLauncher,
     "",
     "sh",
     {"command", "exec", "9<*", "$1/fa_path.lua*", "flock", "-s", "9"},
     "another start would delete the folder before the game has read it"},
    {kLauncher,
     "",
     "sh",
     {"$1/fa_path.lua*", "-ef", "/proc/self/fd/9"},
     "a start would go on with a folder that another one has just deleted"},
    {kLauncher, "", "sh", {"flock", "-n", "8"}, "the folder of a game that is just starting would go"},
    {kLauncher,
     "",
     "sh",
     {"grep", "-f", "-", "-qsF", "/proc/*"},
     "a game that started itself again has no lock on its folder, which would go while the game reads it"},

    // ---- What toolchain.sh installs ----
    {"tools/linux/toolchain.sh",
     "",
     "sh",
     {"dpkg", "--compare-versions", "ge"},
     "a newer CMake, Ninja or ccache of the user would be replaced by an older one"},
    {"tools/linux/toolchain.sh",
     "",
     "sh",
     {"awk", R"(sub(/\r$/,)"},
     "in WSL, on a checkout of Git for Windows, the key of LLVM would end with a carriage return and be refused"},
    {"tools/linux/toolchain.sh",
     "",
     "sh",
     {"chown", "-R", "root:root", "/usr/lib/llvm-$llvm.new"},
     "a run that ends in the middle would leave a compiler which the user's programs can change, and the next takes "
     "it"},
    {"tools/linux/toolchain.sh",
     "",
     "sh",
     {"mv", "/usr/lib/llvm-$llvm.new", "/usr/lib/llvm-$llvm"},
     "a compiler that is not whole, or not root's, would have the name that the next run takes as it is"},

    // ---- Who uses a build folder ----
    {kPrograms,
     "",
     "sh",
     {"links=$(LC_ALL=C*", "ls", "-l", "*/exe", "*/cwd*"},
     "`clean` would delete a folder that a program works in"},
    {kPrograms,
     "",
     "sh",
     {"for", "file", "in", "*/cmdline*"},
     "`clean` would delete a game that another user plays: only its command can be read"},
    {kLinux,
     "scfa_program_in",
     "if",
     {"NOT", "status", "EQUAL", "0"},
     "without an answer of /proc a folder in use would count as free"},
    {"cmake/launch/steps.cmake",
     "scfa_start_game",
     "scfa_lock_holder",
     {"other", "${file}"},
     "the start of a game would take away the lock of another one, and `clean` could delete its program"},

    // ---- What the machine has ----
    {kLinux,
     "scfa_cgroup_limits",
     "file",
     {"STRINGS", "${folder}/memory.max"},
     "a build in a container would run more jobs than its memory holds, and the system ends it"},
    {kLinux,
     "scfa_cgroup_limits",
     "file",
     {"STRINGS", "${folder}/memory.limit_in_bytes"},
     "the same in a container of version 1"},
    {kLinux,
     "scfa_cgroup_limits",
     "file",
     {"STRINGS", "${folder}/cpu.max"},
     "a build in a container would run more jobs than it has processors"},
    {kLinux,
     "scfa_cgroup_limits",
     "file",
     {"STRINGS", "${folder}/cpu.cfs_quota_us"},
     "the same in a container of version 1"},

    // ---- A program in the debugger ----
    {"cmake/launch/systems/linux-terminal.sh",
     "",
     "sh",
     {"quoted=$(printf*", "%sx"},
     "$() takes line ends away, so an option that ends with one would be another"},
  };

  TEST(
    LinuxRules,
    NothingThatProtectsOthersIsLeftOut
  )
  {
    ExpectKept([](const Texts& texts) {
      return Missing(texts, kNeeds);
    });
  }

  TEST(
    LinuxRules,
    NothingThatProtectsOthersIsLeftOut_FindsEachWord
  )
  {
    ExpectEveryWordCounts(kNeeds);
  }

  /** The first call of apt before the key ring of a former run is gone. */
  Breaches FormerKeysInUse(
    const Texts& texts
  )
  {
    const std::string file = "tools/linux/toolchain.sh";
    const std::string& text = texts.at(file);
    const std::size_t apt = text.find("$sudo apt-get");
    if (text.find("$sudo rm -f \"$ring\"") < apt) {
      return {};
    }
    return {
      {file,
       LineAt(text, std::min(apt, text.size())),
       "apt is called before the key ring of a former run is gone",
       "the ring can hold more keys than LLVM's, and apt installs what they have signed",
       "Delete it before the first `apt-get`"}
    };
  }

  TEST(
    LinuxRules,
    AptBelievesNoKeyOfAFormerRun
  )
  {
    ExpectKept(FormerKeysInUse);
  }

  TEST(
    LinuxRules,
    AptBelievesNoKeyOfAFormerRun_FindsEach
  )
  {
    ExpectFound(
      FormerKeysInUse,
      Planted(Checkout(), "tools/linux/toolchain.sh", "$sudo rm -f \"$ring\"\n", ""),
      "tools/linux/toolchain.sh",
      "before the key ring"
    );
  }
} // namespace
