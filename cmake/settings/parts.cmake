# Parts: what the commands can do, how, with what and for which system, in one table. `scfa help`, its --json, every
# refusal and the tests are written from it: a combination that is not here exists nowhere.
#
#   scfa <do> <how> <what> [--target <where>]
#
# scfa_system(<COLUMN> <system> [AS <COLUMN>])  a column of the table, and the word for it behind --target. AS: it has the
#                                              cells of the other column, except where a row names its own
# scfa_how(<word> "<what it is for>")          a way to build
# scfa_part(<word> "<what it is>")             a part of the project
# scfa_cells(<do>... <part>... HOW <word>... <SYSTEM> <value>... [ELSE <value>])
#   SYSTEM  a column; ELSE stands for those that are not named
#   value   for `build` the target that is built, else `yes`, or `wsl` when Windows does it in WSL with the build of Linux; or
#           "-- <reason>", which a refusal prints
# scfa_usual(<do> <how>)                       the way that a refusal proposes
# scfa_was(<do> <word> "<command>")            what an older spelling is called now
# scfa_default(<do> <part>...)                 what the verb takes without a part; `all` is every part that it can do here
# scfa_only(<do> <how>)                        the only way that the verb has, which then has no word for it
# A combination without a row stops the tests of tests/launch, and so does one with two.

scfa_system(WINDOWS windows-x64)
scfa_system(X86 windows-x86)
scfa_system(LINUX linux-x64)
scfa_system(LINUX_ARM64 linux-arm64 AS LINUX)
scfa_system(MACOS macos-arm64)
scfa_system(ANDROID android-arm64)

scfa_how(dev "optimized, without optimization across files and without the recorded profile: for daily work")
scfa_how(release "optimized, as players get the game")
scfa_how(debug "not optimized, so slow: to look for a fault")
scfa_how(memory "finds memory errors while it runs")
scfa_how(races "finds data races between threads while it runs")
scfa_how(coverage "counts which lines run")
scfa_how(profile "records what the game runs, for the optimizer")

scfa_part(game "the game: drawing, interface, sound, input")
scfa_part(server "the dedicated server, which hosts games")
scfa_part(headless "the game without a window: plays a replay and compares its checksums")
scfa_part(editor "the map editor")
scfa_part(tools "setup, signing, measuring and the other programs in tools/")
scfa_part(app "the game for Android")
scfa_part(replays "recorded games, compared beat by beat")
scfa_part(scripts "scripts, workflows and guides")

scfa_only(perf release)
scfa_only(package release)

scfa_usual(build dev)
scfa_usual(test dev)
scfa_usual(play release)
scfa_usual(debug debug)
scfa_was(build test "test dev -N")

scfa_default(build game server)
scfa_default(test all)
scfa_default(play game)
scfa_default(debug game)
scfa_default(perf game)
scfa_default(package game)

set(_elsewhere "-- only its package is built")
set(_one "-- it has one build only: write dev or release")
set(_tests "-- it is a build of the test programs: scfa test <how> -N builds and lists them")

# ---- build ----

scfa_cells(build game HOW dev release debug WINDOWS scfa_main LINUX scfa_client MACOS scfa_client ELSE "${_elsewhere}")
scfa_cells(build server HOW dev release debug WINDOWS server LINUX server MACOS server ELSE "${_elsewhere}")
scfa_cells(build headless HOW dev release debug WINDOWS headless LINUX headless MACOS headless ELSE "${_elsewhere}")
scfa_cells(build editor HOW dev release debug WINDOWS scfa_editor ELSE "-- the map editor is a program for Windows")
scfa_cells(build app HOW dev release debug ELSE "-- scfa package app builds it")
scfa_cells(build tools HOW dev release debug
  ELSE "-- no command builds it alone, and scfa test release runs its tests")
scfa_cells(build replays scripts HOW dev release debug ELSE "-- nothing is built of it")
scfa_cells(build game server headless editor tools app replays scripts HOW memory races coverage
  ELSE "${_tests}")
scfa_cells(build headless HOW profile WINDOWS headless LINUX headless MACOS headless ELSE "-- scfa profile records on this computer")
scfa_cells(build game server editor tools app replays scripts HOW profile
  ELSE "-- the game without a window records: scfa build profile headless")

# ---- test ----

scfa_cells(test game server headless tools HOW dev release debug memory coverage WINDOWS yes LINUX yes MACOS yes
  X86 "-- no command builds the tests for 32 bits yet" ANDROID "-- GitHub tests it: scfa check android-sim")
scfa_cells(test game server headless tools HOW races WINDOWS wsl LINUX yes MACOS yes
  X86 "-- clang-cl has no ThreadSanitizer" ANDROID "-- the same code is searched on Linux")
scfa_cells(test editor HOW races ELSE "-- clang-cl has no ThreadSanitizer, and the map editor is a program for Windows")
scfa_cells(test editor HOW dev release debug memory coverage WINDOWS yes
  ELSE "-- the map editor is a program for Windows")
scfa_cells(test scripts HOW dev release WINDOWS yes LINUX yes MACOS yes
  ELSE "-- its tests do not depend on the system: leave --target out")
scfa_cells(test scripts HOW debug ELSE "${_one}")
scfa_cells(test scripts HOW memory coverage ELSE "-- only the C++ tests have such a build")
scfa_cells(test scripts HOW races ELSE "-- only the C++ tests have such a build")
scfa_cells(test app HOW dev release debug memory coverage races
  ELSE "-- its tests in Java have no command yet, and the engine in it is tested by scfa check android-sim")
scfa_cells(test replays HOW dev release debug WINDOWS yes LINUX yes MACOS yes
  ELSE "-- recorded games are played on this computer only")
scfa_cells(test replays HOW memory races coverage ELSE "-- a recorded game is played with dev, release or debug")
scfa_cells(test game server headless editor tools app replays scripts HOW profile
  ELSE "-- it is no test: scfa profile records")

# ---- play, debug, perf ----

set(_nothing "-- it cannot be started so")
scfa_cells(play game HOW dev release debug WINDOWS yes LINUX yes MACOS yes
  X86 "-- its package is the way to it: scfa package game --target windows-x86"
  ANDROID "-- scfa package app, then install it on the phone")
scfa_cells(debug game HOW dev release debug WINDOWS yes LINUX yes MACOS yes
  ELSE "-- the debugger starts games on this computer only")
scfa_cells(perf game HOW release WINDOWS yes LINUX yes MACOS yes ELSE "-- it measures games on this computer only")
scfa_cells(perf game HOW dev debug ELSE "-- players do not have this build, so its times say nothing")
scfa_cells(play server HOW dev release debug WINDOWS yes LINUX yes MACOS yes
  ELSE "-- a game with a server of its own starts on this computer only")
scfa_cells(debug perf server HOW dev release debug ELSE "${_nothing}")
scfa_cells(play debug perf headless editor tools app replays scripts
  HOW dev release debug ELSE "${_nothing}")
scfa_cells(play debug perf game server headless editor tools app replays scripts
  HOW memory races coverage profile ELSE "-- it is a build of the tests")

# ---- package ----

scfa_cells(package game HOW release
  LINUX_ARM64 "-- there is no package of it yet (https://github.com/Draiget/scfa-re/issues/1159)" ELSE yes)
scfa_cells(package app HOW release ANDROID yes ELSE "-- it is for Android alone: leave --target out")
scfa_cells(package server headless editor tools replays scripts HOW release
  ELSE "-- it has no package, and the server, the setup and the pictures come with the game's")
scfa_cells(package game app server headless editor tools replays scripts
  HOW dev debug memory races coverage profile ELSE "-- people get only release")

# ---- The C++ tests of each part ----

# scfa_tests_of(<part>... FOLDERS <folder of tests/>...). A folder that several parts are built of stands behind all of
# them. One that stands nowhere stops the configure (cmake/ScfaTests.cmake).
scfa_tests_of(game server headless FOLDERS containers core lua memory platform reflection registry resource startup zip)
# A program without a source in tests/ stands there by its own name.
scfa_tests_of(server headless FOLDERS scfa_math_dump ai collision_allocator entity math_dump math_types sim sim_math x87_soft)
scfa_tests_of(game server FOLDERS net netcore netlink)
scfa_tests_of(server FOLDERS remote server)
scfa_tests_of(headless FOLDERS replay replay_sets)
scfa_tests_of(game FOLDERS ao app audio console diagnostics dxgi effect_scan environment featab font gal image_codec
  lighting lights linux macos mesh movie online particles postprocess prefs profiling render render_math renderscale
  scripted_decal shadow shell speed terrain touch tread_rotation ui view vulkan water)
scfa_tests_of(editor FOLDERS editor)
scfa_tests_of(tools FOLDERS launch netmodel plan release setup)
# Tests that ctest runs and that are scripts, by the name of the test.
scfa_tests_of(server NAMES sync_policy_gen)
scfa_tests_of(tools NAMES clean_cache compiler_cache lost_files release_files release_notes test_ends with_pull_requests)
