# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#
# Every flag of `scfa`, with the commands that have it. cmake/launch/line.cmake takes them out of a line wherever they
# stand, before any command sees its words. Each other option goes to the program that the command starts, the game or
# ctest; one that is nearly a flag of the command is refused, and so is each in a command that starts no such program.

# Engine addition: https://github.com/Draiget/scfa-re/issues/610

# scfa_flags(<command>... FLAGS <flag>...): `=<what>` stands behind a flag that takes the next word.
scfa_flags(every FLAGS --dry-run --quiet --verbose --help -h)
scfa_flags(build play debug perf test package FLAGS --target=<system>)
scfa_flags(play package FLAGS --processor=<row>)
scfa_flags(package FLAGS --version=<tag> --fa-lua=<folder> --list)
scfa_flags(build FLAGS --configure)
scfa_flags(test FLAGS --rerun-failed --no-cpp --plan --all --from=<point> --to=<point> --around=<point> --for=<length>)
# ctest's own that choose tests or show more, which these commands look at themselves.
scfa_flags(test FLAGS -R=<regex> -E=<regex> -L=<regex> -LE=<regex> -j=<number> -N -V -VV)
scfa_flags(check FLAGS --body=<file> --kinds --plan --json --base=<commit> --head=<commit>
  --graph=<configuration>=<folder> --same=<folder>=<folder> --quick --full)
scfa_flags(format FLAGS --check)
scfa_flags(profile FLAGS --store)
scfa_flags(clean FLAGS --delete=<size>)
scfa_flags(path FLAGS --remove)
scfa_flags(update FLAGS --latest)
scfa_flags(help FLAGS --json)

# `with <pull requests>` stands at any place of a line like a flag: the command works on the newest master with these on
# top, in a folder of its own (cmake/launch/with.cmake). Each command either takes it or has a sentence that says why not
# and what to type; LineRules.EachCommandTakesPullRequestsOrSaysWhyNot asks for one of the two.
set(SCFA_TAKE_WITH build play debug perf test package check profile)
scfa_flags(${SCFA_TAKE_WITH} FLAGS --trust=<name>)
set(SCFA_WITHOUT_update "it moves this checkout, and pull requests go to a folder beside it, always on the newest master. \
Write the command that you want to run, such as `play release with 947`")
set(SCFA_WITHOUT_fetch "it is about this computer, not about the code. Leave them out")
set(SCFA_WITHOUT_path "it is about the terminal, not about the code. Leave them out")
set(SCFA_WITHOUT_setup "it is about this computer, not about the code. Leave them out")
set(SCFA_WITHOUT_health "it is about this computer, not about the code. Leave them out")
set(SCFA_WITHOUT_hooks "it is about what you push from this checkout, not about their code. Leave them out")
set(SCFA_WITHOUT_format "it changes your own files. To look at those of pull requests: `check with 947`")
set(SCFA_WITHOUT_clean "by itself it removes the folder of the pull requests too. For one build of it, use the `scfa` in \
that folder")

# The commands that start another program, and which: it gets each other option, and all that stands behind a lone `--`,
# where an option that is spelled like one of ours is the program's too.
set(SCFA_HANDS_ON_play "the game")
set(SCFA_HANDS_ON_debug "the game")
set(SCFA_HANDS_ON_perf "the game")
set(SCFA_HANDS_ON_test "ctest")

# ctest's options that take the next word, which is then no part: https://cmake.org/cmake/help/latest/manual/ctest.1.html
set(SCFA_VALUE_BEHIND_test --tests-regex --exclude-regex --label-regex --label-exclude -FA -FS -FC --fixture-exclude-any
  --fixture-exclude-setup --fixture-exclude-cleanup --parallel -O --output-log --output-junit --repeat
  --repeat-until-fail --timeout --stop-time --test-load -I --tests-information --tests-from-file --exclude-from-file
  --schedule-random-seed --test-output-size-passed --test-output-size-failed --test-output-truncation --max-width
  --resource-spec-file -C --build-config)
# ctest's options that build, send or run something else than the tests of this build, or look into another folder.
set(SCFA_NEVER_test "^(--build-(and-test|target|nocmake|run-dir|two-config|exe-dir|generator.*|project|makeprogram|\
noclean|config-sample|options|dir)|--test-(command|timeout|dir|model|action)|--source-dir|--presets?|--presets-file|\
--list-presets|-S|-SP|--script|--script-new-process|-D.*|--dashboard|-M|-T|-A|--add-notes|--extra-submit|\
--submit-index|--group|--tomorrow-tag|--http-header|--overwrite|--interactive-debug-mode)(=.*)?$")
