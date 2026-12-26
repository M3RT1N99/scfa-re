# The only list of what a setting can depend on, and of the values of each. A value belongs to one dimension alone, so that a
# row can say WINDOWS+ARM64 without naming the dimensions. PROCESSOR has its values in cmake/settings/processors.cmake,
# where each has a row of its own. docs/development/BUILDING.md, "Settings", explains what a new value needs.

scfa_dimension(SYSTEM WINDOWS LINUX MACOS ANDROID)
scfa_dimension(ARCH X86 X64 ARM64)
scfa_dimension(PROCESSOR)
scfa_dimension(COMPILER
  CLANG_CL # LLVM's clang with the options of Microsoft's compiler
  CLANG    # LLVM's clang
  NDK)     # the one that Android's NDK brings
# What a build is for: cmake/settings/modes.cmake
scfa_dimension(MODE RELEASE PLAY PERF TEST PLAIN DEV DEBUG RECORD COVERAGE MEMORY RACES)
