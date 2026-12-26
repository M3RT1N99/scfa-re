# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Fails when a header of the software x87 loses a mark its speed or its bits rest on. Which files may include which:
# https://github.com/Draiget/scfa-re/blob/master/cmake/gates/X87Includes.h
#
#   cmake -DROOT=<source tree> -P ScfaCheckX87Layers.cmake

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
scfa_glob_pattern(_root "${ROOT}")
set(_doc "docs/development/X87_MATH.md, Compiler settings")
set(_math "${ROOT}/src/legacy/math")
set(_errors "")

# --- Marks --------------------------------------------------------------------------------
file(GLOB_RECURSE _headers "${_root}/src/legacy/math/x87/*.h")
file(GLOB _entries "${_root}/src/legacy/math/x87/*.cpp")
foreach(_header IN LISTS _headers)
  file(READ "${_header}" _text)
  file(RELATIVE_PATH _name "${_math}" "${_header}")
  if(NOT _text MATCHES "\n#pragma clang fp contract\\(off\\)\n")
    list(APPEND _errors "${_name}: has no '#pragma clang fp contract(off)': in a file with other options its products "
      "and sums fuse, which changes the stored bits")
  endif()
endforeach()
foreach(_file IN LISTS _headers _entries ITEMS "${_math}/X87Soft.h" "${_math}/X87MathSoft.h")
  file(STRINGS "${_file}" _flags REGEX "fpsr|FPSR|mxcsr|MXCSR|fetestexcept|_mm_getcsr|__arm_rsr|__builtin_readflm|<c?fenv")
  if(_flags)
    get_filename_component(_name "${_file}" NAME)
    list(APPEND _errors "${_name}: reads the processor's floating-point flags: the compiler may fold or move the "
      "operation that sets one, which changes the stored bits. Take the exactness from the values, as TwoSum does")
  endif()
endforeach()

file(READ "${_math}/X87Soft.h" _public)
string(FIND "${_public}" "\n#pragma clang attribute push(__attribute__((hot)), apply_to = function)\n" _push)
string(FIND "${_public}" "\n#pragma clang attribute pop\n" _pop)
string(FIND "${_public}" ") noexcept;" _first)
string(FIND "${_public}" "namespace testing" _testing)
if(_push EQUAL -1 OR _pop EQUAL -1 OR _push GREATER _first OR _pop LESS _push OR _testing LESS _pop)
  list(APPEND _errors "X87Soft.h: the routines are not all between the hot mark ('#pragma clang attribute push') and "
    "its pop: they would lie among the exact model's code")
else()
  string(SUBSTRING "${_public}" ${_pop} -1 _after)
  string(REGEX REPLACE "namespace testing.*" "" _after "${_after}")
  if(_after MATCHES "noexcept")
    list(APPEND _errors "X87Soft.h: a routine is declared after the hot mark's pop")
  endif()
endif()

# --- The way from the engine --------------------------------------------------------------------
file(READ "${_math}/X87MathSoft.h" _forwards)
file(STRINGS "${_math}/X87Math.h" _included REGEX "#include \"legacy/math/X87MathSoft\\.h\"")
if(NOT _included)
  list(APPEND _errors "X87Math.h: does not include X87MathSoft.h, so each call takes two more")
endif()
if(_forwards MATCHES "[^/] [*] [a-z]" AND NOT _forwards MATCHES "\n#pragma clang fp contract\\(off\\)\n")
  list(APPEND _errors "X87MathSoft.h: multiplies without '#pragma clang fp contract(off)': in a caller with other "
    "options the sum fuses, which changes the stored bits")
endif()
# X87Math.cpp has the domain's bounds before the inverse angles and the power.
set(_dispatched Acos Asin Pow Acosf Asinf)
string(REGEX REPLACE "namespace testing.*" "" _public "${_public}")
string(REGEX MATCHALL "[A-Z][A-Za-z0-9]+\\([^()]*\\) noexcept" _routines "${_public}")
foreach(_routine IN LISTS _routines)
  string(REGEX REPLACE "\\(.*" "" _routine "${_routine}")
  string(FIND "${_forwards}" "x87::${_routine}(" _at)
  file(STRINGS "${_math}/X87Math.h" _direct REGEX "x87::${_routine}\\(")
  if(_at EQUAL -1 AND NOT _direct AND NOT _routine IN_LIST _dispatched)
    list(APPEND _errors "${_routine}: X87MathSoft.h does not forward to it, so its callers take two more calls")
  endif()
endforeach()

if(_errors)
  list(JOIN _errors "\n  " _errors)
  message(FATAL_ERROR "The layers of the software x87 (${_doc}):\n  ${_errors}")
endif()
message(STATUS "The software x87's files have their marks")
