// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <Windows.h>

#include <array>
#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <shellapi.h>

#include "headless/HeadlessMain.h"
#include "CScApp.h"
#include "scfa/core/diagnostics/CrashHooks.h"
#include "scfa/core/diagnostics/CrashReport.h"
#include "scfa/core/diagnostics/ProbeWatch.h"
#include "scfa/core/time/Timer.h"
#include "scfa/core/utils/Global.h"
#include "scfa/core/utils/Logging.h"
#include "scfa/gal/Error.hpp"
#include "legacy/containers/HashMap.h"
#include "lua/LuaRuntimeTypes.h"
#include "WinApp.h"
#include "moho/app/OutsideLaunch.h"
#include "moho/console/CConCommand.h"
#include "moho/console/CConFunc.h"
#include "moho/core/CpuBudget.h"
#include "moho/misc/StartupHelpers.h"

// crashtest lua_table_corrupt builds a raw VM.
extern "C" lua_State* lua_open();
extern "C" int __cdecl _purecall();

namespace
{
  /**
   * The order matters under FAF's install: its ASI loader (bin\dsound.dll) loads `scripts\UptimeFaker32.asi` on the
   * first call the exe makes to one of the kernel32 functions it hooks.
   */
  int __cdecl QueryStartupInfoBeforeInitializers()
  {
    STARTUPINFOW startupInfo{};
    ::GetStartupInfoW(&startupInfo);
    return 0;
  }
} // namespace

// `.CRT$XI*` entries run from `_initterm_e`, ahead of every C++ initializer.
// Nothing references the table entry by name, so whole-program optimization
// discards it unless the linker is told to keep it (as `Global.cpp` does for
// its TLS callback entry); without it the Release x86 frame clock froze at 0.
#if SCFA_ARCH_X86
#pragma comment(linker, "/INCLUDE:_gQueryStartupInfoBeforeInitializers")
#else // x64 C names carry no leading underscore
#pragma comment(linker, "/INCLUDE:gQueryStartupInfoBeforeInitializers")
#endif
#pragma section(".CRT$XIB", read)
extern "C" __declspec(allocate(".CRT$XIB")) int(__cdecl* const gQueryStartupInfoBeforeInitializers)() =
  &QueryStartupInfoBeforeInitializers;

namespace
{
  // The allocation log (`/alloclog`, `SC_StartMemoryLog`): the open file, the
  // lock every hook call takes, the re-entry guard that keeps the log's own
  // allocations out of it, and the return addresses whose symbol line is
  // already in the file - `MemHookAddr`.
  std::FILE* sAllocLogFile = nullptr;
  CRITICAL_SECTION sAllocLogLock{};
  bool sInMemHook = false;
  fa::hash_set<std::uintptr_t> sMemHookAddr;

  STICKYKEYS sSavedStickyKeys{};
  TOGGLEKEYS sSavedToggleKeys{};
  FILTERKEYS sSavedFilterKeys{};

  /**
   * Removes the allocation hook, closes the log file and deletes its lock.
   */
  void func_CleanupAllocLoc()
  {
    scfa::SetMemHook(nullptr);
    std::fclose(sAllocLogFile);
    sAllocLogFile = nullptr;
    ::DeleteCriticalSection(&sAllocLogLock);
  }

  /**
   * int isFreeing, int size, ... Appends one record under the lock, unless the hook is already running on this thread's
   * record: thread id, performance counter, the operation, size and pointer.
   */
  void func_MemHook(
    const int isFreeing,
    const int size,
    ...
  )
  {
    va_list args;
    va_start(args, size);
    const void* const pointer = va_arg(args, const void*);
    va_end(args);

    ::EnterCriticalSection(&sAllocLogLock);
    if (!sInMemHook) {
      sInMemHook = true;

      const DWORD threadId = ::GetCurrentThreadId();
      std::fwrite(&threadId, sizeof(threadId), 1, sAllocLogFile);
      LARGE_INTEGER counter;
      ::QueryPerformanceCounter(&counter);
      std::fwrite(&counter, sizeof(counter), 1, sAllocLogFile);
      std::fwrite(&isFreeing, sizeof(isFreeing), 1, sAllocLogFile);
      std::fwrite(&size, sizeof(size), 1, sAllocLogFile);
      std::fwrite(&pointer, sizeof(pointer), 1, sAllocLogFile);

      std::uintptr_t frames[64];
      const std::uint32_t frameCount = moho::PLAT_GetCallStack(nullptr, 64, frames);
      for (std::uint32_t index = 0; index < frameCount; ++index) {
        std::fwrite(&frames[index], sizeof(frames[index]), 1, sAllocLogFile);
        if (sMemHookAddr.insert(frames[index]).second) {
          moho::SPlatSymbolInfo symbolInfo{};
          if (moho::PLAT_GetSymbolInfo(frames[index], &symbolInfo)) {
            const fa::string symbolLine = symbolInfo.FormatResolvedLine();
            std::fwrite(symbolLine.c_str(), 1, symbolLine.size() + 1U, sAllocLogFile);
          }
        }
      }

      const std::uintptr_t terminator = 0;
      std::fwrite(&terminator, sizeof(terminator), 1, sAllocLogFile);
      sInMemHook = false;
    }
    ::LeaveCriticalSection(&sAllocLogLock);
  }

  /**
   * Opens the log file for binary write; if that works, writes the performance-counter frequency as its header, sets up
   * the lock, registers the cleanup for exit and installs the hook.
   */
  void InitializeAllocationLog(
    const char* const path
  )
  {
    std::FILE* const file = std::fopen(path, "wb");
    if (file == nullptr) {
      return;
    }

    LARGE_INTEGER frequency;
    ::QueryPerformanceFrequency(&frequency);
    std::fwrite(&frequency, sizeof(frequency), 1, file);
    ::InitializeCriticalSection(&sAllocLogLock);
    sAllocLogFile = file;
    (void)std::atexit(&func_CleanupAllocLoc);
    scfa::SetMemHook(&func_MemHook);
  }

  /**
   * `SC_StartMemoryLog <filename>` console command. Forwards the filename
   * argument straight to `InitializeAllocationLog` above.
   */
  void SC_StartMemoryLog(
    const fa::vector<fa::string>& args
  )
  {
    if (args.size() != 2u) {
      return;
    }

    const fa::string* const pathToken = moho::ConCommandArg(args, 1u);
    if (pathToken == nullptr) {
      return;
    }

    InitializeAllocationLog(pathToken->c_str());
  }

  /**
   * `scfa_crashtest <kind>` console command (deviation, documented): runs one
   * crash path from inside the live game, where the sim and UI VMs exist -
   * the report's Lua section then shows real frames instead of the empty
   * registry a startup-only test produces.
   */
  // Delayed /crashtest state (namespace scope so the crash thread function
  // can reach it).
  struct DelayedCrashRequest
  {
    DWORD seconds = 0;
    char kind[32] = {};
  };
  DelayedCrashRequest gDelayedCrashRequest;

  [[noreturn]] void RunCrashTest(const char* kind); // defined below, beside its docs

  DWORD WINAPI DelayedCrashThread(
    LPVOID
  )
  {
    ::Sleep(gDelayedCrashRequest.seconds * 1000ul);
    RunCrashTest(gDelayedCrashRequest.kind);
    return 0;
  }

  void SC_ScfaCrashTest(
    const fa::vector<fa::string>& args
  )
  {
    const fa::string* const kindToken = moho::ConCommandArg(args, 1u);
    RunCrashTest((kindToken != nullptr) ? kindToken->c_str() : "nullread");
  }

  /**
   * `SC_StopMemoryLog` console command.
   */
  void SC_StopMemoryLog(
    const fa::vector<fa::string>& args
  )
  {
    (void)args;
    func_CleanupAllocLoc();
  }

  /// Help text of the `SC_StartMemoryLog` console command.
  constexpr const char* kConsoleStartupSCStartMemoryLogDescription = "Start up memory logging to filename";

  moho::CConFunc
    gCConFunc_SC_StartMemoryLog("SC_StartMemoryLog", kConsoleStartupSCStartMemoryLogDescription, &SC_StartMemoryLog);

  /// Help text of the `SC_StopMemoryLog` console command.
  constexpr const char* kConsoleStartupSCStopMemoryLogDescription = "Stop memory logging";

  moho::CConFunc
    gCConFunc_SC_StopMemoryLog("SC_StopMemoryLog", kConsoleStartupSCStopMemoryLogDescription, &SC_StopMemoryLog);

  // New engine functionality (documented deviation), registered the same
  // way as the memory-log pair above.
  moho::CConFunc
    gCConFunc_ScfaCrashTest("scfa_crashtest", "Crash the game on purpose to test the crash report", &SC_ScfaCrashTest);

  /**
   * Fatal die-handler callback registered by WinMain.
   */
  void FatalErrorDieHandler(
    const char* const message
  )
  {
    scfa::diag::CrashReportContext reportContext{};
    reportContext.reason = (message != nullptr) ? message : "engine Die()";
    scfa::diag::HandleFatalPath(reportContext);
  }

  /**
   * `/crashtest <kind>` (deviation, documented): drives one crash path on purpose, so the report contents can be
   * verified per kind.
   */
  [[noreturn]]
  void RunCrashTest(
    const char* const kind
  )
  {
    scfa::diag::DiagLine("[CRASHTEST] kind=%s", (kind != nullptr) ? kind : "(none)");

    if (kind != nullptr && std::strcmp(kind, "nullwrite") == 0) {
      *static_cast<volatile int*>(nullptr) = 1;
    } else if (kind != nullptr && std::strcmp(kind, "intdiv") == 0) {
      volatile int zero = 0;
      volatile int one = 1;
      one = one / zero; // stored, or the compiler drops the division
    } else if (kind != nullptr && std::strcmp(kind, "purecall") == 0) {
      // Directly into the CRT purecall handler (the same one CrashHooks installs its logger under); a
      // constructed-dangling-vtable route is UB-shaped and less deterministic than the handler itself.
      ::_purecall();
    } else if (kind != nullptr && std::strcmp(kind, "watch") == 0) {
      // End-to-end hardware-watchpoint verification.
      scfa::diag::InstallProbeWatchHandler();
      scfa::diag::ProbeWatchSelfTest();
      std::abort(); // the self-test log is in scfa_diag.log and the report
    } else if (kind != nullptr && std::strcmp(kind, "terminate") == 0) {
      throw std::runtime_error("crashtest: uncaught exception");
    } else if (kind != nullptr && std::strcmp(kind, "lua_table_corrupt") == 0) {
      // Build a VM, plant the stray-write signature in its globals table,
      // then fault: proves the Lua section finds the VM and flags the
      // corrupt node.
      lua_State* const state = lua_open();
      if (state == nullptr) {
        std::abort();
      }
      Table* const globals = static_cast<Table*>(state->_gt.value.p);
      if (globals != nullptr && globals->node != nullptr) {
        // nil key with a non-nil value in the first hash node - Lua never
        // creates this shape; the dumper must flag it.
        globals->node[0].SetKey(LuaPlus::TObject());
        globals->node[0].i_val.tt = LUA_TBOOLEAN;
        globals->node[0].i_val.value.b = 1;
      }
      (void)*static_cast<volatile const int*>(nullptr);
    } else { // default: nullread
      (void)*static_cast<volatile const int*>(nullptr);
    }

    // If a kind somehow survived, force the issue.
    std::abort();
  }

  /**
   * Applies startup accessibility tweaks or restores previously captured values.
   */
  void ConfigureAccessibilitySystemParameters(
    const bool restoreOriginalValues
  )
  {
    if (restoreOriginalValues) {
      (void)::SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof(STICKYKEYS), &sSavedStickyKeys, 0);
      (void)::SystemParametersInfoW(SPI_SETTOGGLEKEYS, sizeof(TOGGLEKEYS), &sSavedToggleKeys, 0);
      (void)::SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof(FILTERKEYS), &sSavedFilterKeys, 0);
      return;
    }

    STICKYKEYS nextStickyKeys = sSavedStickyKeys;
    if ((sSavedStickyKeys.dwFlags & SKF_STICKYKEYSON) == 0) {
      nextStickyKeys.dwFlags = sSavedStickyKeys.dwFlags & ~(SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
      (void)::SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof(STICKYKEYS), &nextStickyKeys, 0);
    }

    TOGGLEKEYS nextToggleKeys = sSavedToggleKeys;
    if ((sSavedToggleKeys.dwFlags & TKF_TOGGLEKEYSON) == 0) {
      nextToggleKeys.dwFlags = sSavedToggleKeys.dwFlags & ~(TKF_HOTKEYACTIVE | TKF_CONFIRMHOTKEY);
      (void)::SystemParametersInfoW(SPI_SETTOGGLEKEYS, sizeof(TOGGLEKEYS), &nextToggleKeys, 0);
    }

    FILTERKEYS nextFilterKeys = sSavedFilterKeys;
    if ((sSavedFilterKeys.dwFlags & FKF_FILTERKEYSON) == 0) {
      nextFilterKeys.dwFlags = sSavedFilterKeys.dwFlags & ~(FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY);
      (void)::SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof(FILTERKEYS), &nextFilterKeys, 0);
    }
  }

  /**
   * Launches Windows Media Center shell when `/mediacenter` is requested.
   */
  [[nodiscard]]
  bool TryLaunchMediaCenterIfRequested()
  {
    if (!moho::CFG_GetArgOption("/mediacenter", 0, nullptr)) {
      return false;
    }

    if (::GetSystemMetrics(SM_MEDIACENTER) == 0) {
      return false;
    }

    std::array<wchar_t, MAX_PATH> ehomePath{};
    const DWORD expandedLength = ::ExpandEnvironmentStringsW(
      L"%SystemRoot%\\ehome\\ehshell.exe", ehomePath.data(), static_cast<DWORD>(ehomePath.size())
    );
    if (expandedLength == 0 || expandedLength > ehomePath.size()) {
      return false;
    }

    if (::GetFileAttributesW(ehomePath.data()) == INVALID_FILE_ATTRIBUTES) {
      return false;
    }

    const HINSTANCE result = ::ShellExecuteW(nullptr, L"open", ehomePath.data(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<std::uintptr_t>(result) > 32U;
  }

} // namespace

/**
 * HINSTANCE,HINSTANCE,LPSTR,int Applies startup command-line behavior, executes CScApp through WIN_AppExecute, restores
 * input system settings, and returns IWinApp::exitValue.
 */
int (*gGameReplayPlayerMain)(int argc, char** argv) = nullptr;

int WINAPI WinMain(
  HINSTANCE hInstance,
  HINSTANCE hPrevInstance,
  LPSTR lpCmdLine,
  int nShowCmd
)
{
  (void)hInstance;
  (void)hPrevInstance;
  (void)lpCmdLine;
  (void)nShowCmd;

  // Added in our engine implementation (replay timeline): the viewer's hidden process, this same exe with
  // no window or device.
  if (gGameReplayPlayerMain != nullptr && moho::CFG_GetArgOption("/replaykeyframes", 0, nullptr)) {
    return gGameReplayPlayerMain(0, nullptr);
  }
  // Added in our engine implementation (issue #720): the same for a game with carried players, where a simulating
  // PC's game starts this exe again to simulate and to serve the players (moho/app/SimulateStart.cpp).
  if (gGameReplayPlayerMain != nullptr && moho::CFG_GetArgOption("--live-match", 0, nullptr)) {
    return gGameReplayPlayerMain(0, nullptr);
  }

  scfa::SetThreadName(0xFFFFFFFFu, "Main");

  scfa::time::Timer runTimer{};

  scfa::diag::CrtDiagOptions diagOptions{};
  diagOptions.enableHeapCheck = moho::CFG_GetArgOption("/heapcheck", 0, nullptr);
  scfa::diag::InstallCrtDiagnosticHooks(diagOptions);

  // `/crashtest <kind>`: verify one crash path's report before anything
  // else can interfere. The SEH filter is normally installed inside
  // WIN_AppExecute, so install it here first to make the test deterministic.
  // `/crashtestdelay <seconds>` postpones the fault until the game is up, so
  // the report's Lua section shows live sim/UI frames.
  if (moho::CFG_GetArgOption("/crashtest", 0, nullptr)) {
    fa::vector<fa::string> crashTestArgs;
    const char* kind = "nullread";
    if (moho::CFG_GetArgOption("/crashtest", 1, &crashTestArgs) && !crashTestArgs.empty()) {
      kind = crashTestArgs[0].c_str();
    }
    moho::PLAT_Init();
    moho::PLAT_CatchStructuredExceptions();

    DWORD delaySeconds = 0;
    fa::vector<fa::string> delayArgs;
    if (moho::CFG_GetArgOption("/crashtestdelay", 1, &delayArgs) && !delayArgs.empty()) {
      delaySeconds = std::strtoul(delayArgs[0].c_str(), nullptr, 10);
    }

    if (delaySeconds != 0) {
      gDelayedCrashRequest.seconds = delaySeconds;
      (void)::strncpy_s(gDelayedCrashRequest.kind, kind, _TRUNCATE);
      HANDLE thread = ::CreateThread(nullptr, 0, &DelayedCrashThread, nullptr, 0, nullptr);
      if (thread != nullptr) {
        (void)::CloseHandle(thread); // fire-and-forget by design
      }
    } else {
      RunCrashTest(kind);
    }
  }

  // FADeepProbe-compatible startup arming: /w <addr[+off][,...]> arms up to
  // four hardware write watches; /p <addr[:expr][,addr...]> arms int3 code
  // probes. The handler stays dormant (one atomic load per debug exception)
  // until something is armed.
  {
    scfa::diag::InstallProbeWatchHandler();

    fa::vector<fa::string> watchArgs;
    if (moho::CFG_GetArgOption("/w", 1, &watchArgs) && !watchArgs.empty()) {
      (void)scfa::diag::ParseWatchSpec(watchArgs[0].c_str());
    }

    fa::vector<fa::string> probeArgs;
    if (moho::CFG_GetArgOption("/p", 1, &probeArgs) && !probeArgs.empty()) {
      // One address per comma-separated token.
      const char* p = probeArgs[0].c_str();
      while (*p != '\0') {
        char one[128] = {};
        const char* const comma = std::strchr(p, ',');
        const std::size_t length = (comma != nullptr) ? static_cast<std::size_t>(comma - p) : std::strlen(p);
        if (length == 0 || length >= sizeof(one)) {
          break;
        }
        (void)::strncpy_s(one, sizeof(one), p, length);
        (void)scfa::diag::ParseProbeSpec(one);
        if (comma == nullptr) {
          break;
        }
        p = comma + 1;
      }
    }
  }

  if (moho::CFG_GetArgOption("/waitfordebugger", 0, nullptr)) {
    ::MessageBoxW(nullptr, L"Attach a debugger, then press OK.", L"Waiting", 0);
  }

  if (moho::CFG_GetArgOption("/aqtime", 0, nullptr)) {
    moho::APP_SetAqtimeInstrumentationMode(0);
  }

  fa::vector<fa::string> allocLogArgs;
  if (moho::CFG_GetArgOption("/alloclog", 1, &allocLogArgs) && !allocLogArgs.empty()) {
    InitializeAllocationLog(allocLogArgs[0].c_str());
  }

  scfa::SetDieHandler(&FatalErrorDieHandler);

  // Added in our engine implementation: how the game was started (moho/app/OutsideLaunch.h). A launcher this
  // engine refuses, or another program running the lobby of a copy that isn't an official release on the game's
  // own network, gets a message and the game ends before it opens a window.
  if (const std::optional<std::string> refusal = moho::APP_CheckOutsideLaunch(); refusal.has_value()) {
    moho::WIN_OkBox("Supreme Commander: Forged Alliance", refusal->c_str());
    return 1;
  }

  if (moho::CFG_GetArgOption("/singleproc", 0, nullptr)) {
    DWORD_PTR processAffinityMask = 0;
    DWORD_PTR systemAffinityMask = 0;
    (void)::GetProcessAffinityMask(::GetCurrentProcess(), &processAffinityMask, &systemAffinityMask);

    DWORD_PTR selectedMask = 1;
    if (processAffinityMask != 0) {
      unsigned long bitIndex = 0;
      const unsigned long maxBits = static_cast<unsigned long>(sizeof(DWORD_PTR) * 8U);
      while (bitIndex + 1 < maxBits && ((processAffinityMask >> bitIndex) & 1U) == 0U) {
        ++bitIndex;
      }
      selectedMask = static_cast<DWORD_PTR>(1ULL << bitIndex);
    }
    // Changed in our engine implementation: through the CPU budget, so the worker pools size to the
    // one CPU (CpuBudget.h).
    (void)moho::SetProcessCpus(selectedMask);
  }

  if (moho::CFG_GetArgOption("/purgecache", 0, nullptr)) {
    moho::USER_PurgeAppCacheDir();
  }

  (void)::SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof(STICKYKEYS), &sSavedStickyKeys, 0);
  (void)::SystemParametersInfoW(SPI_GETTOGGLEKEYS, sizeof(TOGGLEKEYS), &sSavedToggleKeys, 0);
  (void)::SystemParametersInfoW(SPI_GETFILTERKEYS, sizeof(FILTERKEYS), &sSavedFilterKeys, 0);
  ConfigureAccessibilitySystemParameters(false);

  int exitCode = 0;
  try {
    {
      CScApp app;
      moho::WIN_AppExecute(&app);
      exitCode = app.GetExitValue();
      app.framerates.Reset();
    }

    const int totalSeconds = static_cast<int>(runTimer.ElapsedSeconds());
    scfa::Logf("Elapsed time: %dh%02dm%02ds", totalSeconds / 3600, (totalSeconds % 3600) / 60, totalSeconds % 60);
  } catch (const scfa::gal::Error& galError) {
    std::ostringstream formatted;
    formatted << "file : " << galError.GetFile() << "(" << galError.GetLine() << ")\n";
    formatted << "error: " << galError.what();
    scfa::Die("GAL failure: %s", formatted.str().c_str());
  } catch (const std::exception& ex) {
    scfa::Die("Unhandled C++ error:\n\n%s", ex.what());
  }

  ConfigureAccessibilitySystemParameters(true);
  (void)TryLaunchMediaCenterIfRequested();
  return exitCode;
}
