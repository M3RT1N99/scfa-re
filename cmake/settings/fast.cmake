# Fast: what makes a game fast without another result. What is possible is on for each system and processor. A system that
# goes without has a fact for its reason, with the place where it was seen: a page, or a file of this repository. docs/reference/SWITCHES.md, "What a released game is built with", has the
# measurements. The form of a row is explained in docs/development/BUILDING.md, "Settings".

# ---- Which stored profile a system takes: files in cmake/pgo, recorded with `scfa profile` ----
# A row of cmake/settings/processors.cmake can name one of its own. A file that is named here and is not there stops each
# configure, so a system without a recording gets a "-- <reason>", and cmake/settings/released.cmake decides whether
# people get it.
scfa_stored_profile(
  WINDOWS headless-windows-x64.profdata
  LINUX headless-linux-x64.profdata
  LINUX+ARM64 headless-macos-arm64.profdata # the same software x87, and libc++ names its functions as on a Mac
  MACOS headless-macos-arm64.profdata
  ANDROID headless-macos-arm64.profdata # the same processor family and the same software x87
  ANDROID+X64 "-- only emulators run it (cmake/settings/processors.cmake)"
  # Microsoft writes the size of a pointer into the name of a function
  # (https://learn.microsoft.com/cpp/build/reference/decorated-names): about one in six of those in the 64-bit profile has
  # the same name in a 32-bit build, with less than a tenth of the counts.
  WINDOWS+X86 headless-windows-x86.profdata)

# ---- The compiler ----

scfa_setting(optimize compile "the compiler optimizes for speed" FOR everything WHEN OPTIMIZED
  WINDOWS /O2 # -O3 for clang-cl
  LINUX -O3
  MACOS -O3
  ANDROID -O3)

scfa_setting(inline compile "any function may be inlined, not only those that ask for it" FOR everything WHEN OPTIMIZED
  WINDOWS /Ob2
  LINUX "-- part of -O3 (https://clang.llvm.org/docs/ClangCommandLineReference.html#optimization-level)"
  MACOS "-- part of -O3 (https://clang.llvm.org/docs/ClangCommandLineReference.html#optimization-level)"
  ANDROID "-- part of -O3 (https://clang.llvm.org/docs/ClangCommandLineReference.html#optimization-level)")

scfa_setting(no-assert compile "no assert" FOR everything WHEN OPTIMIZED
  WINDOWS /DNDEBUG
  LINUX -DNDEBUG
  MACOS -DNDEBUG
  ANDROID -DNDEBUG)

scfa_setting(function-sections compile "each function apart, so that the linker drops what nobody calls" FOR engine
  WINDOWS /Gy
  LINUX -ffunction-sections
  MACOS -ffunction-sections
  ANDROID -ffunction-sections)

scfa_setting(data-sections compile "each variable apart, for the same reason" FOR engine
  WINDOWS /Gw
  LINUX -fdata-sections
  MACOS -fdata-sections
  ANDROID -fdata-sections)

# ---- The profile of recorded games ----

scfa_setting(profile compile "optimized for what recorded games ran" FOR everything WHEN PROFILE
  WINDOWS -fprofile-use=<profile>
  LINUX -fprofile-use=<profile>
  MACOS -fprofile-use=<profile>
  ANDROID -fprofile-use=<profile>)

# GUARDED(speed): a function that only its own file sees is found in the profile without the folder of that file.
#   Why, evidence, guard: cmake/ScfaPgoNames.cmake
scfa_setting(profile-names compile "a profile fits every checkout" FOR everything WHEN PROFILE_NAMES
  WINDOWS "-mllvm -static-func-full-module-prefix=false"
  LINUX "-mllvm -static-func-full-module-prefix=false"
  MACOS "-mllvm -static-func-full-module-prefix=false"
  ANDROID "-mllvm -static-func-full-module-prefix=false")

scfa_setting(profile-of-another-library compile "names of Apple's C++ library are found as the NDK writes them"
  FOR everything WHEN PROFILE PROFILE_OF_APPLE
  WINDOWS "-- it has a profile of its own (cmake/pgo/headless-windows-x64.profdata)"
  LINUX "-- it has a profile of its own (cmake/pgo/headless-linux-x64.profdata)"
  MACOS "-- the profile is its own (cmake/pgo)"
  ANDROID -fprofile-remapping-file=<profile-names>)

scfa_setting(profile-quiet compile "code that changed since the recording is no fault" FOR everything WHEN PROFILE
  WINDOWS -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin
  LINUX -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin
  MACOS -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin
  ANDROID -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin)

# An instruction of the Lua interpreter ends in a jump to the next one's function through a table (lua_TailDispatch). The
# profile says which of them follow, and the compiler compared each target with those first and copied them in, one into
# the other: a multiplication took 3,836 instructions in place of 35, and a game with AIs 1 % more in all. Without that
# part of the profile, which only this file goes without, the same game takes 4 % fewer than with one large function.
set(SCFA_INTERPRETER_SOURCES lua/LuaObject.cpp) # below src
scfa_setting(interpreter-jumps compile "an instruction of the Lua interpreter jumps to the next without guessing it"
  FOR interpreter WHEN PROFILE
  X64 -mllvm=-disable-vp
  ARM64 "-- the interpreter is one large function there (https://github.com/Draiget/scfa-re/blob/master/src/lua/LuaObjectBaseLib.inl)"
  X86 "-- the interpreter is one large function there (https://github.com/Draiget/scfa-re/blob/master/src/lua/LuaExecuteTail.inl)")

scfa_setting(cold-code compile "code that no recorded game ran stands apart from the hot code" FOR everything WHEN PROFILE
  WINDOWS "-- the compiler does it for ELF programs only (https://clang.llvm.org/docs/ClangCommandLineReference.html#cmdoption-clang-fsplit-machine-functions)"
  LINUX -fsplit-machine-functions
  MACOS "-- the compiler does it for ELF programs only (https://clang.llvm.org/docs/ClangCommandLineReference.html#cmdoption-clang-fsplit-machine-functions)"
  ANDROID -fsplit-machine-functions)
scfa_setting(cold-code-link link "the same, for what is compiled in the linker" FOR everything WHEN PROFILE THINLTO
  WINDOWS "-- the compiler does it for ELF programs only (https://clang.llvm.org/docs/ClangCommandLineReference.html#cmdoption-clang-fsplit-machine-functions)"
  LINUX -fsplit-machine-functions
  MACOS "-- the compiler does it for ELF programs only (https://clang.llvm.org/docs/ClangCommandLineReference.html#cmdoption-clang-fsplit-machine-functions)"
  ANDROID -fsplit-machine-functions)

# Only the programs that the checks run on a Linux host. The system calls of the static bionic for ARM64 branch to
# __set_errno_internal, which has to lie within 1 MB. With a profile the linker lays functions by who calls whom, and moved
# the calls 2.8 MB away from it. What people get takes bionic from the phone and keeps that order.
scfa_setting(static-libc-together link "the static C library reaches its own functions" FOR everything WHEN STATIC_LIBC PROFILE
  WINDOWS "-- only Android's programs for the checks have a static C library (cmake/ScfaPosix.cmake)"
  LINUX "-- only Android's programs for the checks have a static C library (cmake/ScfaPosix.cmake)"
  MACOS "-- only Android's programs for the checks have a static C library (cmake/ScfaPosix.cmake)"
  ANDROID -Wl,--call-graph-profile-sort=none)

# The second option changes no byte of an object. ccache takes its value for the place of the counts, in place of the build
# folder (https://github.com/ccache/ccache/blob/v4.14.4/src/ccache/ccache.cpp#L2599-L2618): without it no other checkout
# finds an object.
scfa_setting(record compile "counts what the code does, for a new profile" FOR everything WHEN PROFILE_COUNTS
  WINDOWS -fprofile-generate -fcoverage-compilation-dir=.
  LINUX -fprofile-generate -fcoverage-compilation-dir=.
  MACOS -fprofile-generate -fcoverage-compilation-dir=.
  ANDROID -fprofile-generate -fcoverage-compilation-dir=.)
scfa_setting(record-link link "the same" FOR everything WHEN PROFILE_COUNTS
  WINDOWS /INCLUDE:__llvm_profile_runtime
  WINDOWS+X86 /INCLUDE:___llvm_profile_runtime
  LINUX -fprofile-generate
  MACOS -fprofile-generate
  ANDROID -fprofile-generate)

# ---- Across files, in the linker ----

scfa_setting(thinlto compile "optimized across files" FOR everything WHEN THINLTO
  WINDOWS -flto=thin
  LINUX -flto=thin
  MACOS -flto=thin
  ANDROID -flto=thin)
scfa_setting(thinlto-link link "the same" FOR everything WHEN THINLTO
  WINDOWS "-- lld-link sees it in the objects (https://clang.llvm.org/docs/ThinLTO.html)"
  LINUX -flto=thin
  MACOS -flto=thin
  ANDROID -flto=thin)
# Without ThinLTO too: Apple's linker does a part of its work only when it is told so, by its manual (-O).
scfa_setting(optimize-link link "the linker optimizes as much as the compiler" FOR everything WHEN OPTIMIZED
  WINDOWS /opt:lldlto=3
  LINUX -O3
  MACOS -O3
  ANDROID -O3)

# GUARDED(behaviour): a class of the engine that shares an interface with a dynamic library is seen as shared.
#   Why: else the engine's implementation is taken for the only one, and a call to the library's object runs it.
#   Evidence: without the mark the library's object got the engine's function.
#   Guard: https://github.com/Draiget/scfa-re/blob/master/tests/launch/OptimizeRules.cpp
#   To change it: an interface with __declspec(uuid), so each of COM, is seen as shared on Windows, and so are the
#     classes of std. Mark another one [[clang::lto_visibility_public]].
scfa_setting(direct-calls compile "a virtual call with one target in the program is a direct one, and can be inlined"
  FOR everything WHEN THINLTO VTABLES
  WINDOWS -fwhole-program-vtables
  LINUX -fwhole-program-vtables
  MACOS -fwhole-program-vtables
  ANDROID -fwhole-program-vtables)
scfa_setting(direct-calls-link link "the same" FOR everything WHEN THINLTO VTABLES
  WINDOWS "-- lld-link sees it in the objects (https://clang.llvm.org/docs/ThinLTO.html)"
  LINUX -fwhole-program-vtables
  MACOS -fwhole-program-vtables
  ANDROID -fwhole-program-vtables)
# GUARDED(sim-parity): no object is split into two parts for the linker.
#   Why: a file with a class table and no name that other files see can't be split. The linker makes one object of all such
#     files and puts it before the others, so their static initializers run first, those of the client before those of the
#     simulation. The registrations then have another order than on a system without the split, and the client can ask for
#     a type that is not there yet: https://github.com/Draiget/scfa-re/blob/master/cmake/ScfaPosixClient.cmake
#   Evidence: with split objects each configure for Android stops at the look named here. A virtual call becomes a direct one
#     without the split as well.
#   Guard: https://github.com/Draiget/scfa-re/blob/master/cmake/ScfaTrySettings.cmake looks at both in each configure,
#     and https://github.com/Draiget/scfa-re/blob/master/cmake/ScfaStartOrder.cmake at the order of each program.
#   To change it: every object needs the same form, or the linker refuses to mix them.
scfa_setting(split-units compile "static initializers run in the order of the link" FOR everything
  WHEN THINLTO VTABLES
  WINDOWS -fno-split-lto-unit
  LINUX -fno-split-lto-unit
  MACOS -fno-split-lto-unit
  ANDROID -fno-split-lto-unit)
# The programs link everything statically, and what a library exports, as Android's client does, says so itself.
scfa_setting(hidden compile "no library adds a class to the program, unless it is exported" FOR everything
  WHEN THINLTO VTABLES
  WINDOWS "-- a class is hidden there unless it is exported (https://clang.llvm.org/docs/LTOVisibility.html)"
  LINUX -fvisibility=hidden
  MACOS -fvisibility=hidden
  ANDROID -fvisibility=hidden)

# ---- The linker ----

# Some code names a function that no program has, and links only because nobody calls that code either: so every build does
# it, except a Debug build on Windows.
scfa_setting(drop-unused link "code that nobody calls is dropped" FOR everything
  WINDOWS "-- the next row, a Debug build links with /INCREMENTAL, which excludes it (https://github.com/llvm/llvm-project/blob/main/lld/COFF/Driver.cpp)"
  LINUX -Wl,--gc-sections
  MACOS -Wl,-dead_strip
  ANDROID -Wl,--gc-sections)
scfa_setting(drop-unused-release link "the same, for Windows" FOR everything WHEN OPTIMIZED UNLESS LINE_COUNTS
  WINDOWS /OPT:REF
  LINUX "-- the row before does it (cmake/settings/fast.cmake)"
  MACOS "-- the row before does it (cmake/settings/fast.cmake)"
  ANDROID "-- the row before does it (cmake/settings/fast.cmake)")

# Windows folds every pair of equal functions, as the shipped game did; lld's safe way leaves out those whose address the
# program looks at.
scfa_setting(fold-equal link "equal functions are one" FOR everything WHEN OPTIMIZED UNLESS CALL_HASH LINE_COUNTS
  WINDOWS /OPT:ICF
  LINUX -Wl,--icf=safe
  LINUX+RECORD "-- it warns about LLVM's library that writes the counts, stripped like the C++ one, and a warning stops the link (cmake/ScfaLinuxLibcxx.cmake)"
  MACOS "-- Apple's linker does it by itself (https://keith.github.io/xcode-man-pages/ld.1.html#no_deduplicate)"
  ANDROID -Wl,--icf=safe)

# ---- The software x87 (src/legacy/math/x87) ----
#
# GUARDED(speed): every row here, and that they are the source files' own.
#   Why: a source file's options follow the target's and the directory's, so they win whatever the build sets, and each
#     target that compiles the files gets the same: the game, its tests and the comparison with an Intel CPU.
#   Evidence: https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings
#   Guard: x87_compile_commands names each option in its own list and reads the final command of every target:
#     https://github.com/Draiget/scfa-re/blob/master/cmake/ScfaCheckX87Commands.cmake
#   To change it: compare the bits (scfa_x87_soft_digest, scfa_x87_fast_proof) and the time of every routine, then
#     update this file, the doc entry and the guard together.

# In `test memory` and `test races` too, whose other files have less: these are the simulation's most called routines.
scfa_setting(x87-optimize compile "the software x87 is optimized for speed in every build but Debug" FOR x87 UNLESS AS_WRITTEN
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX -O3
  MACOS -O3
  ANDROID -O3)

# Other files keep errno. A square root needs no call beside its instruction.
scfa_setting(x87-errno compile "no routine of the software x87 reads errno" FOR x87
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX -fno-math-errno
  MACOS -fno-math-errno
  ANDROID -fno-math-errno)

# A routine and a loop start on a boundary that the processor fetches whole. No difference measured on an Apple M4.
scfa_setting(x87-align compile "the routines and loops of the software x87 start on a fetch boundary" FOR x87
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX -falign-functions=64 -falign-loops=32
  MACOS -falign-functions=64 -falign-loops=32
  ANDROID -falign-functions=64 -falign-loops=32)

# No difference measured: the fast paths have no loops. For the exact model's, on compilers that unroll less.
scfa_setting(x87-unroll compile "the loops of the exact model are unrolled" FOR x87
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX -funroll-loops
  MACOS -funroll-loops
  ANDROID -funroll-loops)

# Calls between the routines stay direct. No difference in the code of an executable.
scfa_setting(x87-visibility compile "calls between the routines of the software x87 stay direct" FOR x87
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX -fvisibility=hidden
  MACOS -fvisibility=hidden
  ANDROID -fvisibility=hidden)

# Security options of a distribution's or the NDK's defaults, which cost a store and a compare per call. The files handle
# numbers only: they have no buffer that input could overrun.
scfa_setting(x87-no-guards compile "no check of buffers that the software x87 does not have" FOR x87
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX -fno-stack-protector -ftrivial-auto-var-init=uninitialized
  MACOS -fno-stack-protector -ftrivial-auto-var-init=uninitialized
  ANDROID -fno-stack-protector -ftrivial-auto-var-init=uninitialized)

# The exact model in few functions, in the cold section. A smaller value is slower, a larger one no faster.
scfa_setting(x87-inline compile "the exact model of the software x87 is in few functions" FOR x87
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX "-mllvm -inline-threshold=5000"
  MACOS "-mllvm -inline-threshold=5000"
  ANDROID "-mllvm -inline-threshold=5000")

# Shared instruction sequences would become calls inside the fast paths. No difference at -O3 today.
scfa_setting(x87-outline compile "no piece of a fast path becomes a call" FOR x87
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX "-- it is for ARM64 only (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX+ARM64 -mno-outline
  MACOS -mno-outline
  ANDROID -mno-outline
  ANDROID+X64 "-- it is for ARM64 only (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)")

# ELF: a function of the files is never replaced by another library's of that name, so it can be inlined.
scfa_setting(x87-interposition compile "a routine of the software x87 may be inlined into another" FOR x87
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX -fno-semantic-interposition
  MACOS "-- the compiler does it for ELF programs only (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  ANDROID -fno-semantic-interposition)

# x86-64: the compiler runtime is called through its address, without a jump in between.
scfa_setting(x87-plt compile "the software x87 calls the compiler runtime directly" FOR x87
  WINDOWS "-- it computes on the x87 unit (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  LINUX -fno-plt
  LINUX+ARM64 "-- a call there would load an address first (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  MACOS "-- the compiler does it for ELF programs only (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  ANDROID "-- a call there would load an address first (https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings)"
  ANDROID+X64 -fno-plt)
