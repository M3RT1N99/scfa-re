# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Fails when the machine code of the software x87's fast paths (ARM64) loses what makes it fast. No timing: it counts.
#
#   cmake -DOBJDUMP=<llvm-objdump> -DNM=<llvm-nm> -DOBJECTS=<object|...> [-DAPPLE_NAMES=ON]
#         [-DCOMPILER=<clang++> -DTARGET=<its --target=, if any>] [-DPROFILE=ON] -P ScfaCheckX87Shape.cmake
#
# PROFILE says that the objects are compiled with a recorded profile.
#
# With link-time optimization an object is LLVM bitcode, and the linker makes the machine code. COMPILER then makes it
# of each object alone, as the linker does: the options travel in the bitcode, and each function gets its own
# section.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
set(_doc "docs/development/X87_MATH.md, Compiler settings")

# GUARDED(speed): what each routine may cost.
#   Why: a slower routine gives the same bits, so no other test sees it.
#   Evidence: https://github.com/Draiget/scfa-re/blob/master/docs/development/X87_MATH.md#compiler-settings
#   Guard: this file. A routine of legacy/math/X87Soft.h without a row fails.
#   To change it: a row grows only with a measurement that shows the routine is no slower.
#
# <routine>|<instructions>|<movk>|<fmov from an integer register>: about a tenth more than the largest of Apple clang,
# LLVM and the NDK's clang give. A constant loaded from its table takes neither of the last two; one built from
# integers takes up to three movk and one fmov (https://github.com/llvm/llvm-project/issues/229238).
set(_routines
  "Sinf|51|0|1"
  "Cosf|51|0|1"
  "SinCosf|64|0|1"
  "Tanf|54|0|1"
  "Atan2f|79|1|0"
  "Acos|235|0|13"
  "Asin|235|0|13"
  "Acosf|70|0|0"
  "Asinf|66|0|0"
  "Pow|125|2|8"
  "Atan2Difference|161|1|2"
  "Atan2Plus|93|1|2"
  "SinTimesCos|98|0|2"
  "CosTimesCos|92|0|2"
  "SinOfProductTimes|91|0|2"
  "SlerpSphericalBlend|349|0|11"
  "IntrinsicExp|52|1|3"
  "IntrinsicLn|47|1|0"
  "IntrinsicLog10|48|1|0"
  "IntrinsicLnQuotient|77|2|1"
  "ScaledLnQuotient|60|1|1"
  "TwisterWordInRange|41|0|1"
  "BilinearHeight|69|0|0"
  "SubtractBilinearHeight|74|0|0"
  "ScaleVectorMaxLength|37|0|0"
  "ScaleVectorToLength|42|0|0"
  "ScaleVector|39|0|0"
  "BoxRadiusOnAxis|128|0|0"
  "BoxRadiiOnAxes|121|0|0"
  "ScaleVectorToLengthOf|70|0|0"
  "Multiply|16|0|0"
  "SmallRemainder|27|0|1"
  "VectorLengthZYX|28|0|0")
# This one keeps operands across the call of its fallback, so every call stores and loads a few registers. The others
# jump to a cold function with their own operands (legacy/math/x87/X87Soft*.cpp). A routine that no longer keeps one
# leaves the list.
set(_framed SlerpSphericalBlend)

set(_code "")
set(_symbols "")
if(APPLE_NAMES)
  set(_prefix "_")
endif()
# How `nm -m` names the function at the start of a Mach-O object's code. Between "external" and the name stands what the
# symbol is marked with: a profile makes a routine cold that the recorded games seldom called.
set(_first_function "(^|\n)0+ \\(__TEXT,__text\\) [^\n]*external (\\[[^\n]*\\] )?(_[^\n ]*)\n")
foreach(_marks IN ITEMS "external " "private external [cold func] " "weak private external [no dead strip] [cold func] ")
  set(_planted "0000000000000040 (__TEXT,__text) external _g\n0000000000000000 (__TEXT,__text) ${_marks}__ZN1fEv\n")
  if(NOT _planted MATCHES "${_first_function}" OR NOT CMAKE_MATCH_3 STREQUAL "__ZN1fEv")
    message(FATAL_ERROR "ScfaCheckX87Shape.cmake does not see the first function of an object when nm says '${_marks}'")
  endif()
endforeach()
string(REPLACE "|" ";" OBJECTS "${OBJECTS}")
if(NOT OBJECTS)
  message(FATAL_ERROR "OBJECTS names no object of the software x87")
endif()
foreach(_object IN LISTS OBJECTS)
  # Bitcode begins with its own mark, on Apple's systems with that of a wrapper around it. Its machine code goes from the
  # compiler to the readers through pipes: a test leaves no file.
  file(READ "${_object}" _mark LIMIT 4 HEX)
  set(_make "")
  set(_from "${_object}")
  if(_mark MATCHES "^(4243c0de|dec0170b)$")
    set(_for "")
    if(TARGET)
      set(_for "--target=${TARGET}")
    endif()
    set(_make COMMAND "${COMPILER}" --no-default-config ${_for} -x ir -O2 -ffunction-sections -c "${_object}" -o -)
    set(_from -)
  endif()
  execute_process(${_make} COMMAND "${OBJDUMP}" -d -r --no-show-raw-insn "${_from}"
    OUTPUT_VARIABLE _part ERROR_VARIABLE _error RESULTS_VARIABLE _status)
  execute_process(${_make} COMMAND "${NM}" -m "${_from}" OUTPUT_VARIABLE _names ERROR_QUIET)
  if(NOT _status MATCHES "^0(;0)?$" OR NOT _part MATCHES "Disassembly of section")
    message(FATAL_ERROR "The machine code of ${_object} cannot be read: ${_error}")
  endif()
  string(REPLACE ";" "," _part "${_part}")
  # The disassembler calls the first function of a Mach-O object by the assembler's own label.
  if(APPLE_NAMES AND _names MATCHES "${_first_function}")
    string(REPLACE "\n0000000000000000 <ltmp0>:\n" "\n0000000000000000 <${CMAKE_MATCH_3}>:\n" _part "${_part}")
  endif()
  if(_part MATCHES "<ltmp0>:")
    message(FATAL_ERROR "The first function of ${_object} has no name in what ${NM} -m says, so it is not checked")
  endif()
  string(APPEND _code "${_part}\n")
  string(APPEND _symbols "${_names}\n")
endforeach()

# Sets _symbol to the whole name of the function whose name begins with _mangled, and _body to its code; both to
# nothing when no object has it.
macro(scfa_x87_find_function _mangled)
  set(_symbol "")
  set(_body "")
  if(_code MATCHES "\n[0-9a-f]+ <(${_mangled}[a-zA-Z0-9_]*)>:\n")
    set(_symbol "${CMAKE_MATCH_1}")
    string(FIND "${_code}" "<${_symbol}>:\n" _begin)
    string(SUBSTRING "${_code}" ${_begin} -1 _body)
    string(FIND "${_body}" "\n\n" _end)
    string(SUBSTRING "${_body}" 0 ${_end} _body)
  endif()
endmacro()

# The fallbacks by their marks in the sources.
#
# Sets <out> to the functions of a C++ <text> that are marked gnu::cold and gnu::noinline, in any order.
function(scfa_x87_marked out text)
  string(REGEX REPLACE "//[^\n]*" " " text "${text}")
  string(REGEX REPLACE "/[*]([^*]|[*]+[^*/])*[*]+/" " " text "${text}")
  string(REPLACE "[[" "@<" text "${text}") # a list keeps no item apart that has one bracket alone
  string(REPLACE "]]" ">@" text "${text}")
  string(REGEX REPLACE ">@[ \t\n]*@<" ", " text "${text}") # two lists of marks behind each other are one
  string(REGEX REPLACE "[][;]" " " text "${text}")
  string(REGEX MATCHALL "@<[^>]*>@[^(@{}]*[^a-zA-Z0-9_(@{}][a-zA-Z0-9_]+\\(" marks "${text}")
  list(FILTER marks INCLUDE REGEX "^@<[^>]*gnu::cold[^>]*>@")
  list(FILTER marks INCLUDE REGEX "^@<[^>]*gnu::noinline[^>]*>@")
  list(TRANSFORM marks REPLACE "^.*[^a-zA-Z0-9_]([a-zA-Z0-9_]+)\\($" "\\1")
  set(${out} "${marks}" PARENT_SCOPE)
endfunction()
# Planted: both orders, a mark with a third one, two lists, a comment as the only space, each mark alone, twice and not
# at all, and marks in comments.
scfa_x87_marked(_marked "[[gnu::cold, gnu::noinline]] float A(\n) {}\n[[gnu::noinline, gnu::cold]] double B(int i) { v[i]; }
[[nodiscard, gnu::cold, gnu::noinline]] FloatLanes C(\n);\n[[gnu::cold]] float D();\n[[gnu::cold]] [[gnu::noinline]] float/**/G();
[[gnu::noinline]] float H();\n[[gnu::cold, gnu::cold]] float I();\n[[nodiscard]] float J();\nfloat K();\n// [[gnu::cold, gnu::noinline]] float E(
/** [[gnu::cold, gnu::noinline]] */ float F();\n")
if(NOT _marked STREQUAL "A;B;C;G")
  message(FATAL_ERROR "ScfaCheckX87Shape.cmake reads the marks of the fallbacks wrongly: ${_marked}")
endif()
scfa_glob_pattern(_folder "${CMAKE_CURRENT_LIST_DIR}")
file(GLOB_RECURSE _sources "${_folder}/../src/legacy/math/x87/*.cpp" "${_folder}/../src/legacy/math/x87/*.h")
set(_marked "")
foreach(_source IN LISTS _sources)
  file(READ "${_source}" _text)
  scfa_x87_marked(_marks "${_text}")
  list(APPEND _marked ${_marks})
endforeach()
if(NOT "PowRare" IN_LIST _marked OR NOT "TanfRare" IN_LIST _marked)
  message(FATAL_ERROR "ScfaCheckX87Shape.cmake does not find the marks of the fallbacks in src/legacy/math/x87: ${_marked}")
endif()
message(VERBOSE "Marked as fallbacks: ${_marked}")

# Sets <out> to whether <callee>, a function of an ELF object with the disassembly <code>, is a fallback marked cold. One
# of an unnamed namespace is named by its section. The mark puts it into .text.unlikely, but with a recorded <profile>
# the count goes before the mark: RedoBoxRadii runs once in 500 calls and still millions of times in a game, so it lies
# in .text.hot. Then the mark is looked up in the sources.
function(scfa_x87_is_fallback out callee code profile)
  set(cold OFF)
  if(callee MATCHES "^\\.text\\.unlikely\\." OR code MATCHES "section \\.text\\.unlikely\\.${callee}:")
    set(cold ON)
  elseif(profile)
    foreach(name IN LISTS _marked)
      string(LENGTH "${name}" length)
      if(callee MATCHES "^(\\.text\\.hot\\.)?_ZN2fa3x87(12_GLOBAL__N_1|6detail)${length}${name}[EI]")
        set(cold ON)
      endif()
    endforeach()
  endif()
  set(${out} ${cold} PARENT_SCOPE)
endfunction()

# Planted: <profile>|<whether it is a fallback>|<callee>
foreach(_case IN ITEMS "ON|ON|.text.hot._ZN2fa3x8712_GLOBAL__N_112RedoBoxRadiiEPKf" "ON|OFF|.text.hot._ZN2fa3x8710RedoBoxEPKf"
    "OFF|OFF|.text.hot._ZN2fa3x8712_GLOBAL__N_112RedoBoxRadiiEPKf" "OFF|ON|.text.unlikely._ZN2fa3x8712_GLOBAL__N_17PowRareEdd"
    "ON|OFF|_ZN2fa3x874SinfEf")
  string(REPLACE "|" ";" _case "${_case}")
  list(GET _case 0 _profile)
  list(GET _case 1 _expected)
  list(GET _case 2 _callee)
  scfa_x87_is_fallback(_cold "${_callee}" "" ${_profile})
  if(NOT _cold STREQUAL _expected)
    message(FATAL_ERROR "ScfaCheckX87Shape.cmake says of ${_callee}, profile ${_profile}: a fallback ${_cold}")
  endif()
endforeach()

set(_errors "")
set(_known "")
foreach(_row IN LISTS _routines)
  string(REPLACE "|" ";" _row "${_row}")
  list(GET _row 0 _name)
  list(GET _row 1 _most)
  list(GET _row 2 _most_movk)
  list(GET _row 3 _most_fmov)
  string(LENGTH "${_name}" _length)
  list(APPEND _known "${_name}")
  scfa_x87_find_function("${_prefix}_ZN2fa3x87${_length}${_name}E")
  if(NOT _symbol)
    list(APPEND _errors "${_name}: not in the object: remove its row with the routine")
    continue()
  endif()

  string(REGEX MATCHALL "\n +[0-9a-f]+:[ \t]+[a-z][^\n]*" _instructions "${_body}")
  list(FILTER _instructions EXCLUDE REGEX ":[ \t]+(nop|udf)")
  list(LENGTH _instructions _count)
  if(_count GREATER _most)
    list(APPEND _errors "${_name}: ${_count} instructions, at most ${_most}")
  endif()
  # A common path that moved into the cold function leaves only a jump here, which no limit above sees.
  math(EXPR _least "${_most} / 2")
  if(_count LESS _least)
    list(APPEND _errors "${_name}: ${_count} instructions, at least ${_least}: its common path is elsewhere, so every "
      "call takes the rare one. A routine that became shorter gets a smaller row")
  endif()
  set(_movk ${_instructions})
  list(FILTER _movk INCLUDE REGEX "[ \t]movk[ \t]")
  list(LENGTH _movk _count)
  if(_count GREATER _most_movk)
    list(APPEND _errors
      "${_name}: ${_count} movk, at most ${_most_movk}: load constants (Loaded(), x87/fast/Constants.h)")
  endif()
  set(_fmov ${_instructions})
  list(FILTER _fmov INCLUDE REGEX "[ \t]fmov[ \t]+d[0-9]+, x")
  list(LENGTH _fmov _count)
  if(_count GREATER _most_fmov)
    list(APPEND _errors
      "${_name}: ${_count} fmov from integers, at most ${_most_fmov}: load constants (Loaded(), x87/fast/Constants.h)")
  endif()
  # A frame set up before the first branch is paid by every call; one a rare path sets up for itself is not.
  string(REGEX REPLACE "[ \t](b\\.|cbn?z|tbn?z|ret|bl?[ \t]).*" "" _entry "${_body}")
  if(NOT _name IN_LIST _framed AND _entry MATCHES "[^a-z]sp[^a-z]")
    list(APPEND _errors "${_name}: has a stack frame at its entry: something is kept across a call")
  endif()
  # ELF names the section after the mark; Mach-O marks the symbol cold and keeps one section.
  if(NOT APPLE_NAMES AND NOT _code MATCHES "section \\.text\\.hot\\.${_symbol}:")
    list(APPEND _errors "${_name}: not in the hot section: the hot mark of X87Soft.h is gone")
  endif()

  string(REGEX MATCHALL "(BRANCH26|CALL26|JUMP26)[ \t]+[^\n]*" _calls "${_body}")
  list(TRANSFORM _calls REPLACE "^[A-Z0-9]+[ \t]+" "")
  list(REMOVE_DUPLICATES _calls)
  foreach(_callee IN LISTS _calls)
    if(APPLE_NAMES)
      string(REGEX MATCH "\\[cold func\\] ${_callee}\n" _cold "${_symbols}")
    else()
      scfa_x87_is_fallback(_cold "${_callee}" "${_code}" "${PROFILE}")
    endif()
    if(NOT _cold)
      list(APPEND _errors
        "${_name}: calls ${_callee}: a fast path calls only its fallback, marked [[gnu::cold, gnu::noinline]]")
    endif()
  endforeach()
endforeach()

# The exact logarithm divides once, by a reciprocal: GUARDED(speed) at DivideFraction(), x87/common/WideInt.h. The
# compiler's own 128-bit division would be a call of its runtime. Compilers differ in which of the logarithm's functions
# they keep out of line.
foreach(_name IN ITEMS 5exact11IntrinsicLn 6detail9microcode9TimesLog2 6detail9microcode4Log2)
  scfa_x87_find_function("${_prefix}_ZN2fa3x87${_name}E")
  if(_body MATCHES "(BRANCH26|CALL26|JUMP26)[ \t]+_+u?(div|mod|divmod)ti[34]")
    list(APPEND _errors "${_symbol}: calls the compiler's 128-bit division: use DivideFraction(), x87/common/WideInt.h")
  elseif(NOT _symbol AND _name MATCHES "^5exact")
    list(APPEND _errors "exact::IntrinsicLn: not in the object: name another exact logarithm here")
  endif()
endforeach()

# A new routine needs a row.
string(REGEX MATCHALL "\n[0-9a-f]+ <${_prefix}_ZN2fa3x87[0-9]+[A-Za-z0-9]+E" _public "${_code}")
foreach(_symbol IN LISTS _public)
  string(REGEX MATCH "x87([0-9]+)(.*)$" _ "${_symbol}")
  string(SUBSTRING "${CMAKE_MATCH_2}" 0 ${CMAKE_MATCH_1} _name)
  # A longer name is a nested namespace's (exact, testing), whose mangling has a second length.
  if(_name MATCHES "^[A-Z]" AND NOT _name IN_LIST _known)
    list(APPEND _errors "${_name}: has no row in cmake/ScfaCheckX87Shape.cmake")
  endif()
endforeach()

if(_errors)
  list(REMOVE_DUPLICATES _errors)
  list(JOIN _errors "\n  " _errors)
  message(FATAL_ERROR "The software x87's fast paths lost their shape (${_doc}):\n  ${_errors}\n  in ${OBJECTS}")
endif()
list(LENGTH _routines _count)
message(STATUS "${_count} fast paths of the software x87 have their shape")
