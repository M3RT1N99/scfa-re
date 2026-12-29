# The launch commands: decisions and reasons

`scfa help` says what each command does, and [README.md](../../README.md#one-command-for-each-task) lists them. This page is for who changes them: what was decided, why, and what a change of the decision needs. A rule in [`tests/launch`](../../tests/launch) guards most of them; it names the file, the line and what to do.

## Which command, and when

The groups follow what you want to do. [COMMAND-REFERENCE.md](../reference/COMMAND-REFERENCE.md) has every command with all its arguments, its exit status and its systems, in the words of `scfa help <command>`.

**One formula:** `scfa <do> <how> <what> [--target <system>] [options]`

| Place | Words | Left out |
|---|---|---|
| `<do>` | `build`, `test`, `play`, `debug`; `perf` and `package` have one way only and take no `<how>` | |
| `<how>` | `dev`, `release`, `debug`; for tests also `memory`, `races`, `coverage`; for a build also `profile` | the command names those that it has, and starts nothing |
| `<what>` | parts, one or more: `game`, `server`, `headless`, `editor`, `tools`, ..., or `all` | what `scfa help` names for the verb: `game server` for a build, all for the tests |
| `--target` | another system than this computer's | this computer |

| What you want | What you type |
|---|---|
| the game and the server | `scfa build dev` |
| one program alone | `scfa build dev headless` |
| all that this computer can build | `scfa build dev all` |
| to play | `scfa play release` |
| all tests | `scfa test dev` |
| the tests of one part | `scfa test dev server` |
| only what a change reaches | `scfa test dev changed` |
| recorded games, by their checksums | `scfa test release replays` |

Which combination exists stands in [one table](../../cmake/settings/parts.cmake). One that does not is refused before anything starts, with the reason and a line that runs.

**To look first,** `scfa --dry-run play release` prints what it would run and runs nothing. It may stand anywhere in the line, as every flag.

**What you get**

|  | `dev` | `release` | `debug` |
|---|---|---|---|
| **Take it for** | daily work | playing, judging the speed | a fault, in the debugger |
| Optimized by the compiler | yes | yes | no |
| Optimized across files (ThinLTO) | no | yes ¹ | no |
| Recorded profile used ² | no | yes | no |
| The code's own checks (`assert`) | off | off | on |
| A crash leads to | function, file, line | function | function, file, line, variables |
| A compiler warning stops the build | no | yes | yes |

¹ The tests of `release` leave out ThinLTO. ² Where one is stored: Windows x64 and Linux.

A recorded game that is equal in one kind and differs in the other shows a fault that depends on how the engine is compiled.

| Command | What it does | When you need it | What it leaves | Usual example | Then |
|---|---|---|---|---|---|
| **Set up this computer** | | | | | |
| `scfa health` | says what this machine lacks to build, test and play | a new computer; a build that stopped in its first step | nothing | `scfa health` | what it names, then `build` |
| `scfa path` | makes `scfa` work in every folder | once on each computer, before all others | a line for your shell; `path --remove` takes it back | `./scfa path` | `scfa help`, in any folder |
| **Get the newest version** | | | | | |
| `scfa update` | gets the newest version of the engine and your mods | before you play with a friend, and before you start a change | this checkout and your mods in a newer version. It builds and starts nothing | `scfa update` | `play` |
| `scfa fetch` | brings the build tools and libraries that this checkout names | before a journey without a network; else every command does it by itself | the tools in the cache that all checkouts share, and their folders | `scfa fetch` | `build` |
| **Play** | | | | | |
| `scfa play release` | builds the game and starts it on FAF's files | you want to play, or, with `dev`, to see your change in the game | the game in `build/<system>-play`, with a log of each game | `scfa play release /windowed 1920 1080` | `debug` when it fails, `perf` when it is slow |
| `scfa play dev server` | builds the game and its server, and starts a match in which the server runs the simulation | you changed the server, or what a player sees of a server's game. It needs no sign-in and no lobby; `--map` and `--ais` choose the match | as `play`; the game's log names the server's output | `scfa play dev server --map scmp_009 --ais 3` | `play release game` with other players |
| **Change the engine** | | | | | |
| `scfa build release` | builds, and starts nothing | only to know whether it compiles: `scfa build dev`; `play` builds by itself | the same folder as `play` | `scfa build release` | `test` |
| `scfa test release` | builds the tests and runs them | after each change, with `dev`; before a push `check` runs `release` | `build/<system>-test`, or `-dev`, with the log of the tests | `scfa test release -R sim_math` | `format` |
| `scfa format` | formats what you changed, as GitHub wants | before each commit | your changed files, laid out; no commit | `scfa format` | `git commit`, then `check` |
| `scfa check` | runs GitHub's checks here, before you push | before each push; `check --plan` to see what a change reaches, `check --quick` while you work | `build/check-<part>` and logs in `tmp/logs`; the plan in `build/plan` | `scfa check` | `git push` |
| `scfa hooks` | has git check a change before it pushes, when you ask for that | you want `check --quick` to run at each `git push` | with `install` one file, pre-push, where git reads hooks; `uninstall` deletes it | `scfa hooks install` | `git push` |
| **Look for faults** | | | | | |
| `scfa debug debug` | starts the game in a debugger | a crash, or a wrong value | `build/<system>-debug` | `scfa debug debug /windowed 1920 1080` | a test that shows the fault |
| `scfa test memory` | finds memory errors in what the tests run | the code allocates, indexes or keeps pointers. `test dev changed` runs it after a change to code | `build/<system>-memory` | `scfa test memory -R lua` | `check` |
| `scfa test races` | finds data races between threads in the tests | threads share something. `test dev changed` runs it after a change to code | `build/<system>-races` | `scfa test races -R jobstream` | `check` |
| `scfa test release replays` | plays recorded games, comparing each beat's checksum | the simulation, a container, the network code or the replay code changed; [a stretch](#a-stretch-of-a-recorded-game) of a game to look for a fault | a report in `tmp/replays/release` and the downloaded games beside it | `scfa test release replays core` | `check` |
| `scfa test release scripts` | looks for faults in scripts and workflows | a script or a workflow changed. `test` and `check` run it by themselves | nothing | `scfa test release scripts` | `format` |
| `scfa test coverage` | shows which lines the tests reach | you want to know which of your lines no test reaches | pages in `tmp/coverage` | `scfa test coverage -R sim_math` | a test for these lines |
| **Make it faster** | | | | | |
| `scfa perf` | starts the game and shows where its time goes | the game is slow or stutters; before and after you make code faster | a list in `tmp/perf` | `scfa perf /windowed 1920 1080` | the change, then `perf` again |
| `scfa profile` | records what the game runs on this computer, and optimizes for it | once for each computer, for a faster game on it; it takes hours | the profile, in the shared cache | `scfa profile` | `play`; it takes the profile by itself |
| **Publish** | | | | | |
| `scfa package` | makes the package that people download | a release, or to look into its package. Whoever passes one on offers its source code under the same licence, and a changed game has a name of its own ([LEGAL.md](../../LEGAL.md)) | packages in `tmp/release` | `scfa package` | install it and play |
| **Free space** | | | | | |
| `scfa clean` | deletes the builds, logs and temporary files here | this checkout takes too much space. No change needs it | the shared cache, so that the next build is short | `scfa clean --dry-run` | `clean unused` |
| `scfa clean unused` | deletes cached versions that no checkout uses | a worktree is gone, or a library got a new version | all that some checkout still uses | `scfa clean unused` | `health` shows the space |
| `scfa clean cache` | empties the cache that all your checkouts share, or a part of it | you do not trust the cache | everything, until you repeat the size that it showed; the profile that you recorded | `scfa clean cache linker` | `build` |
| `scfa clean all` | deletes what `clean` and `clean unused` delete | all the space that no checkout needs | the shared cache, as far as a checkout uses it | `scfa clean all --dry-run` | `build` |

**`update` and `play` do not overlap.** `update` moves this checkout and your mods to a newer version, and builds and starts nothing. `play` builds the sources that you have and starts them, and moves neither to a newer version. Only FAF's own game files the game itself brings up to date when it starts.

**Conclusion:** while you change the engine you need four: `test`, `format`, `check`, and `play` to look at it.

### A test that stands

A test whose threads wait for each other never ends. The commands that run tests look every 20 seconds and say so in the output of `ctest`:

- **Nothing done:** a test that used next to no processor time since the last look is named by its program, once, with the place where each of its threads waits. On Linux the lines of the code need `lldb` and the system's permission to read another program; without them only the kind of wait is shown, or nothing.
- **Nothing ended:** when no test has begun or ended since the last look, those that run are listed, the longest first.

Nothing is ended for you, and there is no limit of time: a test may wait for a network or a clock and go on. The output cannot tell the two apart; the places where the threads wait can.

`test races` finds such a fault before it happens, when two locks are taken in one order here and in the other there. It does not see a `std::shared_mutex`, on macOS and on Linux: libc++ builds it from other locks. There are four, two of them in [`CVFSImpl.cpp`](../../src/moho/sim/CVFSImpl.cpp) and one each in [`Link.cpp`](../../src/netlink/Link.cpp) and [`Win32Shim.cpp`](../../src/platform/posix/Win32Shim.cpp); look at their order yourself when you change them.

## Commands

| Decision | Reason | To change it |
|---|---|---|
| **One file for each command,** `cmake/launch/commands/<command>.cmake`, the same for all systems | what a command does stands in one place; a system that needs something else gets a value in `cmake/launch/systems/<system>.cmake`, not a second copy | add the value to all three files of the systems. `CommandRules.NoneDoesWhatItsNameDoesNotSay` finds the name of a system in a command |
| **CMake scripts, no other language** | who can build the engine has CMake already, on each system; nothing has to be installed before the first command | a tool in another language is started as a program, like `tools/coverage/report.sh` |
| **`dev` and `debug` leave CMake out** when nothing that configure reads changed; every other preset is configured every time | configure takes long, and what `play release`, `test release` and the packages hold is not to depend on a list of what it reads. In doubt CMake runs; `build <dev\|debug> --configure` runs it in any case | change [`configured.cmake`](../../cmake/launch/configured.cmake), and the test `configured` with it |
| **Settings are presets** | an editor, a workflow and a command build with the same settings, because they name the same preset | change [`CMakePresets.json`](../../CMakePresets.json); the command stays as it is |
| **One way to start a build or the game.** Beside the commands only these scripts stay, each for what no command does: `build.ps1`, `tools/linux/toolchain.sh`, `tools/release/` and `run_tracy.bat` | `build.ps1` builds x86, the map editor and the Tracy build, gives a test build another name and copies into FAF's folder. `toolchain.sh` installs the Linux compiler, also in the workflows. `tools/release/` holds what `release` packs with, publishes, and installs the Mac app. `run_tracy.bat` opens the profiler's window. A second file for the same task gets other settings with time, and nobody knows which one counts | a command that takes over all that a script does; then remove the script in the same pull request. `ScriptRules.NothingInTheRootStartsABuildOrTheGame` finds a new start file beside `build.ps1` |
| **No time limit, no fixed number of jobs** | a slow computer is not a broken one; the machine's threads and memory decide (`scfa_jobs`). A server that sends nothing for five minutes is no slow work: that silence, not the duration, ends a download ([cmake/ScfaNetwork.cmake](../../cmake/ScfaNetwork.cmake)) | `ScriptRules` finds both, also in the workflow files |
| **Short output without a terminal,** all of it in `tmp/logs/` | a script or an agent reads what failed, and nothing is lost | `SCFA_SHORT` is read in [`steps.cmake`](../../cmake/launch/steps.cmake) alone; `FailuresTests.cpp` has the logs with what must be shown. `Failures.ATestThatDidNotRunSaysWhy`: after a failed build only the tests of what did not build go unnamed |

## Pull requests that are not merged yet

Several fixes wait for their review, and you want one game with all of them:

```sh
scfa play release with 947 949 965
```

That takes the newest `master`, puts the pull requests on top in this order, builds and starts the game. It works in a folder of its own beside your checkout, `<your checkout>-with`. Your branch, your commits and your changes stay as they are.

| What you want | What you type |
|---|---|
| to try one | `scfa play release with 947` |
| only to know whether they merge and compile | `scfa build dev game with 947 949` |
| all tests on them | `scfa test dev with 947 949` |
| the tests that these pull requests reach | `scfa test dev changed with 947 949` |
| one part of the tests | `scfa test dev server with 947 949` |
| recorded games, by their checksums | `scfa test release replays with 947 949` |
| one recorded game | `scfa test release replays 28134984 with 947` |
| a crash of one, in the debugger | `scfa debug debug with 947` |
| to see first who wrote what, and whether it merges | `scfa play release with 947 949 --dry-run` |

`with` may stand anywhere in the line, but not between an option of the game and its value, and all else means the same as without it. An option of the game whose own value is the word `with` goes behind a lone `--`. A pull request is its number or the address of its page. Type no `#` before the number: many shells take it and all behind it for a comment, a `--dry-run` too. The same line again fetches again: when nothing moved it starts at once, else only what changed is compiled. Another set takes the same folder.

**The first time you run somebody's code** the line ends before anything is built. It shows each pull request with its author, title and commit, and the line to type if you trust the author. That names the author, once:

```sh
scfa play release with 947 949 --trust=alice
```

A pull request is code that nobody has reviewed. Building it runs it already, with all your rights: it can read and change your files. So look at it first, as you would at a program from a stranger. Whoever opened the pull request answers for all its commits. When the branch belongs to somebody else, both have to be named. The name is kept for this repository with all its worktrees (`git config --get-all scfa.trust`) and is not asked for again, also not for later commits and pull requests of the same author. For several authors: `--trust=alice,bob`. Who can write to `master` anyway is not asked for.

`--dry-run` asks GitHub and lets git merge in its own store. It writes no file of the folder and starts nothing of the pull requests.

**When it stops,** nothing was changed, and the last lines say what to do:

| It says | Why | What to do |
|---|---|---|
| `#949 does not merge with #947, in <files>` | both change the same lines | leave one out, or wait until one is merged |
| `#949 does not merge with master` | `master` moved on | its author has to bring it up to date |
| closed without a merge; there is no such number | | leave it out. One that is merged already is left out by itself |
| there are changes, or commits, in the folder | you worked there, and nothing of yours is thrown away | put them on a branch, or drop them |
| somebody works in the folder | a game or a build of it still runs | end it first |
| it asks for `ghost` | GitHub shows everybody whose account is gone under this one name | name it as the others. It is asked for each time |
| GitHub does not say who wrote it | without an account it answers 60 questions an hour, one for each number | try again later. A commit that it told of before needs no answer |

**Playing with others:** the lobby compares the builds, so all have to type the same numbers in the same order, while `master` and the pull requests stand still. The log and a crash report name them: `with 947 949 on 1a19e247b`.

**Which commands take it:** `build`, `test`, `play`, `debug`, `perf`, `package`, `check` and `profile`. `update`, `path`, `format`, `clean` and `health` say why not. On Windows `test races` cannot run in this folder, because git in WSL does not read it, and says so. `perf` measures the game with the pull requests; compare it with a run of `scfa perf` on `master`. What `package` makes is for a trial and no release.

**To remove it:** `scfa clean` deletes the folder together with your own builds, and keeps it when a change, a commit or a new file of yours is in it. What you put into `build/`, `tmp/` or `dependencies/` there goes too; the list names the dependencies that changed.

| Decision | Reason | To change it |
|---|---|---|
| **A folder of its own,** never the checkout | your branch and changes are not at risk, and both builds stay usable | `with_pull_requests`, a test on small repositories, asks for every line of this section |
| **All or nothing:** git merges before a file is written | a folder with half of a set would be built without a word. It needs git 2.38 | the same test |
| **A line that was ended in the middle is finished by the next one:** while the folder is made or deleted, a reference of git in your checkout says so | the computer may go off at any moment, and what is missing then is no change of yours | the same test ends it at each step |
| **The same set is the same commit** on every computer: its author, dates and git's settings are fixed | the lobby lets only equal builds play together | the same test |
| **The folder's own `scfa` runs the command** | the commands, presets and settings of that code belong to it | `LineRules.EachCommandTakesPullRequestsOrSaysWhyNot`: one place reads `with`, and no command has code for it. `AHintNamesNoCommandThatRefusesPullRequests`: a line to type next is one that runs |
| **A name in the line, no question** | scripts and agents use `scfa` as well, and none of its commands asks | the same test |

## On each system

Each command and each cache, for each system and processor that the engine is built for. The pairs come from [`support.cmake`](../../cmake/settings/support.cmake). Where one does without, the reason stands here.

| | Windows x64 | Linux x64 | Linux ARM64 | macOS ARM64 | Windows x86 (legacy) | Android ARM64 | Android x64 |
|---|---|---|---|---|---|---|---|
| `build`, `check`, `clean`, `clean all`, `clean cache`, `clean unused`, `test coverage`, `debug`, `format`, `health`, `hooks`, `path`, `perf`, `play`, `profile`, `test`, `test replays`, `test scripts`, `update`, `fetch` | yes | yes | yes | yes | - | - | - |
| `package` | yes | yes | - | yes | yes | yes | - |
| `test memory` | yes | yes | yes | yes | - | - | - |
| `test races` | yes | yes | yes | yes | - | - | - |
| compiler cache | yes | yes | yes | yes | - | - | - |
| compiler cache of `test coverage` | no: the build leaves it out, as on the other systems ([where](../../cmake/ScfaCompilerCacheWindows.cmake)) | no: clang would count the lines of the text that the cache gives it, not those of the source ([Compiler cache](../reference/SWITCHES.md#compiler-cache)) | no: as Linux x64 | no: as Linux x64 | - | - | - |
| compiler cache of `profile` | no: a recorded profile names each source by its whole path there ([why](../../cmake/ScfaPgoNames.cmake)) | yes | yes | yes | - | - | - |
| linker cache | yes | yes | yes | yes | - | - | - |
| downloads | yes | yes | yes | yes | yes | yes | yes |
| interface pictures | yes | yes | yes | yes | yes | yes | yes |
| recorded profile | yes | yes | yes | yes | - | - | - |
| saved points | yes | yes | yes | yes | - | - | - |
| FFmpeg | no: there it is compiled with the engine, and comes from the compiler cache ([the movies](../graphics/SCFA_SFD_COMPATIBILITY.md)) | yes | yes | yes | no: as Windows x64 | no: only packages are built for Android, each in a folder of its own ([where](../../cmake/ScfaPosixClient.cmake)) | no: as Android ARM64 |
| DXC | no: Microsoft's release is downloaded ([its entry](../../cmake/ScfaDependencies.cmake)) | no: as Windows x64 | no: each build folder makes its own, as for Android ([where](../../cmake/ScfaPosixClient.cmake)) | yes | no: as Windows x64 | no: only packages are built for Android, each in a folder of its own ([where](../../cmake/ScfaPosixClient.cmake)) | no: as Android ARM64 |
| configure checks | no: only Apple's SDK is one version of all that a check reads ([why](../../cmake/ScfaKnownChecks.cmake)) | no: as Windows x64 | no: as Windows x64 | yes | no: as Windows x64 | no: as Windows x64 | no: as Windows x64 |

- **`-`:** the commands build for the computer that you work on, and none but `package` builds for another pair. Android x64 is for emulators. There is [no package](https://github.com/Draiget/scfa-re/issues/1159) for Linux ARM64 yet. `build.ps1` builds Windows x86, and [README.md](../../README.md#android) says how Android is built.
- **`test memory` on Windows** does not look at the order in which objects are made before `main`: LLVM's own [test of that](https://github.com/llvm/llvm-project/blob/llvmorg-22.1.7/compiler-rt/test/asan/TestCases/initialization-bug.cpp#L1-L9) is expected to fail there. Linux does. Nor does it say that a block from `new` was given back with `free`: LLVM has [that check off](https://github.com/llvm/llvm-project/blob/llvmorg-22.1.7/compiler-rt/lib/asan/asan_flags.inc) there. Nor does it see a local that is used after its function has returned, or a read past a local whose function was running when an exception was thrown further down: with clang on Windows [the code that keeps watch over both breaks C++ exceptions](https://github.com/llvm/llvm-project/issues/215376), so it is left out there. Linux and macOS see both. Faults in the unused part of a `std::vector` or `std::string` are seen when Visual Studio has its component "C++ AddressSanitizer"; without it the command says so.
- **`test races` on Windows** tests the build of Linux: [below](#test-races-on-windows).
- **Legacy:** built, tested and released like the others, without processor levels of its own.
- **From `downloads` on,** the rows are what the [shared cache](../reference/SWITCHES.md#shared-cache) holds: made or fetched once for all checkouts. FFmpeg on Linux is not one entry there: its own `make` takes each file from the [compiler cache](../reference/SWITCHES.md#compiler-cache).
- **The options** of the compiler and the linker stand in [`cmake/settings`](../../cmake/settings), again for each system and processor, and each build compares itself with them.

| Not built | Why |
|---|---|
| Windows ARM64 | the port has not begun: the assembler files and the software x87 are not tried there |
| macOS x64 | not built yet: https://github.com/Draiget/scfa-re/issues/273 |
| Linux x86 | no distribution that has the libraries of the client is 32-bit any more |
| macOS x86 | no macOS since 10.15 runs a 32-bit program |
| Android x86 | the 32-bit libraries of the NDK are not tried |

- Guard: `CommandRules.EachSystemHasItOrAReason` takes the pairs from `support.cmake`, and what each has from the files of the commands and systems, the presets of every way to build and the build itself, and compares them with these tables. A `no` needs a link that shows its reason, and what somebody adds to the shared cache needs a row. `CommandRules.NoCommandAsksForTheSystem` keeps the commands from leaving out a system where the table cannot see it.
- To change it: give the system what it lacks, or `SCFA_NOT_HERE_<command>` in `cmake/launch/systems/<system>.cmake` with the reason, and then the cell here. A new pair starts with its row in `support.cmake`.

### `test races` on Windows

clang for Windows has no ThreadSanitizer: LLVM builds its runtime [for other systems only](https://github.com/llvm/llvm-project/blob/llvmorg-22.1.7/compiler-rt/cmake/config-ix.cmake#L866-L874). So the command hands itself over to `./scfa test races` in WSL, in the same checkout and with the same words. [WSL](https://learn.microsoft.com/windows/wsl/about) is Microsoft's way to run a Linux inside Windows, beside the other programs. The output and the exit status are those of Linux. `scfa test races -N` goes the same way.

- **What it finds:** races in the code that the systems share, with the build of Linux. What only Windows compiles is not looked at.
- **What it needs:** WSL 2 with the Ubuntu of the row `LINUX image` of [`tools.cmake`](../../cmake/settings/tools.cmake), the system of our [Linux toolchain](TOOLCHAINS.md), as its default Linux (`wsl --install -d Ubuntu-<release>`; without the release you get a newer Ubuntu, for which our tools are not made), and in it what a build needs: `wsl sudo bash tools/linux/toolchain.sh --client`, typed in the folder of the checkout. `scfa health` says what is missing. No command of ours installs or changes any of it. Do not choose another default Linux (`wsl --set-default`) while a command runs: each step asks the one that is the default at that moment.
- **Without that** `test races` starts nothing, says what to install and ends with 1. `test release` names it at its end, under "NOT TESTED here".
- **It is slow on a disk of Windows,** as [Microsoft says](https://learn.microsoft.com/windows/wsl/filesystems#file-storage-and-performance-across-file-systems). A clone inside WSL is faster: run `./scfa test races` there, in Linux.
- **A checkout made by `git worktree add` on Windows** cannot be used: its `.git` names the repository by a path that Linux does not know. The command says so.

**What stays afterwards**

- **WSL itself** is yours, and no command of ours switches it off: that would end everything else that runs in it, Docker included. It stops by itself: a Linux 15 seconds after the last command that Windows started in it, and its virtual machine 60 seconds later, unless [your settings](https://learn.microsoft.com/windows/wsl/wsl-config) say otherwise.
- **Programs of ours** end with the command, also when you press Ctrl+C or close its window. They carry a mark, too: what a run left all the same is ended by this mark, at its end or by the next run, and the command names it. A program without the mark is never touched.
- **The build** lies in this checkout, in `build/linux-x64-races`. `scfa clean races` deletes it, and so does `scfa clean`. Neither does while a program in WSL works in it.
- **In the home folder inside WSL** lie two caches, as on every Linux: `~/.cache/scfa-re-build`, the [shared cache](../reference/SWITCHES.md#shared-cache) with what was downloaded and what takes long to make, and that of ccache with the compiled code, `~/.cache/ccache`. ccache keeps its own to 5 GB [unless you say otherwise](https://ccache.dev/manual/latest.html#config_max_size); the first has no limit and grows with each new version of a tool. `wsl ./scfa clean cache --dry-run`, typed in the folder of the checkout, lists what is ours in both with its size, without `--dry-run` it also names the line that deletes that, and `wsl ./scfa clean unused` only what no checkout needs any more. Whether Windows gets the space back depends on the [disk file of WSL](https://learn.microsoft.com/windows/wsl/disk-space), which we do not touch.

**Conclusion:** a race in shared code is found on Windows too, and your WSL keeps its settings and programs; a race in code for Windows alone still needs a look by a person.

## A stretch of a recorded game

`test replays <number>` with one of these forms plays only a part of that game, to look for a fault without playing all that comes before it. **It is a search, not a proof:** only a whole game from its start shows that a build computes the same, and only that belongs in a pull request.

| Form | Plays | Example |
|---|---|---|
| `--from <point> --to <point>` | from the first point to the second | `scfa test release replays 28257003 --from 1325 --to 1345` |
| `--from <point> --for <length>` | from the point, so much further | `scfa test release replays 28257003 --from 2:12.5 --for 2s` |
| `--to <point> --for <length>` | so much before the point, to the point | `scfa test release replays 28257003 --to 1345 --for 200` |
| `--from <point>` | from the point to the end of the game | `scfa test release replays 28257003 --from 1325` |
| `--to <point>` | from the start of the game to the point | `scfa test release replays 28257003 --to 1345` |
| `--around <point>` | 100 beats before the point to 100 after it | `scfa test release replays 28257003 --around 1336` |
| `--around <point> --for <length>` | half of the length on each side of the point | `scfa test release replays 28257003 --around 1336 --for 400` |

**Why `--around` takes 100 beats on each side:** a recording has a checksum of the players every 50 beats as a rule, so this shows the last one that is right and the first one that is wrong. Where they are is read from the recording, not counted. A stretch that ends between two of them is played on to the next one, and the line of each game names the checksums that were compared.

A point and a length are written in any of these ways. Both ends are played, and they have to be two different beats: for one place there is `--around`.

| Written | Means | In beats |
|---|---|---|
| `1325` | beats: a number alone is never seconds | 1,325 |
| `2:12` | minutes and seconds | 1,320 |
| `2:12.5` | the same, with tenths | 1,325 |
| `1:02:12.5` | hours, minutes and seconds | 37,325 |
| `132.5s`, `2m12.5s` | the same as `2:12.5`, with units | 1,325 |

A beat is 0.1 s of the game's time at every speed, so anything finer is refused and never rounded. While a game is paused its beats go on and its clock stands: after a pause, a time here is later than the clock on the screen. Any other mix of the words, an end before the start or at it, and a beat outside of the game are refused before anything is built.

### What a saved point is

The game is saved between two beats, as [the replay viewer](../playing/REPLAY_VIEWER.md#where-keyframes-come-from) does to move back, and goes on from there. A run that starts more than 100 beats before the stretch saves a point just before it, and later runs start from the newest point that is before theirs. Near the start of a game there is nothing to gain, so none is saved. The results are in `tmp/replays/<kind>/stretch`, apart from those of whole games.

- **It is good only for the program that saved it.** The file holds the simulation as that program lays it out, and does not say which one that was. A program of another commit or system reads it without a word, so the name of the point in the cache is a digest of the program, the recording, the game's files and the options. After each change of the code a run plays from the start again.
- **It is there only when it is whole.** The file gets its name after its last byte is written, and ends with a digest that is compared when it is unpacked. When a save fails, the game goes on without a point and the result says why; a damaged point is not used, and the game plays from its start.
- **Points lie in the [shared cache](#shared-cache),** and what they may take is a share of the free disk, so that a search never fills it: the environment variable `SCFA_POINTS_SHARE` sets the share, and `SCFA_POINTS_KEPT` how many the cache keeps ([`points.cmake`](../../cmake/settings/points.cmake) has the values and why). The oldest go first. The same share is all that one run writes for its points, copies included: before each game it takes the largest known point as the size of the next one, and when there is no room for that the game plays without saving one. The last lines of the run say what the points took, or why there is none. headless packs a point while it saves it, counts the bytes and writes none over the limit, on each system ([`KeyframeFile.h`](../../src/headless/KeyframeFile.h)). `scfa clean unused` and `scfa clean cache` delete them, and a damaged one is deleted and made again.

### What it does not prove

- **A fault before the point stays hidden or is carried along:** the game goes on from whatever state the program had saved, right or wrong.
- **A fault that needs what a saved game leaves out can come or go.** Fake radar contacts once came back from a saved game as real ones, and the game left the recorded one 30 beats after its point ([`3b137b2`](https://github.com/Draiget/scfa-re/commit/3b137b2cb)). When a stretch differs and the whole game does not, the fault is in saving: report it.
- **What is drawn at the point's own beat is always other,** because a game that was loaded sends everything once, as to a new viewer. `--state-digests` of headless shows that; the checksums of the simulation are the same at that beat.

### What was measured

Game [28013263](https://replay.faforever.com/28013263), 8 armies, on an Apple M4 that did other work as well, headless of 22/12/2026, a checksum at every beat:

| From | To | Time, loading included | The point's file | Packed with zstd, level 3 |
|---|---|---|---|---|
| the start | 10,500 | 84.6 s | - | - |
| the point at 10,000 | 10,500 | 15.5 s | 112.0 MB | 7.2 MB |
| the point at 6,500 | 7,000 | 7.6 s | 98.2 MB | 6.2 MB |
| the point at 3,000 | 3,500 | 5.3 s | 86.7 MB | 5.4 MB |

Loading took 0.9 to 1.1 s of that, and saving at most 0.8 s. **Conclusion:** the later in the game and the shorter the stretch, the more a point saves; near the start it saves little.

In each of the three stretches the checksums of the simulation for 500 beats from the point on are those of the run from the start; the last beats of a recording that was cut short are left out, because its last orders are missing. That is one game on one system: it shows that a point serves a search, not that every state of every game is saved whole.

## Shared cache

[SWITCHES.md](../reference/SWITCHES.md#shared-cache) says what is in it and where it is.

| Decision | Reason | To change it |
|---|---|---|
| **Outside of every checkout, one for each user** | a new worktree needs neither the network nor the time again, and deleting a checkout deletes nothing that another one uses | `SCFA_CACHE_DIR` names another folder, `OFF` none |
| **Each entry under a digest of all that decides it** | two versions stand side by side; an old result is never taken for a new one | whatever a new step reads goes into its key: `SharedCacheRules.WhateverABuiltPartIsMadeWithCounts` |
| **A download has a second name in each checkout** (a hard link; a copy only on another disk), and each checkout unpacks its own trees | the archive takes its space once. Unpacking is faster than copying a tree, and nobody changes what another checkout compiles | [`ScfaDownloads.cmake`](../../cmake/ScfaDownloads.cmake) alone puts downloads into a checkout |
| **Compiled code through `ccache`, with its direct mode off** | the direct mode returns the old object when a new header hides an older one, which in the simulation is a desync | read [Compiler cache](../reference/SWITCHES.md#compiler-cache) first; the comment marked GUARDED in [`ScfaCompilerCache.cmake`](../../cmake/ScfaCompilerCache.cmake) says what to measure |
| **The compiler gets the text whose digest names the object,** and can open no other file | a file that is saved, or changed and changed back, between two readings would leave an object of other code under that name, for every checkout: in the simulation a desync | [A file that is saved during a compile](../reference/SWITCHES.md#a-file-that-is-saved-during-a-compile) has the proofs to repeat; `CompilerCacheRules.TheCompilerGetsTheTextThatNamesTheObject` fails when the files are compiled again |
| **No precompiled header, and nothing for coverage, with the cache on** | the compiler takes one whole text, and coverage counts the lines of that text | [Compiler cache](../reference/SWITCHES.md#compiler-cache) |
| **Only a folder that no other account can change is a cache,** also not through a group or a folder above it | the build runs what is in it, and on macOS all accounts are in the group `staff` | `Programs.ACacheIsOurFolderAndNobodyElseWritesToIt`, `ACacheThatAnotherAccountCanChangeIsNotUsed` with real folders |
| **An object is kept only of files that did not change while it was compiled** | ccache names it by one reading and the compiler reads again: in the simulation an object of other code is a desync | `CompileProgram.*` for Windows and `CompilerCacheRules.TheCompilerGetsTheTextThatNamesTheObject` for macOS and Linux, with the same [cases](../../tests/launch/compile-cases.txt) |
| **The text of a source goes to `ccache` through a pipe** | it is compared once and never read again, so no drive has to take it | [`ScfaPreprocess.sh`](../../cmake/ScfaPreprocess.sh) |
| **Off in every preset that is not a command's** | a build for other people is made from its sources | `CompilerCacheRules.IsOffByDefault`, `NoReleaseOrWorkflowUsesIt` |
| **A damaged, full or missing cache stops no build** | it saves time and is not needed for a result | keep the build that makes everything itself; `SharedCacheRules.NeverStopsABuildAndNothingIsFetchedPastIt` |

## GitHub's cache

It has 10 GB for the whole repository, and what was not read for longest goes first. [`cache-downloads.yml`](../../.github/workflows/cache-downloads.yml) fills it with what the builds download, [`parity-prewarm.yml`](../../.github/workflows/parity-prewarm.yml) with what the replay checks play, and three jobs keep the code that they compiled. [`cache.cmake`](../../cmake/settings/cache.cmake) lists it all.

| Decision | Reason | To change it |
|---|---|---|
| **One action saves,** [`save-cache`](../../.github/actions/save-cache/action.yml), for the default branch alone | an entry of another branch is read by that branch only, and takes the place of one that all read | `ActionsCacheRules.OneActionSavesAndOneKeyIsForOneContent` |
| **A job may write only when it saves.** Each workflow says `cache-mode: read`, or `none` when it uses no cache, and the saving job alone `write`. In a pull request it would reach only that pull request's own entries, and `save-cache` does not save there | a new step could fill the cache, or save under a name that all read | `ActionsCacheRules.CacheModeOfEachWorkflow`. What each mode allows: [GitHub's page](https://docs.github.com/en/actions/reference/workflows-and-actions/dependency-caching) |
| **One content has one key** | it is saved twice, and each job finds only one of them | the same rule compares the formulas |
| **An entry goes when a newer one of its kind is there:** a download in the last job of `cache-downloads.yml`, by the key that the files of master name, and what has a count or a run in its name in the action [`replaced-entries`](../../.github/actions/replaced-entries/action.yml): behind each run that may have saved one ([`cache-entries.yml`](../../.github/workflows/cache-entries.yml)), and in the weekly run between the new replays and the new maps, which have no room together beside the old ones | three replaced ones of LLVM's installer took 3.4 GB, and the maps of the replay checks were gone; later 60 of 94 entries were replaced ones, with 2.1 GB | the same rule compares the keys that the first job keeps with those that are saved, and asks for the same line ends on Linux and Windows; the test `cache_entries` has the second one choose from a list |
| **Each kind has a row in [`cache.cmake`](../../cmake/settings/cache.cmake):** who saves it and how large it may be. The rows together are below 10 GB | nobody saw what filled the cache | `ActionsCacheRules.EachEntryHasItsRow`. The summary of `cache-entries.yml` shows how much each kind holds. It warns of one that is over its row, and when the largest kind has no room to be saved anew |
| **The Linux checks take what master has compiled:** the two jobs of `linux-client.yml` and the one of `asan.yml` for Linux, through the [compiler cache](../reference/SWITCHES.md#compiler-cache). An object is found by the whole text of its source, its command and its compiler. The code is saved behind the build, from a push to master alone, when more than one source in twenty was compiled | each change compiled the whole engine, for 9 to 20 minutes in a job. Behind the tests it would seldom be saved: most runs on master are replaced by the next push | the actions [`compiled-code`](../../.github/actions/compiled-code/action.yml) before the configure and [`keep-compiled-code`](../../.github/actions/keep-compiled-code/action.yml) behind the build. Another job needs a word of its own, `-DSCFA_COMPILER_CACHE=ON` and a place in the rule |
| **A change that most sources read makes these jobs slower** than without the cache, as such a build has no precompiled header: 217 minutes of processor time in place of 113 when everything is new, 44 when nothing is (`linux-clang-x64-release-plain`, from 60 of 3,206 objects) | of 300 commits on master each reached 2% of the objects on average, five together 9%, which is about 60 minutes. In 7 of 100 such groups it was more than 40%, where the gain ends | compile what is not in the cache with the precompiled header ([Compiler cache](../reference/SWITCHES.md#compiler-cache)) |
| **What ships and what plays recorded games compiles everything itself** | an object of other code there is a desync with every other player | `ActionsCacheRules.OnlyTheseJobsTakeCompiledCode` |
| **No program that a build made is stored** | the replay check played with the `headless` of before a change, as its key left out a file that the sources are made from | the same rule; a check builds what it tests |
| **What a build reads is in its path filter,** also outside the folders of the sources | a change is checked by nobody | `ActionsCacheRules.WhatABuildReadsIsInItsFilter` reads the files' names from `cmake/` |

## What a red check keeps

The summary of a run that failed names the first failures and the command that repeats them at home. Below it stands an archive `red-<job>` for 14 days: the log of each step, the output of each failed test alone in `tests/`, the stacks of one that crashed, and what the machine was.

| Decision | Reason | To change it |
|---|---|---|
| **The last step of each job that builds or tests is [`red-job`](../../.github/actions/red-job/action.yml),** with `if: failure()` | 70 runs that failed in three days left nothing but the log of the whole job | `UploadRules.ARedJobKeepsWhatItKnew`; [`ScfaRedJob.cmake`](../../cmake/ScfaRedJob.cmake) writes it, and the test `red_job` reads what it writes. A new step puts what it prints into `<build>/red/<step>.txt` |
| **A crashed test starts once more under gdb** | the first crash leaves no stack in the container; one that does not come again leaves none either | the part with `STACKS` in that file |
| **Each upload says whom it is for,** in a word behind its days: a trace, a hand-over, a record, or for the checks. A hand-over to a later job is kept for one day | 80 GB were kept that nobody came back for | `UploadRules.EachUploadSaysWhomItIsFor` |
| **The Android app is kept only from a run that somebody started by hand** | releases have it | Actions, Android client, Run workflow |
| **A pull request sees by how much the client grows,** in the summary of the Linux and the Android client | nobody saw it before the release | [`client-size`](../../.github/actions/client-size/action.yml) compares with master's last build and fails nothing |

## Cleaning

| Decision | Reason | To change it |
|---|---|---|
| **One place deletes,** [`disk.cmake`](../../cmake/launch/disk.cmake), after it showed the list | a command that deletes by itself can take what somebody needs | put a new folder on the list with `scfa_list_file`. `CleanRules` finds a folder that a command fills and `clean` does not know |
| **Only what these commands made** | the game, its settings, the sources and `build/macos-client`, a folder in which people build the Mac app by hand and play from, belong to others | the commands build in folders of their own: `CleanRules.TheCommandsBuildInFoldersOfTheirOwn` |
| **A name proves nothing.** [`ScfaDelete.cmake`](../../cmake/ScfaDelete.cmake) alone deletes, replaces and renames for the commands and the caches: only what has a mark that names its own folder, what this process made, or a file whose head says so, and nothing behind a link | `update mods` deleted somebody's folder `scfa-re-update-backup`, and `clean` the files of another folder when `tmp` was a link to it. A mark that is copied with its folder is no proof: people keep files in copies | `Programs.DeleteAndReplaceOnlyWhatTheseCommandsMade`, `CleanRules.NothingElseDeletes`; [`on-windows.cmake`](../../tests/launch/on-windows.cmake) deletes real files. For another proof add it to that file, never an exception at a caller |
| **What is not ours but stands in the way gets another name,** `<name>.kept-<letters>` | the command goes on and nobody is asked | `clean` shows them with their size and the command that deletes them: `CleanRules.NothingThatProtectsFilesIsLeftOut` |
| **What is in use stays, and so do crash reports** | a running game would lose its files; a report cannot be made again | `CleanRules.NothingThatProtectsFilesIsLeftOut` |
| **A checkout on a disk that is not connected still counts** | it comes back, and what it needs would be gone | `Programs.ACheckoutOnADiskThatIsNotConnectedIsNotGone`; `clean cache` frees everything |

## Work at the same time

| Decision | Reason | To change it |
|---|---|---|
| **One command at a time in a build folder,** the next one waits and says for whom | two builds in one folder write the same files | `scfa_lock` in [`steps.cmake`](../../cmake/launch/steps.cmake) |
| **A mark that another process is just replacing is read again,** by `scfa_read_file` in [`ScfaWriteFile.cmake`](../../cmake/ScfaWriteFile.cmake) | a configure fetches everything at once, and each process marks the folder of the downloads. Windows refuses to read a file at that moment, and `file(READ)` would end the configure | `Programs.AMarkThatIsBeingReplacedEndsNobody` |
| **One lock for each entry of the cache, and never two at once** | many checkouts build at the same time; whoever holds one lock and waits for another can wait forever. `clean` looks at each entry again under its lock, because a build may have taken it since the list was made | `SharedCacheRules.EveryEntryIsUsedUnderItsLock`, `NoFunctionLeavesALockBehind`, `Programs.AreAskedAgainBeforeAnEntryGoes` |
| **A disk without locks for Windows is refused,** as that of a clone in WSL is (`\\wsl.localhost`). [`ScfaLock.cmake`](../../cmake/ScfaLock.cmake) first asks each folder for that, without a `TIMEOUT` | with a `TIMEOUT`, CMake [asks such a disk without an end](https://gitlab.kitware.com/cmake/cmake/-/blob/v4.5.0/Source/cmFileLockWin32.cxx#L69-107): `test races` stood there for four hours | `Programs.ADiskWithoutLocksIsRefusedAndNotAskedForever` |
| **Start files in a folder for each choice of game folders,** never changed once they are there, and deleted on Linux when no game uses it any more | the game reads them again when it changes the mod, while a second one may have started | [`scfa-launch`](../../tools/release/linux/scfa-launch) and its Windows twin |

## Checks

| Decision | Reason | To change it |
|---|---|---|
| **A file for each workflow of a pull request** in `cmake/launch/checks` | "passed" is only true when `check` knows every workflow | [How to connect a check](../../CONTRIBUTING.md#how-to-connect-a-check) |
| **A part gives its lock back before the next one starts** | two checks at once, with their parts in another order, waited for each other for ever | an order rule in [`CleanRules.cpp`](../../tests/launch/CleanRules.cpp) |
| **What cannot run here is named at the end,** and never counts as passed | the author learns it before the push, not from GitHub | `scfa_check_needs` in [`check.cmake`](../../cmake/launch/commands/check.cmake) says it |
| **One table of linters and formatters** for `format`, `test`, `check` and GitHub, a file for each kind in [`cmake/launch/linters`](../../cmake/launch/linters). Their versions and digests stand in [`tools.cmake`](../../cmake/settings/tools.cmake) | a second list would miss a new file or language, and "passed" would mean something else in each place | [Linters and formatters](../rules/every-script-passes-its-linter.md) |
| **The tests of `launch/` read the files and write none** | they run in seconds on each system and cannot harm the computer | what only a real Windows can show is in [`on-windows.cmake`](../../tests/launch/on-windows.cmake), which [`windows-commands.yml`](../../.github/workflows/windows-commands.yml) runs for each pull request that changes a command |
| **Every build that somebody plays needs the check of the simulation's math functions:** only `Debug`, the build that records a profile and on Windows `headless` of the build that hashes calls go without, and say so | the system's `sin` is not the same everywhere, and the players would leave each other's game. Without optimization the check finds only small helpers, which its list does not name; the counters of a recording keep small functions that nothing calls, and the build that hashes calls keeps each one | `Programs.OnlyABuildNobodyPlaysGoesWithoutTheMathCheck`, `EffectRules.TheSettingsAreTriedAtEachConfigure` |
| **Each program with the simulation that players or servers run is looked at,** the server too: its math functions, and the order of its static initializers, for which a release needs Ninja | `server` ran the same simulation, and neither look reached it | `EffectRules.EachGameIsLookedAt`, `Programs.NoReleaseGoesWithoutTheLookAtTheOrder`, `Programs.TheOrderIsReadInTheMapOfEachLinker` |
| **An option that no file reads stops `build`, each time** | CMake names it only the first time in a folder, and a misspelt one did nothing from then on | `Programs.AMisspeltOptionIsRefusedEachTime` |
| **`build` takes the type off an option, and no pattern in its name** | CMake does not see that a declared option was read when it came with a type, and would refuse a right one; with a `*` it would forget every option that fits | `Programs.AnOptionReachesConfigureWithoutItsType`, `Programs.StopAtAWordThatTheyDoNotKnow` |
| **A command that finds nothing to do says so.** `test scripts` names the line that looks at every file, and still looks at the list of files that are not clean yet | it ended well without a word, as if it had looked at something; and that list can name a script that the change deletes | `Programs.ScriptsSaysWhenNoneIsChanged` |
| **A flag counts wherever it stands, and a word in the wrong place is refused** | both went to the game or to `ctest`, which say nothing of a word that they do not know: a look at the steps started a build, and `play debug` with a processor started another game than asked for | `Programs.ADryRunMayStandBehindTheKindOfBuild`, `Programs.AWordInTheWrongPlaceIsRefused`; a new word of a command is read before the rest is handed on |
| **`build` makes one program alone when you name it, and says where it is** | headless was built only inside `test replays` and `profile`, the map editor by no command, and nothing said that `build` makes the server too | `Programs.BuildTakesOneProgram`; a new program is a line `SCFA_BUILDS_<program>` in `cmake/launch/systems/<system>.cmake` of each system that has it |
| **A recorded game that differs fails `test replays`** | the sim says it in a line of its log, and `scfa_replays` finds it by its words: when only one of the two changed, every game passed | `ReplayTool.AGameThatDiffersIsADesync`; the words are in [`SimChecksumMessage.h`](../../src/moho/sim/SimChecksumMessage.h) and [`Course.cpp`](../../tools/replays/Course.cpp) |
| **What plays the recorded games is built only when its own files change** | it stands beside `headless`, and a change of the engine must not cost its build too, nor a change of it a build of the game | [`tools/replays`](../../tools/replays/README.md) is a project of its own; GitHub builds it once in each run, as no built program is stored there |
| **A recorded game that cannot be read is no game that the check does not support** | a download that was cut off counted like a game with another mod: it dropped out for good, and the check on GitHub passed without it | `ReplayTool.ADamagedRecordingIsFetchedAgainOrNamed`, and for the runner at home `ReplayRunner.ALostDownloadIsTriedAgain`; the kinds of answer are in [`Faf.h`](../../tools/replays/Faf.h) |
| **Each command stands in one group,** the same in `help` and in the guides | whoever looks for a command knows what he wants to do, not its name | `Group:` at the head of its file; `CommandRules.EachStandsInItsGroup` |
| **How a command builds is asked for, never assumed,** and means the same behind every command | a game of the wrong kind looks like a slow engine, and tests of the wrong kind like right ones | a new word is a row in [`parts.cmake`](../../cmake/settings/parts.cmake), and its build presets for three systems: `PartRules.EachCombinationRunsOrSaysWhy`; for the lines that people copy, `PartRules.EachWrittenCommandRuns` |
| **A guide names only what is there** | whoever starts from nothing can only copy the line | `GuideRules.EachCommandInAGuideExists` |
| **A block to paste runs as it stands:** it has no comment, and nothing behind a line with `sudo` | a Mac's shell takes `#` for a word when it is typed, and an apostrophe after it leaves the shell waiting for the second one; `cmd` on Windows has no `#`. `sudo` hands its own program what was pasted behind it, so [the next lines never run](https://github.com/SergiusDu/scfa-re/actions/runs/51269971867) in a shell that does not take a paste as one piece | `GuideRules.ABlockToPasteRunsAsItStands` finds both in the `sh` and `bat` blocks of the guides; `bash` marks a script |
| **Guides name the command** | two commands in the guides lead to two different builds | `check-files.cmake` finds a build by hand that a command does |
| **Git holds each script that is started by its path as a program** | macOS and Linux refuse another one, and nothing tells on Windows ([#846](https://github.com/Draiget/scfa-re/issues/846)) | `check-files.cmake` finds one in a guide, a workflow or `launch`; `git update-index --chmod=+x <file>` corrects it |

## The game that people download

| Decision | Reason | To change it |
|---|---|---|
| **A package without the version of a release keeps the object files that the same compiler and SDK have made,** and never a setting. In doubt, and with `--version`, the folder starts over | each new build of the Mac app compiled the whole game again. What a setting or another compiler leaves behind would be in the game that people play | `Programs.APackageKeepsTheObjectsOfTheSameCompiler` |
| **Only `package` makes a package,** also in the workflow that publishes | the workflow, a script for Windows and one for the Mac each had presets, options and lists of files of their own. They came apart: one package had loose data beside the game that another left out, and Linux players got a game without the stored profile | [BUILDING.md](BUILDING.md#the-game-that-people-download) says how to add a package. `ReleaseRules.OnlyTheCommandMakesAPackage`, `PackagesComeFromTheTestedPresets` |
| **Each package is looked into before anybody gets it** | a missing file, library or signature shows only on a computer that is not the builder's | a stronger look in `cmake/launch/release/<system>.cmake`. `ReleaseRules.EachPackageIsLookedInto` |
| **A package for newer processors has its row in the name,** and the table decides which there are | FAF, the installer and the updates take a package by its name, and one with newer instructions does not start on older processors | the row in [`processors.cmake`](../../cmake/settings/processors.cmake), after recorded games on such a processor. `ReleaseRules.EachPackageIsLookedInto`, `EachReleasedPackageHasItsJob` |
| **It is configured anew and without the compiler's cache** | a setting of an earlier call would stay in the folder and go out to players; a package depends on nothing but its sources | `ReleaseRules.EachPackageIsLookedInto`, `CompilerCacheRules.IsOnInThePresetsOfTheLaunchCommandsOnly` |

## On Windows

[`ProgramTests.cpp`](../../tests/launch/ProgramTests.cpp) gives the commands made-up answers of Windows and runs on each system. [`on-windows.cmake`](../../tests/launch/on-windows.cmake) asks Windows itself.

| Decision | Reason | To change it |
|---|---|---|
| **A long list goes to a program in parts,** with `scfa_take_part` of [`ScfaLongLists.cmake`](../../cmake/ScfaLongLists.cmake) | a command line holds 32,767 characters. A longer one does not start: `clean` then deleted nothing, and a text was lost without a word | `ScriptRules.NoListOutgrowsACommandLine` finds a list that goes to a program whole |
| **A folder is in use when it cannot be given its own name** | Windows tells nobody in which folder a program works, and deleting would stop halfway | `scfa_program_in` in [`windows.cmake`](../../cmake/launch/systems/windows.cmake). When PowerShell cannot look, the folder stays and the reason is said |
| **FAF's client is found by its command line,** which `tasklist` does not show | it is a `java.exe` like any other. `update` would change the mods below a client that runs | `SCFA_RUNNING_COMMANDS` in the same file |
| **The programs of Git are called by their whole names** | Git's installer puts only `git` on PATH. Without `test.exe`, `health` called every folder unwritable | `scfa_system_programs` in the same file |
| **Each option of the game is kept in a variable of its own** | a CMake list loses an empty option and splits one at `;` | [`scfa-launch.cmake`](../../tools/release/windows/scfa-launch.cmake), where `cmd` makes the junctions, since PowerShell 5.1 reads `[` in a name as a pattern |
| **`health` names what a build cannot work with** | a `%` in `TEMP` stops LLVM with "Unable to create temp file", and from about 125 characters in the checkout's path CMake's own trials fail. Neither names the reason | `scfa_system_health` in the same `windows.cmake` |
| **The sampler looks at each round whether the game has ended,** and measures with a clock that nobody sets | after the clock was set back, `perf` went on sampling a game that was gone | [`sampler64.py`](../../scripts/perf/sampler64.py) `ScriptRules.TheSamplerEndsWithTheGame` looks at both |

What stays as it is: PowerShell hands the arguments of a `.cmd` file to `cmd`, which reads some characters in its own way ([README.md](../../README.md#windows-1)) and refuses more than about 8,100 of them. A `;` in the checkout's path is refused with its reason, because CMake reads it as the end of a name.

## On Linux

`LinuxRules.NothingThatProtectsOthersIsLeftOut` keeps these, where no other rule is named.

| Decision | Reason | To change it |
|---|---|---|
| **What root installs is fetched into a folder of `mktemp -d`** | anyone can make a file in `/tmp` first, and change it between the check of its digest and `sudo install`: another user's program then ran as root | [`toolchain.sh`](../../tools/linux/toolchain.sh); `LinuxRules.RootInstallsNothingFromAFolderOfEverybody` finds a fixed name |
| **The key ring of a former run goes before apt is called** | it can hold more keys than LLVM's, and apt would install what they have signed | [`toolchain.sh`](../../tools/linux/toolchain.sh), `LinuxRules.AptBelievesNoKeyOfAFormerRun` |
| **A newer `ccache` of the user stays** | the script replaced any other version, newer ones too | the comparison in [`toolchain.sh`](../../tools/linux/toolchain.sh) |
| **A container's limits decide the number of jobs,** those of both versions of control groups | a container has fewer threads and less memory than its computer, and the system ends a build that takes more | `scfa_cgroup_limits` in [`linux.cmake`](../../cmake/launch/systems/linux.cmake), and `group_limits` in [`render.py`](../../tools/ui-textures/render.py) with its test in `test_render.py` |
| **`/proc` tells who uses a build folder,** also for a game of another user, whose command alone can be read | `clean` deleted the program of a game that root had started | [`linux-programs.sh`](../../cmake/launch/systems/linux-programs.sh) |
| **A folder of start files goes when no game uses it:** none has a lock on it, and no command that runs names it | each version of FAF's files left one for good. A game that started itself again has no lock any more, so both have to be asked | the end of [`scfa-launch`](../../tools/release/linux/scfa-launch) |
| **The debugger's terminal gets each option as it is,** a line end at its end too | the shell takes that away in `$(...)`, and the game got another option | [`linux-terminal.sh`](../../cmake/launch/systems/linux-terminal.sh) |

## Updates

| Decision | Reason | To change it |
|---|---|---|
| **A mod is whole, old or new, whenever `update` ends** | Ctrl+C or a power cut between two steps left a vault without the mod. The steps to come are written down first, and the next `update` finishes or takes them back | `Programs.AnUpdateThatIsEndedAnywhereLeavesOneWholeMod` ends it before each step; add a step there as well |
| **One lock for the game's settings,** held by `update` and by a game that starts | two updates wrote one settings file, and a game could read half of a change | `UpdateRules.ItLooksBeforeItChanges` |
| **Work of yours stays:** your branch, your commits, changed files, mods that are links or git checkouts | git cannot bring back what was never committed | `UpdateRules.ItNeverDropsAnything` and `NothingThatProtectsPeopleIsLeftOut` |
| **A mod is replaced only when each of its files is as FAF published it** | people edit mods, and the folder can be the only copy. It stays where it is: a second folder of the mod would be a second mod for the game and for FAF's client. The files are looked at once more after the old folder was moved, and a link or a name that cannot be compared keeps the mod too | `Programs.AnUpdateLeavesAModThatSomebodyEdited`; what `update` brought is listed in the mod's `.scfa-re-files`, else the published package decides |
| **Only a real archive counts as a version of a mod** | a proxy answered every address with a page, and `update` asked for version after version for ever | `Programs.TakeNoPageForAVersionOfAMod` |
| **A commit is asked for by its name,** never read from `FETCH_HEAD` | an editor fetches in the same checkout, and the name then leads elsewhere | `UpdateRules.ItNeverDropsAnything` |
| **When the running programs cannot be listed, nothing is replaced** | "not seen" is not "not running", and a game that runs loses its files | `Programs.ThatDoNotTellWhetherTheClientRunsStopAnUpdate` |

## The command `scfa` in every folder

| Decision | Reason | To change it |
|---|---|---|
| **It runs a checkout around the current folder only when that belongs to you** | in a folder that others can write it ran their code as you; git closed the same hole with `safe.directory` | `Programs.PathKnowsTheFilesOfTheShellAndWhoseCheckoutItRuns` |
| **A shell's start file is replaced as a whole,** and never without a home folder | a stop in the middle left half a file, and an empty `HOME` led to files of the system | `CleanRules.AStartFileIsNeverHalfWritten` |
| **zsh's file is looked for in `ZDOTDIR`** | zsh does not read the one in the home folder then, and the command was not found | the same test as in the first row |

## What programs say and take

| Decision | Reason | To change it |
|---|---|---|
| **A long list goes to a program in parts or in a file** | Linux refuses an argument over 128 KiB and Windows a command over 32,767 characters: the program did not start, and that looked like "nothing found" | `ScriptRules.NoListOutgrowsACommandLine`, `Programs.GetALongListInPartsThatStart` |
| **A command stops at a word that it does not know,** before it starts anything, and names its help | `build play -DNAME` went on and ended in an error of CMake | `Programs.StopAtAWordThatTheyDoNotKnow` |
| **ctest looks at its options before the build,** once, in an empty folder: `test`, `test coverage`, `test races` and `test memory` hand them on | ctest reads them only after everything was built; on Windows a mistyped one cost 20 minutes and tested nothing. A list of our own would grow old | `Programs.AnOptionThatCtestDoesNotTakeStopsBeforeTheBuild`; call `scfa_build_tests` with the options |
| **A list of files knows its folder through `scfa_glob_pattern`** | in a checkout named `a [1]` CMake read the name as a pattern, found nothing, and `check` passed without its parts | `ScriptRules.EachGlobKnowsItsFolder` |
| **Names of files come from git without its quotes, letter for letter** | a changed file with `ä` or a quote in its name did not count, so its check did not run | `Programs.ReadTheNameOfEachChangedFile` |
| **A finding of a linter names its file as git does,** with `/` on Windows too | the files on `not-clean.txt` were blamed on Windows, and `format` struck all of them off it | `Programs.OfWindowsNameAFileAsGitDoes` |
| **A run without a single test is a failure** (`--no-tests=error`) | a wrong filter passed | `ScriptRules.NoTestIsNoSuccess` |
| **No line hides the status of a check** (`\|\| true`) | the workflow is green and nothing was checked | `CheckRules.NothingGoesPastTheCheckOfTheWorkflows` |
| **ctest itself reads each test command of the workflows,** and each test that one selects by its name is registered | a lost space started no test, and showed only when the job ran | `CheckRules.EachTestCommandOfAWorkflowStarts` |
| **The rules run in parts, side by side,** and ctest itself is asked whether the parts together have every rule | one after the other they were most of the time of the Linux tests; a part that is gone would leave the others green | `CheckRules.ThePartsOfLaunchHaveEachCase`, a test of its own too: `launch_parts` |
| **A tool that the Linux build makes starts the Linux workflow** when a pull request changes it | a fault in the server's test player was found by the nightly release alone ([#1019](https://github.com/Draiget/scfa-re/issues/1019)) | `paths` in [`linux-client.yml`](../../.github/workflows/linux-client.yml); `LinuxRules.EachToolOfTheBuildStartsTheWorkflow` reads which folders of `tools/` the build names |
| **The rules run for each pull request,** without a list of paths | a change of a workflow, a guide or the mode of a script alone started none of the rules that read it | `CheckRules.NothingGoesPastTheCheckOfTheWorkflows`, and `check-files.cmake` the other way round |
| **A job that checks a pull request has one condition,** `scfa_check_condition`: always here, in a fork by hand alone. One with a secret or a writing right runs here only | the condition named this repository, so nobody could try a check in a fork without changing the workflow, and that change made other rules fail | `CheckRules.ACheckStartsByHandInAFork`; change the words in [`workflows.cmake`](../../cmake/launch/workflows.cmake), then the jobs that the rule names |
| **A job with a secret or a writing right starts in this repository alone,** whatever starts it, `pull_request_target` and `workflow_run` too; a secret counts in each form: `secrets.X`, `secrets['X']`, `secrets: inherit`, `toJSON(secrets)`, in the `env` of the workflow, a job or a step | in a fork such a job would fail for want of the secret, or write with the rights of a stranger's repository | `CheckRules.APrivilegedJobCannotStartInAFork`; a new form gets its planted case there |
| **A silent server ends a download, a slow one does not** | a connection that was dead held a build for ever | `ScriptRules.NoCallWaitsForASilentServer`, `Programs.EndACallToASilentServer` |
| **Each script keeps its line ends in every checkout** ([`.gitattributes`](../../.gitattributes)) | a shell cannot run a script with Windows line ends, and `cmd` loses its labels with the others | `ScriptRules.EachProgramHasItsLineEndsInEveryCheckout` |
| **[`.gitignore`](../../.gitignore) names what tools leave, and no file of the project** | an ignored source is missing in the commit and nobody is told | `ScriptRules.NoFileOfTheProjectIsIgnored`; the Linux client's workflow fails when git sees a file of the build |
| **A download that a server refuses for the moment is asked for again**, up to five times, with 31 seconds of waiting in all: files, git's commits, and `curl` in the scripts. CMake and `map_java.py` give up at once when a file is not there or this computer has no network; `curl` cannot tell a broken connection from a missing file, and asks for both again | GitHub answered 504 for some minutes, and three jobs failed that had nothing wrong | `Programs.AskAServerAgainThatRefusesForTheMoment`, `ScriptRules.ARefusedDownloadIsAskedForAgain` |

## The other rules

Each rule prints what breaks without it. `ScriptRules.TheGuidesNameEachRule` fails when a rule has no line in a guide, and when a guide names one that is gone.

| Rule | What it keeps |
|---|---|
| `CommandRules.EachHasItsHelp`, `EachHasItsFileAndItsRow`, `HelpNamesEachCommand`, `UpdateRules.EachPartHasItsHelpAndItsFunction` | a command or a part of one that nobody can find is not there |
| `CommandRules.WhatPeopleStartIsExecutable`, `ScriptRules.AShellCanReadItsFilesInEveryCheckout` | a double-click works in a fresh checkout |
| `CommandRules.TheyStartWhatTheySay`, `EachIsMadeOfStepsThatExist` | the start files call the command they are named after, and a command only steps that are there |
| `CommandRules.CheckReadsWhenToPlayGames` | `check` plays games when GitHub does |
| `CommandRules.TheBuildsThatLookForErrorsFindThem` | the sanitizers' builds stop at an error |
| `ScriptRules.EachSaysForWhichCMakeItIsWritten`, `AnOlderCMakeCanRunEachRegularExpression` | the scripts run on the oldest CMake that the build takes |
| `ScriptRules.NoConditionReadsAMatchTooEarly` | `if(a MATCHES b AND ... ${CMAKE_MATCH_1})` decides with what the match before it found: a list of files lost the entry behind the one that was gone |
| `ScriptRules.NoTimeLimitAndNoFixedNumberOfJobs`, `TheMachineDecidesTheNumberOfJobs`, `NoPresetGivesUp` | a slow computer finishes, a fast one is used whole |
| `ScriptRules.NoTestProgramIsOptimizedAtItsLink` | a test program does not take minutes to link |
| `ScriptRules.AnUpdateCanReplaceTheStartersOfWindows` | `cmd` reads a batch file while it runs, so an update may change it only behind its last line |
| `CleanRules.ItLooksAndAsksBeforeItDeletes`, `NothingElseDeletes`, `KnowsEveryFolderThatACommandFills` | nothing is deleted unseen, and nothing is left for good |
| `ScriptRules.GitWorksOnTheRepositoryOfTheFolder` | a command that a Git hook starts never changes the repository of that hook: Git hands its own on in variables |
| `Programs.WhatWindowsCannotDoRunsInWslOrSaysWhy` | [`test races` on Windows](#test-races-on-windows) starts nothing where WSL lacks something and says so: by itself with the status 1, in `test release` under "NOT TESTED here". What a run left is ended by our mark, and `clean` waits for who works in the build |
| `CommandRules.WslStaysItsOwners` | WSL is the person's: no file of ours switches it off, ends or deletes a Linux in it, or writes its settings |
| `Programs.AStretchIsReadInEachFormAndRefusedInAnyOther` | [a stretch of a game](#a-stretch-of-a-recorded-game) means the same beats in every form, and a word that is none is refused before anything is built |
| `ReplayTool.OnlyAWholePointIsKept`, `ReplayTool.AGameStartsFromNoDamagedPoint`, `KeyframeFile.TakesExactlyItsLimitAndNotOneByteMore` | a [saved point](#what-a-saved-point-is) that was cut would let a stretch start from a wrong state, and one without a limit could fill the disk |
| `Programs.TheOldestPointGoesAndNoneInUse` | the oldest [saved points](#a-stretch-of-a-recorded-game) go when there are too many, and one that a game starts from stays |
| `ReplayTool.PointsTakeTheirShareOfTheDiskAndNoMore`, `ReplayTool.TheSystemLimitsTheFilesOfAStretch` | a run writes no more for its [saved points](#a-stretch-of-a-recorded-game) than their share of the free disk, and sets aside what each copy takes before anybody writes it; on macOS and Linux the system also stops a file that would fill the disk, and on Windows headless alone keeps to its limit |
| `Programs.ThePointsTakeWhatAPersonAllows` | `SCFA_POINTS_SHARE` and `SCFA_POINTS_KEPT` count when somebody sets them, a wrong word is refused before a build, and the line that says what the points took comes out whole |
| `Programs.ARunCopiesNoMorePointsThanItMay` | the points that a run takes from the shared cache count too, a damaged one as well |
| `Programs.ARecipeGetsItsWordsAsTheyAreWritten` | a program of a [step made once](../reference/SWITCHES.md#shared-cache) gets each word whole, whatever is in it |
| `Programs.ReadTheNotesOfManyCheckouts`, `PrintALongList`, `MeasureManyFilesOfTheCache` | long lists arrive whole on every system |
| `Failures.OfABuildAreWhatTheCompilerSaid`, `Failures.OfTestsAreTheOutputOfThoseThatFailed`, `Failures.NameEveryWayInWhichAProgramEnds` | the short output holds what failed: each program that failed, crashed or ran too long, however ctest writes it |
| `ReplayTool.AKnownDesyncHidesNoOther` | a recorded game with a known desync passes only while it differs at the known beat; another desync of the same game fails the check |
| `Failures.OfALongFailureKeepTheError` | the line with the error stays in the short output, also when a program says more than the output shows |
| `ReplayTool.AKnownDesyncHidesNoOther` | a recorded game with a known desync passes only while it differs at the known beat; another desync of the same game fails the check |
| `LogRules.NoMessageIsForTheDebuggerAlone` | what the engine has to say goes through its log: a message for an attached debugger alone is in no player's log |
| `SkipRules.TheGamesEffectFilesAreNeverMissedInSilence` | a test that needs the game's effect files is skipped without them and never passed, and the Linux workflow has the files |
| `UploadRules.EachUploadSaysWhomItIsFor`, `ARedJobKeepsWhatItKnew` | GitHub [keeps](#what-a-red-check-keeps) what somebody reads, for as long as they need it, and a job that fails leaves more than its log |
| `LintRules.NothingIsLeftOutWithoutAWord`, `TheWorkflowHasNoListOfItsOwn`, `EachProgramHasItsDigest` | each file that git tracks has somebody who looks at it, with programs that nobody can exchange; one that is missing or crashes never counts as passed |
| `LintRules.NoCheckIsSwitchedOffForAllFiles`, `EachCheckThatIsOffHasItsReason` | no setting hides what the [linters](../rules/every-script-passes-its-linter.md) are there to find |
| `Programs.FormattingAPartKeepsTheRest` | in a file with old findings `format` changes your lines and no other, each at its place |
| `LinkerCacheRules.IsBoundedAndKnownToTheCommands` | the linker's cache cannot fill the disk, and `clean` knows it |
| `SharedCacheRules.EveryEntryHasADigestInItsName`, `EveryDownloadHasItsDigest`, `NothingThatKeepsItRightIsLeftOut`, `ItsStepsAreInTheOrderThatKeepsItRight`, `OnlyItsOwnFunctionsChangeIt` | an entry of the [shared cache](../reference/SWITCHES.md#shared-cache) is what its name says, or is made again |
| `SharedCacheRules.WhatACheckoutTakesItNotes`, `GitLeavesThePatchesAsTheyAre`, `EachFileThatDrawsThePicturesCounts` | `clean unused` keeps what a checkout uses, and a changed source gets an entry of its own |
| `SharedCacheRules.GitLeavesOutEveryDownload` | `git status` shows your changes and nothing that the configure downloaded; a new download needs its line in [`.gitignore`](../../.gitignore) |
| `CompilerCacheRules.NothingThatDecidesAnObjectIsLeftOut`, `EveryScriptOfACompileCounts`, `TheCompilerGetsTheTextThatNamesTheObject`, `TheObjectOfTheTextIsTheOneOfTheFiles` | the [compiler cache](../reference/SWITCHES.md#compiler-cache) never gives an object of other sources |
| `CompileProgram.KeepsWhatTheScriptKeeps`, `EveryWordAndEveryByteCounts`, `AnOptionThatOnlyTheCompilerGetsCounts`, `KeepsNothingWhenAFileChangedForAMoment`, `KeepsNothingThatDependsOnAFileThatNobodyReads` | the same on Windows, where the program [`ScfaCompile.h`](../../cmake/ScfaCompile.h) stands before ccache: it never gives an object of other sources or options |
| `CompileProgram.KeepsNothingWhenAnAnswerChangedForAMoment`, `KeepsNothingOfAFileThatOnlyTheCompilerOpens`, `KeepsNothingWithoutOneCertainList` | the compiler finds the files that the reading of the text found, no other one and none less, also those that only `__has_include` asks for, which stand in no text. clang's own list says so, so it has to be one certain list, written by this very compile. A new input that clang lists for the compile alone needs its own check first |
| `CompileProgram.KeepsNothingWhenAFolderWasSwapped`, `KeepsNothingWhenAFolderCannotBeLookedAt`, `KeepsNothingWhenTheLookAtTheCheckoutFailedOnce`, `KeepsNothingOfAFileWithoutAState`, `KeepsNothingWhenAFileOfTheTextAloneWasChanged` | an object is kept only when the state of each file, and of each folder on the way to it from the checkout or the build folder on, can be told and is the same after the compile: a folder that was swapped for another one and put back shows it by its own times alone. A name leads there also by its whole path, so the two are known by their number |
| `CompileProgram.KeepsASourceWhenAFolderOfNoHeaderOfItsChanged`, `LooksAtEachFileOnceBeforeAndOnceAfterTheCompile` | that check costs no hit and little time: folders of the system, and those of the build that hold no header of the source, may change, and each file is looked at once before and once after the compile |
| `CompileProgram.TheEndsOfTheLinesCount`, `TheConfigurationFilesCount` | an object has the checksums of the files as they are on the drive, and the options that clang takes from its [configuration files](../reference/SWITCHES.md#compiler-cache) |
| `CompileProgram.OneAtATimeWritesAnObject` | [two builds in one folder](../reference/SWITCHES.md#two-builds-in-one-folder) never put the object of the one under the name of the other |
| `CompileProgram.TakesNothingWithAListThatWasCut`, `KeepsASourceOfTheBuildFolder` | Ninja gets the list of the files only when it is whole: it names the source, ends its last line and has no sign that more follows |
| `CompileProgram.KnowsTheListOfEachCMake`, `KeepsASourceThatAsksForAFile` | the cache takes and gives objects with each form in which CMake asks clang-cl for that list: `/showIncludes` up to 4.2, `-clang:-MF` since 4.3. A form that is not known sends every source past the cache, and nothing says so; a newer CMake with another one needs it in `ListOf` of [`ScfaCompile.h`](../../cmake/ScfaCompile.h) |
| `CompileProgram.TakesAnObjectFromTheCache`, `AnotherCheckoutFindsTheObject`, `TakesALongCommandFromAFile`, `CompilesWithoutTheCacheInTheSameWay`, `AMistakeIsTheCompilersToTell` | the program finds what was compiled, also for another checkout, and without the cache it compiles the same |
| `compiler_cache` ([`compiler-cache.cmake`](../../tests/launch/compiler-cache.cmake)), on each system | the real ccache and the real compiler, on one small source: a second checkout finds the object, equal byte for byte, another header, macro or option is compiled, and after a hit Ninja still knows the header |
| `with_pull_requests` ([`with.cmake`](../../tests/launch/with.cmake)), on each system | the real git, on small repositories that it makes: each example of [the guide](#pull-requests-that-are-not-merged-yet), conflicts, foreign code, and that nothing of a person goes |
| `CompilerCacheRules.NoSettingUndoesAnother`, `NothingGoesAroundTheGuard`, `IsOnBeforeTheFirstTarget`, `IsOnInThePresetsOfTheLaunchCommandsOnly` | its settings hold for each object of the builds that ask for it, and for no other build |
| `LinkerCacheRules.IsBoundedAndKnownToTheCommands`, `Programs.LinkAlsoWhenTheCacheIsDamaged` | the [linker cache](../reference/SWITCHES.md#linker-cache) stays small, `clean` finds it, and a damaged one costs time and never the link |
| `Programs.TellOnWindowsWhetherAFolderIsInUse`, `ShowTheClientOnWindowsInAJavaOfItsOwn`, `OfGitTellOnWindowsWhetherAFolderCanBeWritten`, `FindOnWindowsTheFoldersThatTheClientWrote` | the decisions of [On Windows](#on-windows), on each system with made-up answers |
| `OptimizeRules.TheCallOfOthersStaysValid` | others build a release tag for their players with `cmake --preset clang-x64-release` and the target `scfa_main`; a new name would break their release, not ours |
| `OptimizeRules.TheOptionsStandInOnePlace`, `TheRowsOfTheSettingsAnswerForEachSystem` | an option of the compiler or the linker is a row of `cmake/settings`, with an answer for each system and processor: one that stands elsewhere reaches one system, and nobody notices that the others lack it. What cannot stand there is listed in the rule with its reason ([Settings](BUILDING.md#settings)) |
| `OptimizeRules.TheMemoryTestsPassOverNothingUnsaid` | `test memory` passes over the faults that [`memory-ignored.txt`](../../cmake/settings/memory-ignored.txt) names, each one object with the open issue that cures it. Anything wider would hide a fault that nobody knows. Cure the fault and take its entry out; a new entry needs its issue above it |
| `OptimizeRules.TheMemoryTestsWatchTheEnginesBlocks` | on Windows AddressSanitizer passes over the heap functions of the system, from which the engine takes its blocks. The build of `test memory` takes them from `malloc`, and no other build does. `Heap.AFaultInAnEngineBlockIsSeen` is the proof: it makes such a fault and expects the report. Keep the row `engine-blocks` of [`diagnose.cmake`](../../cmake/settings/diagnose.cmake) |
| `OptimizeRules.TheMemoryTestsLeaveExceptionsWhole` | with clang on Windows the code that finds a local used after its function has returned [breaks C++ exceptions](https://github.com/llvm/llvm-project/issues/215376): sound ones are reported, others crash. The build of `test memory` leaves that code out on Windows only; Linux and macOS keep it, and their presets switch the check on. Remove the row `address-returned` of [`diagnose.cmake`](../../cmake/settings/diagnose.cmake) when the release of LLVM in [`tools.cmake`](../../cmake/settings/tools.cmake) has the issue solved, and give the Windows preset `detect_stack_use_after_return=1` again |
| `OptimizeRules.TheMemoryRuntimeHasItsPlaces` | on Windows the linker takes a function from the first file that has it. The `malloc` of AddressSanitizer stands before all objects and libraries, and its `operator new` behind them, or no program links: `duplicate symbol` |
| `OptimizeRules.LocksInTheWrongOrderAreReportedOnMacOs`, and the test `lock_order` | `test races` reports two locks that are taken in both orders. On macOS it does so only with the options `detect_deadlocks=1`, which Apple's compiler has off, and `ignore_noninstrumented_modules=0` |
| `ThreadRules.NoStaticObjectWaitsForItsThreadAtTheEnd` | a program that has done its work ends. On Windows one can wait for ever for the thread of a static object; the head of [`ThreadRules.cpp`](../../tests/launch/ThreadRules.cpp) has the reason and the three ways out |
| `ThreadRules.EachThreadStartHasItsRowAndPlace`, `EveryNetlinkCallbackPlacesItsThreadFirst`, `TheSimulationTakesTheFramesClassAndLoadersALowerOne` | each place that starts a thread says what it works for. The frame, the simulation and the threads that carry other players' packets ask the system for the same class; a thread that works in the background may ask for less, and its row says whether a frame may wait for it. One forgotten start is late packets or a stutter on a busy computer, and no test of the game shows it. A new start gets its row in [`ThreadRules.cpp`](../../tests/launch/ThreadRules.cpp) |
| `ThreadRules.TheGameWaitsForNoOtherProgram` | on Linux, Android and macOS the code of the game never waits for another program to end: it calls neither `waitpid` nor `waitid`. A slow disk can hold up even a program that was killed, and the frame that waits for it stands as long. `platform::posix::EndOf` answers at once whether it has ended, so ask it at each beat. Windows still has such a wait ([#1058](https://github.com/Draiget/scfa-re/issues/1058)) |
| `KeyRules.EveryDefaultKeyIsOnASmallKeyboard`, `TheEditorTakesNoKeyFromTheGame`, `ThePageHasTheEditorsKeys` | what the engine puts on a key has one that laptops and small keyboards have, too, no two commands of the editor share one, what runs over a play takes none from the game, and the page shows the keys that the editor has ([Keyboard](../playing/KEYBOARD.md)) |
| `DisplayRules.TheRateOfADisplayHasOneReader` | the refresh rate of a display is read from the system in one place, and not taken from its mode: on macOS a mode can name 60 Hz while the display runs at 120 ([Refresh rate](../graphics/REFRESH_RATE.md)) |
| `SkipRules.ATestThatIsLeftOutSaysWhy`, `TheRaceTestsSayWhatTheyLeaveOut` | a `GTEST_SKIP` right behind an `#if` on a system or a sanitizer names the issue that brings the test back, or what makes it impossible there; each test that `test races` leaves out by name has its reason beside the list. A skip further down in such a block is not seen |
| the test `test_watch` | a [test that stands](#a-test-that-stands) is named, and one that works is left alone |
| the tests `test_end`, `test_ends` | a GoogleTest program that quits in the middle with 0 [is a failure](../../tools/testwatch/TestEnd.cpp), and no test is registered without the program that sees it |
| `CommandRules.TheReferenceIsTheHelp`, `EachOptionIsInTheHelp` | [COMMAND-REFERENCE.md](../reference/COMMAND-REFERENCE.md) says what `help` says, and `help` names each option that a command takes, and no other |
| `EntryRules.TheRootHoldsOnlyWhatIsListed`, `TheTwoFilesOnlyHandOn`, `NothingBuildsBesideTheCommand`, `EachScriptHasItsRow` | [one command does each task](../rules/one-command-does-each-task.md): there is no second way beside `scfa`, and its two files know no command |
| `EntryRules.NoTextNamesAPlaceThatIsNotThere`, `EachCallNamesACommand`, `EachChangeOfTheCommandIsTyped` | what a guide, a script or a workflow names is there, also what runs only at a release, and [`command.yml`](../../.github/workflows/command.yml) types the command on each system |
| `OptimizeRules.EachStoredProfileCanBeCompared` | a profile that no longer fits the code makes the game slower without a word: a release compares it with the [`.matches` of its recording](../reference/SWITCHES.md#your-own-profile), and stops when there is none |
| `OptimizeRules.LinuxSaysWhetherAndroidIsMeant` | `SCFA_PLATFORM_LINUX` is on for Android as well: a condition that forgets it brings the C++ library of the computer that builds into the app |
| `OptimizeRules.ThePresetsNameAModeAndNoSwitch` | a preset says what it is for, and `cmake/settings/modes.cmake` says what that means: a preset that turns ThinLTO off by itself makes a slow game, and the next one of its mode another |
| `BuildMode.EachConfigureOfAFolderHasTheConfigurationOfItsMode` | CMake writes Debug into a new folder on Windows: the second configure, which Ninja also starts by itself, took that for somebody's choice and built a slow game |
| `OptimizeRules.EachReleasedPairWasPlayed` | people get a game only when recorded games [were played with it](../rules/no-compiler-option-may-change-simulation-results.md) and came out equal: with a gap it builds, but this rule is red and no release publishes it |
| `OptimizeRules.NoSourceChangesHowNumbersAreRounded` | a pragma such as `STDC FP_CONTRACT ON` overrules [the options](../rules/no-compiler-option-may-change-simulation-results.md) in its file, and players on ARM64 leave the others' game |
| `OptimizeRules.EachX87BlockNamesTheRegisters` | an x87 block of the 32-bit engine is written with `SCFA_X87` ([`X87Block.h`](../../src/legacy/math/X87Block.h)): without it a player on a Mac with Apple silicon [can compute another value](RETAIL_REPLAY_PARITY.md) than the others |
| `X87Registers.OfTheWrongShotAreFound`, `AreFoundInEachKindOfRead`, `AreFoundInThePartThatWasNotWritten`, `AreFoundAfterEachCalculation`, `AreRightOnceWritten`, `AreNotAskedForAfterOtherInstructions`, `AreNotFollowedOverAJump`, `OfATextThatIsNoDisassemblyAreNotRead` | each link of the 32-bit game and of headless [looks at the finished program](../../cmake/ScfaX87Registers.cmake) for the same fault, as only the linker decides what is inlined where. These keep [its reader](../../tools/x87-registers/X87Registers.h) from passing a program that has the fault |
| `MathCalls.TheNamesOfTheLibrary`, `AFunctionHasOneNameOnEachSystem`, `OfAMachOObject`, `OfAWindowsObject`, `OfAnElfObjectWithAProfile` | a build stops when the simulation calls the system's `sin` and the like, as [the players would leave each other's game](X87_MATH.md#how-the-gates-run). These keep [its reader](../../cmake/gates/MathCalls.h) from missing a call, or taking a reviewed one for a new one, on one of the systems |
| `PlatformMacros.TheCompilersMacrosAreRefused`, `ACommentNamesWhatOnlyOneSystemHas`, `TheNamesOfBeforeAreRefusedWithTheNewOne`, `OurMacrosAndOtherLinesPass`, `CoversTheProjectsCodeButTheHeader` | a platform test asks [`PlatformDefines.h`](../../src/platform/PlatformDefines.h), so that a new system needs no sweep. [This check](../../cmake/gates/PlatformMacros.h) reads the lines that a pull request adds |
| `SharedFields.DirectWritesAreRefused`, `TheHelperReadsAndDeclarationsPass`, `CoversTheSimulationButTheHelper` | three fields of a unit are read by path searches that run beside the simulation: who writes one past [`SIM_SharedWrite`](../../src/moho/sim/SimSharedField.h) makes a race that no replay shows. [The check](../../cmake/gates/SharedFields.h) reads every source |
| `LicenseLine.StandsAmongTheFirstLines`, `CoversEachCAndCppFileOfTheProject`, `NamesEachFileWithoutIt` | every C and C++ file of ours [names its license](../../cmake/gates/LicenseLine.h), so that a copied file keeps it |
| `FafGameVersion.ReadsTheRangeAndTheVersion`, `ABranchAheadOfTheEngineIsRefused` | the engine refuses recorded games of a [version it does not know](../../src/moho/sim/FafGameVersionNumber.h): [this check](../../cmake/gates/FafGameVersion.h) asks FAF each day, before players meet a new one |
| `SourceLines.EveryTrackedFileIsReadAndNamedWithItsLines`, `NothingToLookAtIsNoPass`, `ARuleThatSeesNothingStopsTheCheck`, `OnlyTheAddedLinesOfAChangeCount`, `ACommitIsNoOptionAndNoCommand`, `AFindIsToldAsACompilerOrGitHubWritesIt` | what [these checks](../../cmake/gates/SourceLines.h) share: one that reads nothing, or no longer finds its planted line, stops, and an old line counts against nobody. The name of a commit comes from a pull request, so it must not become an option of Git |
| `ReleaseVersion.TheTagItselfPasses`, `AnotherOneIsRefusedWhereverItStands`, `TheResourceHasItsTextAndItsNumbers` | a game that reports another version than its release [never updates itself](../../tools/release/check/ProgramVersion.h), as 2026.11.016 did |
| `EmbeddedData.TheResourceIsFoundInAProgramOfEachKind`, `AFileOfTheCommitThatIsMissingOrOlderIsNamed` | FAF takes the exe alone, so it has to [carry the engine's data](../../tools/release/check/EmbeddedData.h) of its own commit |
| `GlibcVersions.ANewerOneIsRefusedUntilItsNeedIsWeak`, `AFileThatCannotBeReadIsNoPass` | a program that [needs a newer C library](../../tools/release/check/GlibcVersions.h) does not start on the oldest Linux that players have |
| `ParityGate.MoreThanFiveNewDesyncsInAHundredStopARelease` | [the replay checks](../../tools/release/check/ParityGate.h) decide whether a build may go out: a report that compared nothing must not count as a good one |
| `ReleaseList.TheUpdaterFindsOnlyThePackageThatEveryComputerRuns`, `OnlyAReleaseIsMarkedForFafDevelop`, `NothingThatNobodyPlayedGoesOut`, `SaysWhichVersionsOfTheGameItWasTestedWith` | the game and the setup install what [`release.json`](../../tools/release/check/Manifest.h) names for their system: a package for newer processors there would not start for the others |
| `ReleasePages.EachNoteHasItsAreaAndItsType`, `ASquashMergeGivesEachOfItsNotes`, `TheListOfAVersionHasNewFirstAndRemarksLast`, `AListWithAGapGoesToNobody`, `ThePackagesForNewerProcessorsAreNamed`, `SayWhatAPlayerOfTheMacAppNeeds`, `ThePageSaysWhatWasChecked`, `ThePageStaysShortEnoughForGitHub` | the [page of a release](../../tools/release/check/ReleaseNotes.h) is what players and their launcher read: a note that is lost, or a page that GitHub refuses, shows only once the release is out |
| `FafNotes.OurLauncherOurServersAndOtherSystemsAreLeftOut`, `ACommitToOurCopyOfFafsLuaAloneIsLeftOut`, `TheCategoriesAreThoseOfFafsChangelog`, `ADraftReadsBack`, `ACutSummaryAndAWrappedNoteAreRead`, `ALineThatBelongsNowhereIsRefused`, `TheFilesForFafSayTheSame` | FAF's changelog takes [our notes](../../tools/release/check/FafNotes.h) as they are, and must name nothing that FAF's players do not get |
| `NotesText.ALineEndsWhereUnicodeSaysSo`, `LettersOfSeveralBytesStayWhole`, `AWordIsFoundOnlyAsAWordOfItsOwn`, `TheCommitsOfALogAreReadWhole` | [notes](../../tools/release/check/Notes.h) are written in any language: a letter that is cut in half makes the whole page unreadable |
| `ReleaseHeadings.TheScopeOfACommitPicksOne`, `AreThoseOfTheChangelog` | the page of a release and [the changelog](../../tools/docs/changelog.py) are made by two programs: with other headings the same note would stand in two places |
| `ReleaseRules.TheWorkflowTakesEachStepOfARelease`, `AReleaseOfAnOlderCommitGetsTheWholeProgram` | the [workflow that releases](../../.github/workflows/nightly-release.yml) runs for no pull request, so a step that is lost, such as a look at a package before it is signed, would show only in a release |
| `ReplayTool.AGameThatDiffersIsADesync`, `ASplitOfTheLiveGameIsNoneOfOurs`, `TheChecksOfAServersViewNeedTheirWord`, `AStretchThatMatchesIsNoPass`, `WhoHasLeftIsNotCompared` | what [plays the recorded games](../../tools/replays/README.md) reads a game's end from its log: with one word that only one side changed, a game that differs would pass |
| `ReplayTool.PointsTakeTheirShareOfTheDiskAndNoMore`, `OnlyAWholePointIsKept`, `AGameStartsFromNoDamagedPoint`, `TheSystemLimitsTheFilesOfAStretch` | a stretch [saves the game](../../tools/replays/Stretch.h) in files of gigabytes: they must not fill the disk, and a damaged one must not look like a fault of the engine |
| `ReplayTool.ADamagedRecordingIsFetchedAgainOrNamed`, `ARecordingIsReadAndCut`, `ASeedDrawsTheReplaysThatItAlwaysDrew`, `ABinHoldsWhatItsJobHasTimeFor`, `AFailureThatIsExpectedDoesNotCount`, `OptionsForTheEngineAreSplitAsAShellDoes`, `NoNameInAZipLeadsOutOfItsFolder`, `APlaceOfAPatternTakesWhatItNames` | the same choice of games in each run, and none that drops out without a word |
| `X87Includes.StayInTheirLayers`, `EachSourceIsReadAndNoneMayBeMissing` | a source that includes the software x87 past `X87Math.h` compiles it [with options of its own](X87_MATH.md#compiler-settings), so its results can be others. [This check](../../cmake/gates/X87Includes.h) of each source stops the build |
| `CheckRules.TheCheckOfThePresetsDeletesItsOwnFolderAlone` | the check of the presets deletes folders in a place where others may lie, and its logs are all that tells why it failed |
| `OptimizeRules.TheNativeCasesHaveTheirNames` | in the memory job only the launch tests that run code of their own program are started, by name: a renamed one would no longer run there, and the job would stay green |
| `OptimizeRules.EachPresetStopsAtAWarningOfCMake`, `ScriptRules.NoWarningOfOursStopsNothing` | CMake prints its warnings among hundreds of lines, and nobody reads them there |
| `OptimizeRules.AGainLeftOutForAFaultHasItsIssue` | [every gain stays and the cause is cured](../rules/every-gain-stays-and-the-cause-is-cured.md): a game that goes without an option because of a fault names the issue |
| `ScriptRules.ACommandDeletesForGood` | [a command deletes for good](../rules/a-command-deletes-for-good.md): no script or build file moves something to the system's trash |
| `PartRules.EachCombinationRunsOrSaysWhy`, `PartRules.ATestProgramThatRunsNothingFails`, `PartRules.EachWrittenCommandRuns`, `PartRules.EachPartStartsOnlyItsOwnTests`, `PartRules.AnOldSpellingIsAnsweredWithTheNewOne`, `PartRules.OnlyWhatFailedAndWasAskedForRunsAgain`, `PartRules.ATestWhoseProgramDidNotBuildIsNamed`, `PartRules.WhatWasNamedRunsOrIsRefused`, `PartRules.AnOlderCtestGetsTheSameTests`, `PartRules.ABuildThatFailedNamesALineThatRuns`, `PartRules.OnlyListingTheTestsKeepsTheCountsOfCoverage`, `PartRules.OnlyThePartAppMeansAndroid`, `LineRules.AFlagMeansTheSameAtEachPlace`, `LineRules.TheOrderOfFlagsChangesNoStep`, `LineRules.ADryRunOnlyAsks` | [a command says what it does and guesses nothing](../rules/a-command-says-what-it-does-and-guesses-nothing.md) |
| `PartRules.OutputIsShort`, `PartRules.AWorkflowShowsWhatFailed`, `Programs.AWorkflowTellsAStepThatStandsFromOneThatWorks` | [a program prints only what one acts on](../rules/a-program-prints-only-what-one-acts-on.md) |
| `ScriptRules.NothingIsLeftForNowWithoutItsIssue` | [the best design comes before a trade](../rules/the-best-design-comes-before-a-trade.md): what a comment calls a workaround, a hack or "for now" has an issue |
| `OptimizeRules.NothingThatMakesTheGameFastIsLeftOut`, `NoDirectCallReachesTheWrongClass` | a [released game](../reference/SWITCHES.md#headless) is as fast as the compiler makes it, and still calls the right function |
| `Programs.FitAProfileToEachCheckout` | the stored profile fits [every checkout](../reference/SWITCHES.md#headless). A configure stops when the compiler names functions in another way, or when less than 80 % of the files that the profile names are here |
| `CompilerCacheRules.AFolderOfTheCheckoutIsDefinedOnlyForItsReader` | an object is the same in each checkout, so that one can take it from another |
