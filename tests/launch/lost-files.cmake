# A library that the build makes once comes again when a file of it is gone that Ninja does not know: with the real
# Ninja and the functions of cmake/ScfaBuildOnce.cmake, in both ways in which FFmpeg is made. ctest runs it as
# `lost_files`:
#
#   cmake -DBUILD=<a configured build folder> -DWORK=<a folder of its own> -P tests/launch/lost-files.cmake
#
# It builds a few times and writes some kB, all of them into WORK. Nothing is compiled.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)

get_filename_component(SOURCE "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
load_cache("${BUILD}" READ_WITH_PREFIX THE_ CMAKE_MAKE_PROGRAM)
file(REMOVE_RECURSE "${WORK}")
set(MADE "${WORK}/build")

# What makes the library: a header that the build names, one that it does not, and a line for each time.
file(WRITE "${WORK}/make.cmake" [[
file(WRITE "${TO}/include/named.h" "1\n")
file(WRITE "${TO}/include/inner/other one.h" "12\n")
file(APPEND "${COUNT}" "x")
]])
file(WRITE "${WORK}/CMakeLists.txt" "cmake_minimum_required(VERSION ${CMAKE_VERSION})\nproject(LostFiles LANGUAGES NONE)\n"
  "include(\"${SOURCE}/cmake/ScfaBuildOnce.cmake\")\nset(SCFA_CACHE_DIR OFF)\n" [[
include(ExternalProject)
scfa_build_once(once NAME once TITLE "The library" FOLDER "${CMAKE_BINARY_DIR}/once" FILES include/named.h
  COMMAND "${CMAKE_COMMAND}" "-DCOUNT=${CMAKE_BINARY_DIR}/once.txt" -DTO=<RESULT> -P "${PROJECT_SOURCE_DIR}/make.cmake"
  INPUTS "${PROJECT_SOURCE_DIR}/make.cmake")
set(folder "${CMAKE_BINARY_DIR}/external")
ExternalProject_Add(external SOURCE_DIR "${PROJECT_SOURCE_DIR}" BINARY_DIR "${folder}/build" INSTALL_DIR "${folder}"
  CONFIGURE_COMMAND "" BUILD_COMMAND "" INSTALL_COMMAND
  "${CMAKE_COMMAND}" "-DCOUNT=${CMAKE_BINARY_DIR}/external.txt" "-DTO=${folder}" -P "${PROJECT_SOURCE_DIR}/make.cmake")
scfa_lost_files(lost external "${folder}" include)
ExternalProject_Add_StepDependencies(external install "${lost}")
ExternalProject_Add_Step(external list DEPENDEES install COMMAND ${lost_list})
add_custom_target(everything ALL DEPENDS once external)
]])

function(run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE text)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "${ARGN} ended with ${status}:\n${text}")
  endif()
endfunction()

# Builds. Each way has to have made its library as often as <times> says, and both of its files have to be there.
function(build what times)
  run("${CMAKE_COMMAND}" --build "${MADE}")
  foreach(way once external)
    set(folder "${MADE}/${way}")
    if(way STREQUAL "once")
      string(APPEND folder "/result")
    endif()
    file(SIZE "${MADE}/${way}.txt" made)
    if(NOT made EQUAL times)
      message(SEND_ERROR "${what}, ${way}: made ${made} times and not ${times}")
    endif()
    file(READ "${folder}/include/named.h" named)
    file(READ "${folder}/include/inner/other one.h" other)
    if(NOT named STREQUAL "1\n" OR NOT other STREQUAL "12\n")
      message(SEND_ERROR "${what}, ${way}: a file of the library is not as it was made")
    endif()
  endforeach()
endfunction()

run("${CMAKE_COMMAND}" -G Ninja "-DCMAKE_MAKE_PROGRAM=${THE_CMAKE_MAKE_PROGRAM}" -S "${WORK}" -B "${MADE}")
build("the first build" 1)
build("nothing is lost" 1)
foreach(folder "${MADE}/once/result/include" "${MADE}/external/include")
  file(REMOVE "${folder}/inner/other one.h")
endforeach()
build("a header is gone" 2)
build("nothing is lost afterwards" 2)
foreach(folder "${MADE}/once/result/include" "${MADE}/external/include")
  file(WRITE "${folder}/inner/other one.h" "")
endforeach()
build("a header is empty" 3)
foreach(folder "${MADE}/once/result/include" "${MADE}/external/include")
  file(WRITE "${folder}/.DS_Store" "of the Finder")
endforeach()
build("a file came in addition" 3)
file(REMOVE_RECURSE "${WORK}")
