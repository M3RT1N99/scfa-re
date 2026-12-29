# Linux ARM64 (aarch64) with clang, libc++ and lld, for the headless simulation, the server and the client. Used by the
# linux-clang-arm64-* presets.
#
#   cmake --preset linux-clang-arm64-release && cmake --build --preset linux-clang-arm64-release

set(SCFA_LINUX_PROCESSOR arm64)
include("${CMAKE_CURRENT_LIST_DIR}/linux-clang.cmake")
