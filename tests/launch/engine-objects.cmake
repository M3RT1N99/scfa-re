# The tests link the engine's objects through one response file, _scfa_take_engine_from_one_file of
# cmake/ScfaTests.cmake: with the real Ninja and compiler, on a small engine. ctest runs it as `engine_objects`:
#
#   cmake -DBUILD=<a configured build folder> -DWORK=<a folder of its own> -P tests/launch/engine-objects.cmake
#
# It compiles a few small sources and writes a few MB, all of them into WORK.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)

get_filename_component(SOURCE "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
load_cache("${BUILD}" READ_WITH_PREFIX THE_ CMAKE_TOOLCHAIN_FILE CMAKE_MAKE_PROGRAM)
file(REMOVE_RECURSE "${WORK}")
set(MADE "${WORK}/build")

# What each source prints before main() shows the order of the static initialisers.
function(source name)
  file(WRITE "${WORK}/${name}.cpp" "extern \"C\" int puts(const char*);\nint ${name} = puts(\"${name}\");\n${ARGN}")
endfunction()
source(first)
source(second)
source(own "int main() {}\n")
file(WRITE "${WORK}/CMakeLists.txt" "cmake_minimum_required(VERSION ${CMAKE_VERSION})\nproject(EngineObjects CXX)\n"
  "include(\"${SOURCE}/cmake/ScfaTests.cmake\")\n" [[
add_library(scfa_engine OBJECT first.cpp second.cpp)
add_subdirectory(tests)
]])
file(WRITE "${WORK}/tests/CMakeLists.txt" [[
foreach(program plain taken)
  add_executable(${program} ../own.cpp)
  target_link_libraries(${program} PRIVATE scfa_engine)
endforeach()
_scfa_take_engine_from_one_file(taken)
]])

function(run out)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE text)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "${ARGN} ended with ${status}:\n${text}")
  endif()
  string(REPLACE "\r" "" text "${text}")
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(prints program wanted)
  run(text "${MADE}/tests/${program}.exe")
  if(NOT text STREQUAL wanted)
    message(FATAL_ERROR "${program} ran its static initialisers as\n${text}and not as\n${wanted}")
  endif()
endfunction()

run(text "${CMAKE_COMMAND}" -G Ninja "-DCMAKE_MAKE_PROGRAM=${THE_CMAKE_MAKE_PROGRAM}"
  "-DCMAKE_TOOLCHAIN_FILE=${THE_CMAKE_TOOLCHAIN_FILE}" -DCMAKE_BUILD_TYPE=Release -S "${WORK}" -B "${MADE}")

# Objects named in the link statement are what makes generating slow.
file(READ "${MADE}/build.ninja" ninja)
string(REGEX MATCH "\nbuild tests[/\\\\]taken\\.exe:[^\n]*(\n [^\n]*)*" link "${ninja}")
if(NOT link MATCHES "@CMakeFiles[/\\\\]scfa-engine-objects" OR link MATCHES "scfa_engine\\.dir")
  message(FATAL_ERROR "taken.exe does not take the engine from the one file, its link statement is:${link}")
endif()

set(build "${CMAKE_COMMAND}" --build "${MADE}" --parallel 2)

# A fault in a test's own source shows at once, not after the whole engine.
run(text ${build} --target tests/CMakeFiles/taken.dir/__/own.cpp.obj)
if(EXISTS "${MADE}/CMakeFiles/scfa_engine.dir/first.cpp.obj")
  message(FATAL_ERROR "The source of taken.exe is compiled only after the engine:\n${text}")
endif()

run(text ${build})
prints(plain "first\nsecond\nown\n")
prints(taken "first\nsecond\nown\n")

file(READ "${WORK}/second.cpp" second)
string(REPLACE "\"second\"" "\"changed\"" second "${second}")
file(WRITE "${WORK}/second.cpp" "${second}")
run(text ${build})
prints(taken "first\nchanged\nown\n")

run(text ${build})
if(NOT text MATCHES "no work to do")
  message(FATAL_ERROR "A build with nothing changed did something:\n${text}")
endif()
file(REMOVE_RECURSE "${WORK}")
