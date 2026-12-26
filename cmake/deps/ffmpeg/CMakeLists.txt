# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/1114
#
# FFmpeg for Windows, as static libraries, from its unchanged sources. FFmpeg's own build needs make
# and a shell, so clang-cl compiles here what its configure script and makefiles have said once (Generate.cmake). The other
# systems run these themselves (cmake/ScfaPosixClient.cmake). The program takes FFmpeg::FFmpeg; SCFA_FFMPEG_TARGETS names
# the libraries, for options of the build.

include("${CMAKE_CURRENT_LIST_DIR}/Options.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/generated/both/sources.cmake")
set(tree "${SCFA_FFMPEG_DIR}")
if(NOT EXISTS "${tree}/FF_VERSION")
  message(FATAL_ERROR "FFmpeg is not in ${tree}. It comes with: cmake -DSCFA_DEPENDENCIES_ONLY=ffmpeg -P cmake/ScfaDependencies.cmake")
endif()
scfa_ffmpeg_inputs(inputs "${tree}")
scfa_tool_of(generated LIBRARY ffmpeg SHA256 generated)
if(NOT inputs STREQUAL generated)
  message(FATAL_ERROR "This FFmpeg, or what the game takes of it, has other parts than cmake/deps/ffmpeg/generated was made \
for. Make it anew on Windows, and commit it: cmake -P cmake/deps/ffmpeg/Generate.cmake")
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(arch x64)
else()
  set(arch x86)
endif()

# In every configuration FFmpeg's own -O2, which generated/ has: it leaves out calls of parts that are switched off only when
# it is optimized, and does not link otherwise. No NDEBUG either, as in FFmpeg's build.
foreach(config IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set(CMAKE_C_FLAGS_${config} "")
endforeach()

# What the engine may include of the generated files, without config.h.
set(public "${CMAKE_CURRENT_BINARY_DIR}/include")
configure_file("${CMAKE_CURRENT_LIST_DIR}/generated/both/libavutil/avconfig.h" "${public}/libavutil/avconfig.h" COPYONLY)
# FFmpeg's makefile writes this one from the same file.
file(STRINGS "${tree}/FF_VERSION" version LIMIT_COUNT 1)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/own/libavutil/ffversion.h"
  CONTENT "#define FFMPEG_VERSION \"${version}\"\n" @ONLY)

# Sets <out> to a list of generated/both/sources.cmake.
function(scfa_ffmpeg_list out name)
  if(DEFINED SCFA_FFMPEG_${name}_${arch})
    set(${out} "${SCFA_FFMPEG_${name}_${arch}}" PARENT_SCOPE)
  else()
    set(${out} "${SCFA_FFMPEG_${name}}" PARENT_SCOPE)
  endif()
endfunction()

scfa_ffmpeg_list(definitions DEFINITIONS)
scfa_ffmpeg_list(folders FOLDERS)
scfa_ffmpeg_list(options COMPILE)
# FFmpeg writes the names of its sources into the program: from here on, not with a folder of whoever has built it.
list(APPEND options "/clang:-ffile-prefix-map=${tree}/=dependencies/ffmpeg/")
list(TRANSFORM folders PREPEND "${tree}/")
set(SCFA_FFMPEG_TARGETS "")
foreach(library IN LISTS SCFA_FFMPEG_LIBRARIES)
  scfa_ffmpeg_list(sources ${library}_SOURCES)
  scfa_ffmpeg_list(system ${library}_SYSTEM)
  list(TRANSFORM sources PREPEND "${tree}/")
  add_library(ffmpeg_${library} STATIC ${sources})
  set_target_properties(ffmpeg_${library} PROPERTIES OUTPUT_NAME ${library} FOLDER "dependencies/ffmpeg")
  target_include_directories(ffmpeg_${library}
    PRIVATE "${CMAKE_CURRENT_LIST_DIR}/generated/${arch}" "${CMAKE_CURRENT_LIST_DIR}/generated/both"
      "${CMAKE_CURRENT_BINARY_DIR}/own" "${tree}" ${folders}
    INTERFACE "${tree}" "${public}")
  target_compile_definitions(ffmpeg_${library} PRIVATE ${definitions} HAVE_AV_CONFIG_H BUILDING_${library})
  target_compile_options(ffmpeg_${library} PRIVATE ${options})
  target_link_libraries(ffmpeg_${library} PUBLIC ${SCFA_FFMPEG_TARGETS} ${system})
  list(PREPEND SCFA_FFMPEG_TARGETS ffmpeg_${library})
endforeach()

add_library(ffmpeg INTERFACE)
add_library(FFmpeg::FFmpeg ALIAS ffmpeg)
target_link_libraries(ffmpeg INTERFACE ${SCFA_FFMPEG_TARGETS})
set(SCFA_FFMPEG_TARGETS "${SCFA_FFMPEG_TARGETS}" PARENT_SCOPE)
set(SCFA_FFMPEG_DIR "${SCFA_FFMPEG_DIR}" PARENT_SCOPE)
