# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#
# The planner of `scfa check --plan` (Plan.h): which programs and tests a change can reach, and what a merge needs.
# It is a target of the engine's build (tests/plan/CMakeLists.txt adds this folder), and a project of its own for the
# command, which builds it in build/plan-tool before any other build folder exists (cmake/launch/plan.cmake). It
# needs a C++ compiler and nothing of dependencies/.

# Engine addition: https://github.com/Draiget/scfa-re/issues/610

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
cmake_minimum_required(VERSION ${_scfa_release})
set(_scfa_plan_alone OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_scfa_plan_alone ON)
endif()
if(_scfa_plan_alone AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release) # it reads megabytes of build statements
endif()
project(scfa_plan LANGUAGES CXX)

get_filename_component(_scfa_plan_root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
# The files of the planner that every program with it compiles: tests/plan reads the list too.
set(SCFA_PLAN_SOURCES
  "${CMAKE_CURRENT_LIST_DIR}/Graph.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/Plan.cpp"
  "${_scfa_plan_root}/src/online/Json.cpp"
  CACHE INTERNAL "The planner's sources without its command line")

add_executable(scfa_plan "${CMAKE_CURRENT_LIST_DIR}/Main.cpp" ${SCFA_PLAN_SOURCES})
target_include_directories(scfa_plan PRIVATE "${_scfa_plan_root}/src" "${_scfa_plan_root}/tools")
target_compile_features(scfa_plan PRIVATE cxx_std_23)
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  target_compile_options(scfa_plan PRIVATE /EHsc)
  target_compile_definitions(scfa_plan PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
if(NOT _scfa_plan_alone)
  set_target_properties(scfa_plan PROPERTIES EXCLUDE_FROM_ALL ON FOLDER "Tools")
  scfa_ours(scfa_plan)
endif()
