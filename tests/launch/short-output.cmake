# Runs one logged step as the commands do when no person watches, with a build folder as the checkout: a program that
# ends well, or with FAILED=<n> one whose log has that many failed tests; with WORKFLOW=ON as on GitHub. For the tests
# PartRules.OutputIsShort and AWorkflowShowsWhatFailed.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
cmake_path(SET checkout NORMALIZE "${CMAKE_CURRENT_LIST_DIR}/../..")
set(SCFA_ROOT "${checkout}")
set(SCFA_COMMAND scfa)
set(SCFA_HOST linux-x64)
set(SCFA_DRY_RUN OFF)
set(SCFA_SHORT ON)
unset(ENV{GITHUB_ACTIONS}) # the test itself may run there
if(WORKFLOW)
  set(ENV{GITHUB_ACTIONS} true)
endif()
include("${checkout}/cmake/launch/steps.cmake")
set(SCFA_ROOT "${WORK}") # the log goes there
if(FAILED)
  set(text "")
  foreach(number RANGE 1 ${FAILED})
    string(APPEND text "${number}/134 Test #${number}: test_${number} ........***Failed    0.10 sec\n[ RUN      ] Suite.Case${number}\n"
      "tests/a/Some.cpp:${number}: Failure\nExpected equality of these values:\n  a\n    Which is: 6\n  0\n"
      "[  FAILED  ] Suite.Case${number} (1 ms)\n")
  endforeach()
  file(WRITE "${WORK}/failed.txt" "${text}70% tests passed, ${FAILED} tests failed out of 134\n")
  set(line -P "${CMAKE_CURRENT_LIST_DIR}/print-and-fail.cmake" "${WORK}/failed.txt")
else()
  set(line -E echo "100% tests passed out of 134")
endif()
scfa_try_logged(status "linux-x64-test" "" cmake ${line})
get_property(done GLOBAL PROPERTY SCFA_DONE)
if(done)
  message("ok: ${done}")
endif()
