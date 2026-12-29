// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
//
// Every package that people download is made by `scfa package` (cmake/launch/commands/package.cmake), from
// the release presets, and is looked into before anybody gets it. .github/workflows/nightly-release.yml does not run
// for a pull request, so these rules read it.
#include "Rules.h"

namespace
{
  using namespace rules;

  constexpr const char* kRelease = "cmake/launch/commands/package.cmake";
  constexpr const char* kWindows = "cmake/launch/release/windows.cmake";
  constexpr const char* kLinux = "cmake/launch/release/linux.cmake";
  constexpr const char* kAndroid = "cmake/launch/release/android.cmake";
  constexpr const char* kMac = "cmake/launch/release/macos.cmake";
  constexpr const char* kTypeface = "the interface would show another typeface and say nothing";
  constexpr const char* kLicences = "the licences of the libraries ask for their text with each copy of the game";
  constexpr const char* kNightly = ".github/workflows/nightly-release.yml";
  constexpr const char* kSlower =
    "the game that people download would be built with other settings than those that are tested and fastest, and "
    "nobody would see it: the packages of Windows and Linux had come apart from their presets in this way";

  const std::vector<Need> kNeeds{
    {kRelease,
     "scfa_release_package",
     "scfa_run_logged",
     {"cmake", "${anew}", "--preset", "${preset}"},
     "a setting of an earlier call, or a compiler that has been replaced since, would stay in a release"},
    {kRelease,
     "scfa_release_anew",
     "set",
     {"${out}", "--fresh"},
     "a setting of an earlier call, or a compiler that has been replaced since, would stay in a release"},
    {kRelease,
     "scfa_release_anew",
     "scfa_remove",
     {"${folder}/CMakeCache.txt"},
     "a setting of an earlier call would stay in a package that keeps its object files"},
    {kRelease,
     "scfa_package",
     "scfa_run",
     {"tools/release/Release.cmake", "version", "${tag}", "${programs}"},
     "a game that does not report its release never updates itself"},
    {kRelease,
     "scfa_release_processors",
     "scfa_processor_release",
     {"state", "reason", "${row}"},
     "a game for processors whose results nobody compared would reach players, and end their games in a desync"},
    {kRelease,
     "scfa_release_processors",
     "if",
     {"state", "STREQUAL", "released"},
     "a game for processors whose results nobody compared would reach players, and end their games in a desync"},
    {kRelease,
     "scfa_refuse_package",
     "scfa_refuse",
     {"${package} is ${support}: ${why}"},
     "a system that cmake/settings/support.cmake does not support would get a package"},
    {kRelease,
     "scfa_release_processors",
     "scfa_refuse_package",
     {"${package}", "${processor}"},
     "a system that cmake/settings/support.cmake does not support would get a package"},
    {kRelease,
     "scfa_package",
     "scfa_refuse_package",
     {"${package}", "${processor}"},
     "a wrong word would be answered by Git, or by nothing, when Git refuses the folder"},
    {kRelease,
     "scfa_package",
     "elseif",
     {"word", "MATCHES", "^-DSCFA_WARNINGS_AS_ERRORS="},
     "a package could be made by a compiler whose warnings nobody has read"},
    {kRelease,
     "scfa_release_suffix",
     "if",
     {"NOT", "processor", "STREQUAL", "floor"},
     "FAF, the installer and the updates take a package by its name: one for newer processors would not start for "
     "the other players"},
    {kWindows,
     "scfa_release_pack",
     "scfa_release_has",
     {"${folder}", "${files}"},
     "a package could go out without one of its files"},
    {kWindows,
     "scfa_release_pack",
     "execute_process",
     {"${llvm}/bin/llvm-readobj.exe", "--coff-imports", "${SCFA_ROOT}/${folder}/${file}"},
     "the game would not start where a library is missing that the builder has"},
    {kWindows,
     "scfa_release_pack",
     "scfa_run",
     {"tools/release/Release.cmake", "embedded-data"},
     "the game could hold other data than the sources"},
    {kLinux,
     "scfa_release_pack",
     "scfa_run",
     {"tools/release/linux/package.sh", "${build}", "${version}"},
     "it looks whether the game starts with the oldest glibc that players have"},
    {kLinux,
     "scfa_release_pack",
     "scfa_run",
     {"tools/release/Release.cmake", "glibc", "report"},
     "the installer would not start on the oldest systems that players have"},
    {kAndroid,
     "scfa_release_pack",
     "scfa_release_has",
     {"lib/arm64-v8a/libscfa_client.so", "lib/arm64-v8a/libdxcompiler.so", "assets/engine/scfa-lua.nx2"},
     "Gradle packs what it finds, and does not say what it did not find"},
    {kWindows, "scfa_release_pack", "scfa_release_has_licences", {"${folder}/licenses", "windows"}, kLicences},
    {kLinux, "scfa_release_pack", "scfa_release_has_licences", {"${folder}/licenses", "linux-x64"}, kLicences},
    {kAndroid, "scfa_release_pack", "scfa_release_has_licences", {"${folder}/assets/licenses", "android"}, kLicences},
    {kMac,
     "scfa_release_pack",
     "scfa_release_has_licences",
     {"${folder}/${app}.app/Contents/Resources/licenses", "macos"},
     kLicences},
    {kAndroid, "scfa_release_pack", "scfa_release_has_typeface", {"assets/engine/scfa-ui.nx2"}, kTypeface},
    {kLinux, "scfa_release_pack", "scfa_release_has_typeface", {"scfa-ui.nx2"}, kTypeface},
    {kMac, "scfa_release_pack", "scfa_release_has_typeface", {"${app}.app/Contents/Resources/scfa-ui.nx2"}, kTypeface},
    {kMac,
     "scfa_release_pack",
     "scfa_run",
     {"codesign", "--verify", "--deep", "--strict"},
     "macOS starts no app whose signature is broken"},
    {kMac,
     "scfa_release_pack",
     "scfa_run",
     {"tools/release/macos/check-app.sh", "${oldest}"},
     "the app would not start on the oldest macOS that it is for"},
    {kMac,
     "scfa_release_pack",
     "scfa_run",
     {"ditto", "-x", "-k", "${folder}"},
     "the looks would be into the app before it is packed, and the archive could have lost its links or signature"},
    {"cmake/ScfaMacosApp.cmake",
     "",
     "file",
     {"CREATE_LINK", "../Resources/${_data}", "SYMBOLIC"},
     "data beside the programs has its signature in attributes that many unpackers lose, and the app is then damaged"},
    {"cmake/ScfaMacosApp.cmake",
     "",
     "execute_process",
     {"lipo", "-thin", "${_arch}"},
     "the app would carry code for processors that the game is not built for"},
  };

  TEST(
    ReleaseRules,
    EachPackageIsLookedInto
  )
  {
    ExpectKept([](const Texts& texts) {
      return Missing(texts, kNeeds);
    });
  }

  TEST(
    ReleaseRules,
    EachPackageIsLookedInto_FindsEachWord
  )
  {
    ExpectEveryWordCounts(kNeeds);
  }

  /** The files that make or publish a package: those that name one, and each script that such a file names. */
  std::set<std::string> FilesOfReleases(
    const Texts& texts
  )
  {
    static const std::regex package("scfa-engine-|gh release (create|upload)|action-gh-release");
    // scfa.cmd is the command itself.
    static const std::regex script(R"(\.github/workflows/.*|(?!scfa\.cmd).*\.(sh|ps1|cmd|bat|command))");
    std::set<std::string> releases;
    std::vector<std::string> open;
    for (const auto& [file, text] : texts) {
      if (
        std::regex_match(file, script) && !file.starts_with("launch/") &&
        (file.starts_with("tools/release/") || std::regex_search(text, package))
      ) {
        releases.insert(file);
        open.push_back(file);
      }
    }
    while (!open.empty()) {
      const std::string text = texts.at(open.back());
      open.pop_back();
      for (const auto& [file, ignored] : texts) {
        if (
          std::regex_match(file, script) && !file.starts_with("launch/") && text.contains(file) &&
          releases.insert(file).second
        ) {
          open.push_back(file);
        }
      }
    }
    return releases;
  }

  /** Each line of those files that builds something by itself. */
  Breaches BuildsBesideTheCommand(
    const Texts& texts
  )
  {
    static const std::regex builds(
      R"(cmake(\.exe)?["']? +(--fresh|--preset|--build|-[BSGD] ?\S)(?!.* -P )|gradlew|build\.ps1|\bmsbuild\b|)"
      R"(\bninja +(-|[a-z_]+ *$)(?!-version)|scfa(\.cmd)?["']? +(build|play)\b|SCFA_(MODE|RELEASED)\b)",
      std::regex::icase
    );
    Breaches breaches;
    for (const std::string& file : FilesOfReleases(texts)) {
      std::istringstream stream(texts.at(file));
      int number = 0;
      for (std::string line; std::getline(stream, line);) {
        ++number;
        const std::size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == '#') {
          continue;
        }
        if (std::smatch match; std::regex_search(line, match, builds)) {
          breaches.push_back(
            {file,
             number,
             match.str(),
             kSlower,
             "Call `scfa package <package>`, and put what it lacks into cmake/launch/release or into the "
             "preset release-<package>: docs/rules/released-games-are-built-by-the-package-command.md"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    ReleaseRules,
    OnlyTheCommandMakesAPackage
  )
  {
    ExpectKept(BuildsBesideTheCommand);
  }

  TEST(
    ReleaseRules,
    OnlyTheCommandMakesAPackage_FindsEachOtherWay
  )
  {
    for (const char* const line :
         {"cmake --preset linux-clang-x64-release-plain",
          "cmake --build --preset clang-x64-release --target scfa_main",
          "cmake --fresh --preset release-linux-x64",
          "cmake -B build/other -G Ninja",
          "ninja -C build/other",
          "./gradlew --no-daemon assembleRelease",
          "& ./build.ps1 -NoCopy",
          "sh ./scfa build release"}) {
      SCOPED_TRACE(line);
      const std::string run = std::string("          ") + line + "\n";
      ExpectFound(BuildsBesideTheCommand, Planted(Checkout(), kNightly, "", run), kNightly, "");
      // In a script that a workflow of releases calls, and in a workflow and a script that somebody adds.
      Texts called = Planted(Checkout(), kNightly, "", "          bash tools/linux/more.sh\n");
      called["tools/linux/more.sh"] = "#!/bin/sh\n" + run;
      ExpectFound(BuildsBesideTheCommand, called, "tools/linux/more.sh", "");
      for (const char* const file : {".github/workflows/weekly.yml", "scripts/pack.ps1", "tools/release/pack.sh"}) {
        Texts added = Checkout();
        added[file] = run + "          gh release upload x scfa-engine-x-x64.zip\n";
        ExpectFound(BuildsBesideTheCommand, added, file, "");
      }
    }
  }

  /** What is wrong with the presets release-<package>, from which the packages are made. */
  Breaches PresetsThatAreNoRelease(
    const Texts& texts
  )
  {
    const Presets presets(texts);
    Breaches breaches;
    const auto tell = [&](const std::string& preset, const std::string& what, const std::string& todo) {
      breaches.push_back({kPresets, presets.LineOf(preset), preset + " " + what, kSlower, todo});
    };
    std::set<std::string> systems;
    for (const auto& [name, preset] : presets.byName) {
      if (!name.starts_with("release-") || name == "release-base") {
        continue;
      }
      systems.insert(name.substr(8, name.find('-', 8) - 8));
      const auto parents = presets.MadeOf(name);
      if (!std::ranges::any_of(parents, [](const std::string& parent) {
        return parent.ends_with("-release");
      })) {
        tell(name, "is not made from a -release preset", "Let it inherit the preset whose settings are tested");
      }
      if (!std::ranges::contains(parents, "release-base")) {
        tell(name, "is not made from release-base", "Let it inherit release-base, which lets no warning of CMake pass");
      }
      if (presets.Value(name, "SCFA_WARNINGS_AS_ERRORS") != "ON") {
        tell(name, "lets a warning of the compiler pass", "Set \"SCFA_WARNINGS_AS_ERRORS\": \"ON\" in release-base");
      }
      // What is in the package. How it is compiled stands in the presets that it inherits, which the tests use too.
      static const std::set<std::string> contents{"SCFA_POSIX_CLIENT", "SCFA_UI_TEXTURES"};
      if (const auto* const variables = preset.Get("cacheVariables")) {
        for (const auto& variable : variables->members) {
          if (!contents.contains(variable.first)) {
            tell(name, "sets " + variable.first, "Set it in the -release preset, so that the tests build the same");
          }
        }
      }
    }
    for (const auto& [file, text] : texts) {
      static const std::regex pattern(R"(cmake/launch/release/([a-z]+)\.cmake)");
      if (std::smatch match; std::regex_match(file, match, pattern) && systems.erase(match[1]) == 0) {
        breaches.push_back(
          {file, 1, "no preset", "nothing would make this package", "Add release-" + match[1].str() + "-<processor>"}
        );
      }
    }
    for (const std::string& system : systems) {
      breaches.push_back(
        {kPresets,
         0,
         "release-" + system + " has no file",
         "`release` could not put the package together",
         "Create cmake/launch/release/" + system + ".cmake with scfa_release_pack"}
      );
    }
    return breaches;
  }

  TEST(
    ReleaseRules,
    PackagesComeFromTheTestedPresets
  )
  {
    ExpectKept(PresetsThatAreNoRelease);
  }

  TEST(
    ReleaseRules,
    PackagesComeFromTheTestedPresets_FindsEachOther
  )
  {
    const auto expect = [](const std::string& from, const std::string& to, const std::string& part) {
      SCOPED_TRACE(to);
      ExpectFound(PresetsThatAreNoRelease, Planted(Checkout(), kPresets, from, to), kPresets, part);
    };
    const std::string linux = R"("inherits": ["release-base", "linux-clang-x64-release"])";
    expect(
      R"("SCFA_WARNINGS_AS_ERRORS": "ON")", R"("SCFA_WARNINGS_AS_ERRORS": "OFF")", "lets a warning of the compiler pass"
    );
    expect(linux, R"("inherits": ["release-base", "linux-clang-x64-release-plain"])", "is not made from a -release");
    expect(linux, R"("inherits": "linux-clang-x64-release")", "is not made from release-base");
    expect(
      linux + ",\n      \"cacheVariables\": { ",
      linux + ",\n      \"cacheVariables\": { \"SCFA_THINLTO\": \"OFF\", ",
      "sets SCFA_THINLTO"
    );
    expect(R"("name": "release-linux-x64")", R"("name": "release-bsd-x64")", "release-bsd has no file");
    ExpectFound(
      PresetsThatAreNoRelease,
      Planted(Checkout(), kPresets, R"("name": "release-linux-x64")", R"("name": "linux-x64")"),
      kLinux,
      "no preset"
    );
  }

  /** The systems whose packages the workflow does not make for every row of cmake/settings/processors.cmake. */
  Breaches PackagesWithoutAJob(
    const Texts& texts
  )
  {
    const Presets presets(texts);
    const std::string& workflow = texts.at(kNightly);
    Breaches breaches;
    const auto tell = [&](const std::string& what) {
      breaches.push_back(
        {kNightly,
         1,
         what,
         "a package that the table of the processors releases would be missing in the release, and nobody would know",
         "Let the job's matrix come from `scfa package --list`, as the other systems have it"}
      );
    };
    if (!std::regex_search(workflow, std::regex(R"(\n +packages=\$\(sh \./scfa package --list\)\n)"))) {
      tell("the packages do not come from `scfa package --list`");
    }
    // The words belong to the commit that is built, and this workflow builds older ones too.
    static const std::regex call(R"(scfa(?:\.cmd)? package (?!--list)(\S+))");
    int calls = 0;
    for (std::sregex_iterator it(workflow.begin(), workflow.end(), call), end; it != end; ++it, ++calls) {
      if ((*it)[1] != "\"${words[@]}\"" && (*it)[1] != "$env:WORDS.Split(\"") {
        tell("a job types `scfa package " + (*it)[1].str() + "` itself");
      }
    }
    if (calls == 0) {
      tell("no job calls `scfa package`");
    }
    // The package is compiled by our pinned tools, which this action brings; the configure finds the Xcode by itself.
    const std::size_t mac = workflow.find("fromJSON(needs.plan.outputs.macos)");
    const std::size_t made = workflow.find("scfa package", mac);
    if (mac == std::string::npos || workflow.find("/.github/actions/tools", mac) >= made) {
      tell("the Mac job does not bring the pinned tools before it makes the package");
    }
    for (const auto& [name, preset] : presets.byName) {
      if (!name.starts_with("release-") || name == "release-base") {
        continue;
      }
      const std::string system = name.substr(8, name.find('-', 8) - 8);
      if (
        !workflow.contains("fromJSON(needs.plan.outputs." + system + ")") ||
        !workflow.contains(" " + system + ": ${{ steps.packages.outputs." + system + " }}")
      ) {
        tell("no job makes the packages for " + system);
      }
    }
    return breaches;
  }

  TEST(
    ReleaseRules,
    EachReleasedPackageHasItsJob
  )
  {
    ExpectKept(PackagesWithoutAJob);
  }

  TEST(
    ReleaseRules,
    EachReleasedPackageHasItsJob_FindsEachThatIsMissing
  )
  {
    const auto expect = [](const char* file, const std::string& from, const std::string& to, const std::string& part) {
      SCOPED_TRACE(from);
      ExpectFound(PackagesWithoutAJob, Planted(Checkout(), file, from, to), kNightly, part);
    };
    expect(kNightly, "$(sh ./scfa package --list)", "'[]'", "package --list");
    expect(kNightly, "package $env:WORDS.Split(\" \")", "package game", "a job types `scfa package game` itself");
    expect(
      kNightly,
      "      - uses: $/.github/actions/tools\n",
      "      - uses: $/.github/actions/python\n",
      "bring the pinned tools"
    );
    for (const std::string system : {"windows", "linux", "android", "macos"}) {
      expect(
        kNightly,
        "fromJSON(needs.plan.outputs." + system + ")",
        "fromJSON('[{\"package\": \"x\"}]')",
        "no job makes the packages for " + system
      );
    }
    expect(kPresets, R"("name": "release-linux-x64")", R"("name": "release-bsd-x64")", "for bsd");
  }

  /** The lines of each job of the workflow that releases, without comments, by the job's name. */
  std::map<std::string, std::string> JobsOf(
    const Texts& texts
  )
  {
    static const std::regex head(R"(  ([a-z-]+):)");
    std::map<std::string, std::string> jobs;
    std::string* job = nullptr;
    const std::string& workflow = texts.at(kNightly);
    for (const auto& [number, line] : Lines(workflow.substr(std::min(workflow.find("\njobs:"), workflow.size())))) {
      if (std::smatch match; std::regex_match(line, match, head)) {
        job = &jobs[match[1]];
      } else if (job != nullptr && line.find_first_not_of(' ') != line.find('#')) {
        *job += line + "\n";
      }
    }
    return jobs;
  }

  /** Two texts of a job of which the first has to come before the second; "" for one that only has to be there. */
  struct Step
  {
    const char* job;
    const char* first;
    const char* then;
    const char* why;
  };

  constexpr const char* kDirty = "2026.11.016 went out as \"-dirty\", and such a game never updates itself";
  constexpr const char* kUnseen = "a package that nobody looked at would be signed and reach players";
  constexpr const char* kNotFafs = "FAF's changelog takes what a release changes for its players from this file";
  constexpr const char* kPhone =
    "the phone installs an app over the last one only when both have the project's signature";
  constexpr const char* kWithout = "a release without this package is none for the players who need it";
  constexpr const char* kPlain =
    "the updated interface needs these pictures, and the container has no Chrome to draw them";
  constexpr const char* kNewest = "FAF takes main_x64.exe: one for newer processors would not start for the others";

  const std::vector<Step> kSteps{
    {"build", "--version $env:TAG --fa-lua build/fa-lua-refreshed", "", kDirty},
    {"build-linux", "--version \"$TAG\" --fa-lua build/fa-lua-refreshed", "", kDirty},
    {"build-linux", "-DSCFA_UI_TEXTURES_FILE=build/ui-textures/scfa-ui.nx2", "", kPlain},
    {"ui-textures", "-P tools/ui-textures/archive.cmake", "name: ui-textures", kPlain},
    {"build-android", "--version \"$TAG\" --fa-lua build/fa-lua-refreshed", "", kDirty},
    {"build-macos", "--version \"$TAG\" --fa-lua build/fa-lua-refreshed", "", kDirty},
    {"plan", ".words", "", "the packages of an older commit would be made with the words of this one"},
    {"release", "run: cmake -P tools/release/Release.cmake unproved ", "release-sign", kUnseen},
    {"release", "run: cmake -P tools/release/Release.cmake version ", "release-sign", kUnseen},
    {"release", "run: cmake -P tools/release/Release.cmake embedded-data ", "release-sign", kUnseen},
    {"release", "release-sign", "gh release create", "the game installs no update without a signature"},
    {"release", "embedded-data zips/scfa-engine-*-x64*.zip zips/scfa-engine-*-x86*.zip", "", kUnseen},
    {"release", "needs.plan.result == 'success'", "    needs:", kWithout},
    {"release", "needs.build.result == 'success'", "    needs:", kWithout},
    {"release", "needs.build-linux.result == 'success'", "    needs:", kWithout},
    {"release", "needs.check-linux.result == 'success'", "    needs:", kWithout},
    {"release", "needs.build-android.result == 'success'", "    needs:", kWithout},
    {"release", " build, build-linux, check-linux, build-android, build-macos]", "    steps:", kWithout},
    {"release", "for z in \"scfa-engine-$TAG-x64.zip\" \"scfa-engine-$TAG-x86.zip\"; do unzip", "", kNewest},
    {"build-android", "secrets.SCFA_ANDROID_KEYSTORE_BASE64", "", kPhone},
    {"build-android", "apksigner\" sign", "apksigner\" verify", kPhone},
    {"build-android", "name: zip-${{ matrix.name }}", "", kWithout},
    {"release", "scfa-engine-*.apk main", "gh release create", kWithout},
    {"release", "\"${apk[@]}\" zips/main", "", kWithout},
    {"plan", "git cat-file -e \"$sha:tools/release/faf/$tag.md\"", "", kNotFafs},
    {"plan", "FAF_DEVELOP: ${{ inputs.faf_develop", "", kNotFafs},
    {"release", "Release.cmake faf-draft sha=\"$SHA\"", "Release.cmake faf-notes ", kNotFafs},
    {"release", "Release.cmake faf-notes ", "sha256sum", kNotFafs},
    {"release", "scfa-re-setup* faf-notes.* > SHA256SUMS.txt", "Release.cmake manifest", kNotFafs},
    {"release", " zips/faf-notes.* player-notes.md", "", kNotFafs},
    {"release",
     "Release.cmake manifest zips/release.json",
     "Release.cmake notes zips notes.md player-notes.md",
     "the notes say from the list with which versions of FAF's game the release was tested"},
    {"release",
     "Release.cmake notes zips notes.md player-notes.md",
     "--notes-file notes.md",
     "a release would go out without what it changed"},
  };

  /** What a job may not have. */
  struct NotInJob
  {
    const char* job;
    const char* text;
    const char* why;
  };

  const std::vector<NotInJob> kNotInJobs{
    {"build", "data/fa-lua", kDirty},
    {"build-linux", "data/fa-lua", kDirty},
    {"build-android", "data/fa-lua", kDirty},
    {"build-macos", "data/fa-lua", kDirty},
    {"build-macos", "continue-on-error", "the run has to show that the Mac app failed"},
    {"retry", "build-macos", "a second attempt after a failed Mac app would publish the release again"},
    {"release", "needs.build-macos.result", "a failed Mac app would stop the release for everybody else"},
  };

  /** Where the workflow leaves out or turns around a step of a release. */
  Breaches StepsOfAReleaseThatAreMissing(
    const Texts& texts
  )
  {
    std::map<std::string, std::string> jobs = JobsOf(texts);
    Breaches breaches;
    const auto tell = [&](const std::string& job, const std::string& what, const char* why) {
      breaches.push_back(
        {kNightly,
         LineAt(texts.at(kNightly), texts.at(kNightly).find("\n  " + job + ":\n") + 1),
         job + ": " + what,
         why,
         "Put it back. If the job does the same in another way now, change the row in tests/launch/ReleaseRules.cpp"}
      );
    };
    for (const Step& step : kSteps) {
      const std::string& job = jobs[step.job];
      const std::size_t first = job.find(step.first);
      if (first == std::string::npos) {
        tell(step.job, std::string("no ") + step.first, step.why);
      } else if (*step.then != 0 && (!job.contains(step.then) || job.find(step.then) < first)) {
        tell(step.job, std::string(step.first) + " does not come before " + step.then, step.why);
      }
    }
    for (const NotInJob& row : kNotInJobs) {
      if (jobs[row.job].contains(row.text)) {
        tell(row.job, std::string("has ") + row.text, row.why);
      }
    }
    // What the command made is what goes out.
    static const std::regex path(
      R"re(\n +(?:path: |apk=")?(\S*(?:scfa-engine-|scfa-re-setup|scfa-release-sign)\S*)(?=\n))re"
    );
    for (const char* const name : {"build", "build-linux", "build-android", "build-macos"}) {
      const std::string& job = jobs[name];
      for (std::sregex_iterator at(job.begin(), job.end(), path), end; at != end; ++at) {
        if (!(*at)[1].str().starts_with("tmp/release/")) {
          tell(
            name, (*at)[1].str() + " is not in tmp/release", "a file that `scfa package` did not look into would go out"
          );
        }
      }
    }
    return breaches;
  }

  /** The files that Release.cmake loads, by itself or through others, and that a release of an old commit lacks. */
  Breaches FilesThatAnOlderCommitLacks(
    const Texts& texts
  )
  {
    static const std::regex loaded(R"re("\$\{CMAKE_CURRENT_(?:FUNCTION_)?LIST_DIR\}/([^"$]+\.cmake)")re");
    const std::string& workflow = texts.at(kNightly);
    const std::size_t begin = workflow.find("git checkout --quiet \"$GITHUB_WORKFLOW_SHA\"");
    if (begin == std::string::npos) {
      return {
        {kNightly, 1, "fetches no program for an older commit", kUnseen, "Put the step of the job `release` back"}
      };
    }
    const std::string fetched = workflow.substr(begin, workflow.find("\n          fi\n", begin) - begin) + "\n";
    Breaches breaches;
    std::set<std::string> seen;
    std::vector<std::string> files{"tools/release/Release.cmake"};
    while (!files.empty()) {
      const std::string file = files.back();
      files.pop_back();
      if (!seen.insert(file).second) {
        continue;
      }
      if (!std::regex_search(fetched, std::regex("\\s" + std::regex_replace(file, std::regex("[.]"), "[.]") + "\\s"))) {
        breaches.push_back(
          {kNightly,
           LineAt(workflow, begin),
           "a release of an older commit does not get " + file,
           "tools/release/Release.cmake loads it, so the job would stop before the packages are looked at",
           "Add it to the files that `git checkout` takes there"}
        );
      }
      const std::string& text = texts.at(file);
      for (std::sregex_iterator at(text.begin(), text.end(), loaded), end; at != end; ++at) {
        files.push_back(
          (std::filesystem::path(file).parent_path() / (*at)[1].str()).lexically_normal().generic_string()
        );
      }
    }
    return breaches;
  }

  TEST(
    ReleaseRules,
    AReleaseOfAnOlderCommitGetsTheWholeProgram
  )
  {
    ExpectKept(FilesThatAnOlderCommitLacks);
  }

  TEST(
    ReleaseRules,
    AReleaseOfAnOlderCommitGetsTheWholeProgram_FindsEachMistake
  )
  {
    // One that Release.cmake loads, two that such a file loads, and one that comes new.
    const std::string fetch = "cmake/ScfaPolicy.cmake cmake/ScfaSmallTool.cmake cmake/ScfaTools.cmake \\\n";
    const std::string rest = "              cmake/ScfaXcode.cmake cmake/settings/tools.cmake ";
    for (const std::string file : {"cmake/ScfaPolicy.cmake", "cmake/ScfaXcode.cmake", "cmake/settings/tools.cmake"}) {
      std::string less = fetch + rest;
      less.erase(less.find(file), file.size() + 1);
      ExpectFound(FilesThatAnOlderCommitLacks, Planted(Checkout(), kNightly, fetch + rest, less), kNightly, file);
    }
    const std::string more = "\ninclude(\"${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake\")\n";
    ExpectFound(
      FilesThatAnOlderCommitLacks,
      Planted(Checkout(), "cmake/ScfaSmallTool.cmake", "", more),
      kNightly,
      "cmake/ScfaGlob.cmake"
    );
    ExpectFound(
      FilesThatAnOlderCommitLacks,
      Planted(Checkout(), kNightly, "\"$GITHUB_WORKFLOW_SHA\"", "x"),
      kNightly,
      "no program"
    );
  }

  TEST(
    ReleaseRules,
    TheWorkflowTakesEachStepOfARelease
  )
  {
    ExpectKept(StepsOfAReleaseThatAreMissing);
  }

  TEST(
    ReleaseRules,
    TheWorkflowTakesEachStepOfARelease_FindsEachThatIsMissing
  )
  {
    // The workflow with `from` replaced in one job, wherever it stands there; without it, `to` goes to the job's start.
    const auto planted = [](const std::string& job, const std::string& from, const std::string& to) {
      std::string workflow = Checkout().at(kNightly);
      const std::string head = "\n  " + job + ":\n";
      const std::size_t begin = workflow.find(head, workflow.find("\njobs:"));
      static const std::regex next(R"(\n  [a-z-]+:\n)");
      std::smatch match;
      const std::string rest = begin == std::string::npos ? "" : workflow.substr(begin + head.size() - 1);
      std::string own = std::regex_search(rest, match, next) ? match.prefix().str() : rest;
      const std::string behind = rest.substr(own.size());
      if (from.empty()) {
        own.insert(1, to);
      }
      EXPECT_TRUE(from.empty() || own.contains(from)) << job << " has no longer " << from;
      for (std::size_t at = 0; !from.empty() && (at = own.find(from, at)) != std::string::npos; at += to.size()) {
        own.replace(at, from.size(), to);
      }
      return Texts{{kNightly, workflow.substr(0, begin + head.size() - 1) + own + behind}};
    };
    const auto expect = [](const Texts& texts, const std::string& part) {
      ExpectFound(StepsOfAReleaseThatAreMissing, texts, kNightly, part);
    };
    for (const Step& step : kSteps) {
      SCOPED_TRACE(std::string(step.job) + " " + step.first);
      expect(planted(step.job, step.first, "x"), std::string("no ") + step.first);
      if (*step.then != 0) {
        const std::string turned = std::string("    x: ") + step.then + "\n"; // stands before the first now
        expect(planted(step.job, "", turned), std::string(step.first) + " does not come before " + step.then);
      }
    }
    for (const NotInJob& row : kNotInJobs) {
      SCOPED_TRACE(std::string(row.job) + " " + row.text);
      expect(planted(row.job, "", std::string("    x: ") + row.text + "\n"), std::string("has ") + row.text);
    }
    expect(
      planted("build", "tmp/release/scfa-engine-*.zip", "build/scfa-engine-*.zip"),
      "build/scfa-engine-*.zip is not in tmp/release"
    );
  }
} // namespace
