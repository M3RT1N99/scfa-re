# Linux x86_64 with clang, libc++ and lld, for the headless simulation, the server and the client. Used by the
# linux-clang-x64-* presets.
#
#   cmake --preset linux-clang-x64-release && cmake --build --preset linux-clang-x64-release

set(SCFA_LINUX_PROCESSOR x64)
include("${CMAKE_CURRENT_LIST_DIR}/linux-clang.cmake")
