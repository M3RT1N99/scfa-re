# ScfaDependencies.cmake - puts dependencies/ into the state the build needs.
#
# Runs at configure time (the top-level CMakeLists.txt includes it) and on its own:
#   cmake -P cmake/ScfaDependencies.cmake
#
#   * Git submodules (zlib-1.2.3, FX11, vulkan, ffmpeg): initialised when
#     missing and moved when their pin changes, always with core.autocrlf=false.
#     Git for Windows turns autocrlf on system-wide, and converted line endings
#     break the CR-exact patches.
#   * Downloads (SDL3, Dear ImGui, DXC, DirectXTex, libjuice, libdatachannel and its deps): pinned by SHA256, cached in
#     dependencies/.downloads and extracted into dependencies/<name>.
#   * Patches (dependencies/patches): applied in order onto a fresh baseline. A
#     stamp file in each tree records the patches (and their hashes) it carries,
#     so a re-run does nothing and a changed patch re-creates the tree from its
#     baseline. A tree without a stamp (one made before this script) is adopted
#     as it is when its last patch is already applied (line endings aside),
#     patched when it is the baseline, and re-created from the baseline otherwise.
#
#   * The DirectX SDK (June 2010): an installed one, else its headers and libraries
#     extracted from Microsoft's installer (see scfa_dependency_dxsdk).
#
# SCFA_DEPENDENCIES_ONLY, a list of names (dxsdk for the DirectX SDK), limits a run to those;
# the Linux build (cmake/ScfaPosix.cmake) names its own list. For example:
#   cmake -DSCFA_DEPENDENCIES_ONLY="zlib-1.2.3;monocypher" -P cmake/ScfaDependencies.cmake
#
# FFmpeg (dependencies/ffmpeg, Draiget/ffmpeg-mirror) is the unmodified 7.1.3 source
# with a faf/ CMake build; src/CMakeLists.txt compiles it into static libraries
# (see docs/SCFA_SFD_COMPATIBILITY.md).

if(CMAKE_SCRIPT_MODE_FILE)
  cmake_minimum_required(VERSION 3.25)  # standalone (cmake -P): no project policies yet
endif()
include("${CMAKE_CURRENT_LIST_DIR}/ScfaLegacyNames.cmake")

get_filename_component(_scfa_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT SCFA_DEPENDENCIES_DIR)
  set(SCFA_DEPENDENCIES_DIR "${_scfa_root}/dependencies")
endif()
set(_scfa_patches "${SCFA_DEPENDENCIES_DIR}/patches")
set(_scfa_downloads "${SCFA_DEPENDENCIES_DIR}/.downloads")
find_program(SCFA_GIT git REQUIRED)

function(_scfa_git dir out_rc)
  get_filename_component(_parent "${dir}" DIRECTORY)
  # GIT_CEILING_DIRECTORIES keeps git from treating a downloaded tree as part
  # of this repository, so patch paths resolve against the tree itself.
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${_parent}"
            "${SCFA_GIT}" -c core.autocrlf=false ${ARGN}
    WORKING_DIRECTORY "${dir}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
  set(${out_rc} "${_rc}" PARENT_SCOPE)
  set(_scfa_git_output "${_out}${_err}" PARENT_SCOPE)
endfunction()

function(_scfa_apply_patch dir patch out_rc)
  _scfa_git("${dir}" _rc apply ${ARGN} --unsafe-paths --whitespace=nowarn "${_scfa_patches}/${patch}")
  set(${out_rc} "${_rc}" PARENT_SCOPE)
  set(_scfa_git_output "${_scfa_git_output}" PARENT_SCOPE)
endfunction()

# The stamp's hashes alone, one per line: a stamp written under the patches' old names (*_faf_* before
# 2026-12-08) still describes the same tree.
function(_scfa_patch_stamp_hashes out text)
  string(REGEX REPLACE "[^\n ]+ ([0-9a-fA-F]+)\n" "\\1\n" _hashes "${text}")
  set(${out} "${_hashes}" PARENT_SCOPE)
endfunction()

# The stamp: one "<patch> <sha256>" line per patch, in order.
function(_scfa_patch_stamp_text out)
  set(_text "")
  foreach(_patch IN LISTS ARGN)
    file(SHA256 "${_scfa_patches}/${_patch}" _hash)
    string(APPEND _text "${_patch} ${_hash}\n")
  endforeach()
  set(${out} "${_text}" PARENT_SCOPE)
endfunction()

# Re-creates a tree from its baseline: a fresh extraction for a download, a
# hard reset and clean for a submodule. What a submodule holds besides its
# patch stamp (edits and new files, its patches' changes among them) goes into
# its own stash first, so a reset never deletes anyone's work (issue #644);
# configure stops if it can't be kept.
function(_scfa_rebaseline name kind)
  set(_dir "${SCFA_DEPENDENCIES_DIR}/${name}")
  if(kind STREQUAL "submodule")
    _scfa_git("${_dir}" _rc status --porcelain --untracked-files=all)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "Dependencies: could not read the state of dependencies/${name}, so it is left as it is:\n"
                          "${_scfa_git_output}")
    endif()
    string(REGEX REPLACE "\\?\\? \\.(scfa|faf)-patches\n?" "" _changes "${_scfa_git_output}")
    string(STRIP "${_changes}" _changes)
    if(NOT _changes STREQUAL "")
      _scfa_git("${_dir}" _rc stash push --include-untracked -q
                -m "scfa-re configure: dependencies/${name} as it was before configure reset it")
      if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "Dependencies: dependencies/${name} has changes a reset would delete, and they could not "
                            "be kept in its stash:\n${_scfa_git_output}\nCommit or stash them, then configure again.")
      endif()
      message(WARNING "Dependencies: dependencies/${name} held changes of its own or of its patches; they are in its "
                      "stash before the reset (git -C dependencies/${name} stash show -p --include-untracked)")
    endif()
    _scfa_git("${_dir}" _rc reset --hard -q)
    _scfa_git("${_dir}" _rc2 clean -fdxq)
    if(_rc OR _rc2)
      message(FATAL_ERROR "Dependencies: could not reset dependencies/${name}: ${_scfa_git_output}")
    endif()
  else()
    file(REMOVE_RECURSE "${_dir}")
    _scfa_download_tree(${name})
  endif()
endfunction()

# Applies the patches of one tree, see the header.
function(scfa_dependency_patches name kind)
  if(SCFA_DEPENDENCIES_ONLY AND NOT name IN_LIST SCFA_DEPENDENCIES_ONLY)
    return()
  endif()
  set(_dir "${SCFA_DEPENDENCIES_DIR}/${name}")
  set(_stamp "${_dir}/.scfa-patches")
  # The stamp's name before 2026-12-08. It is read, not removed: an older checkout sharing this folder keeps using it.
  set(_old_stamp "${_dir}/.faf-patches")
  if(NOT CMAKE_SCRIPT_MODE_FILE)
    # A changed patch re-runs configure on the next build, which re-applies it.
    foreach(_patch IN LISTS ARGN)
      set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_scfa_patches}/${_patch}")
    endforeach()
  endif()
  _scfa_patch_stamp_text(_want ${ARGN})
  if(NOT EXISTS "${_stamp}" AND EXISTS "${_old_stamp}")
    file(READ "${_old_stamp}" _old)
    _scfa_patch_stamp_hashes(_old_hashes "${_old}")
    _scfa_patch_stamp_hashes(_want_hashes "${_want}")
    if(_old_hashes STREQUAL _want_hashes)
      file(WRITE "${_stamp}" "${_want}")
      return()
    endif()
    file(COPY_FILE "${_old_stamp}" "${_stamp}")
  endif()
  if(EXISTS "${_stamp}")
    file(READ "${_stamp}" _have)
    if(_have STREQUAL _want)
      return()
    endif()
    message(STATUS "Dependencies: patches for dependencies/${name} changed, re-creating it from its baseline")
    _scfa_rebaseline(${name} ${kind})
  else()
    # Already patched, whatever its line endings (an older copy may have been
    # converted to CRLF): the patches are not applied a second time.
    list(GET ARGN -1 _last)
    _scfa_apply_patch("${_dir}" "${_last}" _rc --reverse --check --ignore-whitespace)
    if(_rc EQUAL 0)
      message(STATUS "Dependencies: dependencies/${name} already carries its patches")
      file(WRITE "${_stamp}" "${_want}")
      return()
    endif()
    # Neither patched nor the baseline (an older copy, other line endings, local
    # edits): start over from the baseline.
    list(GET ARGN 0 _first)
    _scfa_apply_patch("${_dir}" "${_first}" _rc --check)
    if(NOT _rc EQUAL 0)
      message(STATUS "Dependencies: dependencies/${name} is not its baseline, re-creating it")
      _scfa_rebaseline(${name} ${kind})
    endif()
  endif()
  foreach(_patch IN LISTS ARGN)
    _scfa_apply_patch("${_dir}" "${_patch}" _rc)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "Dependencies: ${_patch} does not apply to dependencies/${name}:\n${_scfa_git_output}\n"
                          "Delete dependencies/${name} (or reset the submodule) and configure again.")
    endif()
    message(STATUS "Dependencies: applied ${_patch}")
  endforeach()
  file(WRITE "${_stamp}" "${_want}")
endfunction()

# --- Submodules -----------------------------------------------------------------------
function(scfa_dependency_submodule name)
  if(SCFA_DEPENDENCIES_ONLY AND NOT name IN_LIST SCFA_DEPENDENCIES_ONLY)
    return()
  endif()
  set(_dir "${SCFA_DEPENDENCIES_DIR}/${name}")
  if(EXISTS "${_dir}/.git")
    # Follow a pin change (a pull that moved the gitlink): back to the baseline,
    # check out the new commit, and let scfa_dependency_patches re-apply.
    _scfa_git("${_scfa_root}" _rc ls-files -s -- "dependencies/${name}")
    string(REGEX MATCH "^160000 ([0-9a-f]+)" _m "${_scfa_git_output}")
    set(_want "${CMAKE_MATCH_1}")
    _scfa_git("${_dir}" _rc rev-parse HEAD)
    string(STRIP "${_scfa_git_output}" _have)
    if(NOT _want OR _have STREQUAL _want)
      return()
    endif()
    message(STATUS "Dependencies: moving dependencies/${name} to ${_want}")
    _scfa_rebaseline(${name} submodule)
  else()
    message(STATUS "Dependencies: fetching submodule dependencies/${name}")
  endif()
  execute_process(
    COMMAND "${SCFA_GIT}" -c core.autocrlf=false submodule update --init -- "dependencies/${name}"
    WORKING_DIRECTORY "${_scfa_root}" RESULT_VARIABLE _rc ERROR_VARIABLE _err)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "Dependencies: git submodule update failed for dependencies/${name}:\n${_err}")
  endif()
  # Keep the setting for later checkouts, and rewrite anything a global
  # autocrlf converted during the clone.
  _scfa_git("${_dir}" _rc config core.autocrlf false)
  _scfa_git("${_dir}" _rc rm -r -q --cached .)
  _scfa_git("${_dir}" _rc reset --hard -q)
endfunction()

# --- Downloads ------------------------------------------------------------------------
# libjuice (MPL-2.0): the ICE agent behind src/netlink (issue #228). The tag's
# source archive; cmake/deps/libjuice builds it.
set(_scfa_download_libjuice
    "https://github.com/paullouisageneau/libjuice/archive/refs/tags/v1.7.6.tar.gz"
    "eeff67ebd5c163e219d93dc1957ec0c60bf9d9e3df5fcf4e7560fdd71d4db062"
    "libjuice-1.7.6"
    "libjuice-1.7.6.tar.gz")
# libdatachannel (MPL-2.0) and what it needs for WebRTC data channels (issue
# #238): usrsctp (BSD-3-Clause) and plog (MIT) at the commits libdatachannel
# 0.24.6 pins as submodules, Mbed TLS 3.6 LTS (Apache-2.0) for DTLS. Its
# libjuice submodule is the v1.7.4 tag; it uses scfa_juice (1.7.6 above) instead,
# whose public headers are the same as 1.7.4's.
# cmake/deps/libdatachannel builds them.
set(_scfa_download_libdatachannel
    "https://github.com/paullouisageneau/libdatachannel/archive/refs/tags/v0.24.6.tar.gz"
    "22a66aebebd8dae561d8e5181da96f2fcc203e067c5b2186c07b39af913464c0"
    "libdatachannel-0.24.6"
    "libdatachannel-0.24.6.tar.gz")
set(_scfa_download_usrsctp
    "https://github.com/sctplab/usrsctp/archive/fec583d54493f879d2ae44a743423bf8a04371ab.tar.gz"
    "e5c114afe73c9a0ec419fab5f5b3f63f3ce57b09b90d06ea85e63dca8aed3e7c"
    "usrsctp-fec583d54493f879d2ae44a743423bf8a04371ab"
    "usrsctp-fec583d5.tar.gz")
set(_scfa_download_plog
    "https://github.com/SergiusTheBest/plog/archive/94899e0b926ac1b0f4750bfbd495167b4a6ae9ef.tar.gz"
    "92a08bce559b5f28aa88d3fd9071567414b9f43a83fe2a05a6dd14f1da536072"
    "plog-94899e0b926ac1b0f4750bfbd495167b4a6ae9ef"
    "plog-94899e0b.tar.gz")
set(_scfa_download_mbedtls
    "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.7/mbedtls-3.6.7.tar.bz2"
    "a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6"
    "mbedtls-3.6.7")
set(_scfa_download_dxc
    "https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.9.2609/dxc_2026_09_29.zip"
    "ad31b1fc8443175d204f77a611fdb3ef2ec42759bdc2f1167368de24a4a7e7f1"
    "")
# Monocypher 4.0.2 (BSD-2-Clause or CC0): the net channel's AEAD (src/remote/net,
# issue #145). The tag's source archive; cmake/deps/monocypher builds it.
set(_scfa_download_monocypher
    "https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.2.tar.gz"
    "bc1ca30b1b2654e4e7daf2492c0d204200e55137f23fda6b7142fd7d523bd6b4"
    "Monocypher-4.0.2")
# Zstandard 1.5.7 (BSD-3-Clause): packs a returning player's save (issue #275). The release
# archive; cmake/deps/zstd builds it.
set(_scfa_download_zstd
    "https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz"
    "eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3"
    "zstd-1.5.7")
# libarchive 3.8.11 (BSD-2-Clause): reads the zip, rar, 7z or tar a player imports Forged Alliance's files from on
# Android (src/update/FaArchiveAndroid.cpp). The release archive; cmake/deps/libarchive builds its readers.
set(_scfa_download_libarchive
    "https://github.com/libarchive/libarchive/releases/download/v3.8.11/libarchive-3.8.11.tar.gz"
    "900fe9fc7237c2b04f090f3c3648de8fe597525771f5035016537ce2d667d12b"
    "libarchive-3.8.11")
# XZ Utils 5.8.5 (liblzma 0BSD): the LZMA decoders libarchive reads 7z archives with, on Android. The release archive;
# cmake/deps/xz builds liblzma's decoders.
set(_scfa_download_xz
    "https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz"
    "7393bd41ebac79c9817547f27b599a55db5574978f5902453f5a9e6665fec789"
    "xz-5.8.5")

# FreeType 2.15.0 (FTL): reads font outlines for MSDF text (moho/render/font, issue #306). The
# release archive, checksum from the release announcement; cmake/deps/freetype builds it as a
# static library with only what that needs.
set(_scfa_download_freetype
    "https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.gz"
    "9186627467a616d9a9e3e574748ac0c45fa77398e6364edef3041a8ba8d92f64"
    "freetype-2.15.0")
# The same archive (same checksum) from savannah's mirror redirector and from SourceForge, tried in
# that order when download.savannah.gnu.org fails (it answered 502 on 2026-11-30 and failed CI).
set(_scfa_download_mirrors_freetype
    "https://download-mirror.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.gz"
    "https://sourceforge.net/projects/freetype/files/freetype2/2.15.0/freetype-2.15.0.tar.gz/download")
# msdfgen 1.13 (MIT): generates MSDF glyphs from those outlines (issue #306). The tag's source
# archive; cmake/deps/msdfgen builds the static library.
set(_scfa_download_msdfgen
    "https://github.com/Chlumsky/msdfgen/archive/refs/tags/v1.13.tar.gz"
    "93cd1ad8918c1a78c5c96e82d4f4c77f0eb86c2e7e8579a0967e54196c4b7167"
    "msdfgen-1.13"
    "msdfgen-1.13.tar.gz")
# GoogleTest 1.15.2 (BSD-3-Clause): the tests' framework (tests/README.md). The tag's source
# archive; cmake/deps/googletest builds gtest and gtest_main without gmock.
set(_scfa_download_googletest
    "https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz"
    "7b42b4d6ed48810c5362c265a17faebe90dc2373c885e5216439d37927f02926"
    "googletest-1.15.2"
    "googletest-1.15.2.tar.gz")

# DirectXTex may2026 (MIT): decodes textures when d3dx11_43.dll is missing
# (scfa/gal/backends/common/ImageCodecDirectXTex.cpp, issue #318). The tag's source archive;
# cmake/deps/directxtex builds its CPU code.
set(_scfa_download_DirectXTex
    "https://github.com/microsoft/DirectXTex/archive/refs/tags/may2026.tar.gz"
    "204ae68a66fb15d87867d836efbac9ae5aa799ca2a1867024d96a8168fa3651f"
    "DirectXTex-may2026"
    "DirectXTex-may2026.tar.gz")

# DirectX-Headers 1.619.5 (MIT): the DXGI format numbers (dxgiformat.h) the Vulkan backend and
# the texture code use, and the D3D12 shader reflection structures DXC fills in, on Linux, which
# has no Windows SDK (the Linux client, issue #255). The tag's source archive; headers only.
# Windows builds use the Windows SDK's copies, so only a run that names it downloads it.
set(_scfa_download_DirectX-Headers
    "https://github.com/microsoft/DirectX-Headers/archive/refs/tags/v1.619.5.tar.gz"
    "24a0b7d8079a2dbbc90753c0d8bc812040d052acce2302e69a97c5d873b313b8"
    "DirectX-Headers-1.619.5"
    "DirectX-Headers-1.619.5.tar.gz")

# SDL 3.4.18 (zlib): the client's window, input, dialogs and developer-window renderer on every
# platform (issues #256, #407), the Linux client's audio output and FAudio's platform layer. The
# release archive; cmake/deps/sdl3 (Windows) and cmake/ScfaPosixClient.cmake build it static.
set(_scfa_download_SDL3
    "https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz"
    "9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3"
    "SDL3-3.4.18")
# FAudio 26.10 (zlib): XACT3 (FACT) and X3DAudio (F3DAudio) for the Linux client's sound (issue
# #258), the same reimplementation Wine's XACT uses. The tag's source archive;
# cmake/ScfaPosixClient.cmake builds it static over SDL3. Linux only.
set(_scfa_download_FAudio
    "https://github.com/FNA-XNA/FAudio/archive/refs/tags/26.10.tar.gz"
    "c508f297ec8d065b456b2d9d74bab89ffc84ac3afbcb428bd54e40f09f8b901e"
    "FAudio-26.10"
    "FAudio-26.10.tar.gz")

# DXC v1.9.2609 for Linux (the same release as the dxc entry above): libdxcompiler.so and libdxil.so
# and the headers, for the Linux client's shader compiler (platform/posix/dxc/DxcGlue.cpp). The
# release archive has no top folder. Linux only.
set(_scfa_download_dxc-linux
    "https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.9.2609/linux_dxc_2026_09_28.x86_x64.tar.gz"
    "96faadc7f5c282d2ffda49804beb4c3ee38127bc252b723234e3c5cdf7aa39a1"
    "")

# DirectXMath jun2026 (MIT): the math library DirectXTex needs off Windows, where the Windows SDK
# doesn't provide it (the Linux client's textures, issue #255). The tag's source archive; headers
# only. Linux only.
set(_scfa_download_DirectXMath
    "https://github.com/microsoft/DirectXMath/archive/refs/tags/jun2026.tar.gz"
    "cb46002679b16a25fd11d0a2a13f6a7c7bf9c51bf04258fb5485e5b839da8474"
    "DirectXMath-jun2026"
    "DirectXMath-jun2026.tar.gz")
# stb at 003501f6 (public domain or MIT): stb_image and stb_image_write read and write the PNG, BMP
# and JPG files WIC handles on Windows, for the Linux client (scfa/gal/backends/common/
# ImageCodecDirectXTex.cpp). stb has no releases; a commit's archive. Linux only.
set(_scfa_download_stb
    "https://github.com/nothings/stb/archive/003501f6d7a8668ce8b6d875e34dd97ad0d5d5b5.tar.gz"
    "a6c31950b3bdf05eb92258768ba2a11bd44449490574b1aac67028452288c40d"
    "stb-003501f6d7a8668ce8b6d875e34dd97ad0d5d5b5"
    "stb-003501f6.tar.gz")

# Dear ImGui 1.92.4, docking branch (MIT): the map editor's panels (src/editor, .plans/map-editor).
# The tag's source archive; cmake/deps/imgui builds the core and the Win32 platform backend.
set(_scfa_download_imgui
    "https://github.com/ocornut/imgui/archive/refs/tags/v1.92.4-docking.tar.gz"
    "c5e2053afc707c70385431ed85c500b108b521784a3f6a7a31ea17583aab89a2"
    "imgui-1.92.4-docking"
    "imgui-v1.92.4-docking.tar.gz")

# MoltenVK 1.4.2 (Apache-2.0): Vulkan over Metal for the macOS client (issue #263), the release's
# prebuilt macOS dylib (MoltenVK/MoltenVK/dynamic/dylib/macOS/libMoltenVK.dylib), copied next to
# scfa_client and loaded directly, with no Vulkan loader (scfa/gal/backends/vulkan/VulkanLoader.cpp).
# macOS only.
set(_scfa_download_MoltenVK
    "https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.2/MoltenVK-macos.tar"
    "f95765a6229cb7b915990a2890ce12ebe36a730b021545d3d52ae69ce4c4024e"
    "MoltenVK"
    "MoltenVK-1.4.2-macos.tar")

# DXC v1.9.2609 from source (University of Illinois/NCSA and Apache-2.0 with LLVM exception) for the
# macOS client's shader compiler: Microsoft ships no macOS build, and the same release as the Windows
# (dxc) and Linux (dxc-linux) entries compiles the same SPIR-V everywhere. The tag's source archive
# leaves out DXC's submodules, so the three it needs for SPIR-V and reflection are their own entries,
# at the commits the tag pins (external/ in the tag). cmake/ScfaPosixClient.cmake builds dxcompiler.
# macOS only.
set(_scfa_download_dxc-source
    "https://github.com/microsoft/DirectXShaderCompiler/archive/refs/tags/v1.9.2609.tar.gz"
    "05b8e9622f9b147156998e6aab38d71997ec8391038e7302c703e9ca2448dfed"
    "DirectXShaderCompiler-1.9.2609"
    "DirectXShaderCompiler-1.9.2609.tar.gz")
set(_scfa_download_dxc-spirv-headers
    "https://github.com/KhronosGroup/SPIRV-Headers/archive/496543121ce6419f23d6fa5d7194ba66c36212d2.tar.gz"
    "a9bb9c48713245eacf97cc539b6f1d45405a92d8813f8b82e635f0a085ee9898"
    "SPIRV-Headers-496543121ce6419f23d6fa5d7194ba66c36212d2"
    "SPIRV-Headers-49654312.tar.gz")
set(_scfa_download_dxc-spirv-tools
    "https://github.com/KhronosGroup/SPIRV-Tools/archive/ef96ed763b43b59b33b31b362f09a02b729fa1c9.tar.gz"
    "82c62146083fd558735a3171cf97cfc47903ca7d368482e87f94bd44883c0f00"
    "SPIRV-Tools-ef96ed763b43b59b33b31b362f09a02b729fa1c9"
    "SPIRV-Tools-ef96ed76.tar.gz")
set(_scfa_download_dxc-directx-headers
    "https://github.com/microsoft/DirectX-Headers/archive/980971e835876dc0cde415e8f9bc646e64667bf7.tar.gz"
    "b5a4b6d8806ff7f29f19879f83d015dbe8740676d4ca0b48647a789cc7773c4e"
    "DirectX-Headers-980971e835876dc0cde415e8f9bc646e64667bf7"
    "DirectX-Headers-980971e8.tar.gz")

function(_scfa_download_tree name)
  list(GET _scfa_download_${name} 0 _url)
  list(GET _scfa_download_${name} 1 _sha256)
  list(LENGTH _scfa_download_${name} _n)
  set(_root "")
  if(_n GREATER 2)
    list(GET _scfa_download_${name} 2 _root)
  endif()
  # An optional fourth entry names the cached archive, for URLs whose file
  # name says nothing (a tag archive is just "v1.7.6.tar.gz").
  if(_n GREATER 3)
    list(GET _scfa_download_${name} 3 _file)
  else()
    get_filename_component(_file "${_url}" NAME)
  endif()
  set(_archive "${_scfa_downloads}/${_file}")
  if(EXISTS "${_archive}")
    file(SHA256 "${_archive}" _have)
  endif()
  if(NOT EXISTS "${_archive}" OR NOT _have STREQUAL _sha256)
    # _scfa_download_mirrors_<name>, when set, lists other URLs of the same archive (same checksum),
    # tried in order after the first one fails. The checksum is compared here, not by EXPECTED_HASH,
    # which turns a failed download into an error before the next URL is tried.
    set(_failures "")
    foreach(_try IN LISTS _url _scfa_download_mirrors_${name})
      message(STATUS "Dependencies: downloading ${_try}")
      file(DOWNLOAD "${_try}" "${_archive}" STATUS _status TLS_VERIFY ON)
      list(GET _status 0 _code)
      if(_code EQUAL 0)
        file(SHA256 "${_archive}" _have)
        if(_have STREQUAL _sha256)
          set(_failures "")
          break()
        endif()
        set(_status "SHA256 ${_have}, expected ${_sha256}")
      endif()
      file(REMOVE "${_archive}")
      string(APPEND _failures "\n  ${_try}: ${_status}")
    endforeach()
    if(_failures)
      message(FATAL_ERROR "Dependencies: download failed:${_failures}")
    endif()
  endif()
  string(REPLACE "/" "-" _scratch_name "${name}")
  set(_scratch "${_scfa_downloads}/extract-${_scratch_name}")
  file(REMOVE_RECURSE "${_scratch}")
  get_filename_component(_parent "${SCFA_DEPENDENCIES_DIR}/${name}" DIRECTORY)
  file(MAKE_DIRECTORY "${_parent}")
  file(ARCHIVE_EXTRACT INPUT "${_archive}" DESTINATION "${_scratch}")
  if(_root)
    file(RENAME "${_scratch}/${_root}" "${SCFA_DEPENDENCIES_DIR}/${name}")
    file(REMOVE_RECURSE "${_scratch}")
  else()
    file(RENAME "${_scratch}" "${SCFA_DEPENDENCIES_DIR}/${name}")
  endif()
  file(WRITE "${SCFA_DEPENDENCIES_DIR}/${name}/.scfa-download" "${_sha256}\n")
endfunction()

function(scfa_dependency_download name)
  if(SCFA_DEPENDENCIES_ONLY AND NOT name IN_LIST SCFA_DEPENDENCIES_ONLY)
    return()
  endif()
  set(_dir "${SCFA_DEPENDENCIES_DIR}/${name}")
  if(EXISTS "${_dir}")
    # A tree this script extracted records its archive's checksum (in .faf-download before 2026-12-08). When the pin
    # has moved to another version since, the tree is extracted again (and its patches applied again); a tree without
    # the record (made before this script) is kept as it is.
    set(_record "${_dir}/.scfa-download")
    if(NOT EXISTS "${_record}")
      set(_record "${_dir}/.faf-download")
    endif()
    if(NOT EXISTS "${_record}")
      return()
    endif()
    file(STRINGS "${_record}" _have LIMIT_COUNT 1)
    list(GET _scfa_download_${name} 1 _want)
    if(_have STREQUAL _want)
      return()
    endif()
    message(STATUS "Dependencies: ${name} is pinned to another archive now; extracting it again")
    file(REMOVE_RECURSE "${_dir}")
  endif()
  _scfa_download_tree(${name})
endfunction()

# --- DirectX SDK (June 2010) -----------------------------------------------------------
# An installed SDK is used as it is. Only when none is found, or the one found is not
# June 2010 (D3DX_SDK_VERSION 43), are its Include and Lib folders extracted from
# Microsoft's installer into dependencies/dxsdk; nothing is installed. Its licence
# does not allow redistributing them, so they come from Microsoft, not from here.
set(_scfa_dxsdk_url
    "https://download.microsoft.com/download/A/E/7/AE743F1F-632B-4809-87A9-AA1BB3458E31/DXSDK_Jun10.exe")
set(_scfa_dxsdk_sha256 "705271dc83bfee54d9b94e028426e288d5f070784b7446d164f48ecfbb2a02cb")

function(_scfa_dxsdk_is_june2010 dir out)
  set(${out} FALSE PARENT_SCOPE)
  if(EXISTS "${dir}/Include/d3dx9core.h" AND EXISTS "${dir}/Lib/x86/d3dx9.lib" AND EXISTS "${dir}/Lib/x64/d3dx9.lib")
    file(STRINGS "${dir}/Include/d3dx9core.h" _version REGEX "^#define D3DX_SDK_VERSION 43")
    if(_version)
      set(${out} TRUE PARENT_SCOPE)
    endif()
  endif()
endfunction()

function(scfa_dependency_dxsdk)
  if(SCFA_DEPENDENCIES_ONLY AND NOT "dxsdk" IN_LIST SCFA_DEPENDENCIES_ONLY)
    return()
  endif()
  set(_candidates "")
  if(NOT SCFA_DXSDK_FORCE_DOWNLOAD)  # SCFA_DXSDK_FORCE_DOWNLOAD=ON tests the fallback
    if(SCFA_DXSDK_DIR)
      list(APPEND _candidates "${SCFA_DXSDK_DIR}")
    endif()
    if(DEFINED ENV{DXSDK_DIR})
      file(TO_CMAKE_PATH "$ENV{DXSDK_DIR}" _env)
      list(APPEND _candidates "${_env}")
    endif()
    list(APPEND _candidates "C:/Program Files (x86)/Microsoft DirectX SDK (June 2010)")
  endif()
  list(APPEND _candidates "${SCFA_DEPENDENCIES_DIR}/dxsdk")
  foreach(_dir IN LISTS _candidates)
    string(REGEX REPLACE "/$" "" _dir "${_dir}")
    _scfa_dxsdk_is_june2010("${_dir}" _ok)
    if(_ok)
      set(_found "${_dir}")
      break()
    endif()
  endforeach()
  if(NOT _found)
    message(STATUS "Dependencies: no DirectX SDK (June 2010) found, extracting its headers and libraries from ${_scfa_dxsdk_url}")
    set(_archive "${_scfa_downloads}/DXSDK_Jun10.exe")
    if(EXISTS "${_archive}")
      file(SHA256 "${_archive}" _have)
    endif()
    if(NOT EXISTS "${_archive}" OR NOT _have STREQUAL _scfa_dxsdk_sha256)
      file(DOWNLOAD "${_scfa_dxsdk_url}" "${_archive}" EXPECTED_HASH SHA256=${_scfa_dxsdk_sha256} STATUS _status TLS_VERIFY ON)
      list(GET _status 0 _code)
      if(NOT _code EQUAL 0)
        message(FATAL_ERROR "Dependencies: download failed: ${_scfa_dxsdk_url}: ${_status}")
      endif()
    endif()
    set(_scratch "${_scfa_downloads}/extract-dxsdk")
    file(REMOVE_RECURSE "${_scratch}" "${SCFA_DEPENDENCIES_DIR}/dxsdk")
    file(ARCHIVE_EXTRACT INPUT "${_archive}" DESTINATION "${_scratch}" PATTERNS "DXSDK/Include/*" "DXSDK/Lib/*")
    file(RENAME "${_scratch}/DXSDK" "${SCFA_DEPENDENCIES_DIR}/dxsdk")
    file(REMOVE_RECURSE "${_scratch}")
    set(_found "${SCFA_DEPENDENCIES_DIR}/dxsdk")
    _scfa_dxsdk_is_june2010("${_found}" _ok)
    if(NOT _ok)
      message(FATAL_ERROR "Dependencies: the extracted DirectX SDK is incomplete: ${_found}")
    endif()
  endif()
  message(STATUS "Dependencies: DirectX SDK (June 2010): ${_found}")
  if(NOT CMAKE_SCRIPT_MODE_FILE)
    set(SCFA_DXSDK_DIR "${_found}" CACHE PATH "DirectX SDK (June 2010): D3DX9, XACT3, X3DAudio" FORCE)
  endif()
endfunction()

# --- The dependencies -------------------------------------------------------------------
scfa_dependency_dxsdk()
scfa_dependency_submodule(zlib-1.2.3)
scfa_dependency_submodule(FX11)
scfa_dependency_submodule(vulkan)
scfa_dependency_submodule(ffmpeg)
scfa_dependency_download(dxc)
scfa_dependency_download(libjuice)
scfa_dependency_download(libdatachannel)
scfa_dependency_download(usrsctp)
scfa_dependency_download(plog)
scfa_dependency_download(mbedtls)
scfa_dependency_download(monocypher)
scfa_dependency_download(DirectXTex)
scfa_dependency_download(imgui)
scfa_dependency_download(SDL3)
if(SCFA_DEPENDENCIES_ONLY)
  # Linux only (see their entries above): a run that doesn't name them skips them.
  scfa_dependency_download(DirectX-Headers)
  scfa_dependency_download(FAudio)
  scfa_dependency_download(dxc-linux)
  scfa_dependency_download(DirectXMath)
  scfa_dependency_download(stb)
  # macOS only.
  scfa_dependency_download(MoltenVK)
  scfa_dependency_download(dxc-source)
  scfa_dependency_download(dxc-spirv-headers)
  scfa_dependency_download(dxc-spirv-tools)
  scfa_dependency_download(dxc-directx-headers)
  # Android only.
  scfa_dependency_download(libarchive)
  scfa_dependency_download(xz)
endif()
if(NOT SCFA_FREETYPE_DIR AND NOT DEFINED ENV{SCFA_FREETYPE_DIR})
  scfa_dependency_download(freetype)
endif()
if(NOT SCFA_MSDFGEN_DIR AND NOT DEFINED ENV{SCFA_MSDFGEN_DIR})
  scfa_dependency_download(msdfgen)
endif()
if(NOT SCFA_ZSTD_DIR)
  scfa_dependency_download(zstd)
endif()
if(NOT DEFINED ENV{SCFA_GTEST_DIR} AND NOT (SCFA_GTEST_DIR AND EXISTS "${SCFA_GTEST_DIR}/CMakeLists.txt"))
  scfa_dependency_download(googletest)
endif()

scfa_dependency_patches(zlib-1.2.3 submodule
  zlib_1_2_3_scfa_required.patch)
scfa_dependency_patches(libjuice download
  libjuice_1_7_6_scfa_turn_release.patch
  libjuice_1_7_6_scfa_consent_requests.patch
  libjuice_1_7_6_scfa_skip_private_relay_pairs.patch)
scfa_dependency_patches(libdatachannel download
  libdatachannel_0_24_6_scfa_algorithm_include.patch)
scfa_dependency_patches(SDL3 download
  sdl3_3_4_18_scfa_clipboard_window.patch
  sdl3_3_4_18_scfa_android_background.patch)
if(NOT SCFA_FREETYPE_DIR AND NOT DEFINED ENV{SCFA_FREETYPE_DIR})
  scfa_dependency_patches(freetype download
    freetype_2_15_0_scfa_oom.patch)
endif()
if(SCFA_DEPENDENCIES_ONLY)
  # Linux only, as its download above.
  scfa_dependency_patches(FAudio download
    faudio_26_10_scfa_instance_count.patch)
endif()
