# Added in our engine implementation (issue #215): the git commit the engine is built from,
# compiled into the executable (scfa/core/diagnostics/BuildInfo.h).
#
# scfa_build_info(<target>) adds the build step scfa_build_info, which runs on every
# build and writes ${CMAKE_BINARY_DIR}/generated/faf/BuildInfoGenerated.h only
# when a value changed: a new commit or a local edit shows without reconfiguring,
# and an unchanged tree recompiles nothing. BuildInfo.cpp includes the header, and so does
# the exe's version resource (src/moho/app/MohoVersion.rc, issue #314).
# The same step writes faf/EngineSwitchesGenerated.h, the switch names in docs/reference/SWITCHES.md
# (DesyncRecorder.cpp).
#
# The same file is the step's script (cmake -P), which reads git and writes the
# header.

include("${CMAKE_CURRENT_LIST_DIR}/ScfaPolicy.cmake" NO_POLICY_SCOPE)

include("${CMAKE_CURRENT_LIST_DIR}/ScfaGlob.cmake")
if(CMAKE_SCRIPT_MODE_FILE)
  # --- Script mode: SCFA_SOURCE_DIR, SCFA_OUT, SCFA_ARCH, SCFA_CONFIG, SCFA_DEVELOPMENT ----
  set(_commit "unknown")
  set(_short "unknown")
  set(_describe "unknown")
  set(_branch "unknown")
  set(_dirty 0)

  include("${CMAKE_CURRENT_LIST_DIR}/ScfaGitVariables.cmake")
  find_program(_git git)
  if(_git)
    execute_process(COMMAND "${_git}" -C "${SCFA_SOURCE_DIR}" rev-parse HEAD
      OUTPUT_VARIABLE _out RESULT_VARIABLE _rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(_rc EQUAL 0 AND _out)
      set(_commit "${_out}")
      string(SUBSTRING "${_commit}" 0 7 _short)

      # Local edits to tracked files make the build "-dirty"; untracked files and the pinned
      # dependency submodules don't. A status that fails can't prove the tree clean, so it
      # counts as dirty (a worktree whose submodule folders link elsewhere fails here).
      execute_process(COMMAND "${_git}" -C "${SCFA_SOURCE_DIR}" status --porcelain --untracked-files=no --ignore-submodules=all
        OUTPUT_VARIABLE _out RESULT_VARIABLE _rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
      if(NOT _rc EQUAL 0 OR _out)
        set(_dirty 1)
      endif()

      # A commit that has a tag is that tag, a nightly's too. Others count from the last release,
      # not from a nightly: tools/release/README.md.
      execute_process(COMMAND "${_git}" -C "${SCFA_SOURCE_DIR}" describe --tags --exact-match
        OUTPUT_VARIABLE _out RESULT_VARIABLE _rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
      if(NOT _rc EQUAL 0)
        execute_process(COMMAND "${_git}" -C "${SCFA_SOURCE_DIR}" describe --tags --abbrev=7 --exclude=*-nightly*
          OUTPUT_VARIABLE _out RESULT_VARIABLE _rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
      endif()
      if(_rc EQUAL 0 AND _out AND _dirty)
        set(_describe "${_out}-dirty")
      elseif(_rc EQUAL 0 AND _out)
        set(_describe "${_out}")
      elseif(_dirty)
        set(_describe "${_short}-dirty")
      else()
        set(_describe "${_short}")
      endif()

      # A clean build of a commit tagged as a release or nightly (2026.11.001, 2026.11.002-nightly)
      # goes by that tag, a release before a nightly, the highest number among releases. Old
      # tags such as v1.1.2 and 2026.05.11.001-nightly don't count: tools/release/README.md.
      # A build for development (SCFA_DEVELOPMENT) is no release on any commit: as one, the game on Windows would take
      # the data that it carries instead of the folder where somebody edits it (BuildIsRelease, StartupHelpers.cpp).
      if(NOT _dirty AND NOT SCFA_DEVELOPMENT)
        execute_process(COMMAND "${_git}" -C "${SCFA_SOURCE_DIR}" tag --points-at HEAD --sort=version:refname
          OUTPUT_VARIABLE _out RESULT_VARIABLE _rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(_rc EQUAL 0 AND _out)
          string(REPLACE "\n" ";" _tags "${_out}")
          foreach(_tag IN LISTS _tags)
            if(_tag MATCHES "^[0-9][0-9][0-9][0-9]\\.[0-9][0-9]\\.[0-9]+$")
              set(_version "${_tag}")
            elseif(NOT _version AND _tag MATCHES "^[0-9][0-9][0-9][0-9]\\.[0-9][0-9]\\.[0-9]+-nightly$")
              set(_version "${_tag}")
            endif()
          endforeach()
          # A nightly built from a release's commit: the tag this build is for (SCFA_EXPECT_VERSION), when it's there.
          list(FIND _tags "${SCFA_EXPECT_VERSION}" _at)
          if(_version AND NOT _at EQUAL -1)
            set(_version "${SCFA_EXPECT_VERSION}")
          endif()
        endif()
        if(_version)
          set(_describe "${_version}")
        endif()
      endif()

      # Any other build goes by the newest release or nightly number in its history, then its
      # commit: 2026.11.007-550a314 for a build made after 2026.11.007-nightly. The old
      # 2026.05.11.001-nightly form has four numbers and is left out.
      if(NOT _version)
        execute_process(COMMAND "${_git}" -C "${SCFA_SOURCE_DIR}" describe --tags --abbrev=0
            "--match=[0-9][0-9][0-9][0-9].[0-9][0-9].[0-9]*" "--exclude=*.*.*.*"
          OUTPUT_VARIABLE _out RESULT_VARIABLE _rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(_rc EQUAL 0 AND _out MATCHES "^([0-9][0-9][0-9][0-9]\\.[0-9][0-9]\\.[0-9]+)(-nightly)?$")
          set(_base "${CMAKE_MATCH_1}")
        endif()
      endif()

      execute_process(COMMAND "${_git}" -C "${SCFA_SOURCE_DIR}" branch --show-current
        OUTPUT_VARIABLE _out RESULT_VARIABLE _rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
      if(_rc EQUAL 0 AND _out)
        set(_branch "${_out}")
      else()
        set(_branch "detached")
        # The pull requests of a build that `scfa ... with <pull requests>` made, from its commit (cmake/launch/with.cmake).
        execute_process(COMMAND "${_git}" -C "${SCFA_SOURCE_DIR}" show --no-patch "--format=%ae %s" HEAD
          OUTPUT_VARIABLE _out RESULT_VARIABLE _rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(_rc EQUAL 0 AND _out MATCHES "^scfa-re@localhost scfa (with [0-9 ]+ on [0-9a-f]+)$")
          set(_branch "${CMAKE_MATCH_1}")
        endif()
      endif()
    endif()
  endif()

  # What the label shown to players calls this build.
  if(_version)
    set(_shown "${_version}")
  elseif(_base)
    set(_shown "${_base}-${_short}")
  else()
    set(_shown "${_short}")
  endif()
  if(_dirty)
    string(APPEND _shown "-dirty")
  endif()

  # A release build names the version it must come out as (SCFA_EXPECT_VERSION): anything else, such as
  # "2026.11.016-51b37d2-dirty" for a checkout with local edits, stops the build (issue #525).
  if(SCFA_EXPECT_VERSION AND NOT _shown STREQUAL SCFA_EXPECT_VERSION)
    set(_edits "")
    if(_git)
      execute_process(COMMAND "${_git}" -C "${SCFA_SOURCE_DIR}" status --short --untracked-files=no --ignore-submodules=all
        OUTPUT_VARIABLE _edits ERROR_VARIABLE _edits)
    endif()
    message(FATAL_ERROR "SCFA_EXPECT_VERSION is ${SCFA_EXPECT_VERSION}, but this build is ${_shown}. Tracked files with local edits:
${_edits}")
  endif()

  # The tag as the version resource's numbers (src/moho/app/MohoVersion.rc): 2026.11.001 and
  # 2026.11.001-nightly are 2026,11,1,0. Builds without such a tag are 0,0,0,0.
  set(_numbers "0,0,0,0")
  if(_version MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)")
    math(EXPR _year "${CMAKE_MATCH_1}")
    math(EXPR _month "${CMAKE_MATCH_2}")
    math(EXPR _build "${CMAKE_MATCH_3}")
    set(_numbers "${_year},${_month},${_build},0")
  endif()

  set(_text "// Generated by cmake/ScfaBuildInfo.cmake on every build; do not edit.\n#pragma once\n\n")
  string(APPEND _text "#define SCFA_BUILD_COMMIT \"${_commit}\"\n")
  string(APPEND _text "#define SCFA_BUILD_COMMIT_SHORT \"${_short}\"\n")
  string(APPEND _text "#define SCFA_BUILD_SHOWN \"${_shown}\"\n")
  string(APPEND _text "#define SCFA_BUILD_VERSION_NUMBERS ${_numbers}\n")
  string(APPEND _text "#define SCFA_BUILD_DESCRIBE \"${_describe}\"\n")
  string(APPEND _text "#define SCFA_BUILD_BRANCH \"${_branch}\"\n")
  string(APPEND _text "#define SCFA_BUILD_DIRTY ${_dirty}\n")
  string(APPEND _text "#define SCFA_BUILD_ARCH \"${SCFA_ARCH}\"\n")
  string(APPEND _text "#define SCFA_BUILD_CONFIG \"${SCFA_CONFIG}\"\n")

  # The FAF game versions this build's replay parity checks play: one corpus per version,
  # tools/parity-data/corpus/<version>.tsv.gz (tools/parity-data/README.md). The exe reports them
  # (GetEngineInfo().TestedGameVersions, the version resource) and the launcher compares FAF's
  # running version with them. Empty when the checkout has no tools/ folder.
  scfa_glob_pattern(pattern "${SCFA_SOURCE_DIR}")
  file(GLOB _corpora "${pattern}/tools/parity-data/corpus/*.tsv.gz")
  set(_tested "")
  foreach(_corpus IN LISTS _corpora)
    get_filename_component(_name "${_corpus}" NAME)
    if(_name MATCHES "^([0-9]+)[.]tsv[.]gz$")
      list(APPEND _tested "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  list(SORT _tested COMPARE NATURAL)
  list(JOIN _tested "," _tested)
  string(APPEND _text "#define SCFA_TESTED_GAME_VERSIONS \"${_tested}\"\n")

  file(WRITE "${SCFA_OUT}.tmp" "${_text}")
  file(COPY_FILE "${SCFA_OUT}.tmp" "${SCFA_OUT}" ONLY_IF_DIFFERENT)
  file(REMOVE "${SCFA_OUT}.tmp")

  # The engine's own switches, as docs/reference/SWITCHES.md's tables name them (first column), for the
  # desync dump and telemetry (moho/sim/DesyncRecorder.cpp). telemetry_* stays out: it holds the
  # endpoints and the token.
  set(_names "")
  file(STRINGS "${SCFA_SOURCE_DIR}/docs/reference/SWITCHES.md" _rows REGEX "^[|] `[A-Za-z]+_[A-Za-z0-9_]+` [|]")
  foreach(_row IN LISTS _rows)
    if(_row MATCHES "^[|] `([A-Za-z]+_[A-Za-z0-9_]+)` [|]")
      set(_name "${CMAKE_MATCH_1}") # the next MATCHES overwrites CMAKE_MATCH_1
      if(NOT _name MATCHES "^telemetry_")
        list(APPEND _names "${_name}")
      endif()
    endif()
  endforeach()
  list(REMOVE_DUPLICATES _names)
  list(SORT _names)
  set(_text "// Generated by cmake/ScfaBuildInfo.cmake from docs/reference/SWITCHES.md on every build; do not edit.\n#pragma once\n\n")
  string(APPEND _text "#define SCFA_ENGINE_SWITCHES \\\n")
  foreach(_name IN LISTS _names)
    string(APPEND _text "  \"${_name}\\n\" \\\n")
  endforeach()
  string(APPEND _text "  \"\"\n")
  get_filename_component(_dir "${SCFA_OUT}" DIRECTORY)
  file(WRITE "${_dir}/EngineSwitchesGenerated.h.tmp" "${_text}")
  file(COPY_FILE "${_dir}/EngineSwitchesGenerated.h.tmp" "${_dir}/EngineSwitchesGenerated.h" ONLY_IF_DIFFERENT)
  file(REMOVE "${_dir}/EngineSwitchesGenerated.h.tmp")
  return()
endif()

# --- Configure mode -----------------------------------------------------------------------
set(_scfa_build_info_dir "${CMAKE_BINARY_DIR}/generated")
set(_scfa_build_info_header "${_scfa_build_info_dir}/faf/BuildInfoGenerated.h")
set(_scfa_build_info_script "${CMAKE_CURRENT_LIST_FILE}")
set(SCFA_EXPECT_VERSION "" CACHE STRING "The version this build must report, such as 2026.11.016; empty: any (release builds)")

function(scfa_build_info target arch)
  if(NOT TARGET scfa_build_info)
    set(config "${CMAKE_BUILD_TYPE}")
    set(development "")
    if(SCFA_MODE STREQUAL "DEV")
      set(config "Dev")
      set(development "-DSCFA_DEVELOPMENT=ON")
    endif()
    if(NOT SCFA_PROCESSOR_USED STREQUAL _scfa_floor) # it does not start everywhere, and a crash report has to say so
      string(APPEND config " ${SCFA_PROCESSOR_USED}")
    endif()
    add_custom_target(scfa_build_info
      BYPRODUCTS "${_scfa_build_info_header}" "${_scfa_build_info_dir}/faf/EngineSwitchesGenerated.h"
      COMMAND "${CMAKE_COMMAND}"
        "-DSCFA_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DSCFA_OUT=${_scfa_build_info_header}"
        "-DSCFA_ARCH=${arch}"
        "-DSCFA_CONFIG=${config}"
        "-DSCFA_EXPECT_VERSION=${SCFA_EXPECT_VERSION}"
        ${development}
        -P "${_scfa_build_info_script}"
      COMMENT "Reading the git commit for BuildInfo"
      VERBATIM)
  endif()
  add_dependencies(${target} scfa_build_info)
  target_include_directories(${target} PRIVATE "${_scfa_build_info_dir}")
endfunction()
