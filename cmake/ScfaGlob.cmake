# file(GLOB) takes a path for a pattern: in a checkout at "/src/a [1]" it finds nothing and says nothing.

# Engine addition: https://github.com/Draiget/scfa-re/issues/610
include_guard(GLOBAL)

# GUARDED(checks): each file(GLOB) in cmake/ gets its folder from here.
#   Why: with an empty list a loop does nothing and nobody is told. `check` then found only one of its parts, ran it and
#     said "passed".
#   Evidence: https://github.com/Draiget/scfa-re/issues/610
#   Guard: https://github.com/Draiget/scfa-re/blob/master/tests/launch/ScriptRules.cpp,
#     EachGlobKnowsItsFolder, finds one that begins with a variable from somewhere else.
#   To change it: list files without file(GLOB), then remove this file and the rule together.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

# Sets <out> to the pattern that matches <path> alone.
function(scfa_glob_pattern out path)
  string(REGEX REPLACE "[[*?]" "[\\0]" pattern "${path}")
  set(${out} "${pattern}" PARENT_SCOPE)
endfunction()
