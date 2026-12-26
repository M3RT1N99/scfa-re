# How to build right

Which command to use, which settings you may change, and which nobody may. It holds for people and for AI agents. [COMMANDS.md](COMMANDS.md) says why the commands are as they are.

## Which command

| You want to | Command | What it builds |
|---|---|---|
| play | `scfa play release` | the game with the settings of a release; with ThinLTO, and with [the best profile](../reference/SWITCHES.md#your-own-profile) of recorded games that fits this computer |
| have it optimized for this computer | `scfa profile`, once | headless with counters, which plays recorded games for hours. Later builds take the result by themselves |
| work on the code | `scfa play dev`, and `scfa test dev -R <name>` for the tests of your part | the game and the tests in one build folder, optimized, without optimization across files and without the recorded profile: [the daily loop](DEVELOPING.md#the-daily-loop) |
| test everything before a push | `scfa test release` | every test. After a change to code it also builds with ThreadSanitizer and AddressSanitizer |
| find a fault | `scfa debug debug` | without optimization, with all debug information: slow, for a debugger |
| know whether a pull request will pass | `scfa check` | what its workflows build, as far as this system can |
| find what takes the time | `scfa perf` | the build of `play`. Never measure the debug or a sanitizer's build |
| make the package that people download | `scfa package` | [each package](#the-game-that-people-download) from its sources, and looks into it |
| see which lines the tests reach | `scfa test coverage` | a build of its own, with counters |

A command builds with a preset of [`CMakePresets.json`](../../CMakePresets.json), and an editor that opens the same preset builds the same. One program alone is `scfa build dev server`, `headless` or, on Windows, `editor`. x86 and the copy into FAF's folder are for [`build.ps1`](../../README.md#windows-1).

**Conclusion:** take the command, not a `cmake` line of your own. Then the settings, the cache and the number of jobs are those that were tested.

## The game that people download

`scfa package` makes it, here as on GitHub: the packages of a release come from the same command ([nightly-release.yml](../../.github/workflows/nightly-release.yml)). It publishes nothing.

| Package | Made on | What it looks for in the finished package |
|---|---|---|
| `windows-x64`, `windows-x86` | Windows | every file; no library that a player's Windows may lack; the same data in the game as in `data/scfa` |
| `linux-x64` | Linux, as in the container of the workflow, the row `LINUX image` of [`tools.cmake`](../../cmake/settings/tools.cmake) | nothing that needs a newer glibc than [`linux.cmake`](../../cmake/launch/release/linux.cmake) names |
| `macos-arm64` | macOS | the app as it comes out of the archive: a whole signature; only arm64; no program that needs a newer macOS than the app is for, nor a library that other Macs lack; the server and the installer start |
| `android-arm64` | macOS, Linux or Windows, with the NDK and Java | the engine, the shader compiler and both archives. It has this computer's debug key; the workflow signs it with the project's |

- **Settings.** The build presets `release-<package>` say what is in a package. How it is compiled stands in the `-release` presets that they are made from. The build stops when a setting is missing that makes the game fast ([`released.cmake`](../../cmake/settings/released.cmake)).
- **Systems.** [`support.cmake`](../../cmake/settings/support.cmake) says which pairs of system and architecture are built, and which are legacy: built with the same care, but without packages for single processors. `package` makes both and refuses any other.
- **Processors.** The table [`processors.cmake`](../../cmake/settings/processors.cmake) says for which processors a system gets a package of its own, and why the other rows get none. The first row runs on every player's computer. Its package keeps the plain name, which FAF, the installer and the game's updates look for. Each other package has its row in the name. Without an option `package` makes one for each released row, `--processor <row>` makes only that one, and a row that is not released is refused. The workflow takes its jobs from the same table, through `package --list`.
- **Version.** `--version <tag>` names the release; what gets built is this checkout, so check out the tag first. The command fails when the game reports another version. Without it the package shows what `git describe` says; one with a commit in that name never updates itself.
- **Recorded games for macOS** are played with the program that the release job built. The compiler is the same one everywhere, but the linker and the SDK come from Xcode, and GitHub's image and a Mac at home can have different ones.
- **To add a package:** a configure and a build preset `release-<system>-<processor>`, `cmake/launch/release/<system>.cmake` with `scfa_release_pack`, its column in [`released.cmake`](../../cmake/settings/released.cmake), and a job in the workflow that calls the command.
- **Guard.** [`ReleaseRules.cpp`](../../tests/launch/ReleaseRules.cpp) fails when a workflow or a script builds a released game in another way, or leaves out one of these looks.

## Settings you may change

Give a CMake option once to `build`, as in `scfa build release -DSCFA_UI_TEXTURES=OFF`; the build folder keeps it. A variable of the environment holds for one run, or for all when your shell sets it.

| Setting | Default | What for | Change it when | Price |
|---|---|---|---|---|
| `SCFA_CACHE_DIR`, option or variable | the system's folder for caches, see [Shared cache](../reference/SWITCHES.md#shared-cache) | downloads and slow steps that all checkouts share | another disk is larger or faster | `OFF` shares nothing: every checkout downloads and makes all of it again |
| `SCFA_COMPILER_CACHE`, option | `OFF`; `ON` in the presets of the commands | the same objects without compiling them again, through [ccache](../reference/SWITCHES.md#compiler-cache) | you look for a fault of the cache itself | without it every checkout compiles everything |
| `SCFA_UI_TEXTURES`, option | `AUTO` | the pictures of _Updated UI visuals_ | `ON` to have the configure stop when something for them is missing, `OFF` to leave them out | `OFF`: the game has none to show |
| `SCFA_PCH`, option | `ENGINE` | the precompiled header of the engine's sources | `STD` or `OFF` to find a source that lacks an `#include` | the build takes longer |
| `SCFA_SIM_ALONE`, option, Windows | `OFF` | a build folder for `headless` and the server alone: they compile the sources they link and not the client's too | you work on the server or the simulation and do not need the game from that folder. Give it to a folder of its own (`cmake --preset <name> -B build/<folder> -DSCFA_SIM_ALONE=ON`), and compare that folder with a usual one before you trust it: `scfa check --plan --same <usual folder>=<folder>` | that folder does not build the game, and no command or workflow uses it yet |
| `SCFA_PROFILE`, `SCFA_PGO_PROFILE`, options | on in the presets of games; the file is chosen by itself | a faster game, optimized with counts of recorded games: [which file a build takes](../reference/SWITCHES.md#your-own-profile) | `-DSCFA_PGO_PROFILE=<file>` to compare two profiles, `-DSCFA_PROFILE=OFF` to measure without | without one the game is slower |
| `SCFA_THINLTO`, `SCFA_WHOLE_PROGRAM_VTABLES`, options | on in the presets of games, off in those of tests | optimizing across files in the linker, and direct virtual calls: [what a released game is built with](../reference/SWITCHES.md#headless) | to measure what each brings; tests have ThinLTO off, because each of the many test programs would compile the engine again | `ON`: a longer link. `OFF`: a slower game |
| `SCFA_WARNINGS_AS_ERRORS`, option | `ON` | a warning of the compiler in the engine's own code, or of the linker, stops the build | `OFF` for a compiler newer than the workflows', whose new warnings nobody has settled yet; the game stays the same | a warning that nobody reads; `scfa package` refuses it |
| `SCFA_LLVM_ROOT`, `SCFA_MSVC_TOOLS_DIR`, `SCFA_WINSDK_DIR`, `SCFA_WINSDK_VERSION`, options | found on the computer | the tools on Windows | several versions are installed | none |
| `SCFA_DATA_DIR`, `SCFA_VAULT_PATH`, variables | FAF's own folders | game files, maps and mods | they lie elsewhere | none |

`SCFA_ASAN`, `SCFA_TSAN`, `SCFA_COVERAGE`, `SCFA_ENABLE_TRACY` and `SCFA_LINE_TABLES_ONLY` are switches of whole builds: take the command, `test memory`, `test races` or `test coverage`, or `build.ps1 -Profile` for Tracy.

## Settings

Every option of the compiler and the linker is a row in [`cmake/settings`](../../cmake/settings). A build takes its options from there and, before it compiles anything, looks whether its own commands have them. So an option cannot reach one system and be forgotten on another.

| File | What its rows are for |
|---|---|
| [`exact.cmake`](../../cmake/settings/exact.cmake) | every computer computes the same simulation |
| [`fast.cmake`](../../cmake/settings/fast.cmake) | speed: optimization, the profile, ThinLTO, direct calls, what the linker drops and folds |
| [`strict.cmake`](../../cmake/settings/strict.cmake) | which mistakes stop a build |
| [`compatible.cmake`](../../cmake/settings/compatible.cmake), [`language.cmake`](../../cmake/settings/language.cmake) | the oldest systems, and how the source is read |
| [`diagnose.cmake`](../../cmake/settings/diagnose.cmake) | builds that look for faults |
| [`never.cmake`](../../cmake/settings/never.cmake) | what no build may have, and which kinds of options need a row of their own |
| [`released.cmake`](../../cmake/settings/released.cmake) | what a game for people has to have |
| [`modes.cmake`](../../cmake/settings/modes.cmake) | what a build is for, and the switches that follow: `SCFA_MODE` |
| [`support.cmake`](../../cmake/settings/support.cmake), [`processors.cmake`](../../cmake/settings/processors.cmake), [`dimensions.cmake`](../../cmake/settings/dimensions.cmake) | the systems, processors and compilers that there are. Windows x86 is `LEGACY`: it gets every option that is possible there, and no processor rows of its own |

This prints what a build gets, each option with its row:

```
cmake -DSYSTEM=linux -DARCH=x64 -DMODE=play -P cmake/ScfaSettings.cmake
```

A row looks like this. `WHEN` names the switches that it needs; `FOR` says who gets it:

```cmake
scfa_setting(fold-equal link "equal functions are one" FOR everything WHEN OPTIMIZED UNLESS CALL_HASH LINE_COUNTS
  WINDOWS /OPT:ICF
  LINUX -Wl,--icf=safe
  MACOS "-- Apple's linker does it by itself (<link>)"
  ANDROID -Wl,--icf=safe)
```

- The condition before an option is a value of `dimensions.cmake`, or several, as `WINDOWS+X86`. The one that names the most values decides. Two that are as good as each other are an error, so the order in a file means nothing.
- Every system that is built needs an answer: an option, or `"-- <reason>"`. In `fast.cmake` a reason is a fact, with the place where it was seen in brackets: what is possible is on.

**To add**

| What | How |
|---|---|
| a setting | a row in the file that fits. An option that depends on the build, as a path, is a placeholder: `<profile>`, `<profile-names>`, `<source>` |
| a system or an architecture | its value in `dimensions.cmake`, its pairs in `support.cmake`. The next configure names each row without an answer for it |
| a processor | a row in `processors.cmake` ([below](#processors)) |
| something that a build is for | its value in `dimensions.cmake`, its row in `modes.cmake`, and a preset with `SCFA_MODE` |

Options in another build file stop `scfa check`. The few that cannot be rows, as those of a toolchain file, are listed with their reasons in [`OptimizeRules.cpp`](../../tests/launch/OptimizeRules.cpp).

**What each configure tries** ([`ScfaTrySettings.cmake`](../../cmake/ScfaTrySettings.cmake), a fraction of a second, again only when an option or the compiler changed):

- Your compiler and linker take every option without a warning. Else configure stops and names the row and its file.
- In an optimized game the options do what they are for. Small files in [`cmake/try`](../../cmake/try) have a virtual call with one target and a function that nobody calls: the call has to become a direct one, the function has to be gone. It also builds them without the row `direct-calls`, and stops when it sees no difference then.
- In an optimized game the static initializers run in the order of the link: the simulation registers its types and functions before the client asks for them, in the same order on each system. Two more files are linked in one order and in the other, and configure stops when the initializers do not follow.

[`EffectRules.cpp`](../../tests/launch/EffectRules.cpp) keeps them in place (`EffectRules.TheSettingsAreTriedAtEachConfigure`).

**Conclusion:** the rows are the only place for an option ([the rule](../rules/every-build-setting-stands-in-cmake-settings.md)), and the build tells you what is missing.

### Processors

`-DSCFA_PROCESSOR=<row>` builds the game for newer processors. Such a game does not start on older ones, so the default is the first row of each architecture, which starts everywhere.

- `scfa play release` recognises the processor of your computer and takes the highest row that recorded games have proved. `scfa health` names what it recognised.
- A new row begins as `PROVED "-- <reason>"`. It is not released, and `play` does not take it. It becomes `PROVED yes` when the recorded games, built for it and played on such a processor, give equal results.
- No row brings back the operation that multiplies and adds at once: every configure compiles a product and a sum for the chosen row and stops when they became one.
- A row above the first has no numbers for its gain, since nobody has measured them.

## Settings nobody changes

[No compiler option may change simulation results](../rules/no-compiler-option-may-change-simulation-results.md), so these are fixed for everybody:

| What | Where | Why |
|---|---|---|
| no `-march`, `-mfma`, `-mavx`, `/arch` but the one of a [processor](#processors), no `-ffast-math`, `-Ofast` and contraction | [`never.cmake`](../../cmake/settings/never.cmake), [`exact.cmake`](../../cmake/settings/exact.cmake); every build stops at one of them, on each system | the compiler or the processor would compute other bits |
| the compiler, its version and the C library of Linux | [`cmake/settings/tools.cmake`](../../cmake/settings/tools.cmake) | the math of the library and the code of the compiler reach the simulation. A build takes each from its `RELEASE` on; a release takes the one of `RELEASE` |
| `SCFA_FLOWFIELD_PATHING` | [`CMakeLists.txt`](../../CMakeLists.txt) | it decides which code of the simulation is built |

How one changes such a setting stands in that rule.

**Conclusion:** the first table is yours, the second belongs to all players together.
