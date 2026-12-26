# Each command, with all its arguments

This is what `scfa help <command>` prints, for all commands, and on which systems each runs. [COMMANDS.md](../development/COMMANDS.md) says which one to use when.

The page is written by a program. To change it, change the comment at the head of the command's file in [`cmake/launch/commands`](../../cmake/launch/commands), then run `cmake -P cmake/launch/reference.cmake`.

## For every command

```text
scfa <command> [--dry-run] [arguments]

One command each to check this machine, build, test, debug and start the
engine, from any folder. Without a shell:
  cmake -P cmake/launch/scfa.cmake -- <command> [--dry-run] [arguments]

  help <command>   everything about one command: its arguments, where its
                   results and logs are, its exit status. <command> --help and
                   <command> -h are the same
  --dry-run        prints the programs it would run and runs none
  --quiet          the command in full when it starts, one line when it has
                   ended well, and else one for each failure, with its log. So
                   it is by itself when the output goes to no terminal, but to
                   a script or an agent
  --verbose        shows everything there as well
  with <number>... works on the newest master with these open pull requests
                   on top, in a folder of its own beside this checkout, which
                   stays as it is. For build, test, play, debug, perf,
                   package, check and profile
  --trust=<name>   goes with it, once for each author whose code has not run
                   from this checkout yet

These, and each other flag that a command's help names, may stand anywhere in
the line. Every other option goes to the program that the command starts: to
the game, or to ctest for `test`. One that is spelled like a flag of scfa
goes there from behind a lone --.

In a terminal, and with --dry-run, a command prints the programs it runs,
ready to copy. A combination that does not exist is refused before anything
starts, with a line that runs. No command asks a question, except that `clean` waits for Return after a double click before it deletes.
None sets a time limit, though some of the engine's tests have one of their
own. A second command in the same build folder waits for the first. When a step
fails, the last lines name it and the exit status is that step's. Paths in the
arguments are read from the checkout's folder, whatever the current one is.
```

## Set up this computer

### health

Systems: Linux, macOS, Windows

```text
health: says what this machine lacks to build, test and play

Group:     Set up this computer
For:       A new machine, and a build that stopped in its first step.
Runs:      Nothing that builds or changes anything. It looks for the programs,
           counts the hardware threads and the memory, measures the caches,
           asks the toolchain file of the profile play about the compiler and
           tools/ui-textures about what draws the interface's textures, and
           looks for the game's files.
Arguments: None.
Example:   scfa health
Time:      Seconds.
Results:   One line for each part: ok, note for a convenience, differs for a
           compiler that is right and not the one of the releases, warning
           for what a build can do without, or ERROR for what every build
           needs, with what to do about it. A script or an agent gets the
           last three.
Exit:      0 when this machine can build, 1 when it cannot.
```

### path

Systems: Linux, macOS, Windows

```text
path [--remove]: makes `scfa` work in every folder

Group:     Set up this computer
For:       Typing `scfa` wherever you are, in every shell, without
           ./ in front. Once on each computer. Inside a checkout it works on
           that one, elsewhere on the one whose `path` ran last.
Runs:      Makes a small program that finds the checkout: ~/.local/bin/scfa,
           on Windows two in %LOCALAPPDATA%\scfa-re\bin, for Git Bash and for
           the others. When PATH lacks that folder, it adds it: with a line in
           the start file of your shell (zsh, bash or fish; for another one it
           prints the line), on Windows in your settings. The checkout itself
           never goes on PATH. It replaces nothing that it did not make.
Arguments: --remove    takes all that away again
Example:   ./scfa path
Time:      Seconds.
Results:   What it changed, and whether it works in this terminal or needs a
           new one.
Exit:      0, or 1 when something else has the script's name: then it
           changes nothing.
```

## Get the newest version

### fetch

Systems: Linux, macOS, Windows

```text
fetch: brings the build tools and libraries that this checkout names

Group:     Get the newest version
For:       Being ready before you need it, such as before a journey without a
           network. Each command that builds does the same by itself, and
           `update` ends with it.
Runs:      Fetches what is older here than its row in
           cmake/settings/tools.cmake: CMake, Ninja, ccache, Python, LLVM,
           and the libraries of the game. A newer tool of
           yours stays in use. Nothing goes into the system, and no
           administrator is asked: the tools are in the cache that all your
           checkouts share (`health` shows it).
           Xcode and Visual Studio have installers of their own. On Windows,
           in a terminal, it offers to start the one of Visual Studio.
Arguments: --dry-run says what it would fetch.
Example:   scfa fetch
Time:      A second when nothing is new; else the downloads, with a compiler of
           440 MB (macOS), 900 MB (Windows) or 2000 MB (Linux);
           with the program zstd 280 MB on Windows, 1200 MB on Linux.
Results:   The folders of the tools, for a build with plain cmake.
Exit:      0, or 1 when something could not be fetched.
```

### update

Systems: Linux, macOS, Windows

```text
update [part...] [target]: gets the newest version of the engine and your mods

Group:     Get the newest version
For:       A game with a friend, for which both need the same versions: run it
           on both computers, then compare the last lines. Also before a pull
           request, to work on the newest code.
Runs:      engine  switches this checkout to the target. The next `play` or
                   `build` compiles what changed.
           mods    brings each mod in your vault to the newest version on FAF's
                   server. Mods you selected in the game stay selected.
           Without a part it does both. FAF's own game files are no part: the
           game brings them itself when it starts.
           Then it does `fetch`: the tools and libraries of that version.
           It never touches what is yours: with changes that are not committed,
           commits that upstream does not have, or on a branch of your own it
           leaves the engine as it is, says why, and names the command to do it
           by hand. It leaves a mod that is a link or a git checkout, or in which
           a file is not as FAF published it. While a game or FAF's client runs,
           or a command works here, it does nothing.
Arguments: The engine's target; without one it is the newest release:
           --latest    the newest commit of master, for development
           <release>   this one, such as 2026.12.004
           <commit>    this one of master
           mods <name>...  only these mods, by folder or by name
           --dry-run asks the servers, lists what is out of date and changes
           nothing.
Example:   scfa update
           scfa update engine --latest
           scfa update mods "BlackOps FAF: Unleashed"
Time:      Seconds for the engine; for each mod a few questions to the server,
           one a second, and its download.
Results:   What was updated, what was new already and what was left, with the
           reason, and how to go back. Then the versions of the engine, FAF's
           files and the mods, and the command to send to a friend, such as
           `scfa update 2026.12.004`.
Exit:      0 when all that was asked for is up to date, 1 when something was
           left or failed, 2 for an argument that it does not know.
```

## Play

### play

Systems: Linux, macOS, Windows

```text
play dev|release|debug [game] [--processor <row>] [game options]: builds the game and starts it on FAF's files

Group:     Play
For:       Playing this checkout's engine, or trying a change in the game.
Runs:      The search for the game's files (Forged Alliance, FAF's data folder
           and the vault), the build of the game and of the server that it
           starts for games on your own computer, and the game.
Arguments: dev      for daily work, to try a change: optimized, without
                    optimization across files and without the recorded
                    profile. Not to judge the speed
           release  optimized, as players get the game: to play, and to
                    judge the speed
           debug    not optimized, so slow: to look for a fault. `debug`
                    starts the same build in a debugger
           Behind it the game's. This command adds only what finds the game's files and
           names the log, no option for the simulation, the network or speed:
           the game's defaults are the set to play with. Which options are
           safe with other players, and when to add one:
           docs/reference/SWITCHES.md, "Options in a network game".
           --processor <row>, only with release, builds for a row of
           cmake/settings/processors.cmake, to try one that recorded games
           have not proved; without it the build takes the highest proved one
           that this computer has. `any` is the one that starts everywhere.
           A file's path starts at the checkout's folder, or is complete.
           Folders in unusual places: the environment variables SCFA_FA_PATH,
           SCFA_DATA_DIR and SCFA_VAULT_PATH; on Windows only SCFA_DATA_DIR,
           because FAF's client names the others in its fa_path.lua.
Example:   scfa play release /windowed 1920 1080
Time:      Long in a new folder, where everything is built first; later only
           what changed. Ends when the game does.
Results:   In build/<os>-<arch>-play, -dev or -debug: the programs of the game and its server,
           a log for each game, logs/<time of its start>.sclog, and after a
           crash scfa_crash_latest.txt. The last lines name the files of this game.
Exit:      The game's own status, or that of the step that failed.
```

## Change the engine

### build

Systems: Linux, macOS, Windows

```text
build dev|release|debug [<part>...] [-D...]: builds, and starts nothing

Group:     Change the engine
For:       A build without starting it, for example after a change.
Runs:      `cmake --preset`, which configures the build folder, then
           `cmake --build --preset` with the parts. The first runs every
           time, so a preset that changed reaches a folder made before the
           change; `dev` and `debug` leave it out when nothing that it reads
           has changed.
Arguments: How and which part: `scfa help` has the words. Without a part it
           builds the game and the server; `all` is every part that is built
           on this system; `changed` alone is the programs that the change
           against upstream's master reaches, by the plan that `check` can
           print, and all of them where the plan does not bound the change.
           `build profile headless` is the game that `profile` records with.
           What only tests need is built by `test <how> -N`, which then lists
           the tests and runs none.
           --configure  has CMake configure the folder in any case
           -D<NAME>=<VALUE>, an option of the build that its folder keeps. An
           option that the preset sets itself, like SCFA_COMPILER_CACHE, comes
           back with the next command. What the toolchain file reads, like
           another compiler, and SCFA_DEPENDENCIES_DIR count for every profile
           when release has them.
Example:   scfa build dev headless
Time:      Long in a new folder, where the shader compiler is built from
           source too; later only what changed.
Results:   In build/<os>-<arch>-dev, -play for release, or -debug: the
           programs, which the last line names, and
           CMakeFiles/CMakeConfigureLog.yaml with what configure tried.
Exit:      0, or the status of the step that failed.
```

### check

Systems: Linux, macOS, Windows

```text
check [part...] [--body <file>]: runs GitHub's checks here, before you push

Group:     Change the engine
For:       Before a push or a pull request, in place of the checks one by one.
           It looks at every commit that upstream's master does not have, and
           at what is not committed yet.
Runs:      `test`, and for each workflow of a pull request on GitHub the part
           of its name, when the change starts that workflow. Parts that build
           or play recorded games come last. Every part runs, also after one
           that failed. The last lines name what failed and the command that
           repeats only that, and what did not run here, with the reason.
Arguments: The names of parts, to run only those, whatever changed. The
           command with --dry-run lists them, with the programs each runs.
           --body <file>  the text of the pull request, which one part reads
           --kinds        runs nothing and prints the kinds of files that the
                          change has and script-lint looks at, for GitHub
           --plan         runs nothing and prints what the change can reach:
                          the programs and tests in each configuration with
                          the files that lead to them, the recorded games it
                          asks for, and the parts above that it starts. It
                          reads the build folders of this checkout as they are
                          and says "everything" where they do not bound the
                          change, with the reason. With it:
                          --json           the plan as JSON, and nothing else
                          --base <commit>  the change starts where it left
                                           that commit's line, not upstream's
                                           master
                          --head <commit>  and ends there, not at the files as
                                           they are now
                          --graph <configuration>=<build folder>
                                           plans nothing and writes what that
                                           folder knows into build/plan/graphs,
                                           for the commit that the checkout
                                           holds: a workflow keeps it for the
                                           plans of later changes
                          --same <build folder>=<build folder>
                                           plans nothing and compares what the
                                           programs that play recorded games
                                           are made of in two build folders of
                                           one commit: the objects they link
                                           and their order, each command, what
                                           the simulation registers, what the
                                           program without a window imports.
                                           For a build option that must change
                                           none of it (SCFA_SIM_ALONE)
           --quick        while you work: the short parts, and the tests that
                          the plan names, in the dev build, without those that
                          took more than a minute a run here. No proof for a
                          merge: its last lines name what it left out
           --full         every part, whatever changed
Example:   scfa check
Time:      The first parts take seconds; then as long as `test`, the builds
           for the other systems that this one can make, and the recorded
           games.
Results:   On the screen, in tmp/logs, and where `test` and the recorded games
           leave theirs. A part that builds uses build/check-<part>, which
           `clean` deletes.
Exit:      0 when everything that ran passed, else 1.
New check: CONTRIBUTING.md, "How to connect a check".
```

### format

Systems: Linux, macOS, Windows

```text
format [--check]: formats what you changed, as GitHub wants

Group:     Change the engine
For:       Before a commit. GitHub refuses changed lines that are formatted
           in another way.
Runs:      git-clang-format with .clang-format, for the C and C++ files that
           .github/workflows/format-check.yml checks. It changes only lines
           that upstream's master does not have, committed or not. A new file
           counts after `git add`. Then the formatters that
           cmake/launch/linters names, for scripts and Python: a whole file, or
           only your lines in one that not-clean.txt names.
Arguments: --check   changes nothing and shows what it would change
Example:   scfa format --check
Time:      Seconds.
Results:   The changed files; `git diff` shows them. Nothing is committed.
Exit:      0 when the lines are formatted, by this run or before; with --check
           1 when some are not.
```

### hooks

Systems: Linux, macOS, Windows

```text
hooks [install|uninstall]: has git check a change before it pushes, when you ask for that

Group:     Change the engine
For:       Hearing before a push, and not an hour later from GitHub, that a
           test your change reaches fails. It is local help and no proof:
           GitHub runs its checks whatever a hook said, and a merge needs
           those.
Runs:      Without a word it says whether the hook is there and what it does.
           `install` writes one file, pre-push, into the folder that git
           reads hooks from, also when core.hooksPath names another one than
           .git/hooks. A pre-push hook that is not ours stays as it is: the
           command then prints the line to add to it. `uninstall` deletes
           the file that `install` wrote, and no other.
           The hook reads each branch that git is about to push. For the
           commit that this folder holds, with nothing uncommitted, it runs
           `check --quick`, and a failure stops the push. For any other
           commit it prints `check --plan` of it and stops nothing: it would
           have to change your files to test it, and it never does. It
           stashes, resets and checks out nothing.
Arguments: install    writes the hook
           uninstall  deletes it
           SCFA_HOOKS=off in the environment lets one push pass without it.
Example:   scfa hooks install
Time:      Seconds; then, at each push, as long as `check --quick`.
Results:   The name of the file it wrote or deleted.
Exit:      0; 1 when another hook is in the way, and at a push when
           `check --quick` failed.
```

### test

Systems: Linux, macOS, Windows

```text
test dev|release|debug [<part>...] [ctest options]: builds the tests and runs them

Group:     Change the engine
For:       Every change, before its commit.
Runs:      The tests of each part that `scfa help` names, all of them without a
           part. The C++ tests of the parts are one build and one run of ctest,
           as many at a time as this computer has threads and memory for; the
           scripts and the recorded games follow, each also after one that
           failed. When something does not build, the build goes on with
           the rest, and the tests that need it count as failed. Before a build
           `cmake --preset` configures its folder; only `dev` and `debug` leave
           it out when nothing that it reads has changed.
Arguments: dev      optimized, in the build folder of the game that `play dev`
                    starts: while you work
           release  optimized: what a change has to pass
           debug    not optimized, so slow: to look for a fault, or for one
                    that only one of the two builds has
           memory, races and coverage have a help of their own:
                    scfa help test memory
           Behind it the parts, or `changed` alone: the C++ tests, of the rest
           what the change against upstream's master reaches, and after a
           change to code the C++ tests again for memory errors and races.
           Behind them ctest's options, which choose from the C++ tests, and
           then only those run: -R <regex> the ones whose name matches,
           --rerun-failed the ones that failed last time, -N lists them and
           runs none. ctest looks at them before anything is built.
           --no-cpp  leaves out the C++ tests, for a computer without a
                     compiler
           --plan    with `changed`: of the C++ tests only those that the
                     change reaches, by `check --plan`, and all of them where
                     the plan does not bound the change. While you work; a
                     change has to pass them all
Example:   scfa test dev server
Time:      Long in a new folder, where everything is built first; later only
           what changed is built, and the tests take minutes.
Results:   In Testing/Temporary of build/<os>-<arch>-test, -dev or -debug:
           LastTest.log with the output of every test,
           LastTestsFailed.log with the names of the tests that failed. The
           parts have their own places.
Exit:      0 when everything was built and passed; else not 0, and the last
           lines name what failed and how to repeat only that. A part that
           another system does is named and is no failure; a program that this
           computer lacks is one.
```

## Look for faults

### debug

Systems: Linux, macOS, Windows

```text
debug debug|release [game] [game options]: starts the game in a debugger

Group:     Look for faults
For:       A crash, a failed check or a wrong value.
Runs:      The search for the game's files, the build of `play <how>`, and
           the debugger with the game in it. The game starts with the
           debugger's own command (`run`), and Ctrl+C stops it there.
Arguments: debug    every variable and every step, but slow
           release  the game as players get it, for a fault that only the
                    optimized game has. Variables can be missing in the
                    debugger, and lines out of order
           dev      between the two
           Behind it the game's, as for play.
Example:   scfa debug debug /windowed 1920 1080
Time:      Long in a new folder, where everything is built first; later only
           what changed. Ends with the debugger (`quit`), or at once when there
           is no terminal.
Results:   In the build folder of `play <how>`: the game's program with its
           symbols, and the same files as for play. A crash report is written
           only when the game goes on after the debugger stopped at the crash.
Exit:      The debugger's status, or that of the step that failed.
```

### test coverage

Systems: Linux, macOS, Windows

```text
test coverage [<part>...] [ctest options]: shows which lines the tests reach

Group:     Look for faults
For:       Finding code that no test runs, for example the lines you changed.
Runs:      The build of the profile coverage, which counts how often each line
           runs; every test, one for each hardware thread at a time; and
           tools/coverage/report.sh. What does not build and tests that fail
           stop neither the rest nor the report.
Arguments: ctest's, as for test. -R <regex> counts only those tests;
           --rerun-failed adds to the counts of the run before. -N only
           builds and lists the tests: the counts and the report stay.
Example:   scfa test coverage -R sim_math
Time:      Long in a new folder, where everything is built first, apart from
           the game's own build; later as long as the tests, which run slower
           than in `test`.
Results:   In tmp/coverage: html/index.html shows the source line by line,
           folders.txt sums it up by folder and summary.txt by file. The
           source is the engine's, without tests and dependencies.
Exit:      0 when everything was built and passed; else not 0, and the last
           lines name what failed and how to repeat only that.
```

### test memory

Systems: Linux, macOS, Windows

```text
test memory [<part>...] [ctest options]: finds memory errors in what the tests run

Group:     Look for faults
For:       A change to code that allocates, indexes or keeps pointers. A read
           past the end or after the delete often gives the right value here
           and another one on the next machine. `test` runs this by itself
           after a change to code.
Runs:      The build of every test with the compiler's AddressSanitizer, in a
           folder of its own, then all of them. A test with such an error
           fails, and its output names the line, and where the memory came
           from: https://clang.llvm.org/docs/AddressSanitizer.html
           Small blocks of Lua and of the game's entities come from pages of
           their own, inside which it sees nothing.
Arguments: ctest's options: -R <regex> runs the tests whose name matches,
           --rerun-failed those that failed last time.
Example:   scfa test memory -R lua
Time:      The first build takes as long as that of `test`; the tests take
           about twice as long as without the sanitizer.
Results:   In build/<os>-<arch>-memory/Testing/Temporary: LastTest.log with
           every report, LastTestsFailed.log with the names of the tests.
Exit:      0 when no test failed and no error was found, else not 0.
```

### test races

Systems: Linux, macOS, Windows (in WSL, with the build of Linux)

```text
test races [<part>...] [ctest options]: finds data races between threads in the tests

Group:     Look for faults
For:       A change to threads or to what they share. Two threads that use the
           same memory without an order pass the ordinary tests by luck; in
           the simulation it is a desync that comes one day. `test` runs this
           by itself after a change to code.
Runs:      The build of every test with the compiler's ThreadSanitizer, in a
           folder of its own, then those whose program can start a thread. A
           test with a race fails, and its output names the lines of both
           threads: https://clang.llvm.org/docs/ThreadSanitizer.html
           So does one that takes two locks in one order here and in the
           other there, by which two threads can wait for each other for
           ever. A std::shared_mutex is not among the locks that it knows.
           Windows has no ThreadSanitizer. There the command runs in WSL 2, in
           the same checkout: it tests the build of Linux, so the code that the
           systems share, and not what only Windows compiles. Without WSL, or
           with one that lacks what a build needs, it starts nothing and says
           what to install.
Arguments: ctest's options, which choose from all tests: -R <regex> those
           whose name matches, --rerun-failed those that failed last time.
Example:   scfa test races -R jobstream
Time:      The first build takes as long as that of `test`; the tests take
           several times as long as without the sanitizer.
Results:   In build/<os>-<arch>-races/Testing/Temporary: LastTest.log with
           every report, LastTestsFailed.log with the names of the tests.
Exit:      0 when no test failed and no race was found, else not 0.
```

### test replays

Systems: Linux, macOS, Windows

```text
test dev|release|debug replays [set|id... [stretch]]: plays recorded games, comparing each beat's checksum

Group:     Look for faults
For:       A change to the simulation, a container, the network code or the
           replay code, before its pull request. A game in which this build
           differs from the players' own machines would desync.
Runs:      The build of headless, the game without a window. Then the tools of
           tools/parity-data: they choose the replays, get the game's files
           from your Forged Alliance and the rest from FAF, play one replay
           for each hardware thread at a time, and write the report. Forged
           Alliance is found as by `play`; where FAF's own data is missing,
           SCFA_FA_PATH names its folder. The tools run with your python3.
           One that cannot unpack zstd gets the package that can, in
           tmp/python of this checkout.
Arguments: dev         the player of the games is optimized, without
                       optimization across files and without the recorded
                       profile: while you work
           release     the player of the games is optimized, as the released
                       game: what a change has to pass
           debug       not optimized, so slow. A game that is equal in one
                       and differs in the other shows a fault that depends
                       on how the engine is compiled
           Behind it:
           core        a few games that differ in length, players and maps;
                       the default
           extended    core and more games
           <id>...     only these replays of extended
           Behind them a stretch, to look for a fault. It is a search and no
           proof: only a whole game shows that a build computes the same.
           --from <point> --to <point>        both are played, and differ
           --from <point> --for <length>      so much further
           --to <point> --for <length>        so much before the point
           --from <point>                     to the end of the game
           --to <point>                       from the start of the game
           --around <point>                   100 beats on each side
           --around <point> --for <length>    half of it on each side
           A plain number is always beats, never seconds: 1325. A beat is a
           tick, 0.1 s of game time. Or a time: 2:12, 2:12.5, 1:02:12.5,
           132.5s, 2m12.5s. Players record a checksum every 50 beats, so the
           game is played until the first one behind the end. When it
           starts more than 100 beats before the stretch, the game is saved
           there, and later runs start from that point. A point is good only
           for the program that made it. What a run writes for its points, and
           what the shared cache keeps of them, is a share of the free disk,
           and the cache keeps only so many; the oldest go first. The
           environment variables SCFA_POINTS_SHARE and SCFA_POINTS_KEPT set
           both: cmake/settings/points.cmake. The last lines say what a run
           took, or why it saved none. `clean unused` and `clean cache`
           delete points.
Example:   scfa test release replays core
           scfa test debug replays 28257003 --around 2:12
Time:      The build, then at least as long as the longest game. A line every
           half a minute shows how far each game is. The first run also downloads.
Results:   In tmp/replays/dev, release or debug: report/report.md, results/results.jsonl, and the log
           of each replay that failed in results/logs. Those of a
           stretch are in its folder stretch: stretch.jsonl and logs. The
           downloads stay in tmp/replays for the next run.
Exit:      0 when every replay was compared and none failed that is not known
           to fail; else not 0, and the last lines say how to repeat only the
           others.
```

### test scripts

Systems: Linux, macOS, Windows

```text
test <how> scripts: looks for faults in scripts and workflows

Group:     Look for faults
For:       A change to a script, a workflow or Python. A fault there shows
           on another system, or when something fails that no test makes
           fail. `test` and `check` run this by themselves after such
           a change.
Runs:      The linters and formatters that cmake/launch/linters names for the
           kinds of the changed files, and only those. The first run fetches
           them into the shared cache.
Arguments: --all   every file, not only the changed ones
Example:   scfa test release scripts
Time:      Seconds; with --all up to a minute.
Results:   Each finding, with its file and line. `format` corrects the layout.
Exit:      0 when nothing was found and every program ran, else 1.
```

## Make it faster

### perf

Systems: Linux, macOS, Windows

```text
perf [game] [game options]: starts the game and shows where its time goes

Group:     Make it faster
For:       A game that is slow or stutters, before you change code to speed it
           up, and after it.
Runs:      What play does, with the system's sampler beside the game: it looks
           at every thread, on Windows at the six busiest, many times a second
           until the game ends, and slows the game down little. The build ends
           before the game starts; do not run another one beside it.
Arguments: The game's, as for play. A recorded game makes two runs comparable:
           /replay <file> /exitattick <tick> plays it and quits there.
Example:   scfa perf /windowed 1920 1080
Time:      As play. Ends when the game does; then the report takes a moment.
Results:   tmp/perf/<date and time>-<letters>.txt, one for each run; the last
           lines name it. On macOS the calls of each thread as a tree and,
           under "Sort by top of stack", the functions by the time they took;
           on Linux only the functions, for all threads of one name together;
           on Windows those of the main and of the sim thread, and the frames.
Exit:      The game's own status, or that of the step that failed; 1 when the
           game ended well and there is no report.
```

### profile

Systems: Linux, macOS, Windows

```text
profile [--store]: records what the game runs on this computer, and optimizes for it

Group:     Make it faster
For:       A faster game on this computer. The compiler makes fast what
           recorded games ran often, and small what they never ran. The
           results of the simulation stay the same.
Runs:      The build of headless, the game without a window, with counters in
           it. It plays a few recorded games one after another, each compared
           beat by beat as by `test replays`. Their counts become one profile,
           which stays in the shared cache for every checkout. From then on
           `build`, `play`, `perf` and `test replays` take it by themselves, as
           long as it fits the code: `health` says which profile they use.
Arguments: --store     records nothing: puts the profile of this computer into
                       cmake/pgo, for a pull request
Example:   scfa profile
Time:      The build, then one to several hours: the games run slower with the
           counters, one at a time. The first run also downloads.
Results:   In the shared cache. The counts take at most 200 MB on the way, and
           are deleted after each game. The games' reports are in
           tmp/replays/profile.
Exit:      0 when every game was compared and the profile is stored, else the
           status of the step that failed.
```

## Publish

### package

Systems: Linux, macOS, Windows

```text
package [game|app] [--target <system>]: makes the package that people download

Group:     Publish
For:       A release. The packages of a release on GitHub are made by this
           command too, so yours are built alike. Whoever passes one on
           offers its source code under the same licence, and a changed game
           has a name of its own: LEGAL.md.
Runs:      The build of the preset release-<package> of CMakePresets.json,
           with every setting that makes the game fast; it fails when one is
           missing. Then it puts the package together and looks into it:
           whether all its files are there, and whether it starts on the
           oldest system that it is for. It publishes nothing.
Arguments: game, for this computer or for the system that --target names:
           windows-x64, windows-x86, linux-x64, macos-arm64; app is the
           same as game --target android-arm64. Without a part it is the game.
           --processor <row>  only the package for these processors, a row of
                              cmake/settings/processors.cmake. Without it,
                              one for each row that is released
           --version <tag>    the version that the game has to report, which
                              git knows as a tag of this commit
           --fa-lua <folder>  newer files of FAF for scfa-lua.nx2
           -D<name>=<value>   a setting of this build, as for `build`
           --list             only names the packages of every system, as JSON
Example:   scfa package --version 2026.12.004
Time:      As long as a first `build`: a package is made from its sources,
           without the compiled code of other builds.
Results:   In tmp/release, and the last lines name each file.
Exit:      0 when each package was made and is right, else not 0.
```

## Free space

### clean

Systems: Linux, macOS, Windows

```text
clean [mode...]: deletes the builds, logs and temporary files here

Group:     Free space
For:       Disk space, or a build whose state is in doubt. A change needs no
           clean: every build looks at what changed.
Runs:      First it shows what goes and how much space that frees, then it
           deletes it: the build folders of these commands, with the logs of
           the tests and of the games you played with them, and what `test
           coverage`, `perf`, `check`, the recorded games and the short output
           (--quiet) left in tmp/. After a double click it waits for Return in
           between. The rest stays: the sources, dependencies/, every other
           folder of build/ and tmp/, the game and its settings. So does a
           folder in which a command works or from which a program runs. Crash
           reports stay too: those in a build folder move to the checkout's
           folder.
Arguments: mode...   only the build folders of these: play, dev, test,
                     debug, coverage, profile, races, memory.
           cache, unused and all are commands of their own:
           scfa help clean cache
           --dry-run, right after `clean`, shows all this and deletes nothing.
Example:   scfa clean --dry-run
Time:      Seconds. The next build takes what it can from the shared cache.
Results:   The list with the sizes, what stays and why, and the free space.
Exit:      0 when all of it is gone, 1 when something stays, 2 for an argument
           that is no mode or whose folder is no build of this checkout.
```

### clean all

Systems: Linux, macOS, Windows

```text
clean all: deletes what `clean` and `clean unused` delete

Group:     Free space
For:       All the disk space that no checkout needs.
Runs:      First it shows what goes and how much space that frees, then it
           deletes the builds, logs and temporary files of this checkout, and
           the cached versions that no checkout on this computer uses any
           more. What the next build takes from the shared cache stays; to
           empty that: scfa help clean cache
Arguments: None. --dry-run shows all this and deletes nothing.
Example:   scfa clean all --dry-run
Time:      Seconds. The next build takes what it can from the shared cache.
Results:   The list with the sizes, what stays and why, and the free space.
Exit:      0 when all of it is gone, 1 when something stays.
```

### clean cache

Systems: Linux, macOS, Windows

```text
clean cache: empties the cache that all your checkouts share, or a part of it

Group:     Free space
For:       Disk space, or a cache whose content is in doubt. For room alone
           `clean unused` is enough: it slows down no build.
Runs:      It shows what would go, how much space that frees and what it costs
           to fill it again, and deletes nothing yet. The line that deletes it
           stands below the list: it repeats the size, so that nobody empties
           the cache of all checkouts by habit, and no script does. After a
           double click it waits for Return instead. Every checkout stays as
           it is, and so does what ccache keeps for other projects. An entry
           that a build uses right now stays too.
Arguments: part...   only these: objects, this project's compiled code in
                     ccache; linker, what the linker keeps; libraries, with
                     textures and answers of the compiler; downloads; points,
                     from which recorded games go on; profiles, recorded on
                     this computer. Without a part all of them but the
                     profiles, which take hours to record again.
           --delete <size>, as the last list showed it, deletes. When the
                     size is another one by now, it shows the new list.
           --dry-run shows all this and names no line that deletes.
Example:   scfa clean cache linker
Time:      Seconds. The next build in a new folder downloads and builds
           again what is gone.
Results:   The list with the sizes, what stays and why, and the free space. A
           download that a checkout has too takes its space until that is gone.
           Where the cache is: scfa health
Exit:      0 when all of it is gone, when nothing was there and with
           --dry-run, 1 when something stays, 2 when it only showed the list
           or an argument is wrong.
```

### clean unused

Systems: Linux, macOS, Windows

```text
clean unused: deletes cached versions that no checkout uses

Group:     Free space
For:       Disk space, without making the next build slower: after a library
           got a new version, or when a worktree is gone.
Runs:      Every checkout notes in the shared cache what it uses. This command
           shows the downloads, libraries and textures that no checkout on this
           computer uses any more, each with its size, and deletes them.
           Compiled code needs no command: ccache deletes what was used least
           when it reaches its limit.
Arguments: None. --dry-run shows all this and deletes nothing.
Example:   scfa clean unused --dry-run
Time:      Seconds.
Results:   The list with the sizes, what stays and why, and the free space.
Exit:      0 when all of it is gone, 1 when something stays.
```

