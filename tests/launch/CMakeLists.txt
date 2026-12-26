# The rules of the launch commands (launch/, cmake/launch/) and of what builds keep for the next one
# (cmake/ScfaCache.cmake, cmake/ScfaCompilerCache.cmake), and what the short output of the commands says of three logs.
# All of it reads and writes nothing; Rules.h says how to add a rule. Added from tests/CMakeLists.txt (Windows) and
# cmake/ScfaPosix.cmake (Linux and macOS).

add_executable(scfa_launch_tests EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/ActionsCacheRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/CheckRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/CleanRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/CommandRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/CompileProgramTests.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/CompilerCacheRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/EffectRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/EntryRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/FailuresTests.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/GateTests.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/GuideRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/LinkerCacheRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/LineRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/LintRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/LinuxRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/OptimizeRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/PartRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/ProgramTests.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/ReleaseRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/ScriptRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/SharedCacheRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/SkipRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/ThreadRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/ToolRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/UpdateRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/VersionRules.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/X87RegistersTests.cpp"
  "${PROJECT_SOURCE_DIR}/cmake/gates/MathCalls.cpp"
  "${PROJECT_SOURCE_DIR}/cmake/gates/X87Includes.cpp"
  "${PROJECT_SOURCE_DIR}/src/online/Json.cpp"
  "${PROJECT_SOURCE_DIR}/src/scfa/core/algorithms/SHA256.cpp")
target_link_libraries(scfa_launch_tests PRIVATE gtest_main $<$<PLATFORM_ID:Windows>:ws2_32>)
target_include_directories(scfa_launch_tests PRIVATE
  "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/tools" "${PROJECT_SOURCE_DIR}")
target_compile_features(scfa_launch_tests PRIVATE cxx_std_23)

# Every file here reads the checkout, so none of them has an object that another checkout could use.
target_compile_definitions(scfa_launch_tests PRIVATE "SCFA_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\""
  "SCFA_TEST_CMAKE=\"${CMAKE_COMMAND}\"" "SCFA_TEST_BUILD=\"${CMAKE_BINARY_DIR}\"")

# The list with which CompilerCacheRules.cpp compiles a few sources as the cache does, also in a build without it.
if(NOT SCFA_PLATFORM_WINDOWS)
  include(ScfaCompileFiles)
  set(_scfa_profile "${SCFA_PGO_PROFILE_USED}") # the commands of a build with a profile name this one
  if(NOT _scfa_profile)
    set(_scfa_profile "${PROJECT_SOURCE_DIR}/cmake/pgo/headless-linux-x64.profdata")
  endif()
  scfa_write_compile_files("${CMAKE_BINARY_DIR}/CMakeFiles/ScfaCompileFilesOfTests.json" "${_scfa_profile}"
    "${CMAKE_BINARY_DIR}/${SCFA_PGO_NAMES_USED}")
  target_compile_definitions(scfa_launch_tests PRIVATE "SCFA_TEST_PROFILE=\"${_scfa_profile}\""
    "SCFA_TEST_COMPILE_FILES=\"${CMAKE_BINARY_DIR}/CMakeFiles/ScfaCompileFilesOfTests.json\"")
endif()

if(SCFA_PLATFORM_WINDOWS)
  target_compile_options(scfa_launch_tests PRIVATE /EHsc)
  target_compile_definitions(scfa_launch_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(scfa_launch_tests PROPERTIES FOLDER "Tests/Toolchain")
# In a build that looks for wrong memory only these, which run code of this program: the compiler's launcher
# (cmake/ScfaCompile.h), the gates of a build (cmake/gates), the reader of x87 registers and that of JSON. The others
# start CMake's scripts, which a sanitizer does not see: 970 s there. OptimizeRules.TheNativeCasesHaveTheirNames compares
# the names with the sources.
set(_scfa_native
  CompileProgram.KeepsWhatTheScriptKeeps
  CompileProgram.TakesAnObjectFromTheCache
  CompileProgram.KnowsTheListOfEachCMake
  CompileProgram.KeepsNothingWithoutOneCertainList
  CompileProgram.KeepsASourceThatAsksForAFile
  CompileProgram.KeepsNothingWhenAnAnswerChangedForAMoment
  CompileProgram.KeepsNothingWhenAFolderWasSwapped
  CompileProgram.KeepsNothingWhenAFolderCannotBeLookedAt
  CompileProgram.KeepsNothingWhenTheLookAtTheCheckoutFailedOnce
  CompileProgram.KeepsASourceWhenAFolderOfNoHeaderOfItsChanged
  CompileProgram.KeepsNothingWhenAFileOfTheTextAloneWasChanged
  CompileProgram.KeepsASourceOfTheBuildFolder
  CompileProgram.TakesNothingWithAListThatWasCut
  CompileProgram.LooksAtEachFileOnceBeforeAndOnceAfterTheCompile
  CompileProgram.KeepsNothingOfAFileWithoutAState
  CompileProgram.KeepsNothingOfAFileThatOnlyTheCompilerOpens
  CompileProgram.EveryWordAndEveryByteCounts
  CompileProgram.AnOptionThatOnlyTheCompilerGetsCounts
  CompileProgram.KeepsNothingWhenAFileChangedForAMoment
  CompileProgram.AnotherCheckoutFindsTheObject
  CompileProgram.CompilesWithoutTheCacheInTheSameWay
  CompileProgram.KeepsNothingThatDependsOnAFileThatNobodyReads
  CompileProgram.AMistakeIsTheCompilersToTell
  CompileProgram.TakesALongCommandFromAFile
  MathGate.LooksAtNothingTwice
  MathGate.LooksAtTheChangedObjectAloneAndRefusesItsCall
  MathGate.SeesOtherBytesOfTheSameSize
  MathGate.RefusesAgainWhatNobodyCured
  MathGate.ANewARenamedAndADeletedObject
  MathGate.AChangedListIsComparedWithEveryObjectAndReadsNone
  MathGate.AnotherProgramToolOrTargetLooksAtEverythingAgain
  MathGate.ACheckThatEndedHalfWayLeavesNothingThatCounts
  MathGate.FactsThatSomethingElseChangedCountForNothing
  MathGate.StopsWhenAnObjectChangesWhileItIsRead
  MathGate.APathMayHaveAColonAndABlank
  MathGate.TheListOfObjectsIsWholeOrNothing
  MathGate.StopsWhenItNoLongerSeesWhatIsPlanted
  MathGate.StopsWhenItSeesNoReviewedCallOrAnObjectIsMissing
  MathGate.MakesMachineCodeOfIntermediateCodeThatNamesAnOperation
  MathCalls.TheNamesOfTheLibrary
  MathCalls.AFunctionHasOneNameOnEachSystem
  MathCalls.OfAMachOObject
  MathCalls.OfAnElfObjectWithAProfile
  X87Includes.StayInTheirLayers
  X87Includes.EachSourceIsReadAndNoneMayBeMissing
  X87Registers.OfTheWrongShotAreFound
  X87Registers.AreFoundInEachKindOfRead
  X87Registers.AreFoundAfterEachCalculation
  X87Registers.AreNotAskedForAfterOtherInstructions
  X87Registers.AreRightOnceWritten
  X87Registers.AreFoundInThePartThatWasNotWritten
  X87Registers.AreNotFollowedOverAJump
  X87Registers.OfATextThatIsNoDisassemblyAreNotRead
  OptimizeRules.EachPresetStopsAtAWarningOfCMake
)
set(_scfa_only "")
if(SCFA_ASAN)
  list(JOIN _scfa_native ":" _scfa_only)
  set(_scfa_only "--gtest_filter=${_scfa_only}")
endif()
# In parts, so that ctest shares the cases between the processors: GoogleTest gives each case to exactly one of them.
# There are more parts than processors on GitHub's runners, because the cases are not equally long. COST starts the parts
# before the short tests, else the longest ones begin last and everything waits for them.
set(_scfa_parts 8)
foreach(_scfa_part RANGE 1 ${_scfa_parts})
  math(EXPR _scfa_index "${_scfa_part} - 1")
  add_test(NAME launch_${_scfa_part} COMMAND scfa_launch_tests ${_scfa_only})
  set_tests_properties(launch_${_scfa_part} PROPERTIES LABELS "Launch" COST 100
    ENVIRONMENT "GTEST_TOTAL_SHARDS=${_scfa_parts};GTEST_SHARD_INDEX=${_scfa_index}")
endforeach()
# That the parts have every case. Not in a part alone, where it would go with the part that is gone.
add_test(NAME launch_parts COMMAND scfa_launch_tests --gtest_filter=CheckRules.ThePartsOfLaunchHaveEachCase*)
set_tests_properties(launch_parts PROPERTIES LABELS "Launch")

# `scfa ... with <pull requests>` with the real git on small repositories. It writes about 2 MB, into its own folder.
add_test(NAME with_pull_requests COMMAND "${CMAKE_COMMAND}" "-DWORK=${CMAKE_BINARY_DIR}/with-test"
  -P "${CMAKE_CURRENT_LIST_DIR}/with.cmake")
set_tests_properties(with_pull_requests PROPERTIES LABELS "Launch" SKIP_REGULAR_EXPRESSION "skipped: ")

# `scfa clean` on a small shared cache of its own. It writes about 30 MB, into its own folder.
add_test(NAME clean_cache COMMAND "${CMAKE_COMMAND}" "-DWORK=${CMAKE_BINARY_DIR}/clean-cache-test"
  -P "${CMAKE_CURRENT_LIST_DIR}/clean-cache.cmake")
set_tests_properties(clean_cache PROPERTIES LABELS "Launch")

# A library that the build makes once, with the real Ninja, after a header of it is gone. It writes a few kB.
add_test(NAME lost_files COMMAND "${CMAKE_COMMAND}" "-DBUILD=${CMAKE_BINARY_DIR}"
  "-DWORK=${CMAKE_BINARY_DIR}/lost-files-test" -P "${CMAKE_CURRENT_LIST_DIR}/lost-files.cmake")
set_tests_properties(lost_files PROPERTIES LABELS "Launch")

# What the job of each night makes of the answers of servers.
add_test(NAME tool_updates COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_LIST_DIR}/tool-updates.cmake")
set_tests_properties(tool_updates PROPERTIES LABELS "Launch")

# A build tool that is missing or too old is fetched, from a folder in place of a server.
add_test(NAME bring_tools COMMAND "${CMAKE_COMMAND}" "-DWORK=${CMAKE_BINARY_DIR}/bring-tools-test"
  -P "${CMAKE_CURRENT_LIST_DIR}/bring-tools.cmake")
set_tests_properties(bring_tools PROPERTIES LABELS "Launch")

# The tests link the engine from one response file, with the real Ninja and compiler. It writes a few MB.
if(WIN32)
  add_test(NAME engine_objects COMMAND "${CMAKE_COMMAND}" "-DBUILD=${CMAKE_BINARY_DIR}"
    "-DWORK=${CMAKE_BINARY_DIR}/engine-objects-test" -P "${CMAKE_CURRENT_LIST_DIR}/engine-objects.cmake")
  set_tests_properties(engine_objects PROPERTIES LABELS "Launch")
endif()

# The compiler cache with the real ccache and compiler. It writes a few MB, into its own folder.
add_test(NAME compiler_cache COMMAND "${CMAKE_COMMAND}" "-DBUILD=${CMAKE_BINARY_DIR}"
  "-DWORK=${CMAKE_BINARY_DIR}/compiler-cache-test" -P "${CMAKE_CURRENT_LIST_DIR}/compiler-cache.cmake")
set_tests_properties(compiler_cache PROPERTIES LABELS "Launch" SKIP_REGULAR_EXPRESSION "skipped: ")

# When `scfa` leaves CMake out, with the real git and CMake on a small repository in its own folder.
add_test(NAME configured COMMAND "${CMAKE_COMMAND}" "-DWORK=${CMAKE_BINARY_DIR}/configured-test"
  "-DNINJA=${CMAKE_MAKE_PROGRAM}" -P "${CMAKE_CURRENT_LIST_DIR}/configured.cmake")
set_tests_properties(configured PROPERTIES LABELS "Launch")
