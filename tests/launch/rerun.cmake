# Prints the tests that `--rerun-failed` takes when <ASKED>, a list, are the tests of the asked parts and `server` and
# `lua` failed last time: without ASKED all that failed. For the test PartRules.OnlyWhatFailedAndWasAskedForRunsAgain.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
cmake_path(SET checkout NORMALIZE "${CMAKE_CURRENT_LIST_DIR}/../..")
set(SCFA_ROOT "${checkout}")
set(SCFA_COMMAND scfa)
set(SCFA_HOST linux-x64)
include("${checkout}/cmake/launch/steps.cmake")
set(SCFA_ROOT "${WORK}") # the build folder `build` is there
file(WRITE "${WORK}/build/Testing/Temporary/LastTestsFailed.log" "2:server\n3:lua\n")
set(file "")
if(ASKED)
  set(file "${WORK}/build/tests-asked.txt")
  list(JOIN ASKED "\n" text)
  file(WRITE "${file}" "${text}\n")
endif()
scfa_only_failed(file "${file}" build)
file(READ "${file}" text)
message("again: ${text}")
