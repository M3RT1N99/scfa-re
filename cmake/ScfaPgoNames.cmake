# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Makes a stored profile (cmake/pgo) apply in every checkout, and stops the configure when it does not.
#
# GUARDED(speed): no name in a stored profile holds a folder of the computer that recorded it.
#   Why: a profile finds a function by its name, and two kinds of names hold the path of their source:
#     - a function that only its own file sees is "<path>;<name>" in a profile. With -static-func-full-module-prefix=false,
#       which scfa_pgo_name_options gives to recording and using alike, <path> is the name of the file alone;
#     - clang-cl puts a digest of the path into each name of an anonymous namespace, ?A0x1937BE35, and has no option
#       against it. The stored profile has ?A0x{src/lua/LuaObject.cpp} there, and each configure puts in the digest that
#       the compiler makes in this checkout.
#     A name that is not found costs no error and no warning: the function is compiled as if nobody had measured it.
#   Evidence: in another folder than the one that recorded, the compiler found nothing for 2,168 of the 10,938 functions
#     that the recorded games ran on Linux and for 2,100 of 10,649 on Windows, 15.3 % and 14.3 % of all counts.
#   Guard: scfa_pgo_profile below, at each configure with a profile.
#   To change it: docs/reference/SWITCHES.md, "A profile applies in every checkout".
#
# To store a profile that was recorded with clang-cl, in the checkout that recorded it:
#   cmake -DSTORE=cmake/pgo/headless-windows-x64.profdata -DPROFDATA=<llvm-profdata> -DRAW="<a.profraw>;<b.profraw>" \
#         -P cmake/ScfaPgoNames.cmake

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")

# At least so many of a hundred source files that the profile names must be in this checkout. One that was renamed or
# deleted loses its counts, as a function that changed does; far fewer means that the names no longer fit.
set(SCFA_PGO_SOURCES_FOUND 80)

# For recording and for using a profile.
function(scfa_pgo_name_options)
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:SHELL:-mllvm -static-func-full-module-prefix=false>")
endfunction()

# ---- XXH3, 64 bits, no seed: the digest that clang-cl makes of a source's path ----
# https://github.com/Cyan4973/xxHash/blob/v0.8.3/doc/xxhash_spec.md#xxh3-algorithm-overview
# Each number of 64 bits is two halves here, <name>l and <name>h: math() has signed numbers of 64 bits, and warns of a
# product or a sum that goes beyond them.

# The default secret, up to where a path of 240 bytes reaches.
string(CONCAT _scfa_xxh3_secret
  "b8fe6c3923a44bbe7c01812cf721ad1cded46de9839097db7240a4a4b7b3671fcb79e64eccc0e578825ad07dccff7221b8084674f743248e"
  "e03590e6813a264c3c2852bb91c300cb88d0658b1b532ea371644897a20df94e3819ef46a9deacd8a8fa763fe39c343ff9dcbbc7c70b4f1d"
  "8a51e04bcdb45931c89f7ec9d9787364eac5ac8334d3ebc3c581a0fffa1363eb")

# Sets <to> to the 8 bytes at <at> of <hex>; the first byte is the lowest.
macro(_scfa_read8 to hex at)
  math(EXPR _from "2 * (${at})")
  string(SUBSTRING "${hex}" ${_from} 16 _eight)
  string(REGEX REPLACE "(..)(..)(..)(..)(..)(..)(..)(..)" "0x\\4\\3\\2\\1;0x\\8\\7\\6\\5" _eight "${_eight}")
  list(GET _eight 0 ${to}l)
  list(GET _eight 1 ${to}h)
endmacro()

# Sets <to> to the product of the halves <a> and <b>.
macro(_scfa_multiply to a b)
  math(EXPR _few "${a} * (${b} & 0xffff)")
  math(EXPR _many "${a} * (${b} >> 16)")
  math(EXPR _few "${_few} + ((${_many} & 0xffff) << 16)")
  math(EXPR ${to}l "${_few} & 0xffffffff")
  math(EXPR ${to}h "(${_many} >> 16) + (${_few} >> 32)")
endmacro()

# Adds to <sum> the mix of the 16 bytes at <at> of <hex> with the secret at <secret>: the two halves of their product of
# 128 bits, one over the other.
macro(_scfa_mix16 sum hex at secret)
  _scfa_read8(_a "${hex}" "${at}")
  _scfa_read8(_b "${hex}" "${at} + 8")
  _scfa_read8(_s "${_scfa_xxh3_secret}" "${secret}")
  _scfa_read8(_t "${_scfa_xxh3_secret}" "${secret} + 8")
  foreach(_half l h)
    math(EXPR _a${_half} "${_a${_half}} ^ ${_s${_half}}")
    math(EXPR _b${_half} "${_b${_half}} ^ ${_t${_half}}")
  endforeach()
  _scfa_multiply(_p ${_al} ${_bl})
  _scfa_multiply(_q ${_al} ${_bh})
  _scfa_multiply(_r ${_ah} ${_bl})
  _scfa_multiply(_s ${_ah} ${_bh})
  math(EXPR _second "${_ph} + ${_ql} + ${_rl}")
  math(EXPR _third "${_sl} + ${_qh} + ${_rh} + (${_second} >> 32)")
  math(EXPR _fourth "(${_sh} + (${_third} >> 32)) & 0xffffffff")
  math(EXPR ${sum}l "${${sum}l} + (${_pl} ^ (${_third} & 0xffffffff))")
  math(EXPR ${sum}h "(${${sum}h} + ((${_second} & 0xffffffff) ^ ${_fourth}) + (${${sum}l} >> 32)) & 0xffffffff")
  math(EXPR ${sum}l "${${sum}l} & 0xffffffff")
endmacro()

macro(_scfa_avalanche value) # times 0x165667919e3779f9
  math(EXPR ${value}l "${${value}l} ^ (${${value}h} >> 5)")
  _scfa_multiply(_p ${${value}l} 0x9e3779f9)
  _scfa_multiply(_q ${${value}l} 0x16566791)
  _scfa_multiply(_r ${${value}h} 0x9e3779f9)
  math(EXPR ${value}h "(${_ph} + ${_ql} + ${_rl}) & 0xffffffff")
  math(EXPR ${value}l "${_pl} ^ ${${value}h}")
endmacro()

# Sets <out> to what clang-cl writes behind ?A0x for a source that it was given as <path>: the low 32 bits of XXH3, in
# capitals and without leading zeros. "" for a path of less than 17 or more than 240 bytes, which take other steps.
function(scfa_pgo_path_digest out path)
  string(HEX "${path}" hex)
  string(LENGTH "${hex}" length)
  math(EXPR length "${length} / 2")
  if(length LESS 17 OR length GREATER 240)
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  math(EXPR suml "${length} * 0x85ebca87") # times the first prime of 64 bits, 0x9e3779b185ebca87
  math(EXPR sumh "(${length} * 0x9e3779b1 + (${suml} >> 32)) & 0xffffffff")
  math(EXPR suml "${suml} & 0xffffffff")
  math(EXPR last "${length} - 16")
  if(length GREATER 128)
    foreach(i RANGE 7)
      _scfa_mix16(sum "${hex}" "16 * ${i}" "16 * ${i}")
    endforeach()
    _scfa_avalanche(sum)
    math(EXPR more "${length} / 16 - 8")
    set(i 0)
    while(i LESS more)
      _scfa_mix16(sum "${hex}" "128 + 16 * ${i}" "16 * ${i} + 3")
      math(EXPR i "${i} + 1")
    endwhile()
    _scfa_mix16(sum "${hex}" "${last}" 119)
  else()
    foreach(i RANGE 3) # from both ends to the middle
      math(EXPR more "32 * ${i}")
      if(i EQUAL 0 OR length GREATER more)
        _scfa_mix16(sum "${hex}" "16 * ${i}" "32 * ${i}")
        _scfa_mix16(sum "${hex}" "${last} - 16 * ${i}" "32 * ${i} + 16")
      endif()
    endforeach()
  endif()
  _scfa_avalanche(sum)
  math(EXPR sum "${suml}" OUTPUT_FORMAT HEXADECIMAL)
  string(SUBSTRING "${sum}" 2 -1 sum)
  string(TOUPPER "${sum}" sum)
  set(${out} "${sum}" PARENT_SCOPE)
endfunction()

# Sets <out> to the digest of <file>, a path from the root of the checkout <root>, as the build gives it to clang-cl.
function(_scfa_pgo_source_digest out root file)
  file(TO_NATIVE_PATH "${root}/${file}" given)
  scfa_pgo_path_digest(digest "${given}")
  set(${out} "${digest}" PARENT_SCOPE)
endfunction()

# Sets <out> to the source files of the checkout <root>, from there on.
function(_scfa_pgo_sources out root)
  scfa_glob_pattern(pattern "${root}")
  file(GLOB_RECURSE sources RELATIVE "${root}" "${pattern}/src/*.c" "${pattern}/src/*.cpp")
  set(${out} "${sources}" PARENT_SCOPE)
endfunction()

# Runs a tool of LLVM, and stops when it fails.
function(_scfa_pgo_run)
  execute_process(COMMAND ${ARGV} RESULT_VARIABLE status OUTPUT_VARIABLE said ERROR_VARIABLE said)
  if(NOT status EQUAL 0)
    list(JOIN ARGV " " command)
    message(FATAL_ERROR "The stored profile cannot be used:\n${command}\n${said}")
  endif()
endfunction()

# ---- The checks ----

# Sets <why> to what is wrong with the names in <text>, a profile as llvm-profdata writes it for people, or to "".
# <sources> are the source files of the checkout, from its root on.
function(scfa_pgo_check_names why text sources)
  set(${why} "" PARENT_SCOPE)
  string(REPLACE ";" "\t" text "${text}") # or a list would break at the end of each file's name
  string(REGEX MATCHALL "\n[^\t\n]+\t" files "\n${text}")
  list(TRANSFORM files REPLACE "[\t\n]" "")
  list(REMOVE_DUPLICATES files)
  set(folders ${files})
  list(FILTER folders INCLUDE REGEX "[/\\\\]")
  if(folders)
    list(LENGTH folders count)
    list(GET folders 0 one)
    set(${why} "it names ${count} source files by their folder, such as ${one}: no other checkout finds their functions" PARENT_SCOPE)
    return()
  endif()
  set(names ${sources})
  list(TRANSFORM names REPLACE "^.*/" "")
  string(REGEX MATCHALL "[?]A0x{[^}\n]+}" anonymous "${text}")
  list(REMOVE_DUPLICATES anonymous)
  list(TRANSFORM anonymous REPLACE "^[?]A0x{(.*)}$" "\\1")
  list(LENGTH files all)
  list(LENGTH anonymous more)
  math(EXPR all "${all} + ${more}")
  list(REMOVE_ITEM files ${names})
  list(REMOVE_ITEM anonymous ${sources})
  list(APPEND files ${anonymous})
  list(LENGTH files gone)
  math(EXPR least "${all} * ${SCFA_PGO_SOURCES_FOUND}")
  math(EXPR found "100 * (${all} - ${gone})")
  if(all EQUAL 0)
    set(${why} "it names no source file: this is no profile of the engine" PARENT_SCOPE)
  elseif(found LESS least)
    list(SUBLIST files 0 5 some)
    list(JOIN some ", " some)
    set(${why} "${gone} of the ${all} source files that it names are not in this checkout, such as ${some}. At least ${SCFA_PGO_SOURCES_FOUND} % have to be" PARENT_SCOPE)
  endif()
endfunction()

# Compiles two functions the way the build does, and stops when their names in a profile are not those that are expected.
# Nothing else tells that a new compiler, or an option that got lost, makes other names.
function(_scfa_pgo_check_compiler folder)
  file(WRITE "${folder}/Probe.cpp" "namespace { __attribute__((noinline)) int Anonymous(int x) { return x % 7 ? x : 2; } }\n"
    "__attribute__((noinline)) static int Local(int x) { return x % 5 ? x : 3; }\nint Both(int x) { return Anonymous(x) + Local(x); }\n")
  file(TO_NATIVE_PATH "${folder}/Probe.cpp" source)
  set(options -fprofile-generate -mllvm -static-func-full-module-prefix=false -mllvm -enable-name-compression=false)
  if(MSVC)
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" --target=${CMAKE_CXX_COMPILER_TARGET} /nologo /O1 ${options} /c "/Fo${folder}/Probe.obj" -- "${source}"
      RESULT_VARIABLE status OUTPUT_VARIABLE said ERROR_VARIABLE said)
    scfa_pgo_path_digest(digest "${source}")
    set(expected "Probe.cpp;?Anonymous@?A0x${digest}@@" "Probe.cpp;?Local@@")
  else()
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -O1 ${options} -c -o "${folder}/Probe.obj" "${source}"
      RESULT_VARIABLE status OUTPUT_VARIABLE said ERROR_VARIABLE said)
    set(expected "Probe.cpp;_ZN12_GLOBAL__N_19Anonymous" "Probe.cpp;_ZL5Local")
  endif()
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "The compiler does not compile for a profile:\n${said}")
  endif()
  file(STRINGS "${folder}/Probe.obj" names REGEX "Probe[.]cpp;")
  set(names "\n${names}")
  string(REPLACE "\\;" ";" names "${names}")
  foreach(file_and_name IN ITEMS 0 1)
    math(EXPR at "2 * ${file_and_name}")
    list(SUBLIST expected ${at} 2 name)
    string(FIND "${names}" "${name}" there)
    if(there LESS 0)
      message(FATAL_ERROR "This compiler calls a function of one file otherwise in a profile than the stored one does. "
        "Expected: ${name}. It wrote: ${names}\nThe stored profile would silently count for less. Bring "
        "cmake/ScfaPgoNames.cmake up to the compiler, or build with a -plain preset.")
    endif()
  endforeach()
endfunction()

# Sets <out> to a profile whose names are those of this checkout, made from the stored <profile>, and stops when it does
# not fit. <profdata> is llvm-profdata of the compiler's LLVM.
function(scfa_pgo_profile out profile profdata)
  file(MD5 "${profile}" id)
  file(MD5 "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" rules)
  set(folder "${CMAKE_BINARY_DIR}/pgo")
  # Its name says what it was made from, and nobody writes to it again: an object in the cache must be of the profile
  # that names it (cmake/ScfaCompile.sh). Only clang-cl has the folder of the checkout in what is made. In the name of
  # the others it would hide from a second checkout each object that the first one put into the cache.
  set(checkout "")
  if(MSVC)
    set(checkout "${PROJECT_SOURCE_DIR}")
  endif()
  string(MD5 made "${id} ${rules} ${CMAKE_CXX_COMPILER} ${CMAKE_CXX_COMPILER_VERSION} ${checkout}")
  set(local "${folder}/profile-${made}.profdata")
  set(${out} "${local}" PARENT_SCOPE)
  if(EXISTS "${local}")
    return()
  endif()
  file(MAKE_DIRECTORY "${folder}")
  _scfa_pgo_check_compiler("${folder}")
  _scfa_pgo_run("${profdata}" merge -text -o "${folder}/profile.proftext" "${profile}")
  file(READ "${folder}/profile.proftext" text)
  _scfa_pgo_sources(sources "${PROJECT_SOURCE_DIR}")
  scfa_pgo_check_names(why "${text}" "${sources}")
  if(why)
    message(FATAL_ERROR "${profile} does not fit this checkout: ${why}. docs/reference/SWITCHES.md, \"A profile applies in every "
      "checkout\", says how to store one that does; a -plain preset builds without.")
  endif()
  string(REGEX MATCHALL "[?]A0x{[^}\n]+}" anonymous "${text}")
  if(anonymous)
    list(REMOVE_DUPLICATES anonymous)
    foreach(name IN LISTS anonymous)
      string(REGEX REPLACE "^[?]A0x{(.*)}$" "\\1" file "${name}")
      _scfa_pgo_source_digest(digest "${PROJECT_SOURCE_DIR}" "${file}")
      if(digest STREQUAL "")
        message(FATAL_ERROR "The path of ${file} has to be 17 to 240 bytes long, or its functions are compiled without a "
          "profile. Move the checkout; a -plain preset builds without one.")
      endif()
      set("SCFA_DIGEST/${file}" "${digest}")
    endforeach()
    # All of them at once. The names are full of @, which string(CONFIGURE) would take for its own.
    string(ASCII 1 at)
    string(REPLACE "@" "${at}" text "${text}")
    string(REGEX REPLACE "[?]A0x{([^}\n]+)}" "?A0x\${SCFA_DIGEST/\\1}" text "${text}")
    string(CONFIGURE "${text}" text)
    string(REPLACE "${at}" "@" text "${text}")
    file(WRITE "${folder}/profile.proftext" "${text}")
    _scfa_pgo_run("${profdata}" merge -o "${local}.new" "${folder}/profile.proftext")
  else()
    file(COPY_FILE "${profile}" "${local}.new")
  endif()
  file(REMOVE "${folder}/profile.proftext")
  file(MD5 "${profile}" now)
  if(NOT now STREQUAL id)
    message(FATAL_ERROR "${profile} was changed while the build made its own from it. Configure again.")
  endif()
  file(CHMOD "${local}.new" PERMISSIONS OWNER_READ GROUP_READ WORLD_READ)
  file(RENAME "${local}.new" "${local}")
endfunction()

# ---- To store a profile ----

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE AND STORE)
  cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH root)
  set(text_file "${STORE}.proftext")
  # -sparse leaves out what no game ran. With a count of zero the compiler would take it for cold code and make it small
  # and slow, among it what only the game client runs.
  _scfa_pgo_run("${PROFDATA}" merge -sparse -text -o "${text_file}" ${RAW})
  file(READ "${text_file}" text)
  _scfa_pgo_sources(sources "${root}")
  string(REGEX MATCHALL "[?]A0x[0-9A-F]+" digests "${text}")
  if(digests)
    list(REMOVE_DUPLICATES digests)
    foreach(file IN LISTS sources)
      _scfa_pgo_source_digest(digest "${root}" "${file}")
      if("?A0x${digest}" IN_LIST digests)
        list(REMOVE_ITEM digests "?A0x${digest}")
        set("SCFA_FILE/${digest}" "{${file}}")
      endif()
    endforeach()
    if(digests)
      message(FATAL_ERROR "No source of ${root} has the digests ${digests}: store the profile in the checkout that recorded it")
    endif()
    string(ASCII 1 at)
    string(REPLACE "@" "${at}" text "${text}")
    string(REGEX REPLACE "[?]A0x([0-9A-F]+)" "?A0x\${SCFA_FILE/\\1}" text "${text}")
    string(CONFIGURE "${text}" text)
    string(REPLACE "${at}" "@" text "${text}")
  endif()
  scfa_pgo_check_names(why "${text}" "${sources}")
  if(why)
    message(FATAL_ERROR "This profile does not fit ${root}: ${why}")
  endif()
  file(WRITE "${text_file}" "${text}")
  # In the format of the release before. The compiler of the NDK takes the profile of macOS and is older than ours, and it
  # refuses a newer format ("unsupported instrumentation profile format version"). The counts are the same in both.
  # Guard: the job `android` of the workflow build-settings configures Android with the stored profile.
  # https://github.com/llvm/llvm-project/blob/main/llvm/tools/llvm-profdata/llvm-profdata.cpp, DoWritePrevVersion
  _scfa_pgo_run("${PROFDATA}" merge --write-prev-version -o "${STORE}" "${text_file}")
  file(REMOVE "${text_file}")
endif()
