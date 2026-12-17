// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#ifndef SCFA_CORE_DIAGNOSTICS_CRASHREPORT_H
#define SCFA_CORE_DIAGNOSTICS_CRASHREPORT_H

#include <cstdio>

struct _EXCEPTION_POINTERS;

namespace scfa::diag
{

  /** Fault context handed to crash-section writers. */
  struct CrashSectionInfo
  {
    /** SEH exception address, null on non-SEH fatal paths. */
    const void* faultAddress = nullptr;
    /** Access-violation target address (read/write), null otherwise. */
    const void* accessTarget = nullptr;
  };

  /**
   * Callback that appends one named section to the crash report (sim state,
   * Lua stacks, ...). Registered by engine layers at startup; invoked only on
   * the crash path, with a `std::FILE*` sink already positioned inside the
   * section header.
   */
  using CrashSectionWriter = void (*)(std::FILE* sink, const CrashSectionInfo& info);

  /**
   * Section placement: sections with priority below kAfterModulesPriority run
   * between Registers and Threads (game context reads better there than
   * buried under hundreds of stack lines); the rest run after Modules.
   * Lower priority runs earlier within each group.
   */
  constexpr int kAfterModulesPriority = 500;

  /** Registers one extra report section (max 8, priority order). */
  void AddCrashSection(const char* name, CrashSectionWriter writer, int priority = kAfterModulesPriority);

  struct CrashReportContext
  {
    /** SEH exception being handled, or null for non-SEH fatal paths. */
    _EXCEPTION_POINTERS* exceptionInfo = nullptr;
    /** Non-SEH cause: engine Die() message, "std::terminate", "pure virtual call"... */
    const char* reason = nullptr;
  };

  /** Added in our engine implementation: beside a report, the crash window's "Send report" was pressed. */
  inline constexpr char kCrashSendMarker[] = ".send";
  /** Added in our engine implementation: beside a report, it was sent (moho/sim/CrashUpload.h). */
  inline constexpr char kCrashSentMarker[] = ".sent";

  /** Added in our engine implementation: what the crash window does about sending its report. */
  enum class ECrashReportSending
  {
    Offer,     ///< a "Send report" button
    Automatic, ///< marked for sending without asking: the player opted in (/telemetry)
    Never,     ///< nothing offered or sent
  };

  /** Added in our engine implementation: set once at startup (moho::TELEMETRY_Startup), read by the crash window. */
  inline ECrashReportSending sCrashReportSending = ECrashReportSending::Offer;

  /** Report file path: `<exe dir>\scfa_crash_YYYYMMDD_HHMMSS.txt` (per crash). */
  const char* CrashReportPath();

  /** Stable copy of the newest report: `<exe dir>\scfa_crash_latest.txt`. */
  const char* CrashLatestReportPath();

  /** Minidump path: this run's report stem with `.dmp` (mirrored to latest). */
  const char* CrashDumpPath();

  /**
   * Writes the full crash report: build/process/system header, exception, registers, all-thread symbolised stacks,
   * module list, registered sections, recent log lines.
   */
  bool WriteCrashReport(const CrashReportContext& context);

  /**
   * Added in our engine implementation (issue #216): the report's build, process and system sections (commit, exe
   * stamp, command line, OS, CPU model and flags, RAM) on their own, for the desync dump.
   */
  void WriteEnvironmentReport(std::FILE* sink);

  /** Added in our engine implementation (issue #216): the report's loaded-module list on its own. */
  void WriteModuleList(std::FILE* sink);

  /**
   * One fatal path end-to-end: write the report, write the minidump, show the crash-report dialog. The dialog appears
   * only on the call that actually wrote the report.
   */
  void HandleFatalPath(const CrashReportContext& context);

  /**
   * Writes `<exe dir>\scfa_crash.dmp` via MiniDumpWriteDump. On by default; set SCFA_MINIDUMP=0 to disable. (Operator
   * decision 2026-10-13: the dump is what answers the questions the text report cannot.)
   */
  bool WriteCrashMinidump(_EXCEPTION_POINTERS* exceptionInfo);

  /** Added in our engine implementation, debugging aid (default off): a sim Lua script error was just logged. */
  void NoteSimLuaError(const char* message);

  /**
   * Copies the report text to the clipboard (CF_UNICODETEXT, no CRT heap).
   * Client only (CrashReportDialog.cpp).
   */
  void CopyCrashReportToClipboard();

  /**
   * Modal crash dialog built from an in-memory template (no resource dependency): read-only report text + Copy / Open
   * folder / Close. Falls back to a message box when even that fails. Client only (CrashReportDialog.cpp).
   */
  void ShowCrashReportDialog(const char* reportPath);

  /**
   * Added in our engine implementation (dedicated-server plan WPR.12): the
   * dialog the fatal path shows after writing the report and the minidump.
   * CrashReportDialog.cpp sets it to ShowCrashReportDialog during static
   * initialisation; a program without the client (headless, the game server)
   * leaves it null and ends without a dialog.
   */
  using CrashReportDialogHook = void (*)(const char* reportPath);
  extern CrashReportDialogHook sCrashReportDialog;

} // namespace scfa::diag

#endif // SCFA_CORE_DIAGNOSTICS_CRASHREPORT_H
