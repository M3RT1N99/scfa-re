# Contributing

Thanks for helping. This engine has one job above all others: play every game exactly like the retail `ForgedAlliance.exe`, so our players can share games and replays with retail players and with each other. Most review comments come back to that, so please read [Sim parity](#sim-parity-the-rule-that-decides-most-reviews) before you start.

## Before you start

- For anything bigger than a small fix, open an issue first (or comment on one) and say what you plan to do. A short plan saves a rewrite.
- Say when you start, so nobody else does the same work: comment "working on this" on the issue, or open a draft PR early. Check open issues and draft PRs before you begin. If you stop, say so, so someone else can take it over.
- One topic per pull request. A bug fix, a refactor and a new switch are three PRs.
- The engine is licensed under `AGPL-3.0-or-later` ([LEGAL.md](LEGAL.md)). A pull request gives your change under that license and lets the maintainer license it under another free or open-source license later ([Contributions](LEGAL.md#contributions)). Code from another project says where it comes from and under which license.
- The checks in `.github/workflows` run only in Draiget/scfa-re: in a fork they are skipped, so a fork's pushes use none of its Actions minutes and need none of this repository's secrets. A pull request here runs them.
- Build and run it yourself, on x64 and x86: [Build](README.md#build). `.\build.ps1 -Arch both` builds both. A pull request whose description says it was not built, or not run, is closed without review.

## Build, test and check with the commands

**New here?** [docs/development/DEVELOPING.md](docs/development/DEVELOPING.md) goes from nothing to your first pull request, with the shortest command for each kind of change.

This holds for people and for AI agents alike: wherever [`scfa`](README.md#one-command-for-each-task) has a command for it, build, test and check with that one and not with a command line of your own, so that the settings, the shared cache and the number of jobs are those that were tested. `scfa help` lists the commands with their purpose, and `scfa help <command>` explains one. A script or an agent gets a short output that names the log with the rest. Run `scfa check` before you open a pull request: it runs what the workflows run, as far as your system can, and names what it left out. For what no command does, such as x86, the guides give the lines.

[docs/development/BUILDING.md](docs/development/BUILDING.md) has the settings of a build: which you may change, and which nobody may.

To add to them: [a new command](docs/rules/one-command-does-each-task.md), [a new check](#how-to-connect-a-check), [the names of a new command](#code-format), and [why the commands are as they are](docs/development/COMMANDS.md).

## Rules

One file in [`docs/rules`](docs/rules) for each, and **its name is the rule**, so that people, tools and AI assistants know the rules from the list of files. Inside: why, how, an example, what guards it, and the way to an exception.

- **[Every fact has one source of truth](docs/rules/every-fact-has-one-source-of-truth.md)**: the main rule. Many of the others apply it.
- [A change to a check needs a maintainer](docs/rules/a-change-to-a-check-needs-a-maintainer.md)
- [A command deletes for good](docs/rules/a-command-deletes-for-good.md)
- [A command says what it does and guesses nothing](docs/rules/a-command-says-what-it-does-and-guesses-nothing.md)
- [A program prints only what one acts on](docs/rules/a-program-prints-only-what-one-acts-on.md)
- [A rule file is named by its rule](docs/rules/a-rule-file-is-named-by-its-rule.md)
- [A rule is short, structured and linked](docs/rules/a-rule-is-short-structured-and-linked.md)
- [A test is seen failing before it counts](docs/rules/a-test-is-seen-failing-before-it-counts.md)
- [A version is a minimum](docs/rules/a-version-is-a-minimum.md)
- [A warning stops the build](docs/rules/a-warning-stops-the-build.md)
- [Every build setting stands in `cmake/settings`](docs/rules/every-build-setting-stands-in-cmake-settings.md)
- [Every command serves every system or says why](docs/rules/every-command-serves-every-system-or-says-why.md)
- [Every gain stays and the cause is cured](docs/rules/every-gain-stays-and-the-cause-is-cured.md)
- [Every possible optimization is on by default](docs/rules/every-possible-optimization-is-on-by-default.md)
- [Every program fails early, loudly and never stalls](docs/rules/every-program-fails-early-loudly-and-never-stalls.md)
- [Every raise brings its new abilities](docs/rules/every-raise-brings-its-new-abilities.md)
- [Every script passes its linter](docs/rules/every-script-passes-its-linter.md)
- **[Every version stands in one file](docs/rules/every-version-stands-in-one-file.md)**: `cmake/settings/tools.cmake`, for tools, libraries, images and SDKs.
- [No compiler option may change simulation results](docs/rules/no-compiler-option-may-change-simulation-results.md)
- **[One command does each task](docs/rules/one-command-does-each-task.md)**: where a new command goes, and what refuses a second way.
- [Released games are built by the package command](docs/rules/released-games-are-built-by-the-package-command.md)
- [The best design comes before a trade](docs/rules/the-best-design-comes-before-a-trade.md)
- [Workflows take versions and settings from their source](docs/rules/workflows-take-versions-and-settings-from-their-source.md)

## What every pull request needs

Reviewing a change means checking it, and the maintainers can't test every pull request from scratch. So every pull request brings its own proof:

1. **Evidence for every change.** The template's **Evidence** section says, for each change, what shows the problem and what shows the change fixes it: a replay ID and the beat it goes wrong at, log lines, a crash stack, before/after screenshots or a video for UI and rendering, the test that covers it. A change with no evidence behind it is taken out of the PR or the PR is closed. "Should work" is not evidence.
2. **Replays on x64 and x86, for sim code only.** A pull request that touches code the sim runs, shared containers included, plays the core set from [docs/development/PR_REPLAY_CHECK.md](docs/development/PR_REPLAY_CHECK.md) on both architectures and lists every replay in the **Testing** table, failures included ([Sim parity](#sim-parity-the-rule-that-decides-most-reviews), rule 5). The `PR sim impact` check fails with fewer than 3 different replays on x64 or on x86. Everything else needs no replays: UI and its Lua, rendering, audio, movies, lobby and network, replay controls, tools, build files, documentation. Its proof is the Evidence section. One build change does need them: another compiler version or other optimisation, floating-point or CPU options, as they change the machine code of the simulation.

## Sim parity: the rule that decides most reviews

Supreme Commander runs in lockstep. Every player's machine runs the whole simulation and only the players' commands travel over the network. If one machine computes anything differently, even one bit, that game desyncs. A replay is the same thing: the recorded commands are played into the sim again, and it must reach the same checksums.

Code under `src/moho/{sim,unit,ai,entity,command,collision,path,projectile,vision,script,math}/`, `src/lua/` and `src/legacy/math/` runs in the sim, and so do the shared containers and the sim Lua under `data/scfa/`. For that code:

1. **Same behaviour as retail, unless it is gated.** A refactor, a crash fix or a performance change must leave every checksum identical. A deliberate gameplay change must be off for retail games and replays, gated on `sim_FafGameVersion`, and the PR says how.
2. **A switch never changes what the sim computes.** Every performance switch gives the same checksums whether it is on or off ([docs/reference/SWITCHES.md](docs/reference/SWITCHES.md)). A setting that changes the result is a gameplay change, not a switch: rule 1 applies.
3. **No new sim setting that changes the result.** A sim console variable or sim command (`TSimConVar`, `CSimConFunc`, a `DoSimCommand` alias) goes to every player through the command stream and into the replay. Debug tools that only draw or print are fine, as long as they are registered cheat-only (`allowWithoutCheats = false`). Anything that changes sim state through one needs the maintainer's agreement before you write it.
4. **Nothing local reaches the sim.** Thread count, frame rate, wall-clock time, hardware, file timestamps, UI state and local console variables must not change what the sim computes.
5. **Prove it with replays.** Play the core set from [docs/development/PR_REPLAY_CHECK.md](docs/development/PR_REPLAY_CHECK.md) on x64 and on x86 (the extended set too for pathfinding, formations, x87 math, AI-facing engine functions or sim threading) and list every replay in the PR, failures included. How parity is measured: [docs/development/RETAIL_REPLAY_PARITY.md](docs/development/RETAIL_REPLAY_PARITY.md).

A PR that ticks "Sim behaviour changes" or "Not sure", or that adds a sim console variable or sim command, gets the **`parity: at risk`** label automatically. It is not merged until the maintainer has signed off on why it cannot desync a game or a replay; they remove the label when it is settled.

UI, rendering, audio and movies are not in the sim and can change freely, but a change to what the original game did should say so (the reviewer adds `retail divergence`).

## Features that need other players on our engine

A feature that only works when other players run our engine asks one shared announcement. Don't add another way to detect our builds, or a new message type: [docs/modding/PEER_FEATURES.md](docs/modding/PEER_FEATURES.md) says how to add it.

## Working on engine code

The original game's behaviour is the reference: what players see, and what replays and multiplayer games show (the parity rules above).

- Containers use the project's types (`fa::vector`, `fa::string`, `scfa::` containers). Struct layouts are free to change: a `static_assert` on a size or offset belongs only where a format depends on it (shader constant buffers, network packets, file headers).
- Use named fields and real virtual calls, not pointer arithmetic or offsets (`*(int*)(p + 0x78)`).
- No stub or placeholder functions.

## Code format

New names use `scfa`, not `faf`: C++ names, files and folders, CMake options and targets, environment variables, console switches, Lua functions and settings keys. `faf` stays only where a name means Forged Alliance Forever's own services, files or Lua API (`faforever.com`, `init_faf.lua`, `GpgNetSend`). Every new C or C++ file starts with the two-line project header the others carry.

What people start or install carries the project's name, `scfa`. The launch commands (`scfa help`) name their parts so:

| Part | Name | Example |
|---|---|---|
| A command | one plain word in lower case that says what you get; a narrower kind of it is a second word | `test`, `test races` |
| Its files | the same words in the folder of each layer | `cmake/launch/commands/test/races.cmake`, `launch/macos/test-races.command` |
| A system | `macos`, `linux`, `windows` or `android` | `launch/macos` |
| A preset | `<system>-<architecture>-<profile>` | `macos-arm64-play` |

A guide names the command wherever one does the task, so that everyone builds with the same settings and the shared cache. A build by hand stays only where no command does the same, and the guide says so. `scfa check check-files` finds the others, and so does the workflow of that name.

C and C++ code under `src/`, `tests/` and `tools/` is formatted with the repository's [.clang-format](.clang-format), in the release that `ALL clang-format` of [`cmake/settings/tools.cmake`](cmake/settings/tools.cmake) names: each release formats some lines in another way. The `Format` check fails a pull request when a line it adds or changes is not formatted. Lines the PR doesn't touch are not checked, so older code is not a reason to reformat whole files.

Before pushing, format the lines your branch changes and commit the result:

```sh
scfa format
```

It fetches that clang-format by its digest, once, and leaves the one of your computer alone. New files are included once `git add` knows them.

### Language level

The code is C++23. Each system compiles it with the standard library of its own compiler, in the versions of [`tools.cmake`](cmake/settings/tools.cmake): Microsoft's on Windows, libc++ on Linux, macOS and Android, which has less of the C++23 library. Use only what all have; the jobs of the others fail otherwise.

Prefer the C++23 spelling where it fits:

- `s.contains(x)`, `s.starts_with(x)`, `s.ends_with(x)` on strings (`fa::string` has them too) and `map.contains(key)`, not `find` compared with `npos` or `end()`.
- `std::to_underlying(e)` for an enum's integer value, `std::byteswap` for a byte swap, `0uz` for a `std::size_t` literal, `#elifdef` / `#elifndef`.
- `static` call operators on function objects without state (hashers, comparators, deleters).
- An explicit object parameter (`template <class Self> auto& Get(this Self& self)`) instead of a const and a mutable copy of the same method, or a CRTP base.
- A function that can fail returns `std::expected<T, std::string>` (`std::expected<void, std::string>` when there is no value), not a `bool` and an error out-parameter: the engine's own code does this throughout. Success text that the old message parameter also carried goes in the value (`std::expected<std::string, std::string>`). `std::optional`'s `and_then`, `transform` and `or_else`. `std::ranges::to`. `if consteval`.

[libc++'s status page](https://libcxx.llvm.org/Status/Cxx23.html) says which release brought what. No release has `std::move_only_function`, `std::generator`, `std::stacktrace`, `std::spanstream` and `views::chunk` yet. The NDK's and Xcode's libc++ is older than the one for Linux: `views::zip`, `views::enumerate`, `views::stride` and `std::ranges::fold_left` came late and may lack there.

Keep `SCFA_UNREACHABLE`, which reports an error and carries on. For a point no input can reach, such as the end of a switch that returns for every value of an enum the engine itself produces, use `SCFA_UNREACHABLE()` (`scfa/core/utils/Unreachable.h`): `std::unreachable()` in release builds, a report and an abort otherwise. Never use it where the value can come from a replay, the network, Lua or a file.

### Platform guards

Platform code tests the macros in [src/platform/PlatformDefines.h](src/platform/PlatformDefines.h), never the compilers' own (`_WIN32`, `__linux__`, `__ANDROID__`, `__APPLE__`): `#if SCFA_PLATFORM_WINDOWS` and `#if SCFA_PLATFORM_POSIX`. Code that every POSIX system shares (the SDL window layer, `src/platform/posix/`, sockets, threads) tests `SCFA_PLATFORM_POSIX`, so the macOS port gets it too. `SCFA_PLATFORM_LINUX`, `SCFA_PLATFORM_MACOS` and `SCFA_PLATFORM_ANDROID` (Android, which is Linux to the other macros: what its C library, bionic, has or lacks) are only for something one system has, named in a comment on the same line: `#if SCFA_PLATFORM_LINUX // MSG_NOSIGNAL; macOS sets SO_NOSIGPIPE`. The `platform-macros` check fails a pull request that adds a line breaking this; run it before pushing with `python .github/scripts/platform_macros.py --diff origin/master HEAD`.

## Writing tests

Use **GoogleTest (GTest)** for all unit and integration tests. Do not roll custom or ad-hoc test harnesses (such as custom `Check` loops, hand-rolled `gFailures` counters, or manual `main()` runners).

- **Standard assertions and fixtures**: Use standard GTest macros (`TEST`, `TEST_F`, `EXPECT_TRUE`, `EXPECT_EQ`, `ASSERT_TRUE`, etc.). They provide structured output, accurate failure source locations, and automatic failure propagation.
- **Entry point**: Link against `gtest_main` whenever the test executable does not require special command-line handling. If custom CLI arguments are required (e.g. data file paths or flags), call `::testing::InitGoogleTest(&argc, argv)` and return `RUN_ALL_TESTS()` from `main()`.
- **CMake & CTest integration**:
  - Link test executables against `gtest` or `gtest_main` (`target_link_libraries(<target> PRIVATE ... gtest_main)`).
  - Register the executable with `add_test(NAME <name> COMMAND <target>)`.
  - Set IDE grouping: `set_target_properties(<target> PROPERTIES FOLDER "Tests/<Subgroup>")`.
  - Label tests for CTest selection: `set_tests_properties(<name> PROPERTIES LABELS "<Label>")`.
  - The `scfa_tests` target builds every executable of the engine build that links `gtest` or `gtest_main` ([cmake/ScfaTests.cmake](cmake/ScfaTests.cmake)), so a new test needs no list entry. Standalone test projects such as `tests/particles/upload_host` are built on their own.
- **Existing tests group**: All existing test suites converted from custom harnesses belong to the `Existing` group (suite names prefixed with `Existing_`, CTest label `Existing`, CMake folder `Tests/Existing`, and grouped under the `existing_tests` custom build target). New tests should define clear suite names for their module without the `Existing_` prefix.
- **Running tests** ([all commands](README.md#one-command-for-each-task)):
  | Command | Builds and runs |
  |---|---|
  | `scfa test dev` | every test, while you work |
  | `scfa test release` | every test, before the pull request; `scfa check` runs it too |
  | `scfa test dev -R sim_math` | the tests whose name matches |
  | `scfa test dev -L Existing` | the existing group |

  For one case of a program, start the program from the build folder after that:
  ```powershell
  .\build\windows-x64-test\tests\scfa_net_tests.exe --gtest_filter=Existing_NetRobustness.LuaValidValues
  ```
- **Client fixes come with a test**: when a fix has logic that can run without a window or a GPU (coordinate conversion, a resize queue, a path or prefs rule), move that logic into a function or small class that a test can call without the window. The `Linux client` check builds the Linux client and every test program, and runs ctest, on each pull request that changes code or build files.
- **Coverage**: `scfa test coverage` builds with llvm-cov counters ([cmake/settings/diagnose.cmake](cmake/settings/diagnose.cmake)), runs every test and writes a per-file and per-folder line coverage report of `src/` to `tmp/coverage/`.

### How to connect a check

Before a push, `scfa check` runs what the workflows of a pull request run on GitHub. For "passed" to be true, it has to know every one of them. A workflow that it does not know, or a part that is left out without a word, comes back as GitHub's red cross, after the author was told that all is well. So every workflow in `.github/workflows` that a pull request starts has a file of the same name in [`cmake/launch/checks`](cmake/launch/checks), added in the same pull request as the workflow. The workflow [`check-files.yml`](.github/workflows/check-files.yml) fails without it and says which file to create.

The file says what it needs, then runs the workflow's own commands. This one belongs to a workflow `example.yml`:

```cmake
# What it looks for, in one sentence.
scfa_check_needs(SYSTEM linux PROGRAMS go)
scfa_check_run(python3 tools/example.py --check)
```

- **`scfa_check_needs`** names what a computer must have for the commands after it: a system, a processor, programs, the Android NDK, the text of the pull request. Where something is missing, `check` says at its end what did not run, why, and how to install it. It never counts that part as passed. All needs are explained above that function in [`check.cmake`](cmake/launch/commands/check.cmake).
- **`scfa_check_run`** runs a command, `scfa_check_step` one without which the next ones mean nothing. The words have to be those of the workflow, options included. Only the folder of a build, the number of jobs and a limit of time may differ.
- **`scfa_check_configure`** and **`scfa_check_build`** do what `cmake --preset` and `cmake --build --preset` do in the workflow, in a build folder of the part, `SCFA_CHECK_BUILD`.
- **What `check` does not run** has to be named with some words of the command: `scfa_check_setup("<words>")` for one that only makes GitHub's computer ready, `scfa_check_only_on_github("<reason>" "<words>")` for one that can run only there, or without words for a whole workflow. Words that are a whole command stand for that one alone.
- **Nothing else** may stand in the file, no `if` and no `return`: they could leave something out without a word. When a part starts is read from the workflow's `paths`. `check` has no list of its parts.

**Two guards watch each other.** `check-files.yml` runs [`check-files.cmake`](cmake/launch/check-files.cmake), in seconds and without a build. It fails for a workflow without a file, a file without its workflow, a command that only one of the two has, a need that is not named before the command, and when the tests of `tests/launch` no longer run for each pull request. [`CheckRules.cpp`](tests/launch/CheckRules.cpp) in those tests fails when `check-files.yml` is gone, switched off or no longer starts for each pull request. It has no list of paths, because the rules read files everywhere, and a rule whose file is missing in such a list never says anything. Both prove themselves: they take the files that are there, plant one mistake after the other in memory, and expect each to be found.

**To change this rule on purpose,** change both guards and this section in one pull request, and say in its text what tells an author from then on that a workflow is not connected.

## Commits and pull request titles

Commit titles and PR titles follow [Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/). PRs are squash-merged and the PR's title becomes the commit title, so a CI check (`Commit titles`) checks that title and leaves the titles of a PR's commits free. A PR with one commit is the exception: the merge uses that commit's title, so it is checked too. Every commit on `master` is checked, and no commit in a PR may carry an AI or bot attribution line, because a squash copies commit messages into the merged one.

```
<type>(<scope>): <what is true after this change>
```

| Type | For |
|---|---|
| `feat` | new behaviour or feature |
| `fix` | bug fix, including behaviour brought back in line with the original game |
| `perf` | performance change (behind a switch, see rule 2 above) |
| `refactor` | restructuring with no behaviour change |
| `test` | tests, scenarios, replay tooling |
| `docs` | documentation only |
| `build` | CMake, dependencies, build and release scripts |
| `ci` | GitHub workflows and their scripts |
| `chore` | anything else that does not change the engine |
| `revert` | reverts an earlier commit |

Rules the check enforces:

- The type is one of those above, in lowercase.
- `feat`, `fix`, `perf`, `refactor` and `test` need a scope: the area the change touches, in lowercase (`ui`, `sim`, `render`, `d3d12`, `audio`, `lua`, `net`, `replay`, `range-rings`, ...). Several are separated by commas: `perf(d3d12,vulkan)`. The scope is optional for the other types.
- One space after the colon; the title does not end with a full stop; at most 150 characters.
- A `!` after the scope marks a breaking change, e.g. a changed save or replay format: `feat(replay)!: ...`.
- In a commit message, a blank line separates the title from the body.
- No AI or bot `Co-authored-by:` lines and no "Generated with ..." lines. Commits are authored by the people who submit them.
- A `fixup!` or `squash!` title is refused wherever a title is checked. Merge commits and git's own `Revert "..."` titles are accepted as they are.

Write the title as what is now true, not as an instruction, and put the issue number at the end:

```
fix(ui): command feedback blips show when the camera is zoomed out (#25)
perf(sim): recon blips refresh per army on sim workers
feat(lua): GetDepositsAroundPoint in the UI state
docs(switches): sim_Workers takes effect on the next dispatch
```

The body says why, and for a fix to match the original game, what shows the difference: a replay and the beat, a log, a side-by-side comparison. Check your titles before pushing (with Node.js, from `RELEASE` of [`tools.cmake`](cmake/settings/tools.cmake) on):

```powershell
node .github/scripts/commit-lint.js --range origin/master..HEAD
node .github/scripts/commit-lint.js "fix(ui): my title"
```

To check every commit as you make it, call `node .github/scripts/commit-lint.js --file "$1"` from a `commit-msg` hook.

Commits made before this rule use an older `Area: sentence` style; they stay as they are.

### Player notes

Each release carries short notes for players, which FAF Develop's lobby changelog shows. They come from `Player-Note:` lines in the commit messages since the previous release (`tools/release/nightly_notes.py`). A `feat`, `fix` or `perf` commit that changes `src/` or `data/` ends with one:

```
fix(render): shadows no longer flicker when zooming out

Player-Note: Shadows no longer flicker when you zoom out.
```

Write one when players will notice the change in the game: what they see or hear, the UI or controls, how units and the game behave, multiplayer and connections, a crash or desync that no longer happens, or a speed-up they can feel. One plain sentence, without file, function or switch names. When players won't notice it (a refactor, logging, a change behind a switch that is off by default), write `Player-Note: none`, which the release leaves out. Other commit types need no line.

The [changelog](docs/changelog/README.md) lists each note with a type: **new** for a `feat` commit, **fixed** for a `fix`, **faster** for a `perf`. When that says it wrong, open the note with the type in brackets: `Player-Note: [changed] Queue editing is off until you turn it on in Options.` or `Player-Note: [removed] ...`. A change that people who write mods or Lua will notice (a new or changed engine function, a console variable, a file format) gets an `Api-Note:` line the same way, with the names in it; the changelog lists these under "Lua API and mods".

## Pull requests

- Fill in the template ([.github/pull_request_template.md](.github/pull_request_template.md)), especially **Evidence**, **Sim impact** (tick exactly one box) and **Testing** (for sim code, the replays you played on x64 and x86). The `PR sim impact` check fails without them ([What every pull request needs](#what-every-pull-request-needs)).
- Most labels are set automatically from the template, the changed files and the diff: `sim: ...`, `area: ...`, `parity: at risk`, `recovery`, `needs template`, `needs replay check`, `merge conflict`. A label a maintainer sets or removes by hand is left alone.
- Say what you could not test. "Not tested on x86" is useful; silence is not.
- Keep the PR up to date with `master` and resolve conflicts yourself.

## Reporting bugs

Open an issue with what you did, what happened, what retail does instead, the build (x86/x64, renderer) and, if you can, a replay ID or a short video. For a desync, the replay ID and the beat it desyncs at are the most useful things you can give.
