# Shared part of the clang-cl toolchains (clang-cl-x64.cmake, clang-cl-x86.cmake).
#
# Compiles with clang-cl and links with lld-link against the MSVC STL/CRT
# headers and static libraries and the Windows SDK. Those are found here, so a
# configure works from any shell, not only from a Visual Studio developer
# prompt:
#
#   SCFA_LLVM_ROOT        LLVM install (clang-cl, lld-link, llvm-lib, llvm-rc,
#                        llvm-mt, llvm-ml). Default: $ENV{LLVM_ROOT}, else
#                        C:/Program Files/LLVM.
#   SCFA_MSVC_TOOLS_DIR   VC\Tools\MSVC\<version> of a Visual Studio 2022 with
#                        the C++ workload. Default: $ENV{VCToolsInstallDir}
#                        (developer prompt), else the default toolset of the
#                        newest Visual Studio vswhere reports.
#   SCFA_WINSDK_DIR       Windows 10/11 SDK root. Default: $ENV{WindowsSdkDir},
#                        else the KitsRoot10 registry value.
#   SCFA_WINSDK_VERSION   SDK version. Default: $ENV{WindowsSDKVersion}, else
#                        the newest one installed.
#
# clang-cl and lld-link take the last three as /vctoolsdir, /winsdkdir and
# /winsdkversion and derive the per-architecture include and library paths
# from them.

include("${CMAKE_CURRENT_LIST_DIR}/../ScfaGlob.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../ScfaTools.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/scfa-legacy-names.cmake")

if(NOT DEFINED SCFA_TARGET_ARCH)
  message(FATAL_ERROR "Include clang-cl-x64.cmake or clang-cl-x86.cmake, not clang-cl-common.cmake.")
endif()

# try_compile projects re-read this file; pass the detected locations on.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
  SCFA_TARGET_ARCH SCFA_LLVM_ROOT SCFA_MSVC_TOOLS_DIR SCFA_WINSDK_DIR SCFA_WINSDK_VERSION)

# --- LLVM ---------------------------------------------------------------------
if(NOT SCFA_LLVM_ROOT)
  if(DEFINED ENV{LLVM_ROOT})
    set(SCFA_LLVM_ROOT "$ENV{LLVM_ROOT}")
  else()
    set(SCFA_LLVM_ROOT "C:/Program Files/LLVM")
  endif()
endif()
file(TO_CMAKE_PATH "${SCFA_LLVM_ROOT}" SCFA_LLVM_ROOT)
set(SCFA_LLVM_ROOT "${SCFA_LLVM_ROOT}" CACHE PATH "LLVM install root (clang-cl, lld-link, llvm-*)")
if(NOT EXISTS "${SCFA_LLVM_ROOT}/bin/clang-cl.exe")
  message(FATAL_ERROR "clang-cl.exe not found under SCFA_LLVM_ROOT=${SCFA_LLVM_ROOT}")
endif()
execute_process(COMMAND "${SCFA_LLVM_ROOT}/bin/clang-cl.exe" --version OUTPUT_VARIABLE _scfa_clang_banner)
scfa_clang_version(_scfa_clang_version "${_scfa_clang_banner}")
scfa_tool_of(_scfa_release WINDOWS llvm RELEASE)
scfa_at_least(WINDOWS llvm "${_scfa_clang_version}" "LLVM" "winget install --exact --id LLVM.LLVM --version ${_scfa_release}")

# --- MSVC toolset (STL and CRT headers and libraries) -------------------------
if(NOT SCFA_MSVC_TOOLS_DIR)
  if(DEFINED ENV{VCToolsInstallDir})
    set(SCFA_MSVC_TOOLS_DIR "$ENV{VCToolsInstallDir}")
  else()
    set(_scfa_vswhere "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/Installer/vswhere.exe")
    if(EXISTS "${_scfa_vswhere}")
      execute_process(
        COMMAND "${_scfa_vswhere}" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64
                -property installationPath
        OUTPUT_VARIABLE _scfa_vs_root OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
    if(_scfa_vs_root)
      file(TO_CMAKE_PATH "${_scfa_vs_root}" _scfa_vs_root)
      file(STRINGS "${_scfa_vs_root}/VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt" _scfa_vc_version LIMIT_COUNT 1)
      string(STRIP "${_scfa_vc_version}" _scfa_vc_version)
      set(SCFA_MSVC_TOOLS_DIR "${_scfa_vs_root}/VC/Tools/MSVC/${_scfa_vc_version}")
    endif()
  endif()
endif()
file(TO_CMAKE_PATH "${SCFA_MSVC_TOOLS_DIR}" SCFA_MSVC_TOOLS_DIR)
if(SCFA_MSVC_TOOLS_DIR MATCHES "/([0-9]+[.][0-9.]+)/?$")
  scfa_at_least(WINDOWS msvc "${CMAKE_MATCH_1}" "MSVC"
    "`scfa fetch` in a terminal, or an update in the Visual Studio Installer")
endif()
string(REGEX REPLACE "/$" "" SCFA_MSVC_TOOLS_DIR "${SCFA_MSVC_TOOLS_DIR}")
set(SCFA_MSVC_TOOLS_DIR "${SCFA_MSVC_TOOLS_DIR}" CACHE PATH "VC/Tools/MSVC/<version> directory")
if(NOT EXISTS "${SCFA_MSVC_TOOLS_DIR}/include/vcruntime.h")
  message(FATAL_ERROR "No MSVC toolset found (SCFA_MSVC_TOOLS_DIR=${SCFA_MSVC_TOOLS_DIR}). "
                      "Install Visual Studio 2022 with the C++ workload or set SCFA_MSVC_TOOLS_DIR.")
endif()

# --- Windows SDK ----------------------------------------------------------------
if(NOT SCFA_WINSDK_DIR)
  if(DEFINED ENV{WindowsSdkDir})
    set(SCFA_WINSDK_DIR "$ENV{WindowsSdkDir}")
  else()
    cmake_host_system_information(RESULT SCFA_WINSDK_DIR QUERY WINDOWS_REGISTRY
      "HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots" VALUE KitsRoot10 VIEW BOTH)
  endif()
endif()
file(TO_CMAKE_PATH "${SCFA_WINSDK_DIR}" SCFA_WINSDK_DIR)
string(REGEX REPLACE "/$" "" SCFA_WINSDK_DIR "${SCFA_WINSDK_DIR}")
set(SCFA_WINSDK_DIR "${SCFA_WINSDK_DIR}" CACHE PATH "Windows SDK root (Windows Kits/10)")

if(NOT SCFA_WINSDK_VERSION)
  if(DEFINED ENV{WindowsSDKVersion})
    string(REGEX REPLACE "[/\\\\]$" "" SCFA_WINSDK_VERSION "$ENV{WindowsSDKVersion}")
  else()
    scfa_glob_pattern(pattern "${SCFA_WINSDK_DIR}")
    file(GLOB _scfa_sdk_versions RELATIVE "${SCFA_WINSDK_DIR}/Include" "${pattern}/Include/10.*")
    set(SCFA_WINSDK_VERSION "")
    foreach(_v IN LISTS _scfa_sdk_versions)
      if(EXISTS "${SCFA_WINSDK_DIR}/Include/${_v}/um/windows.h" AND _v VERSION_GREATER SCFA_WINSDK_VERSION)
        set(SCFA_WINSDK_VERSION "${_v}")
      endif()
    endforeach()
  endif()
endif()
set(SCFA_WINSDK_VERSION "${SCFA_WINSDK_VERSION}" CACHE STRING "Windows SDK version (10.0.x.y)")
if(NOT EXISTS "${SCFA_WINSDK_DIR}/Include/${SCFA_WINSDK_VERSION}/um/windows.h")
  message(FATAL_ERROR "No Windows SDK found (SCFA_WINSDK_DIR=${SCFA_WINSDK_DIR}, "
                      "SCFA_WINSDK_VERSION=${SCFA_WINSDK_VERSION}).")
endif()

# --- Tools ----------------------------------------------------------------------
set(CMAKE_C_COMPILER   "${SCFA_LLVM_ROOT}/bin/clang-cl.exe")
set(CMAKE_CXX_COMPILER "${SCFA_LLVM_ROOT}/bin/clang-cl.exe")
set(CMAKE_LINKER       "${SCFA_LLVM_ROOT}/bin/lld-link.exe")
set(CMAKE_AR           "${SCFA_LLVM_ROOT}/bin/llvm-lib.exe")
set(CMAKE_RC_COMPILER  "${SCFA_LLVM_ROOT}/bin/llvm-rc.exe")
set(CMAKE_MT           "${SCFA_LLVM_ROOT}/bin/llvm-mt.exe")
if(SCFA_TARGET_ARCH STREQUAL "x64")
  set(CMAKE_ASM_MASM_COMPILER "${SCFA_LLVM_ROOT}/bin/llvm-ml64.exe")
else()
  set(CMAKE_ASM_MASM_COMPILER "${SCFA_LLVM_ROOT}/bin/llvm-ml.exe")
endif()

# Toolset and SDK locations for the compiler and the linker. Both derive the
# include/library paths for the target architecture from these.
set(_scfa_cl_sysroot
  "/vctoolsdir \"${SCFA_MSVC_TOOLS_DIR}\" /winsdkdir \"${SCFA_WINSDK_DIR}\" /winsdkversion ${SCFA_WINSDK_VERSION}")
set(_scfa_link_sysroot
  "/vctoolsdir:\"${SCFA_MSVC_TOOLS_DIR}\" /winsdkdir:\"${SCFA_WINSDK_DIR}\" /winsdkversion:${SCFA_WINSDK_VERSION}")

string(APPEND CMAKE_C_FLAGS_INIT " ${_scfa_cl_sysroot}")
string(APPEND CMAKE_CXX_FLAGS_INIT " ${_scfa_cl_sysroot}")
foreach(_kind EXE SHARED MODULE)
  string(APPEND CMAKE_${_kind}_LINKER_FLAGS_INIT " ${_scfa_link_sysroot}")
endforeach()

# llvm-rc preprocesses with clang, which does not take the toolset/SDK
# locations; give it the SDK headers resource scripts include (windows.h,
# winres.h) directly.
set(_scfa_sdk_inc "${SCFA_WINSDK_DIR}/Include/${SCFA_WINSDK_VERSION}")
string(APPEND CMAKE_RC_FLAGS_INIT
  " -I \"${_scfa_sdk_inc}/um\" -I \"${_scfa_sdk_inc}/shared\" -I \"${_scfa_sdk_inc}/ucrt\""
  " -I \"${SCFA_MSVC_TOOLS_DIR}/include\"")
