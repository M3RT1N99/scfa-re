# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
# Engine addition: https://github.com/Draiget/scfa-re/issues/610
#
# Configures one build folder several times, as far as the configuration goes, and prints the mode and the configuration
# of each time. The cache exists only in memory; no file is written.
# ProgramTests.cpp runs it: cmake -P mode.cmake
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaSettings.cmake")

# One configure of a folder on Windows.
function(configure)
  scfa_choose_mode()
  # What CMake does in project() there (its Modules/CMakeInitializeConfigs.cmake): it writes into an empty cache only.
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Choose the type of build, options are: None Debug Release ...")
  message(NOTICE "${SCFA_MODE_USED} ${CMAKE_BUILD_TYPE}")
endfunction()

# Another folder, with what a person sets for it.
function(folder)
  unset(SCFA_CONFIGURATION_OF_MODE CACHE)
  unset(CMAKE_BUILD_TYPE CACHE)
  set(SCFA_MODE "" CACHE STRING "" FORCE)
  foreach(set IN LISTS ARGN)
    string(REPLACE "=" ";" set "${set}")
    list(GET set 0 name)
    list(GET set 1 value)
    set(${name} "${value}" CACHE STRING "No help, variable specified on the command line." FORCE)
  endforeach()
endfunction()

folder(SCFA_MODE=RELEASE)
configure()
configure()
configure()
set(SCFA_MODE DEBUG CACHE STRING "" FORCE) # the same folder for something else
configure()
configure()

folder() # nobody chose anything
configure()
configure()

folder(CMAKE_BUILD_TYPE=Debug) # a person's choice stays
configure()
configure()

folder(SCFA_MODE=RELEASE)
set(CMAKE_BUILD_TYPE Debug CACHE STRING "Choose the type of build, options are: None Debug Release ..." FORCE) # from before
configure()
configure()

folder(SCFA_MODE=RELEASE)
configure()
set(SCFA_MODE DEBUG CACHE STRING "" FORCE) # and in the same command the type that the mode before had given
set(CMAKE_BUILD_TYPE Release CACHE STRING "No help, variable specified on the command line." FORCE)
configure()
configure()
