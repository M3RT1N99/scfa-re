# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/1114
#
# Makes generated/ anew, what FFmpeg's configure script and makefiles say for clang-cl on Windows:
#
#   cmake -P cmake/deps/ffmpeg/Generate.cmake
#
# On Windows, with what the game is built with; the shell is Git's. A second run gives the same files. The build says when
# it is due: after a change in Options.cmake, or a release of FFmpeg with other parts. It takes a few minutes.
#   generated/both/         the files that are the same for x64 and x86, and sources.cmake for CMakeLists.txt here
#   generated/x64/, x86/    the other ones

include("${CMAKE_CURRENT_LIST_DIR}/../../ScfaPolicy.cmake" NO_POLICY_SCOPE)
if(NOT CMAKE_HOST_WIN32)
  message(FATAL_ERROR "FFmpeg's configure script asks clang-cl and the Windows SDK, so this runs on Windows. The other \
systems need no generated files: their build runs that script itself.")
endif()
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
include("${CMAKE_CURRENT_LIST_DIR}/Options.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/Makefiles.cmake")

# ---- FFmpeg, the compiler and the SDK: those of the build ----
set(SCFA_DEPENDENCIES_ONLY ffmpeg)
include("${root}/cmake/ScfaDependencies.cmake")
set(tree "${SCFA_FFMPEG_DIR}")
set(SCFA_TARGET_ARCH x64)
include("${root}/cmake/toolchains/clang-cl-common.cmake")
get_filename_component(git "${SCFA_GIT}" DIRECTORY)
find_program(shell sh PATHS "${git}/../usr/bin" "${git}/../bin" "${git}/../../usr/bin" NO_DEFAULT_PATH)
if(NOT shell)
  message(FATAL_ERROR "No sh.exe beside ${SCFA_GIT}: install Git for Windows")
endif()
get_filename_component(tools "${shell}" DIRECTORY)
cmake_path(CONVERT "${SCFA_LLVM_ROOT}/bin;${tools}" TO_NATIVE_PATH_LIST path)
set(ENV{PATH} "${path};$ENV{PATH}")
set(ENV{LC_ALL} C)

# ---- configure, for both at the same time ----
string(RANDOM LENGTH 8 name)
set(work "${root}/build/ffmpeg-${name}")
set(target_x64 --arch=x86_64 --extra-cflags=--target=x86_64-pc-windows-msvc)
set(target_x86 --arch=x86 --extra-cflags=--target=i686-pc-windows-msvc)
# A script for each, in its folder: the variables INCLUDE and LIB differ.
foreach(arch IN ITEMS x64 x86)
  set(include "${SCFA_MSVC_TOOLS_DIR}/include")
  set(lib "${SCFA_MSVC_TOOLS_DIR}/lib/${arch}")
  foreach(part IN ITEMS ucrt um shared)
    string(APPEND include ";${SCFA_WINSDK_DIR}/Include/${SCFA_WINSDK_VERSION}/${part}")
  endforeach()
  foreach(part IN ITEMS ucrt um)
    string(APPEND lib ";${SCFA_WINSDK_DIR}/Lib/${SCFA_WINSDK_VERSION}/${part}/${arch}")
  endforeach()
  # --disable-debug: how the libraries are debugged is the build's to say. On x86 configure would else add -Oy- after it
  # has found the register EBP free for inline assembly, which clang-cl then cannot compile.
  list(JOIN target_${arch} "' '" target)
  list(JOIN SCFA_FFMPEG_OPTIONS "' '" options)
  file(CONFIGURE OUTPUT "${work}/${arch}/run.sh" @ONLY NEWLINE_STYLE LF CONTENT [=[
cd '@work@/@arch@' || exit
export INCLUDE='@include@' LIB='@lib@'
exec sh '@tree@/configure' --toolchain=msvc --cc=clang-cl --cxx=clang-cl --ld=lld-link --ar=llvm-lib --nm=llvm-nm \
  --target-os=win32 '@target@' --disable-debug '@options@' > configure.log 2>&1
]=])
endforeach()
message(STATUS "FFmpeg: its configure script runs for x64 and x86, in ${work}")
# The commands of one execute_process run at the same time; none reads what the other one writes.
execute_process(COMMAND "${shell}" "${work}/x64/run.sh" COMMAND "${shell}" "${work}/x86/run.sh" RESULTS_VARIABLE results)
if(NOT results STREQUAL "0;0")
  foreach(arch IN ITEMS x64 x86)
    file(READ "${work}/${arch}/configure.log" log)
    message("---- ${arch} ----\n${log}")
  endforeach()
  message(FATAL_ERROR "FFmpeg's configure script failed (${results}). More is in ffbuild/config.log of ${work}/x64 and x86")
endif()

# ---- The files ----
set(all "${CMAKE_CURRENT_LIST_DIR}/generated")
file(REMOVE_RECURSE "${all}")

function(write_file name text)
  if(name MATCHES "\\.[ch]$") # .github/scripts/license_header.py: a generated file gets the line from its generator
    string(PREPEND text "// Written by FFmpeg's configure script for cmake/deps/ffmpeg/Generate.cmake\n"
      "// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later\n")
  endif()
  file(CONFIGURE OUTPUT "${all}/${name}" CONTENT "${text}" @ONLY NEWLINE_STYLE LF)
endfunction()

set(names "")
foreach(arch IN ITEMS x64 x86)
  list(APPEND names config.h config_components.h libavutil/avconfig.h)
  foreach(library IN LISTS SCFA_FFMPEG_LIBRARIES) # not the lists of libraries that the game does not take
    scfa_glob_pattern(pattern "${work}/${arch}/lib${library}")
    file(GLOB some RELATIVE "${work}/${arch}" "${pattern}/*_list.c")
    list(APPEND names ${some})
  endforeach()
endforeach()
list(REMOVE_DUPLICATES names)
foreach(name IN LISTS names)
  foreach(arch IN ITEMS x64 x86)
    file(READ "${work}/${arch}/${name}" text_${arch})
    # The release of the compiler stands there, for FFmpeg's own programs to print: nobody has to make the file anew for it.
    string(REGEX REPLACE "(#define CC_IDENT )[^\n]*" "\\1\"clang-cl\"" text_${arch} "${text_${arch}}")
    string(REGEX REPLACE "[ \t]+\n" "\n" text_${arch} "${text_${arch}}") # git would complain of them
  endforeach()
  if(text_x64 STREQUAL text_x86)
    write_file("both/${name}" "${text_x64}")
  else()
    write_file("x64/${name}" "${text_x64}")
    write_file("x86/${name}" "${text_x86}")
  endif()
endforeach()

# ---- sources.cmake ----
set(text "# Made by cmake/deps/ffmpeg/Generate.cmake, not by hand\n")

# Adds a list that CMakeLists.txt reads: once when it is the same for both, else with the architecture in its name.
function(add_list name x64 x86)
  set(ends "_x64" "_x86")
  if(x64 STREQUAL x86)
    set(ends "")
    set(x64_ "${x64}")
  endif()
  set(_x64 "${x64}")
  set(_x86 "${x86}")
  if(ends STREQUAL "")
    list(JOIN x64 "\n  " lines)
    string(APPEND text "\nset(SCFA_FFMPEG_${name}\n  ${lines})\n")
  else()
    foreach(end IN LISTS ends)
      list(JOIN ${end} "\n  " lines)
      string(APPEND text "\nset(SCFA_FFMPEG_${name}${end}\n  ${lines})\n")
    endforeach()
  endif()
  set(text "${text}" PARENT_SCOPE)
endfunction()

foreach(library IN LISTS SCFA_FFMPEG_LIBRARIES)
  foreach(arch IN ITEMS x64 x86)
    scfa_ffmpeg_sources(${arch} "${tree}" "${work}/${arch}" ${library} EXTRALIBS-${library} CPPFLAGS CFLAGS)
    set(libs_${arch} "${${arch}_EXTRALIBS-${library}}")
    list(TRANSFORM libs_${arch} REPLACE "^-l|\\.lib$" "")
  endforeach()
  add_list(${library}_SOURCES "${x64_SOURCES}" "${x86_SOURCES}")
  add_list(${library}_SYSTEM "${libs_x64}" "${libs_x86}")
endforeach()

# FFmpeg's compile command, without what CMakeLists.txt and the build say themselves.
foreach(arch IN ITEMS x64 x86)
  set(definitions_${arch} "${${arch}_CPPFLAGS}")
  list(FILTER definitions_${arch} INCLUDE REGEX "^-D")
  list(TRANSFORM definitions_${arch} REPLACE "^-D" "")
  set(folders_${arch} "${${arch}_CPPFLAGS}")
  list(FILTER folders_${arch} INCLUDE REGEX "^-I")
  string(REPLACE "-I${tree}/" "" folders_${arch} "${folders_${arch}}")
  set(options_${arch} "${${arch}_CFLAGS}")
  list(FILTER options_${arch} EXCLUDE REGEX "^(-nologo|-Z7|-Zi|--target=.*)$")
  set(other "${${arch}_CPPFLAGS}")
  list(FILTER other EXCLUDE REGEX "^-[DI]")
  if(other OR folders_${arch} MATCHES "-I")
    message(FATAL_ERROR "FFmpeg's CPPFLAGS have what CMakeLists.txt does not know: ${other} ${folders_${arch}}")
  endif()
endforeach()
add_list(DEFINITIONS "${definitions_x64}" "${definitions_x86}")
add_list(FOLDERS "${folders_x64}" "${folders_x86}")
add_list(COMPILE "${options_x64}" "${options_x86}")
write_file(both/sources.cmake "${text}")

# What the files were made from, for the build to compare: cmake/settings/tools.cmake keeps each digest.
scfa_ffmpeg_inputs(inputs "${tree}")
scfa_tool_of(before LIBRARY ffmpeg SHA256 generated)
file(READ "${root}/cmake/settings/tools.cmake" rows)
string(REPLACE "SHA256 generated ${before}" "SHA256 generated ${inputs}" rows "${rows}")
file(WRITE "${root}/cmake/settings/tools.cmake" "${rows}")
file(REMOVE_RECURSE "${work}")
message(STATUS "FFmpeg: ${all} is new")
