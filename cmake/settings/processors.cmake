# Processors: the levels that a game can be built for with -DSCFA_PROCESSOR=<row>. The first row of an architecture is its
# floor: the oldest processor that the game supports, the default of each build, and the game that everybody can take.
# docs/development/BUILDING.md, "Processors", explains how to add one.
#
# scfa_processor(<name> ARCH <X86|X64|ARM64> WHAT "<who has it>"
#   INCLUDES <row>                        the level below it
#   WINDOWS|LINUX|MACOS|ANDROID <option>  or "-- <reason>" where nothing has to be said, or the level does not exist
#   HAS_LINUX <flags of /proc/cpuinfo>    how a computer is recognised; without any, no command takes the row by itself
#   HAS_WINDOWS <numbers of IsProcessorFeaturePresent>
#   HAS_MACOS <generation in machdep.cpu.brand_string>
#   RELEASE_<SYSTEM> yes                  people get a package of it, or "-- <reason>"
#   PROVED yes)                           recorded games gave equal results with it, or "-- <reason>": no package then, and
#                                         `scfa play release` does not take it by itself
#
# GUARDED(sim-parity): a row is PROVED only by recorded games on such a processor, played by the build for it.
#   Why: a level brings instructions that multiply and add at once. -ffp-contract=off keeps the compiler from them, and one
#     mistake there is a desync between two players who both have the right version.
#   Evidence: https://github.com/Draiget/scfa-re/blob/master/CONTRIBUTING.md#sim-parity-the-rule-that-decides-most-reviews
#   Guard: cmake/ScfaCheckSettings.cmake lets no other -march, -mcpu or /arch into a build, and refuses to release a row
#     that is not proved.
#   To change it: play the recorded games of docs/development/PR_REPLAY_CHECK.md with the row, and name the run in the pull request.
#
# x86-64-v4 (AVX-512) has no row: some processors lower their clock for it, and half of the players' processors lack it.

scfa_processor(x86-sse2 ARCH X86 WHAT "every processor since 2001"
  WINDOWS /arch:SSE2
  LINUX "-- there is no 32-bit build"
  MACOS "-- there is no 32-bit build"
  ANDROID "-- there is no 32-bit build"
  RELEASE_WINDOWS yes
  PROVED yes)

scfa_processor(x86-64 ARCH X64 WHAT "every 64-bit processor of Intel and AMD"
  WINDOWS "-- the compiler's default"
  LINUX "-- the compiler's default"
  MACOS "-- there is no build for Macs with an Intel processor yet"
  ANDROID "-- the NDK's default"
  RELEASE_WINDOWS yes
  RELEASE_LINUX yes
  RELEASE_ANDROID "-- only emulators run it"
  PROVED yes)

scfa_processor(x86-64-v2 ARCH X64 WHAT "Intel since Nehalem, 2008, and AMD since Bulldozer, 2011"
  INCLUDES x86-64
  WINDOWS /clang:-march=x86-64-v2
  LINUX -march=x86-64-v2
  MACOS "-- there is no build for Macs with an Intel processor yet"
  ANDROID "-- the NDK builds for one level only"
  HAS_WINDOWS 36 37 38 # SSSE3, SSE4.1, SSE4.2
  HAS_LINUX cx16 lahf_lm popcnt sse4_1 sse4_2 ssse3
  RELEASE_WINDOWS "-- who has this has mostly the next level too"
  RELEASE_LINUX "-- who has this has mostly the next level too"
  PROVED "-- no recorded game was played with it")

scfa_processor(x86-64-v3 ARCH X64 WHAT "Intel Core since Haswell, 2013, and AMD since Excavator, 2015"
  INCLUDES x86-64-v2
  WINDOWS /clang:-march=x86-64-v3
  LINUX -march=x86-64-v3
  MACOS "-- there is no build for Macs with an Intel processor yet"
  ANDROID "-- the NDK builds for one level only"
  HAS_WINDOWS 40 # AVX2, and every processor of Intel and AMD with it has the others
  HAS_LINUX abm avx avx2 bmi1 bmi2 f16c fma movbe xsave
  RELEASE_WINDOWS yes
  RELEASE_LINUX yes
  PROVED "-- no recorded game was played with it")

scfa_processor(arm64 ARCH ARM64 WHAT "every 64-bit ARM processor of a phone, of Windows or of Linux"
  WINDOWS "-- the compiler's default"
  LINUX "-- the compiler's default"
  MACOS "-- each Mac has at least the next row"
  # An atomic operation looks at run time whether the processor has the fast instruction, the NDK's default.
  ANDROID "-- the NDK's default"
  RELEASE_WINDOWS "-- there is no build for Windows on ARM yet"
  RELEASE_LINUX "-- there is no package of it yet (https://github.com/Draiget/scfa-re/issues/1159)"
  RELEASE_ANDROID yes
  PROVED yes)

scfa_processor(arm64-v8.2 ARCH ARM64 WHAT "phones since about 2018"
  INCLUDES arm64
  WINDOWS "-- there is no build for Windows on ARM yet"
  LINUX "-- there is no build for it"
  MACOS "-- Macs have rows of their own"
  ANDROID -march=armv8.2-a
  RELEASE_ANDROID "-- an app holds one library for all 64-bit ARM phones"
  PROVED "-- no recorded game was played with it")

scfa_processor(apple-m1 ARCH ARM64 WHAT "every Mac with an Apple processor"
  WINDOWS "-- a processor of Macs"
  LINUX "-- a processor of Macs"
  MACOS -mcpu=apple-m1
  ANDROID "-- a processor of Macs"
  HAS_MACOS 1
  RELEASE_MACOS yes
  PROVED yes)

scfa_processor(apple-m2 ARCH ARM64 WHAT "Macs since 2022, with the Pro, Max and Ultra of that generation"
  INCLUDES apple-m1
  WINDOWS "-- a processor of Macs"
  LINUX "-- a processor of Macs"
  MACOS -mcpu=apple-m2
  ANDROID "-- a processor of Macs"
  HAS_MACOS 2
  RELEASE_MACOS yes
  PROVED "-- there was no such Mac to play recorded games on")

scfa_processor(apple-m3 ARCH ARM64 WHAT "Macs since 2023, with the Pro, Max and Ultra of that generation"
  INCLUDES apple-m2
  WINDOWS "-- a processor of Macs"
  LINUX "-- a processor of Macs"
  MACOS -mcpu=apple-m3
  ANDROID "-- a processor of Macs"
  HAS_MACOS 3
  RELEASE_MACOS yes
  PROVED "-- there was no such Mac to play recorded games on")

scfa_processor(apple-m4 ARCH ARM64 WHAT "Macs since 2024, with the Pro, Max and Ultra of that generation"
  INCLUDES apple-m3
  WINDOWS "-- a processor of Macs"
  LINUX "-- a processor of Macs"
  MACOS -mcpu=apple-m4
  ANDROID "-- a processor of Macs"
  HAS_MACOS 4
  RELEASE_MACOS yes
  PROVED "-- no recorded game was played with it yet")

scfa_processor(apple-m5 ARCH ARM64 WHAT "Macs since 2025, with the Pro, Max and Ultra of that generation"
  INCLUDES apple-m4
  WINDOWS "-- a processor of Macs"
  LINUX "-- a processor of Macs"
  MACOS -mcpu=apple-m5
  ANDROID "-- a processor of Macs"
  HAS_MACOS 5
  RELEASE_MACOS yes
  PROVED "-- there was no such Mac to play recorded games on")

scfa_processor(apple-m6 ARCH ARM64 WHAT "Macs since 2026, with the Pro, Max and Ultra of that generation"
  INCLUDES apple-m5
  WINDOWS "-- a processor of Macs"
  LINUX "-- a processor of Macs"
  # Then: -mcpu=apple-m6, HAS_MACOS 6 and RELEASE_MACOS yes. The configuring says when the compiler knows it.
  MACOS "-- the LLVM of cmake/settings/tools.cmake does not know it yet, and a Mac with it takes the row above"
  ANDROID "-- a processor of Macs"
  PROVED "-- there was no such Mac to play recorded games on")
