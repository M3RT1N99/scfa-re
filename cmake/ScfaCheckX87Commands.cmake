# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Fails when the software x87 (legacy/math/x87) is not compiled as cmake/settings says, by cmake/ScfaCodegen.cmake and
# cmake/ScfaX87Codegen.cmake. Every build that compiles it runs this first (cmake/ScfaX87Codegen.cmake), as an
# option for one platform or preset is in no other build's command. Its rules:
# - Its files have each option of the list below, and no later option cancels one. The list repeats
#   rows FOR x87 of cmake/settings on purpose: an option removed there is missed here.
# - They have no other option, and the options are in their order.
# - They have the processor options of every other file, so that link-time optimization can inline them.
# - Each option is set in a file whose change starts the comparison with Intel.
# - Each file is compiled once, so the object that is compared is the one the simulation runs.
# - No file that contains the software's code has an option that may change a stored bit.
#
#   cmake -DROOT=<sources> -DBUILD=<build folder> -DPLATFORM=<Apple|Android|Linux> -DARCH=<arm64|x86_64>
#         -DCONFIG=<configuration> -DMULTI_CONFIG=<bool> -P ScfaCheckX87Commands.cmake

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
set(_doc "docs/development/X87_MATH.md, Compiler settings")
set(_commands "${BUILD}/compile_commands.json")
if(NOT EXISTS "${_commands}")
  message(FATAL_ERROR "No ${_commands}: CMAKE_EXPORT_COMPILE_COMMANDS is off, so the options of the software x87 "
    "cannot be checked (${_doc})")
endif()

# <option>|<why it is there>
set(_wanted
  "-fno-math-errno|a square root stays one instruction, without a call for errno"
  "-falign-functions=64|each routine starts on a cache line"
  "-falign-loops=32|each loop starts on a fetch boundary"
  "-funroll-loops|the exact model's loops are unrolled"
  "-fvisibility=hidden|calls between the routines stay direct"
  "-fno-stack-protector|no canary is stored and compared in each call"
  "-ftrivial-auto-var-init=uninitialized|no local is filled before it is set"
  "-inline-threshold=5000|the exact model is compiled in few functions")
if(NOT CONFIG STREQUAL "Debug")
  list(APPEND _wanted "-O3|the kernels get the compiler's highest level")
endif()
if(CONFIG STREQUAL "Release")
  list(APPEND _wanted "-gline-tables-only|a profiler tells the inlined kernels apart")
endif()
if(ARCH STREQUAL "arm64")
  list(APPEND _wanted "-mno-outline|no shared instruction sequence becomes a call in a fast path")
endif()
if(NOT PLATFORM STREQUAL "Apple")
  list(APPEND _wanted "-fno-semantic-interposition|the file's functions can be inlined into each other")
  if(ARCH STREQUAL "x86_64")
    list(APPEND _wanted "-fno-plt|the compiler runtime is called without a jump in between")
  endif()
endif()

# The software's files. X87SoftTesting.cpp is the routines too: it holds the exact model for the tests and tools.
set(_library X87SoftAngles.cpp X87SoftArithmetic.cpp X87SoftLogExp.cpp X87SoftTrig.cpp)
set(_software ${_library} X87SoftTesting.cpp)
# Options that may change a stored bit, or that need a newer processor than the build supports.
string(CONCAT _forbidden "-ffast-math|-Ofast|-funsafe-math-optimizations|-fassociative-math|-freciprocal-math"
  "|-ffinite-math-only|-fno-honor-(nans|infinities)|-fno-signed-zeros|-fapprox-func|-frounding-math"
  "|-fdenormal-(fp-)?math(-f32)?=.*|-mdaz-ftz|-m(arch|cpu|tune)=native|-mfma4?|-march=(haswell|x86-64-v[34])"
  "|-ffp-model=(fast|aggressive)|-ffp-contract=(on|fast.*)|-ffp-eval-method=.*|-mrecip.*")

set(_errors "")
macro(add_error)
  string(CONCAT _text ${ARGN})
  list(APPEND _errors "${_text}")
endmacro()

# The words of a line of compile_commands.json that holds a command. The line is JSON, and its value is quoted for the
# shell where a path has a space. string(JSON) reads the line alone: in the whole file each access parses thousands of
# commands.
function(command_words _line _result)
  string(REGEX REPLACE ",[ \t]*$" "" _line "${_line}")
  string(JSON _command GET "{${_line}}" command)
  separate_arguments(_words NATIVE_COMMAND "${_command}")
  set(${_result} "${_words}" PARENT_SCOPE)
endfunction()

# The word behind an option of a command.
function(word_after _option _result)
  list(FIND ARGN "${_option}" _at)
  math(EXPR _at "${_at} + 1")
  list(GET ARGN ${_at} _word)
  set(${_result} "${_word}" PARENT_SCOPE)
endfunction()

# The options of a command that can change a result, in order. Any option counts, also a new or unusual one (-Xclang,
# -mllvm, --param), except those known to say what is built, where the code is placed, how it is reported or how it is
# instrumented. A definition counts too, since it can give a builtin another meaning. The known ones stand last: the
# software reads the first two, which have the values it is checked with, and none of the others.
function(numeric_options _result)
  set(_words "${ARGN}")
  foreach(_pair IN ITEMS
      "-include;platform/PlatformDefines.h" # the software's own, set in cmake/ScfaX87.cmake
      "-Xclang;-fno-pch-timestamp" # ccache needs it: https://ccache.dev/manual/latest.html#_precompiled_headers
      "-mllvm;-static-func-full-module-prefix=false") # what a profile calls a static function (cmake/ScfaPgoNames.cmake)
    string(REPLACE ";${_pair};" ";" _words ";${_words};")
  endforeach()
  list(REMOVE_ITEM _words "" "-I${ROOT}/src")
  list(FILTER _words INCLUDE REGEX "^[-@]")
  set(_harmless
    "-(c|o|arch|isysroot)$" "-g" "-W([^ap]|[ap][^,])" "-std(lib)?=" "--(target|sysroot)=" "--no-default-config$"
    "-mmacosx-version-min" "-no-canonical-prefixes" "-pthread" "-f(function|data)-sections" "-f(PI|pi)"
    "-f(color|diagnostics|(cs-)?profile|coverage)-" "-fno-pch-timestamp" "-flto" "-fsplit-lto-unit"
    "-fwhole-program-vtables" "-fvisibility" "-fsanitize" "-fno-omit-frame-pointer"
    "-fno-optimize-sibling-calls" "-fstack-protector" "-funwind-tables"
    "-ffile-(prefix-map|compilation-dir)=" "-U__(DATE|TIME|TIMESTAMP)__$" # names of files and times, no numbers
    "-(frewrite-includes|fpch-preprocess)$" # for ccache, which preprocesses with them
    "-DSCFA_(SOFT_X87|NATIVE_DIALECT)=1$" "-DCMAKE_INTDIR="
    "-D(NDEBUG|ANDROID|_FORTIFY_SOURCE=[0-9]|_ITERATOR_DEBUG_LEVEL=0|LUAPLUS_LIB|LUA_NUMBER=float|gpg=scfa)$"
    "-DGPG_(ASSERT|NONVIRTUAL_DESTROY|PREREGISTER_INIT|UNREACHABLE)=SCFA_[A-Z_]+$"
    "-DSCFA_(FLOWFIELD_PATHING|SERVER_MODE|COVERAGE_PROFILE)=1$" "-DSCFA_PGO_PROFILE_ID=[0-9a-f]+$")
  list(JOIN _harmless "|" _harmless)
  list(FILTER _words EXCLUDE REGEX "^(${_harmless})")
  set(${_result} "${_words}" PARENT_SCOPE)
endfunction()

# The list above lets none of these through. The first one makes RoundToInt(2.5f) 3 instead of 2.
foreach(_planted IN ITEMS "-D__builtin_nearbyintf=__builtin_roundf" "-DSCFA_SOFT_X87=0" "-DNDEBUGGING" "-Dscfa=gpg"
    "-D" "-U__ARM_FEATURE_FMA" "-O3" "-ffast-math")
  numeric_options(_seen clang++ -DNDEBUG "${_planted}" -c)
  if(NOT _seen STREQUAL _planted)
    message(FATAL_ERROR "numeric_options takes ${_planted} for an option that changes no result")
  endif()
endforeach()

# What the two files set, in the order of a command. A multi-configuration generator writes no such lists, as they would
# differ between its configurations.
if(NOT MULTI_CONFIG)
  file(STRINGS "${BUILD}/codegen-CXX.txt" _shared)
  file(STRINGS "${BUILD}/codegen-x87.txt" _own)
  numeric_options(_set ${_shared} ${_own})
  list(FILTER _own INCLUDE REGEX "^-m(arch|cpu|tune)=")
  if(_own)
    add_error("cmake/settings, FOR x87: '${_own}' is for the software alone. Link-time optimization inlines a "
      "function only into one with the same processor options, so every routine would stay a call. Set it for all "
      "files (cmake/ScfaCodegen.cmake)")
  endif()
endif()

list(JOIN _software "|" _kernels)
string(REPLACE "." "\\." _kernels "${_kernels}")
# The kernels are compiled as part of these files alone (cmake/ScfaCheckX87Layers.cmake).
string(APPEND _kernels "|x87_soft/[^/ ]*\\.cpp|x87-oracle/[^/ ]*\\.cpp")
file(STRINGS "${_commands}" _lines REGEX "\"command\": .*(${_kernels})")
set(_compiled "")
foreach(_line IN LISTS _lines)
  command_words("${_line}" _words)
  word_after(-c _source ${_words})
  word_after(-o _output ${_words})
  if(NOT _source MATCHES "/(${_kernels})$")
    continue()
  endif()
  # A multi-configuration generator lists the command of every configuration and names each in this definition.
  if(MULTI_CONFIG AND NOT "-DCMAKE_INTDIR=\"${CONFIG}\"" IN_LIST _words)
    continue()
  endif()

  # -ffp-contract is decided by the last of itself and -ffp-model, which sets it too.
  set(_contract "")
  foreach(_option IN LISTS _words)
    if(_option MATCHES "^-ffp-(contract|model)=")
      set(_contract "${_option}")
    endif()
    # The exact `-ffp-contract=on` of -ffp-model=precise may come first, never last.
    if(_option MATCHES "^(${_forbidden})$" AND NOT _option MATCHES "^-ffp-contract=")
      add_error("${_output}: ${_option} may change the stored bits or need a newer processor")
    endif()
  endforeach()
  if(NOT _contract STREQUAL "-ffp-contract=off")
    add_error("${_output}: -ffp-contract=off is not the last word ('${_contract}' is): a fused multiply-add the "
      "kernels did not ask for changes the stored bits")
  endif()
  get_filename_component(_file "${_source}" NAME)
  if(NOT _file IN_LIST _software)
    continue()
  endif()

  foreach(_entry IN LISTS _wanted)
    string(REGEX MATCH "^([^|]*)\\|(.*)$" _ "${_entry}")
    set(_want "${CMAKE_MATCH_1}")
    set(_why "${CMAKE_MATCH_2}")
    # The option's family: -fno-x, -fx and -fx=value cancel each other, as the levels of -O and -g do.
    if(_want MATCHES "^-(O|g)")
      set(_family "-${CMAKE_MATCH_1}.*")
    else()
      string(REGEX REPLACE "^-([fm]?)(no-)?([^=]*).*$" "-\\1(no-)?\\3(=.*)?" _family "${_want}")
    endif()
    set(_last "")
    foreach(_option IN LISTS _words)
      if(_option MATCHES "^${_family}$")
        set(_last "${_option}")
      endif()
    endforeach()
    if(_last STREQUAL "")
      add_error("${_output}: ${_want} is missing: ${_why}")
    elseif(NOT _last STREQUAL _want)
      add_error("${_output}: a later ${_last} cancels ${_want}: ${_why}")
    endif()
  endforeach()
  if(NOT _file IN_LIST _library)
    continue()
  endif()

  if(_output MATCHES "/scfa_x87_soft\\.dir/")
    list(APPEND _compiled "${_file}")
    # The list above is not enough: it cannot name every option there is.
    numeric_options(_used ${_words})
    if(NOT MULTI_CONFIG AND NOT _used STREQUAL _set)
      set(_more ${_used})
      list(REMOVE_ITEM _more ${_set})
      set(_less ${_set})
      list(REMOVE_ITEM _less ${_used})
      list(FILTER _used EXCLUDE REGEX "^-fno-builtin-")
      foreach(_options IN ITEMS _more _less _used)
        list(JOIN ${_options} " " ${_options})
      endforeach()
      add_error("${_output}: not the options that cmake/settings has for every file and for x87, in their "
        "order. Added: '${_more}'. Missing: '${_less}'. In the command: '${_used}'. Set an option in a row there: "
        "a change there starts the comparison with Intel (.github/workflows/x87-reference.yml)")
    endif()
  elseif(NOT _output MATCHES "/scfa_x87_thinlto_tests\\.dir/") # a test of link-time optimization, with its own objects
    add_error("${_output}: a second object of ${_file} would run unchecked: link scfa_x87_soft")
  endif()
endforeach()
foreach(_file IN LISTS _library)
  set(_objects ${_compiled})
  list(FILTER _objects INCLUDE REGEX "^${_file}$")
  list(LENGTH _objects _count)
  if(NOT _count EQUAL 1)
    add_error("${_count} commands compile ${_file} for scfa_x87_soft, not 1")
  endif()
endforeach()

# An option set before cmake/ScfaCodegen.cmake is read is in its list too, so a file that starts the comparison must
# name each. The -fno-builtin-* ones are formed there from the list of calls.
if(NOT MULTI_CONFIG)
  file(STRINGS "${BUILD}/x87-inputs.txt" _files REGEX "\\.cmake$")
  set(_named "")
  foreach(_file IN LISTS _files)
    file(READ "${_file}" _text)
    string(REGEX REPLACE "#[^\n]*" "" _text "${_text}")
    string(REGEX MATCHALL "[^][\"();:<>, \t\r\n]+" _words "${_text}")
    list(APPEND _named ${_words})
  endforeach()
  list(FILTER _set EXCLUDE REGEX "^-fno-builtin-")
  if(NOT _set)
    add_error("codegen-CXX.txt and codegen-x87.txt name no option, so none was compared")
  endif()
  list(REMOVE_ITEM _set ${_named})
  if(_set)
    list(JOIN _set " " _set)
    add_error("'${_set}' comes from a file that does not start the comparison with Intel "
      "(.github/workflows/x87-reference.yml): set it in a row of cmake/settings")
  endif()
endif()

# SCFA_SOFT_X87 marks every file that sees X87MathSoft.h, whose sum of squares is compiled into its callers. The
# header's own pragma beats -ffp-contract=on, not =fast, which acts after the pragmas.
file(STRINGS "${_commands}" _lines REGEX "\"command\": .*-DSCFA_SOFT_X87=1")
# The contract has its own check below: `on` may come first, never last.
string(REPLACE "|-ffp-contract=(on|fast.*)" "" _unsafe "${_forbidden}")
set(_unsafe "[ \"=](${_unsafe})([ \"]|$)")
foreach(_planted IN ITEMS -funsafe-math-optimizations -ffast-math -mfma -march=haswell -ffp-model=fast
    -Xclang=-ffast-math)
  if(NOT " clang++ ${_planted} -c" MATCHES "${_unsafe}")
    message(FATAL_ERROR "The check of the callers' options does not see ${_planted}")
  endif()
endforeach()
# What -Xclang hands on takes effect after every other option, wherever it stands, and has names of its own, such as
# -menable-no-nans. So only what the precompiled header needs may be handed on.
function(handed_on _result _line)
  string(REGEX REPLACE " -Xclang (-emit-pch|-fno-pch-timestamp|-include(-pch)? -Xclang [^- ][^ ]*)" "" _line "${_line}")
  string(REGEX MATCH "-Xclang[ =][^ ]*" _rest "${_line}")
  set(${_result} "${_rest}" PARENT_SCOPE)
endfunction()
handed_on(_rest " -Xclang -include-pch -Xclang /a/cmake_pch.hxx.pch -Xclang -include -Xclang /a/cmake_pch.hxx -c")
if(_rest)
  message(FATAL_ERROR "The check of the callers' options refuses a precompiled header: ${_rest}")
endif()
foreach(_planted IN ITEMS "-Xclang -menable-no-nans" -Xclang=-ffp-contract=fast "-Xclang -ffp-contract=fast"
    "-Xclang -include -Xclang -menable-no-nans" "-Xclang -emit-pch -Xclang -ffast-math")
  handed_on(_rest " ${_planted} -c")
  if(NOT _rest)
    message(FATAL_ERROR "The check of the callers' options does not see ${_planted}")
  endif()
endforeach()
foreach(_line IN LISTS _lines)
  handed_on(_rest "${_line}")
  if(_rest)
    string(REGEX MATCH "-o [^ ]*" _output "${_line}")
    add_error("${_output}: ${_rest} goes past every other option, so it may change the stored bits of the software "
      "x87's inline code")
  endif()
  if(_line MATCHES "${_unsafe}")
    set(_option "${CMAKE_MATCH_1}")
    string(REGEX MATCH "-o [^ ]*" _output "${_line}")
    add_error("${_output}: ${_option} may change the stored bits of the software x87's inline code, or need a newer "
      "processor")
  endif()
  if(NOT _line MATCHES "-ffp-contract=off" OR _line MATCHES "-ffp-contract=off.* -ffp-(contract=(on|fast)|model=)")
    string(REGEX MATCH "-o [^ ]*" _output "${_line}")
    add_error("${_output}: -ffp-contract=off is missing or not the last word: the software x87's inline code would "
      "fuse, which changes the stored bits")
  endif()
endforeach()

if(_errors)
  list(JOIN _errors "\n  " _errors)
  message(FATAL_ERROR "The software x87 is not compiled as its settings say (${_doc}):\n  ${_errors}")
endif()
list(LENGTH _compiled _compiled)
message(STATUS "${_compiled} commands compile the software x87 with its options")
