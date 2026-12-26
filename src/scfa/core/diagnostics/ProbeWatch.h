// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#ifndef SCFA_CORE_DIAGNOSTICS_PROBEWATCH_H
#define SCFA_CORE_DIAGNOSTICS_PROBEWATCH_H

#include <cstdio>

struct _EXCEPTION_POINTERS;

namespace scfa::diag
{

  struct CrashSectionInfo;

  /**
   * Memory watches (hardware, DR0-DR3) and code probes (software int3). Dormant unless armed; one atomic load per debug
   * exception otherwise. Watches: "addr" or "addr+offset" (hex).
   */
  bool ParseWatchSpec(const char* spec);         // "1a2b3000+474"
  bool ParseProbeSpec(const char* spec);         // "438310" / "438310:ecx+474"
  bool ParseFadepProbeRequest(const char* text); // "FADeepProbe watchaddr ..." / "... probe ..."

  /** Takes every watch off, on all threads; the log of what they saw stays. */
  void ClearWatches();

  /** Installs the vectored handler front-most. Safe to call more than once. */
  void InstallProbeWatchHandler();

  /** Crash-report section writer: the Watch/Probe log. */
  void WriteProbeWatchSection(std::FILE* sink, const CrashSectionInfo& info);

  /** Test hooks (used by /crashtest probe variants). */
  void ProbeWatchSelfTest();

} // namespace scfa::diag

#endif // SCFA_CORE_DIAGNOSTICS_PROBEWATCH_H
