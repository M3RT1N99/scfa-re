# Gives this build the options of cmake/settings that follow from its system, its processor and what it is for. Which
# option that is stands in cmake/settings alone; people and presets choose
#
#   SCFA_MODE=<value>                  what the build is for: cmake/settings/modes.cmake
#   SCFA_PROCESSOR=<row>               cmake/settings/processors.cmake; the default starts everywhere
#   a switch of modes.cmake, as SCFA_THINLTO=OFF, against what the mode says
#   SCFA_PGO_PROFILE=<file.profdata>   a profile of your own instead of the stored one
#
# Include this before the first target.
include("${CMAKE_CURRENT_LIST_DIR}/ScfaSettings.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaPgoNames.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ScfaTools.cmake")

if(CMAKE_GENERATOR MATCHES "Ninja") # the compiler was looked at by the toolchain file
  scfa_ninja_too_old(_scfa_wrong "${CMAKE_MAKE_PROGRAM}" "`scfa health` names the command")
  if(_scfa_wrong)
    message(FATAL_ERROR "The build needs ${_scfa_wrong}")
  endif()
endif()

scfa_forget_old_defaults("${PROJECT_SOURCE_DIR}/cmake/pgo")
set(SCFA_PGO_PROFILE "" CACHE FILEPATH "A profile of your own instead of the stored one")
set(SCFA_PROCESSOR "" CACHE STRING "A row of cmake/settings/processors.cmake; empty is the one that starts everywhere")

# ---- The system, its processor and the compiler ----

set(SCFA_SETTINGS_SYSTEM "")
foreach(_system IN LISTS SCFA_SYSTEMS)
  if(SCFA_PLATFORM_${_system})
    set(SCFA_SETTINGS_SYSTEM ${_system})
  endif()
endforeach()
set(SCFA_SETTINGS_ARCHITECTURE "")
foreach(_architecture IN LISTS SCFA_ARCHITECTURES)
  if(SCFA_ARCH_${_architecture})
    set(SCFA_SETTINGS_ARCHITECTURE ${_architecture})
  endif()
endforeach()
scfa_support_of(_scfa_state _scfa_reason "${SCFA_SETTINGS_SYSTEM}" "${SCFA_SETTINGS_ARCHITECTURE}")
if(_scfa_state STREQUAL "not built")
  message(FATAL_ERROR "There is no build for ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}: ${_scfa_reason} "
    "(cmake/settings/support.cmake).")
endif()
if(SCFA_PLATFORM_ANDROID)
  set(SCFA_SETTINGS_COMPILER NDK)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  set(SCFA_SETTINGS_COMPILER CLANG_CL)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  set(SCFA_SETTINGS_COMPILER CLANG)
endif()
get_property(_scfa_compilers GLOBAL PROPERTY "SCFA_SUPPORT_${SCFA_SETTINGS_SYSTEM}_${SCFA_SETTINGS_ARCHITECTURE}")
if(NOT SCFA_SETTINGS_COMPILER IN_LIST _scfa_compilers)
  message(FATAL_ERROR "${SCFA_SETTINGS_SYSTEM} ${SCFA_SETTINGS_ARCHITECTURE} is built with ${_scfa_compilers}, and this is "
    "${CMAKE_CXX_COMPILER_ID} (${CMAKE_CXX_COMPILER}). Take one of the presets; `scfa fetch` brings the compiler.")
endif()

# ---- The switches: as somebody set them, or else as the mode says ----

get_property(_scfa_of_mode GLOBAL PROPERTY "SCFA_MODE_${SCFA_MODE_USED}_SWITCHES")
get_property(_scfa_switches GLOBAL PROPERTY SCFA_SWITCHES)
foreach(_switch IN LISTS _scfa_switches)
  get_property(_variable GLOBAL PROPERTY "SCFA_SWITCH_${_switch}_VARIABLE")
  get_property(_what GLOBAL PROPERTY "SCFA_SWITCH_${_switch}_WHAT")
  if(_variable)
    set(${_variable} "" CACHE STRING "${_what}. ON, OFF, or empty: as SCFA_MODE says")
    set_property(CACHE ${_variable} PROPERTY STRINGS "" ON OFF)
    if("${${_variable}}" STREQUAL "")
      if(_switch IN_LIST _scfa_of_mode)
        set(${_variable} ON)
      else()
        set(${_variable} OFF)
      endif()
    endif()
  endif()
endforeach()
if(SCFA_PGO_PROFILE)
  set(SCFA_PROFILE ON)
endif()
if((SCFA_MODE_USED STREQUAL "MEMORY" AND NOT SCFA_ASAN) OR (SCFA_MODE_USED STREQUAL "RACES" AND NOT SCFA_TSAN))
  message(FATAL_ERROR "SCFA_ASAN or SCFA_TSAN is off in a build of the mode ${SCFA_MODE_USED}: its tests would pass and "
    "have looked at nothing. Take the option away, or another mode.")
endif()
message(STATUS "SCFA_MODE: ${SCFA_MODE_USED}")

# ---- What goes together ----

set(_scfa_looks_for "")
foreach(_switch IN ITEMS SCFA_PGO_GENERATE SCFA_ASAN SCFA_TSAN SCFA_COVERAGE SCFA_CALL_HASH_BUILD)
  if(${_switch})
    list(APPEND _scfa_looks_for ${_switch})
  endif()
endforeach()
list(LENGTH _scfa_looks_for _count)
if(_count GREATER 1)
  message(FATAL_ERROR "Each of these wants a build of its own: ${_scfa_looks_for}")
elseif(_count AND (SCFA_PROFILE OR SCFA_PGO_PROFILE OR SCFA_THINLTO))
  message(FATAL_ERROR "${_scfa_looks_for} looks at the code as it is written: turn SCFA_PROFILE, SCFA_PGO_PROFILE and "
    "SCFA_THINLTO off, as the presets for it do.")
endif()
if(SCFA_COVERAGE AND NOT SCFA_ARCH_64BIT)
  message(FATAL_ERROR "SCFA_COVERAGE is for 64-bit builds only.")
endif()
if(SCFA_BOLT_RELOCS AND NOT SCFA_SETTINGS_SYSTEM STREQUAL "LINUX")
  message(FATAL_ERROR "SCFA_BOLT_RELOCS: llvm-bolt is tried on Linux only.")
endif()

# Sets <out> to the options that <name>, a row of the processors, needs here.
function(_scfa_processor_options out name)
  get_property(options GLOBAL PROPERTY "SCFA_PROCESSOR_${name}_${SCFA_SETTINGS_SYSTEM}")
  if("${options}" MATCHES "^-- ")
    set(options "")
  endif()
  set(${out} "${options}" PARENT_SCOPE)
endfunction()

# Compiles one product and sum for the processor <name>, with the words of <instead> replaced. Sets <out> to `unknown`
# when the compiler does not know the processor, to `fused` when it makes one operation of the two, else to `apart`.
function(_scfa_try_processor out name)
  set(source "${CMAKE_BINARY_DIR}/settings/Fused.cpp")
  if(NOT EXISTS "${source}")
    file(WRITE "${source}" "extern \"C\" float Fused(float a, float b, float c) { return a * b + c; }\n")
  endif()
  _scfa_processor_options(options "${name}")
  foreach(row IN ITEMS optimize floating-point no-contraction)
    scfa_place(place ${SCFA_SETTINGS_SYSTEM} ${SCFA_SETTINGS_ARCHITECTURE} "${name}" ${SCFA_SETTINGS_COMPILER} ${SCFA_MODE_USED})
    scfa_setting_options(more ${row} "${place}")
    list(APPEND options ${more})
  endforeach()
  if(ARGN)
    string(REPLACE ${ARGN} options "${options}")
  endif()
  set(target "")
  if(CMAKE_CXX_COMPILER_TARGET)
    set(target "--target=${CMAKE_CXX_COMPILER_TARGET}")
  endif()
  set(as_text -S -o -)
  if(MSVC)
    set(as_text /clang:-S /clang:-o /clang:- --)
  endif()
  execute_process(COMMAND "${CMAKE_CXX_COMPILER}" ${target} ${options} ${as_text} "${source}"
    RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE said)
  if(NOT status EQUAL 0)
    if(said MATCHES "(unknown|unsupported|invalid)[^\n]*(cpu|CPU|arch)")
      set(${out} unknown PARENT_SCOPE)
      return()
    endif()
    message(FATAL_ERROR "The compiler does not compile one line for ${name}:\n${said}")
  endif()
  if(text MATCHES "[ \t](fn?m(add|sub)|fml[as]|vfn?m(add|sub))")
    set(${out} fused PARENT_SCOPE)
  elseif(text MATCHES "mul")
    set(${out} apart PARENT_SCOPE)
  else()
    message(FATAL_ERROR "No product is in what the compiler made for ${name}:\n${text}")
  endif()
endfunction()

scfa_processors(_scfa_rows ${SCFA_SETTINGS_SYSTEM} ${SCFA_SETTINGS_ARCHITECTURE})
list(GET _scfa_rows 0 _scfa_floor)
set(SCFA_PROCESSOR_USED "${SCFA_PROCESSOR}")
if(SCFA_PROCESSOR_USED STREQUAL "")
  set(SCFA_PROCESSOR_USED "${_scfa_floor}")
elseif(NOT SCFA_PROCESSOR_USED IN_LIST _scfa_rows)
  list(JOIN _scfa_rows ", " _scfa_rows)
  message(FATAL_ERROR "SCFA_PROCESSOR is ${SCFA_PROCESSOR}, and ${SCFA_SETTINGS_SYSTEM} ${SCFA_SETTINGS_ARCHITECTURE} has "
    "${_scfa_rows} (cmake/settings/processors.cmake).")
endif()
while(TRUE)
  _scfa_try_processor(_scfa_operation "${SCFA_PROCESSOR_USED}")
  if(NOT _scfa_operation STREQUAL "unknown")
    break()
  endif()
  get_property(_scfa_below GLOBAL PROPERTY "SCFA_PROCESSOR_${SCFA_PROCESSOR_USED}_INCLUDES")
  message(STATUS "This compiler does not know ${SCFA_PROCESSOR_USED} yet: the game is built for ${_scfa_below}")
  set(SCFA_PROCESSOR_USED "${_scfa_below}")
endwhile()
# GUARDED(sim-parity): a product and a sum stay two operations, whatever the processor could do.
#   Why, evidence: cmake/settings/exact.cmake, the row no-contraction
#   Guard: here, at each configure; the second line plants the fault, so that a compiler with other names is noticed.
if(_scfa_operation STREQUAL "fused")
  message(FATAL_ERROR "For ${SCFA_PROCESSOR_USED} the compiler makes one operation of a product and a sum, in spite of "
    "cmake/settings/exact.cmake. The game would compute other results than everybody else's.")
endif()
if(SCFA_ARCH_ARM64 OR SCFA_PROCESSOR_USED STREQUAL "x86-64-v3")
  _scfa_try_processor(_scfa_operation "${SCFA_PROCESSOR_USED}" "contract=off" "contract=fast")
  if(NOT _scfa_operation STREQUAL "fused")
    message(FATAL_ERROR "cmake/ScfaApplySettings.cmake no longer sees a fused operation of this compiler")
  endif()
endif()
# A processor that the compiler knows and cmake/settings does not: nobody would get a game for it.
if(SCFA_PLATFORM_MACOS)
  execute_process(COMMAND "${CMAKE_CXX_COMPILER}" --print-supported-cpus OUTPUT_VARIABLE _scfa_known ERROR_VARIABLE _scfa_known)
  string(REGEX MATCHALL "apple-m[0-9]+" _scfa_known "${_scfa_known}")
  list(REMOVE_DUPLICATES _scfa_known)
  list(REMOVE_ITEM _scfa_known ${_scfa_rows})
  if(_scfa_known)
    set(_scfa_stops NOTICE)
    set(_scfa_note "NOTE: ")
    if(SCFA_RELEASED)
      set(_scfa_stops FATAL_ERROR)
      set(_scfa_note "")
    endif()
    message(${_scfa_stops} "${_scfa_note}The compiler knows ${_scfa_known}: add a row to cmake/settings/processors.cmake "
      "(docs/development/BUILDING.md, \"Processors\").")
  endif()
endif()
if(NOT SCFA_PROCESSOR_USED STREQUAL _scfa_floor)
  message(STATUS "SCFA_PROCESSOR: the game starts only on ${SCFA_PROCESSOR_USED} and newer")
endif()

# ---- The profile ----

set(SCFA_PGO_PROFILE_USED "")
# The names of Apple's C++ library as the NDK writes them, for a profile that was recorded on macOS. ccache does not read
# this file, so its name says what is in it: another text is another option, which makes every object anew. The path is
# the one from the build folder, where the compiler runs, so that all checkouts share the objects.
set(_scfa_names "${PROJECT_SOURCE_DIR}/cmake/pgo/apple-to-ndk.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_scfa_names}")
file(MD5 "${_scfa_names}" SCFA_PGO_NAMES_USED)
set(SCFA_PGO_NAMES_USED "pgo/apple-to-ndk-${SCFA_PGO_NAMES_USED}.txt")
configure_file("${_scfa_names}" "${CMAKE_BINARY_DIR}/${SCFA_PGO_NAMES_USED}" COPYONLY)
set(_scfa_stored "")
if(SCFA_PGO_PROFILE OR SCFA_PROFILE)
  set(_scfa_stored "${SCFA_PGO_PROFILE}")
  if(NOT _scfa_stored)
    string(REGEX REPLACE "\\..*$" "" _scfa_compiler "${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}")
    string(TOLOWER "${_scfa_compiler}" _scfa_compiler)
    scfa_processor_profile(_scfa_stored "${SCFA_PROCESSOR_USED}" ${SCFA_SETTINGS_SYSTEM} "${_scfa_compiler}")
  endif()
  if(NOT _scfa_stored)
    message(STATUS "No profile is stored for ${SCFA_SETTINGS_SYSTEM} ${SCFA_SETTINGS_ARCHITECTURE}: the game is built without")
  elseif(NOT EXISTS "${_scfa_stored}")
    message(FATAL_ERROR "SCFA_PGO_PROFILE: there is no ${_scfa_stored}")
  else()
    # The compiler reads the profile, but nothing tells the build that: a new profile under the same name left every
    # object as it was. Its hash in a definition makes a changed profile rebuild everything; CMake configures again when
    # the file changes.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_scfa_stored}")
    file(MD5 "${_scfa_stored}" _scfa_pgo_profile_md5)
    add_compile_definitions(SCFA_PGO_PROFILE_ID=${_scfa_pgo_profile_md5})
    # LLVM's tools of the same release as the compiler stand beside it, in Xcode and the NDK too.
    cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH _scfa_llvm_bin)
    find_program(SCFA_LLVM_PROFDATA NAMES llvm-profdata HINTS "${_scfa_llvm_bin}" NO_DEFAULT_PATH REQUIRED)
    if(SCFA_CHECKOUT_AS_COMPILED) # Windows with the compiler cache
      scfa_pgo_profile_as_compiled(SCFA_PGO_PROFILE_USED "${_scfa_stored}" "${SCFA_LLVM_PROFDATA}")
    else()
      scfa_pgo_profile(SCFA_PGO_PROFILE_USED "${_scfa_stored}" "${SCFA_LLVM_PROFDATA}")
    endif()
  endif()
endif()

set(SCFA_PGO_PROFILE_STORED "${_scfa_stored}" CACHE INTERNAL "The profile that this folder is built with, or nothing")

# ---- The options ----

set(SCFA_SWITCHES_ON "")
foreach(_switch IN LISTS _scfa_switches)
  get_property(_variable GLOBAL PROPERTY "SCFA_SWITCH_${_switch}_VARIABLE")
  if(_variable)
    if(${_variable})
      list(APPEND SCFA_SWITCHES_ON ${_switch})
    endif()
  endif()
endforeach()
if(SCFA_ANDROID_STATIC_EXECUTABLES)
  list(APPEND SCFA_SWITCHES_ON STATIC_LIBC)
endif()
set(_scfa_file "")
if(SCFA_PGO_PROFILE_USED)
  set(_scfa_file "${_scfa_stored}")
endif()
scfa_switches_that_follow(SCFA_SWITCHES_ON "${CMAKE_BUILD_TYPE}" ${SCFA_SETTINGS_SYSTEM} "${_scfa_file}")
scfa_place(SCFA_SETTINGS_PLACE ${SCFA_SETTINGS_SYSTEM} ${SCFA_SETTINGS_ARCHITECTURE} ${SCFA_PROCESSOR_USED}
  ${SCFA_SETTINGS_COMPILER} ${SCFA_MODE_USED})

# Sets <out> to the options of <kind> FOR the words behind it, as target_compile_options and target_link_options take them,
# and set_property(SOURCE) for the groups of files. FOR_ANOTHER_BUILD leaves the options as the compiler takes them.
function(scfa_options_for out kind)
  cmake_parse_arguments(PARSE_ARGV 2 s "FOR_ANOTHER_BUILD" "" "")
  scfa_settings_with(rows ${kind} "${SCFA_SWITCHES_ON}" ${s_UNPARSED_ARGUMENTS})
  set(options "")
  foreach(row IN LISTS rows)
    scfa_setting_options(its ${row} "${SCFA_SETTINGS_PLACE}")
    get_property(languages GLOBAL PROPERTY "SCFA_SETTING_${row}_LANGUAGES")
    list(JOIN languages "," languages)
    foreach(option IN LISTS its)
      scfa_fill_option(option "${option}" "${SCFA_PGO_PROFILE_USED}" "${SCFA_PGO_NAMES_USED}" "${PROJECT_SOURCE_DIR}")
      if(s_FOR_ANOTHER_BUILD)
        list(APPEND options "${option}")
        continue()
      endif()
      if(option MATCHES "^-[a-z]+ ") # two words that belong together
        string(PREPEND option "SHELL:")
      endif()
      if(kind STREQUAL "compile" AND NOT ARGN MATCHES "^(event-tables|effects11)$") # assembler and resource files take none of them
        set(option "$<$<COMPILE_LANGUAGE:${languages}>:${option}>")
      endif()
      list(APPEND options "${option}")
    endforeach()
  endforeach()
  set(${out} "${options}" PARENT_SCOPE)
endfunction()

# Gives targets of ours that stand without the engine the options for each source of ours.
function(scfa_ours)
  scfa_options_for(options compile ours)
  foreach(target IN LISTS ARGN)
    target_compile_options(${target} PRIVATE ${options})
  endforeach()
endfunction()

# CMake's own -O3 or /O2 for Release: they stand in cmake/settings/fast.cmake.
foreach(_language C CXX OBJC OBJCXX)
  set(CMAKE_${_language}_FLAGS_RELEASE "")
endforeach()

_scfa_processor_options(_scfa_options "${SCFA_PROCESSOR_USED}")
foreach(_option IN LISTS _scfa_options)
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:${_option}>")
  if(NOT SCFA_PLATFORM_WINDOWS) # clang tells the linker of ThinLTO too; lld-link reads it in the objects
    add_link_options("${_option}")
  endif()
endforeach()
scfa_options_for(_scfa_options compile everything)
add_compile_options(${_scfa_options})
scfa_options_for(_scfa_options link everything)
add_link_options(${_scfa_options})

# Sets <out> to <name>, a file of the compiler's own libraries for Windows. clang-cl knows where they are, but CMake starts
# lld-link itself, which takes them by name.
function(scfa_compiler_library out name)
  scfa_glob_pattern(llvm "${SCFA_LLVM_ROOT}")
  string(REGEX MATCH "^[0-9]+" major "${CMAKE_CXX_COMPILER_VERSION}") # an older one can lie beside it
  file(GLOB found "${llvm}/lib/clang/${major}*/lib/windows/${name}")
  list(LENGTH found count)
  if(NOT count EQUAL 1)
    message(FATAL_ERROR "${count} files ${name} under ${SCFA_LLVM_ROOT}/lib/clang/${major}, and the linker needs the one of this compiler.")
  endif()
  set(${out} "${found}" PARENT_SCOPE)
endfunction()

if(SCFA_ASAN AND SCFA_PLATFORM_WINDOWS)
  include("${CMAKE_CURRENT_LIST_DIR}/ScfaAddressSanitizer.cmake")
endif()
if(SCFA_PGO_GENERATE OR SCFA_COVERAGE)
  add_compile_definitions(SCFA_COVERAGE_PROFILE=1) # headless writes the counts at its end
  if(SCFA_PLATFORM_WINDOWS) # lld-link takes no -fprofile-generate; the runtime goes in by name
    string(REGEX REPLACE "-.*$" "" _scfa_processor "${CMAKE_CXX_COMPILER_TARGET}") # as the compiler calls it
    scfa_compiler_library(_scfa_profile_rt "clang_rt.profile-${_scfa_processor}.lib")
    link_libraries("${_scfa_profile_rt}")
  endif()
endif()
if(SCFA_THINLTO)
  if(SCFA_SETTINGS_SYSTEM STREQUAL "LINUX") # its system's ar does not read such objects. The other toolchains bring one that does
    cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH _scfa_llvm_bin)
    find_program(SCFA_LLVM_AR NAMES llvm-ar HINTS "${_scfa_llvm_bin}" NO_DEFAULT_PATH REQUIRED)
    find_program(SCFA_LLVM_RANLIB NAMES llvm-ranlib HINTS "${_scfa_llvm_bin}" NO_DEFAULT_PATH REQUIRED)
    set(CMAKE_AR "${SCFA_LLVM_AR}")
    set(CMAKE_RANLIB "${SCFA_LLVM_RANLIB}")
  endif()
  include("${CMAKE_CURRENT_LIST_DIR}/ScfaLinkCache.cmake")
  if(SCFA_LINKER_CACHE)
    scfa_use_linker_cache()
  endif()
endif()

# Whether this compiler and linker take all of them, and whether they do what they are there for.
include("${CMAKE_CURRENT_LIST_DIR}/ScfaTrySettings.cmake")
