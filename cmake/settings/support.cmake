# Which systems the game is built for on which processors, with which compilers. Each pair is here, those without a build
# with the reason. LEGACY means: it is built, tested and released with everything that the others have, and gets no
# processor rows of its own. The build, the commands, the packages and the table in docs/development/COMMANDS.md read it from here.

scfa_support(WINDOWS X86 CLANG_CL LEGACY)
scfa_support(WINDOWS X64 CLANG_CL)
scfa_support(WINDOWS ARM64 "-- the port has not begun: the assembler files and the software x87 are not tried there")

scfa_support(LINUX X86 "-- no distribution that has the libraries of the client is 32-bit any more")
scfa_support(LINUX X64 CLANG)
scfa_support(LINUX ARM64 "-- the port has not begun: the toolchain file and the packages are for x64")

scfa_support(MACOS X86 "-- no macOS since 10.15 runs a 32-bit program")
scfa_support(MACOS X64 "-- not built yet: https://github.com/Draiget/scfa-re/issues/273")
scfa_support(MACOS ARM64 CLANG)

scfa_support(ANDROID X86 "-- the NDK's 32-bit libraries are not tried")
scfa_support(ANDROID X64 NDK) # for the emulator
scfa_support(ANDROID ARM64 NDK)
