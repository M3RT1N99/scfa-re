// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation: hypot and hypotf for the Linux client and installer, so they run on glibc 2.34.
//
// glibc 2.35 gave the two a new version, and a program linked there asks for it: one std::hypot of two numbers anywhere
// in it, or in a library it links, raised what it needs to glibc 2.35. They are the only older libm
// functions 2.35 did this to. The program's own definitions come before libm's, for every object in it, and call the
// version every glibc has. tools/release/Release.cmake checks the result.

#include "platform/PlatformDefines.h"

#if SCFA_PLATFORM_LINUX // glibc's symbol versions; bionic has none
#include <features.h>

#if defined(__GLIBC__)
// The first version that glibc has on the processor
#if SCFA_ARCH_X64
#define SCFA_FIRST_GLIBC "GLIBC_2.2.5"
#elif SCFA_ARCH_ARM64
#define SCFA_FIRST_GLIBC "GLIBC_2.17"
#endif

extern "C" {
double scfa_glibc_hypot(double x, double y) noexcept;
float scfa_glibc_hypotf(float x, float y) noexcept;
__asm__(".symver scfa_glibc_hypot,hypot@" SCFA_FIRST_GLIBC);
__asm__(".symver scfa_glibc_hypotf,hypotf@" SCFA_FIRST_GLIBC);

__attribute__((visibility("hidden"))) double hypot(
  const double x,
  const double y
) noexcept
{
  return scfa_glibc_hypot(x, y);
}

__attribute__((visibility("hidden"))) float hypotf(
  const float x,
  const float y
) noexcept
{
  return scfa_glibc_hypotf(x, y);
}
}
#endif
#endif
