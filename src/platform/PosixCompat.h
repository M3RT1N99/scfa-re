// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PlatformDefines.h"

// Added in our engine implementation (the macOS and Android ports): every thread this code starts
// goes through platform/posix/FpEnvPosix.cpp's scfa_pthread_create on macOS and Android,
// std::thread's included (libc++ starts it with an inline call to pthread_create in our own
// objects), for Linux's 8 MB stack. macOS gives a new thread 512 KB, and saving the sim needs more;
// bionic gives about 1 MB. A macro, as Apple's linker has no --wrap; on Android x86_64 the call goes
// on through FpEnvPosix.cpp's --wrap of pthread_create.
#if SCFA_PLATFORM_MACOS || SCFA_PLATFORM_ANDROID // default thread stacks: macOS 512 KB, bionic 1 MB
#define pthread_create scfa_pthread_create
#endif

// Added in our engine implementation (dedicated-server plan WPL.5): the Windows names the
// shared simulation code uses from <Windows.h> and the MSVC CRT, for builds without them
// (Linux). The Linux build force-includes this header (cmake/ScfaPosix.cmake); Windows
// builds never see it. Each name means what it means on Windows.

#if !SCFA_PLATFORM_WINDOWS && defined(__cplusplus)

#include <cstddef>
#include <cstdint>
#include <strings.h>
#include <time.h>

// Windows headers reach the shared code through other headers, so names such as HANDLE,
// DWORD and FILETIME are used in files that never include <Windows.h> themselves; this
// build provides them everywhere, as the Windows build effectively does.
#include <Windows.h>

using LONGLONG = std::int64_t;
using ULONGLONG = std::uint64_t;

#define LOBYTE(w) (static_cast<std::uint8_t>(static_cast<std::uintptr_t>(w) & 0xFFu))
#define HIBYTE(w) (static_cast<std::uint8_t>((static_cast<std::uintptr_t>(w) >> 8) & 0xFFu))
#define MAKEWORD(a, b) (static_cast<std::uint16_t>(LOBYTE(a) | (static_cast<std::uint16_t>(LOBYTE(b)) << 8)))

inline int _stricmp(
  const char* const lhs,
  const char* const rhs
) noexcept
{
  return ::strcasecmp(lhs, rhs);
}

inline int _strnicmp(
  const char* const lhs,
  const char* const rhs,
  const std::size_t count
) noexcept
{
  return ::strncasecmp(lhs, rhs, count);
}

#endif // !defined(_WIN32) && defined(__cplusplus)
