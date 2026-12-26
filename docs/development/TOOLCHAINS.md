# Toolchains

Every version stands once, in [`cmake/settings/tools.cmake`](../../cmake/settings/tools.cmake): one row for each tool and system (`scfa_tool`), each library (`scfa_library`) and each image of a server (`scfa_image`). Everything else reads it there ([the rule](../rules/every-version-stands-in-one-file.md)).

**Why:** all players of a game have to compute the same simulation, so a release, its checks and a rebuilt commit need the same compiler and C library. Before, the versions stood in more than twenty files, and nothing compared the copies ([#825](https://github.com/Draiget/scfa-re/issues/825), [#872](https://github.com/Draiget/scfa-re/issues/872)).

## What a row says

| Word | Meaning |
|---|---|
| `RELEASE` | what the workflows download, a release is built with and each build needs at least. [Each newer one is right](../rules/a-version-is-a-minimum.md) |
| `FREE` or `PROOF` | how the row may go up: freely, or with what a raise has to show. [What a raise has to prove](#what-a-raise-has-to-prove) |
| `NEWEST` | where the look of each night asks for the newest one |
| `NOTES` | where its maker tells what is new, when that is not GitHub's page of releases |
| `HELD` | what keeps the row from the newest one today, or why nobody asks |
| `SHA256` | the digest of what is downloaded, for each platform; `pypi-<platform>` for a package of Python; `any` or a name of its own for a library |
| `LICENSE`, `FOR` | a library's licence, and what it does here |
| `URL`, `MIRROR`, `FOLDER`, `FILE` | where a library or a tool comes from, with `<release>` in place of the version; a tool's `FOLDER` is the one of its program |
| `PATCH` | a file of [`dependencies/patches`](../../dependencies/patches), applied in the order of the lines |
| `TAG` | the project's tag of the release, when neither `URL` nor `SUBMODULE` is the project itself: [known vulnerabilities](#known-vulnerabilities) are looked up by it |
| `UNASKED` | why nobody asks for its known vulnerabilities |
| `JUDGED` | the ids of known vulnerabilities that do not reach us, with the reason |
| `SUBMODULE`, `COMMIT` | the folder and the commit that Git has for it, in place of an address |

## Who reads it

| Reader | How | What it does with it |
|---|---|---|
| the toolchain files, `ccache`, the linters, `format` | `scfa_tool_of` in [`ScfaTools.cmake`](../../cmake/ScfaTools.cmake) | configure refuses a compiler, glibc or NDK that is older than `RELEASE` |
| [`ScfaDependencies.cmake`](../../cmake/ScfaDependencies.cmake) and others that fetch a library | `scfa_library_of` in [`ScfaTools.cmake`](../../cmake/ScfaTools.cmake) | fetches, compares the digest, unpacks and patches |
| [the Android app](../../android/app/build.gradle.kts), [`map_java.py`](../../android/map_java.py), [`website.py`](../../tools/docs/website.py) | read the row as text | the SDK, Java, and the library that draws diagrams |
| [`tools/linux/toolchain.sh`](../../tools/linux/toolchain.sh) | read the row as text | installs what is missing or too old |
| the workflows | the actions in [`.github/actions`](../../.github/actions) | install what a build needs and name the caches |
| a script | `cmake "-DTOOL=LINUX llvm RELEASE" -P cmake/ScfaTools.cmake` | prints one value |

### The tools of a workflow

**A job uses no CMake, Ninja, ccache or Python that GitHub's computer brings.** That one is older, and it changes from one day to the next. [`ScfaJobTools.cmake`](../../cmake/ScfaJobTools.cmake) installs those of the rows, as `scfa` does on a contributor's computer, prints which ones the job then finds, and stops when one is older than `RELEASE`. In a container [`toolchain.sh`](../../tools/linux/toolchain.sh) does the same. The CMake of the computer runs this first step, and nothing else.

Git, `gh`, `jq`, `curl`, Docker, `zstd` and the shells come with GitHub's computer or from the archive of its system. Nothing that a build makes depends on them.

| Action | Gives a job |
|---|---|
| [`tools`](../../.github/actions/tools/action.yml) | CMake and Ninja, ccache if it asks, LLVM for a Mac if it asks, and the versions as outputs. It chooses no Xcode: the configure takes one with the SDK of the row `MACOS sdk`, by [`ScfaXcode.cmake`](../../cmake/ScfaXcode.cmake), or stops |
| [`python`](../../.github/actions/python/action.yml) | what `tools` gives, Python, and packages in the versions of the file |
| [`windows-build`](../../.github/actions/windows-build/action.yml) | LLVM, checked against its digest, what `python` gives, and the downloads in the cache |
| [`android-build`](../../.github/actions/android-build/action.yml) | the NDK, and what `python` gives |

- **`uses: $/.github/actions/<name>`** takes the action from [the workflow's own commit](https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax#jobsjob_idstepsuses), not from the checkout.
- **Replay check and Nightly release build other commits** and pass `commit:`, so that each is built with its own versions. Its file is read as text and never run: these jobs have rights that the commit's author does not have.
- **Nightly release needs `scfa` in that commit,** which makes its packages. An older one is not built.
- **What GitHub reads before any file** is a copy in the workflow: the label of a runner, the image of a container, the default of an input. A test compares each copy with its row.
- **Actions and packages with a lock file** are raised by [Dependabot](../../.github/dependabot.yml), one pull request a week for each kind.

## An older tool is replaced by itself

A raise of a row reaches everybody with the next pull, and stops nobody: before its work each command of `scfa` looks whether a tool is older than its row, fetches that one with a line that says so, and goes on.

```mermaid
flowchart LR
  C["scfa play, build, test, ..."] --> L{"Is the tool of the row<br>in the shared cache?"}
  L -- yes --> G[The command goes on with it]
  L -- no --> O{"Is this computer's own<br>new enough?"}
  O -- yes --> G
  O -- no --> F["Fetch it, compare the digest,<br>start it once"]
  F --> G
  F -- "no network, other bytes" --> S[Stop, and say what is needed]
```

[`ScfaBringTools.cmake`](../../cmake/ScfaBringTools.cmake) does it for CMake, Ninja, ccache, Python and LLVM. `scfa fetch` is that step alone, with the libraries; `scfa update` ends with it. Nothing goes into the system, no administrator is asked, and `PATH` changes for the command alone.

| State or event | What happens | What proves it |
|---|---|---|
| your own tool is newer than the row | it is used, and nothing is fetched | `bring_tools` |
| no network, or the server has other bytes | the command stops before its work and names tool, version and reason; nothing half stays | `bring_tools` |
| two commands at once, also in two checkouts | one fetches, the other waits for it | `bring_tools` |
| a checkout of an older commit | it gets its own older versions beside the newer ones | `bring_tools` |
| old tools | the last but one of a tool goes with the next raise, unless a checkout still names it; the rest with `scfa clean unused` | `bring_tools` |
| the CMake that runs `scfa` is itself too old | it only fetches the right one, which then runs the command. That works from the CMake on that [`ScfaPolicy.cmake`](../../cmake/ScfaPolicy.cmake) names first | a step of [`build-settings.yml`](../../.github/workflows/build-settings.yml) |
| a build folder of another LLVM | it is configured anew, with `--fresh`, and compiled anew | `scfa_other_compiler` in [`steps.cmake`](../../cmake/launch/steps.cmake) |
| LLVM's archives for Windows and Linux | the small one is packed with a window of 1 GB, which CMake does not open. A computer with the program `zstd` takes that one, every other the larger `.tar.xz` | `bring_tools` |
| Xcode is too old | nobody but Apple's installer brings one: the configure stops and says where the newest is, or for a package with the version of a release, which SDK its Xcode has to have | [`macos-clang-arm64.cmake`](../../cmake/toolchains/macos-clang-arm64.cmake) |
| Visual Studio is too old | the configure stops; `scfa fetch` in a terminal offers to start its installer, which asks for an administrator | [`windows.cmake`](../../cmake/launch/systems/windows.cmake) |
| `cmake --preset ...` without `scfa` | an older CMake or compiler stops the configure. `scfa fetch` prints the folders of the right ones | the first `CMakeLists.txt` |

## The compiler of the Mac

LLVM compiles the game on every system, so on macOS too: one compiler for all players' builds, with the same settings, faults and cures. Xcode gives the SDK, the linker, Metal's tools and the signing.

| State or event | What happens | What proves it |
|---|---|---|
| any build | LLVM, the row `MACOS llvm`. No clang of Xcode or Homebrew is taken, also when it is newer in PATH | `Programs.ABuildFindsTheXcodeWithItsCompiler` |
| a processor that this LLVM does not know yet | the game is built for the newest one that it knows, and the configure says so | [`ScfaApplySettings.cmake`](../../cmake/ScfaApplySettings.cmake) |
| a build folder of Xcode's clang, or of an older LLVM | `scfa` configures it anew; without `scfa` the configure stops | `Programs.ABuildFolderKeepsOneCompiler` |
| a build folder whose Ninja is too old by now, or gone | `scfa` gives it the one of PATH; without `scfa` the configure stops | `Programs.ABuildFolderGetsTheNewNinja` |

The archive is Homebrew's, by its digest, as LLVM has none for each release. The libraries that it loads are put beside it, and nothing of Homebrew has to be there: [`ScfaBringTools.cmake`](../../cmake/ScfaBringTools.cmake).

## Changing a version

1. **A newer release is taken at once.** That something newer is out, or that a vulnerability is known, is reason enough; only a red check holds a raise, and then that check is the next work.
2. [`tool-updates.yml`](../../.github/workflows/tool-updates.yml) does the work each night: it finds what is behind, downloads the files for their digests and never runs them, and brings two pull requests up to date, one for the rows with `FREE` and one for those with `PROOF`. A maintainer approves their workflows to run, as GitHub starts none by itself for a pull request of a workflow, and merges them like any other.
3. By hand it is the same: change the row, or let [`ScfaToolUpdates.cmake`](../../cmake/ScfaToolUpdates.cmake) and [`ScfaToolRaise.cmake`](../../cmake/ScfaToolRaise.cmake) do it, whose heads have the commands. `LINUX image` goes up with `LINUX glibc`. A stored profile that a new compiler does not read is recorded again (`scfa profile`).
4. The patches of a library have to apply to the new release. One that its project has taken in goes.
5. **A raise brings its new abilities along.** Whoever does it reads what the maker says of every release between the old and the new one. What makes the game, the builds or the tests better, even a little, is taken in, shown by a measurement; what is not gets its reason. The pull request has the links and two open points for it, and the issue names one where nobody has filled them.
6. What cannot go up gets `HELD` with the reason. It stands in the issue of that workflow until it can.

One repository setting belongs to it: Settings, Actions, General, "Allow GitHub Actions to create and approve pull requests". Without it the branches are there, and the issue has the command that opens the pull request.

**A known hole:** the job runs with the code of `master` alone, and the line that says so stands in the workflow itself. Who may push a branch here can start the workflow from it without that line. That gives them nothing new, as the same right lets them push to those branches; only an environment that `master` alone may use would close it.

[Dependabot](../../.github/dependabot.yml) raises what has a lock file: actions, npm, Go, Python, Rust and Gradle. It cannot read `tools.cmake`: it knows no CMake and takes no form of one's own.

### Known vulnerabilities

The same workflow asks [OSV](https://osv.dev) about each row that has a project there, and puts what is open at the top of its issue. What is judged or not asked for stands behind it and in the log, and keeps no issue open by itself. A project on GitHub is asked for by the commit of its release, by its tag, and with its name in small letters too: each way finds ids that the others miss, and one release of FFmpeg had 40 by the last one alone. Two old releases are asked for as well, and when nothing comes for them, "none" for the others is not believed. It blocks nothing. A source that gave no answer is named, never taken for "none". A row that nobody can ask for, such as a runner of GitHub or an image of a whole system, has `UNASKED` with the reason, and the issue names it; a row with neither a question nor that word fails the test `tool_updates`. An id whose repair is in the history of our release stands apart, with the commit; one that OSV returns for that very commit is open. One that does not reach us gets `JUDGED` with the reason, and the look fails once nobody reports that id any more.

## What a raise has to prove

There is one condition: **everything keeps working with the original game.** A player on it and one on ours compute the same game in one match, its recorded games play equal, and its files and mods load. Whoever shows that may raise, replace or change anything here. A row with `PROOF` says what to show; [these games](PR_REPLAY_CHECK.md) and [this comparison with the original](RETAIL_REPLAY_PARITY.md) are how.

| Rows | What the game takes from it | What shows that all still works |
|---|---|---|
| `WINDOWS llvm`, `LINUX llvm`, `ANDROID ndk`, `MACOS llvm`, `WINDOWS msvc` | each instruction of the simulation, and the order that `std::sort` gives equal elements | recorded games on every system, with [the settings that fix the bits](../../cmake/settings/exact.cmake) |
| `IMAGE server` | the C library under the server's own copy of the simulation | recorded games in that image |
| `ALL faf-game`, `ALL faf-game-of-call-hashes` | the version whose replays are played, and the hashes to compare with | its replays with the original checksums; hashes recorded anew |
| `LIBRARY zlib` | the bytes of the game's archives, among them all Lua and blueprints | the same bytes from each entry, old beside new. What it packs may differ: nothing compares packed bytes |
| `LIBRARY zstd` | the save that a returning player gets | a return between the release and the one before |
| `LIBRARY monocypher`, `LIBRARY mbedtls`, `LIBRARY libdatachannel`, `LIBRARY libjuice`, `LIBRARY libplum`, `LIBRARY usrsctp` | the connection between players, not what they compute | a match between the release and the one before |
| `LIBRARY ffmpeg`, `LIBRARY FAudio`, `LIBRARY dxsdk` | the movies and sound banks of the original game | each plays as before |
| `LIBRARY DirectXTex`, `LIBRARY DirectXMath`, `LIBRARY stb` | its pictures | each reads as before |
| `LIBRARY map-java` | the maps that are made for a match | the same map from the same seed |

**No row is held for good.** Those that are behind have `HELD`, with what is missing today.

Four parts of the simulation have no version, as they are our own code, and stand under the same condition. The places where systems can differ are collected in [#1087](https://github.com/Draiget/scfa-re/issues/1087).

| Part | Why it is as it is | What would allow another |
|---|---|---|
| [math as on the x87](X87_MATH.md) | the original computes with it, and a library's `sin` or `pow` gives other last bits | equal results over all inputs, or [this sweep](../../tools/mathsweep) and the recorded games |
| [Lua](../../src/lua) and [its numbers as text](../../src/lua/LuaNumberText.h) | mods see its order of tables and its text of numbers | the same results from the game's and the mods' scripts, in recorded games |
| [random numbers](../../src/moho/sim/CMersenneTwister.h) and [the checksum](../../src/scfa/core/algorithms/MD5.h) | the original's players compare them on each beat | none while they do: both sides have to change together |
| the format of recorded and saved games | the original wrote those that people have | reading the old ones stays |

## What guards it

| Test in [`ToolRules.cpp`](../../tests/launch/ToolRules.cpp) | Fails when |
|---|---|
| `VersionsStandInOneFile` | a version stands in a second place; a workflow installs a package, a compiler or a list of dependencies by hand, or uses an action without its commit |
| `WorkflowsWriteNoOption` | a workflow gives a build an option that belongs to [`cmake/settings`](../../cmake/settings) |
| `Programs.ABuildTakesTheFirstToolThatIsNewEnough` | a folder that is too old hides a newer one, a release candidate counts as its release, or a package with the version of a release is made with another tool than `RELEASE` |
| `Programs.ABuildFindsTheXcodeWithItsCompiler` | a Mac has an Xcode that is new enough, and a build takes the active one that is too old ([#827](https://github.com/Draiget/scfa-re/issues/827)) |
| `Programs.AScriptStartsOnlyWithAPythonThatIsNewEnough` | a script fails somewhere inside with a Python older than `RELEASE`, and nothing says why ([#1014](https://github.com/Draiget/scfa-re/issues/1014)) |
| `CopiesInWorkflowsAreEqual` | a copy differs from its row, or a file asks for a CMake of its own in place of the row |
| `AChosenCommitBringsItsContainer` | a workflow that builds a commit of somebody's choice takes its container from another commit |
| `AVersionIsOnlyAMinimum` | something asks for one exact version, or has an upper end |
| `EachRowIsKeptUpToDate` | a row lacks `FREE` or `PROOF`, a digest, or both `NEWEST` and `HELD` |
| `EachProofIsExplained` | the table of [What a raise has to prove](#what-a-raise-has-to-prove) lacks a row with `PROOF`, or has another one |
| `NobodyRunsTheFile` | something includes the file in place of reading it |
| `AJobInstallsTheToolsThatItCalls` | a job calls CMake, Ninja, ccache, Python or `scfa` before it has the one of the file ([#1103](https://github.com/Draiget/scfa-re/issues/1103)) |

| Test in [`VersionRules.cpp`](../../tests/launch/VersionRules.cpp) | Fails when |
|---|---|
| `EachVersionHasOneHome` | a download, an image, an installed package, an SDK, a digest or a text has a version that is neither in a row nor in a list that Dependabot raises. Also for a kind of list, or a place that downloads, which nobody has named there |
| `OnlyTheChangeIsLookedAt` | a change of one file makes it read the others too; it reads all when the rows change, and on master |
| `EachWordOfARowThatATextNamesIsThere` | a document or script names a word of the rows, such as `RELEASE`, that no row has any more |
| `EachLibraryIsToldInFull` | a row lacks its licence, purpose, source or patch, a project has two rows, or a submodule is at another commit than its row |

`bring_tools` and `tool_updates` run the scripts themselves, with a folder in place of a server and answers of their own.

What a workflow has to write itself has a row `scfa_workflow_writes` at the end of the file, with the reason.
