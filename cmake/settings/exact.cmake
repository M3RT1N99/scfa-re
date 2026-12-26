# Equal results: every player's computer computes the same simulation, bit for bit. One other bit on one of them is a
# desync for all. The form of a row is explained in docs/development/BUILDING.md, "Settings".
#
# GUARDED(sim-parity): every row here, and cmake/settings/never.cmake.
#   Why: another rounding, contraction or library call gives another bit on one player's computer.
#   Evidence: https://github.com/Draiget/scfa-re/blob/master/CONTRIBUTING.md#sim-parity-the-rule-that-decides-most-reviews
#   Guard: cmake/ScfaCheckSettings.cmake compares each build's commands with the rows, and takes each row out once.
#   To change it: recorded games on every system that the row names, in a pull request of its own.

scfa_setting(floating-point compile "each operation is done and rounded as it is written" FOR engine
  WINDOWS /fp:precise
  LINUX -ffp-model=precise
  MACOS -ffp-model=precise
  ANDROID -ffp-model=precise)

scfa_setting(no-contraction compile "a product and a sum round twice, also where the processor could do both at once"
  FOR engine
  WINDOWS /clang:-ffp-contract=off
  LINUX -ffp-contract=off
  MACOS -ffp-contract=off
  ANDROID -ffp-contract=off)

# The functions of the math library that clang would compute itself, or replace, when the argument is a constant.
set(_scfa_math acos asin atan atan2 cos cosh sin sinh tan tanh exp exp2 expm1 log log10 log1p log2 logb pow cbrt hypot
  erf erfc tgamma lgamma)
list(TRANSFORM _scfa_math REPLACE "(.+)" "-fno-builtin-\\1;-fno-builtin-\\1f;-fno-builtin-\\1l" OUTPUT_VARIABLE _scfa_math)
list(TRANSFORM _scfa_math PREPEND "/clang:" OUTPUT_VARIABLE _scfa_math_windows)
scfa_setting(math-calls compile "sin of a constant is computed by the library at run time, as every other sin" FOR engine
  WINDOWS ${_scfa_math_windows}
  # sqrt too: under the x87 control word of the simulation it has to stay a call.
  WINDOWS+X86 ${_scfa_math_windows} /clang:-fno-builtin-sqrt /clang:-fno-builtin-sqrtf /clang:-fno-builtin-sqrtl
  LINUX ${_scfa_math}
  MACOS ${_scfa_math}
  ANDROID ${_scfa_math})

# libc++ spells std::sin(float), std::pow(float, float) and the like as __builtin_sinf and __builtin_powf, which
# -fno-builtin does not reach. Without errno clang takes them for pure: std::sin(0.5f) became a constant from the
# compiler's own library and std::pow(x, 2.0f) became x*x (Apple clang 17). The cost is a look at sqrt's argument.
scfa_setting(math-errno compile "libc++'s spelling of the same functions stays a call too" FOR engine
  WINDOWS "-- clang-cl uses Microsoft's library, which calls them by their own names"
  LINUX -fmath-errno
  MACOS -fmath-errno
  ANDROID -fmath-errno)

scfa_setting(aliasing compile "memory that is read as another type is read, not assumed" FOR engine
  WINDOWS /clang:-fno-strict-aliasing
  LINUX -fno-strict-aliasing
  MACOS -fno-strict-aliasing
  ANDROID -fno-strict-aliasing)

scfa_setting(integer-overflow compile "an integer that overflows wraps" FOR engine
  WINDOWS /clang:-fwrapv
  LINUX -fwrapv
  MACOS -fwrapv
  ANDROID -fwrapv)

# Since clang 20 -fwrapv leaves pointers out: https://releases.llvm.org/20.1.0/tools/clang/docs/ReleaseNotes.html
scfa_setting(pointer-overflow compile "a check whether a pointer went over the end of memory stays" FOR engine
  WINDOWS /clang:-fwrapv-pointer
  LINUX -fwrapv-pointer
  MACOS -fwrapv-pointer
  ANDROID -fwrapv-pointer)

scfa_setting(null-checks compile "a check for null stays, also behind a use" FOR engine
  WINDOWS /clang:-fno-delete-null-pointer-checks
  LINUX -fno-delete-null-pointer-checks
  MACOS -fno-delete-null-pointer-checks
  ANDROID -fno-delete-null-pointer-checks)

scfa_setting(float-to-integer compile "a float outside its integer's range gives the nearest one, and NaN 0" FOR engine
  WINDOWS /clang:-fno-strict-float-cast-overflow
  LINUX -fno-strict-float-cast-overflow
  MACOS -fno-strict-float-cast-overflow
  ANDROID -fno-strict-float-cast-overflow)

scfa_setting(endless-loops compile "a loop is not assumed to end" FOR engine
  WINDOWS /clang:-fno-finite-loops
  LINUX -fno-finite-loops
  MACOS -fno-finite-loops
  ANDROID -fno-finite-loops)

scfa_setting(missing-return compile "code behind a missing return stays as it is" FOR engine LANGUAGES CXX
  WINDOWS /clang:-fno-strict-return
  LINUX -fno-strict-return
  MACOS -fno-strict-return
  ANDROID -fno-strict-return)

scfa_setting(signed-char compile "char has a sign" FOR engine
  WINDOWS "-- clang-cl gives it one on each processor"
  LINUX -fsigned-char
  MACOS -fsigned-char
  ANDROID -fsigned-char)

scfa_setting(volatile compile "volatile orders what threads see, as Microsoft's compiler has it" FOR own
  WINDOWS "-- clang-cl does so by itself for x86 and x64"
  WINDOWS+ARM64 /volatile:ms # Microsoft's own is off there
  LINUX -fms-volatile
  MACOS -fms-volatile
  ANDROID -fms-volatile)

scfa_setting(sqrt-call compile "sqrt stays a call under the x87 control word of the simulation" FOR own
  WINDOWS "-- only x86 computes under that control word"
  WINDOWS+X86 /FIplatform/X87SqrtCall.h
  LINUX "-- as Windows x64"
  MACOS "-- as Windows x64"
  ANDROID "-- as Windows x64")

# Without symbols, debug lines and a build id, equal code gives an equal program. .github/workflows/x87-reference.yml
# compares the program with the base's, to skip the full check after a comment or a rename.
scfa_setting(x87-digest link "equal code gives an equal program that compares the software x87" FOR x87-digest
  WINDOWS "-- the workflow compares the build for Android"
  LINUX "-- the workflow compares the build for Android"
  MACOS "-- the workflow compares the build for Android"
  ANDROID -Wl,--strip-all -Wl,--build-id=none)
