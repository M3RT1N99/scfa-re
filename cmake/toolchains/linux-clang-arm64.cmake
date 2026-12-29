# Linux ARM64 (aarch64) with clang, libc++ and lld, for the headless simulation, the server and the client. Used by the
# linux-clang-arm64-* presets. One for the released game comes with its package:
# https://github.com/Draiget/scfa-re/issues/1159
#
#   cmake --preset linux-clang-arm64-release-plain && cmake --build --preset linux-clang-arm64-release-plain

set(SCFA_LINUX_PROCESSOR arm64)
include("${CMAKE_CURRENT_LIST_DIR}/linux-clang.cmake")
