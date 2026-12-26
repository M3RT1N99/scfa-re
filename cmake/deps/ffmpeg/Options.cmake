# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/1114
#
# What of FFmpeg the game takes, for its configure script on each system: cmake/ScfaPosixClient.cmake runs it in the
# build, and Generate.cmake here once for Windows. The movies of the game need these parts and no others:
# https://github.com/Draiget/scfa-re/blob/master/docs/graphics/SCFA_SFD_COMPATIBILITY.md#ffmpeg-dependency-and-build

include("${CMAKE_CURRENT_LIST_DIR}/../../ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/../../ScfaGlob.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../../ScfaSources.cmake")
scfa_source_folder(SCFA_FFMPEG_DIR ffmpeg) # its sources

set(SCFA_FFMPEG_OPTIONS
  --disable-autodetect # no library of the computer that builds is picked up
  --disable-x86asm --disable-everything --disable-programs --disable-doc --disable-network
  --enable-static --disable-shared
  --disable-avdevice --disable-avfilter
  --enable-avcodec --enable-avformat --enable-avutil --enable-swscale --enable-swresample
  --enable-decoder=mpeg1video,mpeg2video,adpcm_adx,mp1,mp2,mp3
  --enable-parser=mpegvideo,mpegaudio,adx
  # The game opens MPEG-PS. FFmpeg finds out with the others what the streams in it are.
  --enable-demuxer=mpegps,mpegvideo,adx,mp3
  --enable-protocol=file)

# The libraries, each after those that it needs.
set(SCFA_FFMPEG_LIBRARIES avutil swresample swscale avcodec avformat)

# Sets <out> to a digest of all that decides the files in generated/: the options above, and of FFmpeg in <tree> its
# configure script, its makefiles and the lists of parts that configure reads. A release that changes none of them needs
# no new files, as most that only repair something.
function(scfa_ffmpeg_inputs out tree)
  set(files configure libavcodec/allcodecs.c libavcodec/bitstream_filters.c libavcodec/hwaccels.h libavcodec/parsers.c
    libavformat/allformats.c libavformat/protocols.c)
  scfa_glob_pattern(pattern "${tree}")
  file(GLOB makefiles RELATIVE "${tree}" "${pattern}/ffbuild/*.mak" "${pattern}/lib*/Makefile"
    "${pattern}/lib*/*/Makefile" "${pattern}/lib*/*/*/Makefile")
  list(APPEND files ${makefiles})
  list(SORT files)
  set(all "${SCFA_FFMPEG_OPTIONS}\n")
  foreach(file IN LISTS files)
    file(SHA256 "${tree}/${file}" digest)
    string(APPEND all "${digest}  ${file}\n")
  endforeach()
  string(SHA256 all "${all}")
  set(${out} "${all}" PARENT_SCOPE)
endfunction()
