// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "WinApp.h"
#include "moho/misc/WideStringRange.h"
#include "platform/X87Precision.h"

#include "platform/Platform.h"

#include <DbgHelp.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <intrin.h>
#include <limits>
#include <mutex>
#include <new>
#include <sstream>
#include <string>
#include <stdexcept>
#include <typeinfo>
#include <type_traits>
#include <vector>

#include <float.h>
#include <commctrl.h>
#include <objbase.h>
#include <TlHelp32.h>

#include "legacy/thread/Mutex.h"
#include "CWaitHandleSet.h"
#include "CScApp.h"
#include "scfa/core/diagnostics/CrashReport.h"
#include "scfa/core/utils/Logging.h"
#include "scfa/core/time/Timer.h"
#include "IWinApp.h"
#include "legacy/containers/Vector.h"
#include "AppRuntimeTypes.h"
#include "moho/app/WEmitterEditor.h"
#include "moho/misc/EventPump.h"
#include "moho/misc/FileWaitHandleSet.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/ui/TouchLayer.h"
#include "moho/misc/TimeBar.h"
#include "moho/render/d3d/CD3DDevice.h"
#include "moho/resource/ResourceManager.h"
#include "moho/core/Thread.h"

#include "scfa/core/reflection/StaticInitPhase.h"
#include "moho/console/CConCommand.h"
#include "platform/Window.h"
#include "platform/sdl/TestInput.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996)
#endif

/**
 * wx builds the application object through this: wxCreateApp checks the build
 * options and news a MohoApp, the wxAppInitializer's static constructor
 * registers it, and wxGetApp is the accessor DECLARE_APP names in
 * WxRuntimeTypes.h. wxEntry, called by WIN_AppExecute, runs it. MohoApp's
 * constructor and deleting destructor are the compiler's.
 */
IMPLEMENT_APP_NO_MAIN(
  moho::MohoApp
)

namespace moho
{
  struct STimeBarThreadInfo;

  /**
   * The log window's target.
   */
  CWinLogTarget sLogWindowTarget{};
} // namespace moho

namespace
{
  constexpr float kMaxFiniteTimeoutMs = 4294967300.0f;
  constexpr float kInfiniteWakeupMs = std::numeric_limits<float>::infinity();

  moho::IWinApp* sSupComApp = nullptr;
#if SCFA_PLATFORM_WINDOWS
  HHOOK sWindowHook = nullptr;
#endif
  scfa::time::Timer wakeupTimer;
  float wakeupTimerDur = kInfiniteWakeupMs;
#if SCFA_PLATFORM_WINDOWS
  [[maybe_unused]] constexpr DWORD kPlatformSymbolHandlerOptions =
    SYMOPT_FAIL_CRITICAL_ERRORS | // suppress critical-error UI while probing symbols.
    SYMOPT_LOAD_LINES |           // include source line records for resolved addresses.
    SYMOPT_DEFERRED_LOADS |       // lazily load module symbols as needed.
    SYMOPT_UNDNAME;               // undecorate C++ names in symbol output.
  static_assert(
    kPlatformSymbolHandlerOptions == 0x216u,
    "PLAT_Init symbol options must match recovered SymSetOptions(0x216)"
  );
#endif

  // The splash screen WINX_InitSplash shows is the window system's
  // (platform::window::ShowSplash, issue #407).

  [[maybe_unused]] const bool gWinAppBootstrap = []() {
    moho::register_startTime();
    moho::register_wakeupTimer();
    return true;
  }();

#if SCFA_PLATFORM_WINDOWS
  constexpr wchar_t kDxdiagOutputFileName[] = L"dxdiag.txt";
  constexpr wchar_t kDxdiagCommandPrefix[] = L"dxdiag.exe ";
#endif // SCFA_PLATFORM_WINDOWS: dxdiag

  /**
   * Builds `lhs + rhs` for one wide-string plus zero-terminated wide literal.
   */
  std::wstring BuildWideStringPlusWideLiteral(
    const std::wstring& lhs,
    const wchar_t* const rhs
  )
  {
    std::wstring tmp(lhs);
    const wchar_t* const safeRhs = (rhs != nullptr) ? rhs : L"";
    tmp += safeRhs;
    return tmp;
  }

  /**
   * Builds `lhs + rhs` for one wide-string plus wide-string pair.
   */
  std::wstring BuildWideStringPlusWideString(
    const std::wstring& lhs,
    const std::wstring& rhs
  )
  {
    std::wstring tmp(lhs);
    tmp.append(rhs, 0, std::wstring::npos);
    return tmp;
  }

  // The registry, dxdiag, the Windows-key hook, the crash dialog and the structured-exception
  // filter are Windows' (the Linux client, issue #255).
#if SCFA_PLATFORM_WINDOWS
  /**
   * Forwards one C-string reverse-character search to CRT `strrchr`.
   * Only the registry path parser below calls it.
   */
  char* FindLastCharacterInCString(
    char* const text,
    const int character
  ) noexcept
  {
    return std::strrchr(text, character);
  }

  struct ParsedRegistryPath
  {
    HKEY rootKey = HKEY_CURRENT_USER;
    char* subKey = nullptr;
    const char* valueName = nullptr;
  };

  [[nodiscard]] HKEY ResolveRegistryRootKey(
    const char* const rootKeyName
  ) noexcept
  {
    if (rootKeyName == nullptr) {
      return HKEY_CURRENT_USER;
    }
    if (_stricmp(rootKeyName, "HKEY_CLASSES_ROOT") == 0) {
      return HKEY_CLASSES_ROOT;
    }
    if (_stricmp(rootKeyName, "HKEY_CURRENT_USER") == 0) {
      return HKEY_CURRENT_USER;
    }
    if (_stricmp(rootKeyName, "HKEY_LOCAL_MACHINE") == 0) {
      return HKEY_LOCAL_MACHINE;
    }
    if (_stricmp(rootKeyName, "HKEY_USERS") == 0) {
      return HKEY_USERS;
    }
    if (_stricmp(rootKeyName, "HKEY_CURRENT_CONFIG") == 0) {
      return HKEY_CURRENT_CONFIG;
    }
    if (_stricmp(rootKeyName, "HKEY_DYN_DATA") == 0) {
      return reinterpret_cast<HKEY>(static_cast<std::uintptr_t>(0x80000006u));
    }
    if (_stricmp(rootKeyName, "HKEY_PERFORMANCE_DATA") == 0) {
      return HKEY_PERFORMANCE_DATA;
    }
    return HKEY_CURRENT_USER;
  }

  [[nodiscard]] ParsedRegistryPath ParseRegistryPathInPlace(
    char* const mutablePath
  ) noexcept
  {
    ParsedRegistryPath parsed{};
    if (mutablePath == nullptr) {
      return parsed;
    }

    char* subKey = std::strchr(mutablePath, '\\');
    const char* valueName = subKey;
    if (subKey != nullptr) {
      ++subKey;
      subKey[-1] = '\0';

      char* const lastSeparator = FindLastCharacterInCString(subKey, '\\');
      if (lastSeparator != nullptr) {
        *lastSeparator = '\0';
        valueName = lastSeparator + 1;
      } else {
        valueName = subKey;
        subKey = nullptr;
      }
    } else {
      valueName = nullptr;
      subKey = nullptr;
    }

    parsed.rootKey = ResolveRegistryRootKey(mutablePath);
    parsed.subKey = subKey;
    parsed.valueName = valueName;
    return parsed;
  }
#endif // SCFA_PLATFORM_WINDOWS: the registry

  [[nodiscard]]
  std::wstring GetErrorReportOutputDirSnapshot()
  {
    // Added in our engine implementation (dedicated-server plan WPL.4): the
    // attachment registry is moho/misc/WinPlatform.cpp's.
    return moho::PLAT_GetErrorReportOutputDir();
  }

#if SCFA_PLATFORM_WINDOWS
  /**
   * Builds `prefix + suffix` for wide-string command fragments used by the
   * crash-report dxdiag launcher.
   */
  [[nodiscard]]
  std::wstring BuildDxdiagCommandLine(
    const std::wstring& outputPath
  )
  {
    return BuildWideStringPlusWideLiteral(std::wstring(kDxdiagCommandPrefix), outputPath.c_str());
  }

  /**
   * Launches `dxdiag.exe` with an output path under the report directory, waits
   * up to 60 seconds for completion, then registers the file when it exists.
   */
  void PLAT_CreateDxdiagForReport()
  {
    const std::wstring outputPath = GetErrorReportOutputDirSnapshot() + kDxdiagOutputFileName;
    const std::wstring commandLineText = BuildDxdiagCommandLine(outputPath);

    std::vector<wchar_t> commandLine(commandLineText.begin(), commandLineText.end());
    commandLine.push_back(L'\0');

    STARTUPINFOW startupInfo{};
    startupInfo.cb = sizeof(startupInfo);
    PROCESS_INFORMATION processInformation{};

    if (
      ::CreateProcessW(
        nullptr,
        commandLine.data(),
        nullptr,
        nullptr,
        FALSE,
        0x4000020u,
        nullptr,
        nullptr,
        &startupInfo,
        &processInformation
      ) != FALSE
    ) {
      (void)::WaitForSingleObject(processInformation.hProcess, 60000u);
      (void)::CloseHandle(processInformation.hProcess);
      (void)::CloseHandle(processInformation.hThread);
    }

    const fa::string outputPathUtf8 = scfa::STR_WideToUtf8(outputPath.c_str());
    if (moho::FILE_GetFileInfo(outputPathUtf8.c_str(), nullptr, false)) {
      moho::PLAT_RegisterFileForErrorReport(outputPath.c_str());
    }
  }
#endif // SCFA_PLATFORM_WINDOWS: dxdiag

  /**
   * Returns true when OS version probing fails or platform is not
   * `VER_PLATFORM_WIN32_WINDOWS`.
   */
  bool HasCorrectPlatform()
  {
    OSVERSIONINFOW versionInfo{};
    versionInfo.dwOSVersionInfoSize = sizeof(versionInfo);
    return !::GetVersionExW(&versionInfo) || versionInfo.dwPlatformId != VER_PLATFORM_WIN32_WINDOWS;
  }

  /**
   * Returns elapsed wake-timer milliseconds and resets the timer origin.
   */
  float ProbeWakeTimerMs()
  {
    const LONGLONG elapsedCycles = wakeupTimer.ElapsedCyclesAndReset();
    return scfa::time::CyclesToMilliseconds(elapsedCycles);
  }

  /**
   * float Applies x87 `frndint` rounding, then adjusts down by one when the original value is below the rounded lane
   * (floor-equivalent in default rounding mode).
   */
  [[nodiscard]] int FloorFrndintAdjustDown(
    const float value
  ) noexcept
  {
    const float rounded = std::nearbyintf(value);
    return static_cast<int>(rounded) + ((value < rounded) ? -1 : 0);
  }

  /**
   * Added in our engine implementation: one event of the window system (platform/Window.h), through the application
   * shell, without waiting.
   */
  bool DispatchPendingMessage()
  {
    if (!gShellApp->Pending()) {
      return false;
    }
    gShellApp->Dispatch();
    return true;
  }

  DWORD ComputeWaitTimeoutMs()
  {
    const float remainingMs = wakeupTimerDur - ProbeWakeTimerMs();
    if (remainingMs < 0.0f) {
      return 0;
    }

    if (remainingMs > kMaxFiniteTimeoutMs) {
      return INFINITE;
    }

    return static_cast<DWORD>(FloorFrndintAdjustDown(remainingMs));
  }

  /**
   * Suppresses left/right Windows keys for low-level keyboard hook events when
   * app-level key suppression is enabled; otherwise forwards to next hook.
   */
#if SCFA_PLATFORM_WINDOWS
  LRESULT CALLBACK WindowHook(
    const int code,
    const WPARAM wParam,
    const LPARAM lParam
  )
  {
    if (code == HC_ACTION && sSupComApp->AppDoSuppressWindowsKeys() && wParam >= WM_KEYDOWN && wParam <= WM_KEYUP) {
      const auto* const keyData = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
      if (keyData->vkCode == VK_LWIN || keyData->vkCode == VK_RWIN) {
        return 1;
      }
    }

    return ::CallNextHookEx(sWindowHook, code, wParam, lParam);
  }

  [[maybe_unused]] constexpr WORD kCrashDialogTemplateId = 0x7A;
  /**
   * Suspends every thread of this process except the calling one, so a crash report can walk their stacks without them
   * moving. Counterpart to `ResumeSiblingThreads` semantics: callers must terminate the process afterwards.
   */
  void SuspendSiblingThreadsForCrashReport()
  {
    const HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
      return;
    }

    THREADENTRY32 threadEntry{};
    threadEntry.dwSize = sizeof(threadEntry);
    if (::Thread32First(snapshot, &threadEntry) == FALSE) {
      ::CloseHandle(snapshot);
      return;
    }

    const DWORD processId = ::GetCurrentProcessId();
    const DWORD currentThreadId = ::GetCurrentThreadId();
    do {
      if (threadEntry.th32OwnerProcessID != processId || threadEntry.th32ThreadID == currentThreadId) {
        continue;
      }

      HANDLE threadHandle = ::OpenThread(THREAD_SUSPEND_RESUME, FALSE, threadEntry.th32ThreadID);
      if (threadHandle != nullptr) {
        (void)::SuspendThread(threadHandle);
        ::CloseHandle(threadHandle);
      }
    } while (::Thread32Next(snapshot, &threadEntry) != FALSE);

    ::CloseHandle(snapshot);
  }

  void TryReportFault(
    _EXCEPTION_POINTERS* const exceptionInfo
  )
  {
    if (exceptionInfo == nullptr) {
      return;
    }

    using ReportFaultFn = DWORD(WINAPI*)(LPEXCEPTION_POINTERS, DWORD);
    HMODULE faultReportingModule = ::GetModuleHandleW(L"faultrep.dll");
    bool loadedNow = false;
    if (faultReportingModule == nullptr) {
      faultReportingModule = ::LoadLibraryW(L"faultrep.dll");
      loadedNow = (faultReportingModule != nullptr);
    }

    if (faultReportingModule != nullptr) {
      const auto reportFault = reinterpret_cast<ReportFaultFn>(::GetProcAddress(faultReportingModule, "ReportFault"));
      if (reportFault != nullptr) {
        (void)reportFault(exceptionInfo, 0);
      }
    }

    if (loadedNow && faultReportingModule != nullptr) {
      (void)::FreeLibrary(faultReportingModule);
    }
  }

  /**
   * Maps Windows structured-exception codes to fixed symbolic names.
   */
  const char* StructuredExceptionToString(
    const DWORD exceptionCode
  )
  {
    switch (exceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION:
      return "EXCEPTION_ACCESS_VIOLATION";
    case EXCEPTION_DATATYPE_MISALIGNMENT:
      return "EXCEPTION_DATATYPE_MISALIGNMENT";
    case EXCEPTION_BREAKPOINT:
      return "EXCEPTION_BREAKPOINT";
    case EXCEPTION_SINGLE_STEP:
      return "EXCEPTION_SINGLE_STEP";
    case EXCEPTION_IN_PAGE_ERROR:
      return "EXCEPTION_IN_PAGE_ERROR";
    case EXCEPTION_ILLEGAL_INSTRUCTION:
      return "EXCEPTION_ILLEGAL_INSTRUCTION";
    case EXCEPTION_NONCONTINUABLE_EXCEPTION:
      return "EXCEPTION_NONCONTINUABLE_EXCEPTION";
    case EXCEPTION_INVALID_DISPOSITION:
      return "EXCEPTION_INVALID_DISPOSITION";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
      return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
    case EXCEPTION_FLT_DENORMAL_OPERAND:
      return "EXCEPTION_FLT_DENORMAL_OPERAND";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
      return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
    case EXCEPTION_FLT_INEXACT_RESULT:
      return "EXCEPTION_FLT_INEXACT_RESULT";
    case EXCEPTION_FLT_INVALID_OPERATION:
      return "EXCEPTION_FLT_INVALID_OPERATION";
    case EXCEPTION_FLT_OVERFLOW:
      return "EXCEPTION_FLT_OVERFLOW";
    case EXCEPTION_FLT_STACK_CHECK:
      return "EXCEPTION_FLT_STACK_CHECK";
    case EXCEPTION_FLT_UNDERFLOW:
      return "EXCEPTION_FLT_UNDERFLOW";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
      return "EXCEPTION_INT_DIVIDE_BY_ZERO";
    case EXCEPTION_INT_OVERFLOW:
      return "EXCEPTION_INT_OVERFLOW";
    case EXCEPTION_PRIV_INSTRUCTION:
      return "EXCEPTION_PRIV_INSTRUCTION";
    case EXCEPTION_STACK_OVERFLOW:
      return "EXCEPTION_STACK_OVERFLOW";
    default:
      return "Unrecognised structured exception";
    }
  }

  /** The crash record's second home, written with a bare `FILE*` that is closed before this function returns. */
  void WriteCrashRecordLine(
    const char* const format,
    ...
  )
  {
    std::FILE* const file = std::fopen("crash_callstack.txt", "a");
    if (file == nullptr) {
      return;
    }

    std::va_list args;
    va_start(args, format);
    (void)std::vfprintf(file, format, args);
    va_end(args);

    (void)std::fputc('\n', file);
    (void)std::fclose(file);
  }

  /**
   * Writes the fault and its symbolised callstack to the log. Kept deliberately small and allocation-light - it runs
   * inside an exception filter, on a process that has already faulted.
   */
  void LogCrashSummaryAndCallstack(
    _EXCEPTION_POINTERS* const exceptionInfo
  )
  {
    if (exceptionInfo == nullptr || exceptionInfo->ExceptionRecord == nullptr) {
      return;
    }

    // Start a fresh record for this fault, so the file always describes the
    // crash that just happened rather than accumulating across runs.
    if (std::FILE* const truncate = std::fopen("crash_callstack.txt", "w"); truncate != nullptr) {
      (void)std::fclose(truncate);
    }

    const EXCEPTION_RECORD& record = *exceptionInfo->ExceptionRecord;
    const std::uintptr_t faultAddress = reinterpret_cast<std::uintptr_t>(record.ExceptionAddress);

    scfa::Logf(
      "CRASH: %s (0x%08X) at address %p",
      StructuredExceptionToString(record.ExceptionCode),
      static_cast<unsigned int>(record.ExceptionCode),
      record.ExceptionAddress
    );
    WriteCrashRecordLine(
      "CRASH: %s (0x%08X) at address %p",
      StructuredExceptionToString(record.ExceptionCode),
      static_cast<unsigned int>(record.ExceptionCode),
      record.ExceptionAddress
    );

    if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2u) {
      scfa::Logf(
        "CRASH: attempted to %s memory at %p",
        record.ExceptionInformation[0] == 8u ? "execute" : (record.ExceptionInformation[0] != 0u ? "write" : "read"),
        reinterpret_cast<const void*>(record.ExceptionInformation[1])
      );
      WriteCrashRecordLine(
        "CRASH: attempted to %s memory at %p",
        record.ExceptionInformation[0] == 8u ? "execute" : (record.ExceptionInformation[0] != 0u ? "write" : "read"),
        reinterpret_cast<const void*>(record.ExceptionInformation[1])
      );
    }

    // The module and offset of the fault. The exe is built with ASLR, so the
    // raw address alone cannot be looked up in main.pdb afterwards.
    HMODULE faultModule = nullptr;
    char faultModulePath[MAX_PATH]{};
    if (
      ::GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        static_cast<LPCSTR>(record.ExceptionAddress),
        &faultModule
      ) != FALSE &&
      ::GetModuleFileNameA(faultModule, faultModulePath, MAX_PATH) != 0u
    ) {
      const char* moduleName = std::strrchr(faultModulePath, '\\');
      moduleName = moduleName != nullptr ? moduleName + 1 : faultModulePath;
      const std::uintptr_t moduleBase = reinterpret_cast<std::uintptr_t>(faultModule);
      const std::uintptr_t offset = faultAddress - moduleBase;
      scfa::Logf("CRASH: fault is %s+0x%zX (module base %p)", moduleName, offset, static_cast<void*>(faultModule));
      WriteCrashRecordLine(
        "CRASH: fault is %s+0x%zX (module base %p)", moduleName, offset, static_cast<void*>(faultModule)
      );
    }

    std::uintptr_t stackFrames[64]{};
    std::uint32_t frameCount = moho::PLAT_GetCallStack(exceptionInfo->ContextRecord, 64, stackFrames);
    if (frameCount == 0u) {
      // A fault late in shutdown comes after PLAT_Exit has released the symbol
      // handler, and the walk then yields nothing. Bring it back for the report.
      moho::PLAT_Init();
      frameCount = moho::PLAT_GetCallStack(exceptionInfo->ContextRecord, 64, stackFrames);
    }
    if (frameCount == 0u) {
      scfa::Logf("CRASH callstack: unavailable.");
      WriteCrashRecordLine("CRASH callstack: unavailable.");
      return;
    }

    const fa::string callstackText = moho::PLAT_FormatCallstack(0, static_cast<std::int32_t>(frameCount), stackFrames);

    // One Logf per frame. scfa::Logf formats through a bounded buffer, so a
    // single multi-line call silently loses everything past the first frame or
    // two -- which is precisely the part that names the faulting engine code.
    scfa::Logf("CRASH callstack: %u frames", static_cast<unsigned int>(frameCount));
    WriteCrashRecordLine("CRASH callstack: %u frames", static_cast<unsigned int>(frameCount));
    const char* const text = callstackText.c_str();
    std::size_t lineStart = 0u;
    for (std::size_t i = 0u;; ++i) {
      const char ch = text[i];
      if (ch != '\n' && ch != '\0') {
        continue;
      }
      std::size_t lineLength = i - lineStart;
      if (lineLength > 400u) {
        lineLength = 400u; // keep each line well inside Logf's buffer
      }
      if (lineLength != 0u) {
        scfa::Logf("CRASH   %.*s", static_cast<int>(lineLength), text + lineStart);
        WriteCrashRecordLine("CRASH   %.*s", static_cast<int>(lineLength), text + lineStart);
      }
      if (ch == '\0') {
        break;
      }
      lineStart = i + 1u;
    }

    // Raw return addresses as well: when symbolisation fails for a frame the
    // text above says nothing useful, but these still resolve against main.pdb.
    for (std::uint32_t frame = 0u; frame < frameCount; ++frame) {
      scfa::Logf("CRASH   frame[%u] = %p", frame, reinterpret_cast<const void*>(stackFrames[frame]));
      WriteCrashRecordLine("CRASH   frame[%u] = %p", frame, reinterpret_cast<const void*>(stackFrames[frame]));
    }
  }

  /**
   * Handles unhandled structured exceptions: writes the local crash report first, then offers WER ReportFault when
   * `/bugreport` is present, then shows the local crash-report dialog.
   */
  LONG WINAPI TopLevelExceptionFilter(
    _EXCEPTION_POINTERS* const exceptionInfo
  )
  {
    if (exceptionInfo == nullptr || exceptionInfo->ExceptionRecord == nullptr) {
      return EXCEPTION_CONTINUE_SEARCH;
    }

    // The full report first, before anything that can block or fail: all
    // threads, registers, modules, log tail. Everything after this line is
    // best-effort.
    scfa::diag::CrashReportContext reportContext{};
    reportContext.exceptionInfo = exceptionInfo;
    (void)scfa::diag::WriteCrashReport(reportContext);
    (void)scfa::diag::WriteCrashMinidump(exceptionInfo);

    // Same record into the engine log and the legacy per-crash file.
    LogCrashSummaryAndCallstack(exceptionInfo);

    if (moho::sMainWindow != nullptr) {
      (void)::DestroyWindow(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(moho::sMainWindow->GetHandle())));
    }

    if (moho::CFG_GetArgOption("/bugreport", 0, nullptr)) {
      // Windows Error Reporting, opt-in. The game log and dxdiag are still
      // generated and registered as report attachments, as the BugSplat
      // callback used to do.
      moho::PLAT_CreateGameLogForReport();
      PLAT_CreateDxdiagForReport();
      SuspendSiblingThreadsForCrashReport();
      TryReportFault(exceptionInfo);
    }

    if (exceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_BREAKPOINT) {
      return EXCEPTION_CONTINUE_SEARCH;
    }

    scfa::diag::ShowCrashReportDialog(scfa::diag::CrashLatestReportPath());
    return EXCEPTION_CONTINUE_SEARCH;
  }
#endif // SCFA_PLATFORM_WINDOWS: the Windows-key hook, the crash dialog and the exception filter

} // namespace

/**
 * Puts the text on the clipboard.
 */
bool moho::WIN_CopyToClipboard(
  const wchar_t* const text
)
{
  if (text == nullptr) {
    return false;
  }
  return platform::window::SetClipboardText(scfa::STR_WideToUtf8(text).c_str());
}

/**
 * Re-initializes the shared wakeup timer baseline used by the main loop.
 */
void moho::register_startTime()
{
  new (&wakeupTimer) scfa::time::Timer();
}

/**
 * Restores the wakeup timer duration lane to the process-default infinity
 * value used at startup.
 */
void moho::register_wakeupTimer()
{
  wakeupTimerDur = kInfiniteWakeupMs;
}

/**
 * Returns the task stage run before each frame's window events.
 */
moho::CTaskStage& moho::WIN_GetBeforeEventsStage()
{
  static CTaskStage sBeforeEventsStage;
  return sBeforeEventsStage;
}

/**
 * Returns the task stage run before each frame's idle wait.
 */
moho::CTaskStage& moho::WIN_GetBeforeWaitStage()
{
  static CTaskStage sBeforeWaitStage;
  return sBeforeWaitStage;
}

/**
 * Lazily constructs and returns one process-global wait-handle set used by
 * WinApp main-loop wait orchestration.
 */
moho::CWaitHandleSet* moho::WIN_GetWaitHandleSet()
{
  static CWaitHandleSet sWaitHandleSet{};
  return &sWaitHandleSet;
}

/**
 * Converts non-negative relative timeout to an absolute wakeup deadline and
 * keeps only the earliest deadline; negative input requests immediate wake.
 */
void moho::WIN_SetWakeupTimer(
  float milliseconds
)
{
  float resolvedWakeup = 0.0f;
  if (milliseconds >= 0.0f) {
    const float absoluteWakeupMs = scfa::time::CyclesToMilliseconds(wakeupTimer.ElapsedCycles()) + milliseconds;
    if (wakeupTimerDur <= absoluteWakeupMs) {
      return;
    }
    milliseconds = absoluteWakeupMs;
    resolvedWakeup = milliseconds;
  }

  wakeupTimerDur = resolvedWakeup;
}

/**
 * Requests immediate exit from the active wx app main loop. The two
 * addresses are byte-identical bodies of this one definition.
 */
void moho::WIN_AppRequestExit()
{
  gShellApp->ExitMainLoop();
}

/**
 * Updates the process-global main-window owner pointer.
 */
void moho::WIN_SetMainWindow(
  ShellWindow* const mainWindow
)
{
  sMainWindow = mainWindow;
}

namespace
{
  // Added in our engine implementation: `/testinput <file>`, a test run's scripted input
  // (platform/sdl/TestInput.h). Its console steps run through CON_Execute, and every logged line
  // reaches its waits.
  class TestInputLogTarget final : public scfa::LogTarget
  {
  public:
    TestInputLogTarget()
      : scfa::LogTarget(true)
    {}

    void OnMessage(
      const scfa::LogSeverity level,
      const fa::string& message,
      const fa::vector<fa::string>& context,
      const int previousDepth
    ) override
    {
      (void)level;
      (void)context;
      (void)previousDepth;
      platform::window::test::NoteLogLine(message.c_str());
    }
  };

  void RunTestInputCommand(
    const char* const command
  )
  {
    moho::CON_Execute(command);
  }

  void StartTestInput()
  {
    fa::vector<fa::string> args;
    if (!moho::CFG_GetArgOption("/testinput", 1, &args) || args.empty()) {
      return;
    }
    static TestInputLogTarget sLogTarget; // registered for the rest of the process
    (void)platform::window::test::Start(args[0].c_str(), &RunTestInputCommand);
  }
} // namespace

/**
 * Drives app bootstrap, frame pumping, and shutdown around the IWinApp interface.
 */
void moho::WIN_AppExecute(
  IWinApp* const app
)
{
  if (app == nullptr) {
    return;
  }

  sSupComApp = app;
  // The window system (platform/Window.h, SDL3) before anything makes a window (issue #407).
  if (!platform::window::Init()) {
    WIN_OkBox("Forged Alliance", "The window system could not be started. See the log for the reason.");
    sSupComApp = nullptr;
    return;
  }
  // A touch screen's fingers, where the window system's touch host takes them (issue #480).
  moho::touch::Install();
#if !SCFA_PLATFORM_WINDOWS
  // No low-level keyboard hook: the window system keeps the desktop's keys (issue #256).
  HMODULE const selfModule = ::GetModuleHandleW(nullptr);
#else
  const HMODULE module = ::GetModuleHandleW(nullptr);
  sWindowHook = ::SetWindowsHookExW(WH_KEYBOARD_LL, &WindowHook, module, 0);

  HMODULE selfModule = nullptr;
  ::GetModuleHandleExW(
    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
    reinterpret_cast<LPCWSTR>(&WindowHook),
    &selfModule
  );
#endif
  // enterLoop = false: wx initialises and builds the MohoApp, and the loop
  // below pumps it.
  ShellEntry(static_cast<ShellInstanceHandle>(selfModule), nullptr, nullptr, 0, false);

  if (!HasCorrectPlatform()) {
    WIN_OkBox(
      "Old OS Version",
      "This program needs Windows NT, 2000, XP or a later version to run.\n"
      "Windows 95, 98 and ME cannot be used."
    );
    sSupComApp = nullptr;
    return;
  }

  THREAD_SetAffinity(true);
  ::InitCommonControls();
  ::CoInitialize(nullptr);
  PLAT_Init();
  PLAT_CatchStructuredExceptions();
  wakeupTimer.Reset();
  wakeupTimerDur = kInfiniteWakeupMs;

  if (!app->Init()) {
    ::TerminateProcess(::GetCurrentProcess(), 1u);
  }
  // wxApp::m_exitOnFrameDelete = Yes and m_keepGoing = TRUE,
  // the flag this loop runs on.
  gShellApp->SetExitOnFrameDelete(true);
  ShellGetApp().SetKeepGoing();
  StartTestInput();

  platform::SetX87PrecisionControl(_PC_24); // _controlfp(0x20000, 0x30000)

  bool success = true;
  bool acceptNewEvent = true;
  for (;;) {
    while (acceptNewEvent) {
      ::SleepEx(0, TRUE);
      WIN_GetBeforeEventsStage().UserFrame();
      acceptNewEvent = false;
    }

    // Changed in our engine implementation: taking the message is the check, as a second
    // PeekMessage per pass was 7 % of an uncapped frame. TheApp->Dispatch() could also block, see
    // there.
    if (DispatchPendingMessage()) {
      success = true;
      continue;
    }

#if SCFA_PLATFORM_POSIX
    // Added in our engine implementation: a window size that has settled reaches the
    // device between frames.
    WSupComFrame::ApplyPendingResize();
#endif
    // Added in our engine implementation (issue #879): full screen follows a display that changed, between frames too.
    WSupComFrame::FollowDisplay();
    // Added in our engine implementation: where the frame's WM_PAINT would come, after the
    // messages and before idle.
    if (moho::D3D_RunDirectPaint()) {
      success = true;
    }

    // Changed in our engine implementation: with idle work done this goes on to the next frame
    // without asking for messages a second or third time; one that arrives now waits for the top of
    // the next frame.
    if (success) {
      success = gShellApp->ProcessIdle();
      if (success) {
        continue;
      }
    }

    if (!ShellGetApp().KeepGoing()) {
      break;
    }

    app->Main();
    // Added in our engine implementation (issue #412): the developer windows
    // draw once a frame.
    platform::tools::RenderAll();
    // Added in our engine implementation: a test run's scripted input takes its
    // next steps.
    platform::window::test::Tick();
    success = true;
    acceptNewEvent = true;

    WIN_GetBeforeWaitStage().UserFrame();

    const DWORD timeoutMs = ComputeWaitTimeoutMs();
    wakeupTimerDur = kInfiniteWakeupMs;
    // Added in our engine implementation: no paint message wakes this wait for a frame that
    // draws without one.
    WIN_GetWaitHandleSet()->MsgWaitEx(moho::D3D_IsDirectPaintPending() ? 0u : timeoutMs);
  }

  app->Destroy();
  WINX_Exit();
  PLAT_Exit();

  // Drain what the teardown queued, then let wx go.
  if (gShellApp != nullptr) {
    bool moreIdle = true;
    for (;;) {
      if (gShellApp->Pending()) {
        gShellApp->Dispatch();
        moreIdle = true;
        continue;
      }
      if (!moreIdle) {
        break;
      }
      moreIdle = gShellApp->ProcessIdle();
    }
    gShellApp->OnExit();
    ShellApp::CleanUp();
  }

#if SCFA_PLATFORM_WINDOWS
  if (sWindowHook != nullptr) {
    ::UnhookWindowsHookEx(sWindowHook);
    sWindowHook = nullptr;
  }
#endif

  RES_Exit();
  platform::window::Shutdown();
  sSupComApp = nullptr;
}

/**
 * Installs the engine top-level SEH filter.
 */
void moho::PLAT_CatchStructuredExceptions()
{
#if SCFA_PLATFORM_WINDOWS
  (void)::SetUnhandledExceptionFilter(&TopLevelExceptionFilter);
#endif
  // Elsewhere crashes are signals, which scfa/core/diagnostics/posix/DiagnosticsPosix.cpp reports.
}

/**
 * Produces one UTF-8 log-history text blob consumed by crash/report export
 * paths. The current logging backend already applies bounded history.
 */
fa::string moho::LOG_GetRecentLines(
  const std::uint32_t maxLines
)
{
  (void)maxLines;
  return scfa::GetRecentLogLines();
}

/**
 * Writes current in-memory log history to `<report_dir><app_short_name>.sclog`
 * and registers the generated file as a crash-report attachment.
 */
void moho::PLAT_CreateGameLogForReport()
{
  const fa::string recentLogLines = LOG_GetRecentLines(0);
  const char* const appShortName =
    (sSupComApp != nullptr && !sSupComApp->shortName.empty()) ? sSupComApp->shortName.c_str() : "SupCom";
  const std::wstring logFilePrefix =
    BuildWideStringPlusWideString(GetErrorReportOutputDirSnapshot(), scfa::STR_Utf8ToWide(appShortName));
  const std::wstring logFilePath = BuildWideStringPlusWideLiteral(logFilePrefix, L".sclog");

  HANDLE logFileHandle =
    ::CreateFileW(logFilePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (logFileHandle == INVALID_HANDLE_VALUE) {
    const fa::string errorText = WIN_GetLastError();
    const fa::string utf8Path = scfa::STR_WideToUtf8(logFilePath.c_str());
    scfa::Warnf(
      "PLAT_CreateGameLogForReport(\"%s\") could not create the log file: %s", utf8Path.c_str(), errorText.c_str()
    );
    return;
  }

  DWORD bytesWritten = 0;
  if (
    ::WriteFile(
      logFileHandle, recentLogLines.c_str(), static_cast<DWORD>(recentLogLines.size()), &bytesWritten, nullptr
    ) == FALSE
  ) {
    const fa::string errorText = WIN_GetLastError();
    const fa::string utf8Path = scfa::STR_WideToUtf8(logFilePath.c_str());
    scfa::Warnf(
      "PLAT_CreateGameLogForReport(\"%s\") could not write the log file: %s", utf8Path.c_str(), errorText.c_str()
    );
    (void)::CloseHandle(logFileHandle);
    return;
  }

  PLAT_RegisterFileForErrorReport(logFilePath.c_str());
  (void)::CloseHandle(logFileHandle);
}

/**
 * Reads one registry value payload into `outData` and returns byte count read.
 * The read size is clamped to 0x100 bytes.
 */
std::uint32_t moho::PLAT_GetRegistryValue(
  const char* const keyPath,
  void* const outData,
  const std::uint32_t maxDataBytes
)
{
  (void)maxDataBytes;
  if (keyPath == nullptr || outData == nullptr) {
    return 0;
  }

#if !SCFA_PLATFORM_WINDOWS
  // No registry: nothing to read, as for a key Windows doesn't have (the Linux client, issue #255).
  scfa::Logf("PLAT_GetRegistryValue: Could not open registry key \"%s\"", keyPath);
  return 0;
#else
  fa::vector<std::uint8_t> keyBuffer{};
  keyBuffer.resize(std::strlen(keyPath) + 1U);

  char* const mutableKeyPath = reinterpret_cast<char*>(keyBuffer.begin());
  std::strcpy(mutableKeyPath, keyPath);
  const ParsedRegistryPath parsedPath = ParseRegistryPathInPlace(mutableKeyPath);

  HKEY openedKey = nullptr;
  if (::RegOpenKeyExA(parsedPath.rootKey, parsedPath.subKey, 0, 0x20019u, &openedKey) != ERROR_SUCCESS) {
    scfa::Logf("PLAT_GetRegistryValue: Could not open registry key \"%s\"", keyPath);
    return 0;
  }

  DWORD bytesRead = 0x100u;
  if (
    ::RegQueryValueExA(openedKey, parsedPath.valueName, nullptr, nullptr, static_cast<LPBYTE>(outData), &bytesRead) !=
    ERROR_SUCCESS
  ) {
    (void)::RegCloseKey(openedKey);
    scfa::Logf("PLAT_GetRegistryValue: Could not read registry key \"%s\"", keyPath);
    return 0;
  }

  (void)::RegCloseKey(openedKey);
  return bytesRead;
#endif
}

/**
 * Returns the clipboard's text in UTF-8, empty when it holds none.
 */
fa::string moho::WIN_GetClipboardText()
{
  // The window system reads the clipboard's text as UTF-8 on every platform (issue #409).
  return fa::string(platform::window::GetClipboardText().c_str());
}

namespace
{
  // Added in our engine implementation (dedicated-server plan WPL.4, WPR.12):
  // WIN_OkBox's box (moho/misc/WinPlatform.cpp), MB_SETFOREGROUND.
  void ShowOkBox(
    const scfa::StrArg caption,
    const scfa::StrArg text
  )
  {
    (void)platform::window::ShowMessageBox(
      moho::sMainWindow != nullptr ? moho::sMainWindow->GetPlatformWindow() : nullptr, caption, text, false
    );
  }

  [[maybe_unused]] const bool gOkBoxPresenterSet = (moho::sOkBoxPresenter = &ShowOkBox, true);

  // Added in our engine implementation (dedicated-server plan WPL.4): sAppExitMainLoop, what cfunc_EndLoggingStatsL
  // (moho/misc/StatItem.cpp) did before the move.
  void AppExitMainLoop()
  {
    if (gShellApp != nullptr) {
      gShellApp->ExitMainLoop();
    }
  }

  [[maybe_unused]] const bool gAppExitMainLoopSet = (moho::sAppExitMainLoop = &AppExitMainLoop, true);

  // Added in our engine implementation (dedicated-server plan WPL.4): the event pump
  // CSimDriver::PerformNextEvent (moho/sim/SimDriver.cpp) ran before the move.
  void AppPumpEvents()
  {
    // The game's windowless replay player (/replaykeyframes) has no shell: nothing to pump.
    if (gShellApp == nullptr) {
      return;
    }
    bool keepIdle = true;
    for (;;) {
      if (gShellApp->Pending()) {
        gShellApp->Dispatch();
        keepIdle = true;
        continue;
      }

      if (!keepIdle) {
        break;
      }

      keepIdle = gShellApp->ProcessIdle();
    }
  }

  [[maybe_unused]] const bool gAppPumpEventsSet = (moho::APP_SetEventPump(&AppPumpEvents), true);

  // Added in our engine implementation (dedicated-server plan WPL.4): sAppPumpStep, the loop body of
  // PausedMainThread::WaitUntilResumedAndDelete (moho/misc/PausedThread.cpp) before the move.
  bool AppPumpStep(
    bool& processIdle
  )
  {
    if (gShellApp != nullptr && gShellApp->Pending()) {
      gShellApp->Dispatch();
      return true;
    }

    // Added in our engine implementation (issue #412): the developer windows (the Lua debugger
    // that holds the main thread here) draw while it waits.
    platform::tools::RenderAll();
    // Added in our engine implementation: a test run's scripted input goes on while the
    // debugger holds the thread.
    platform::window::test::Tick();
    if (processIdle && gShellApp != nullptr) {
      processIdle = gShellApp->ProcessIdle();
    }
    return false;
  }

  [[maybe_unused]] const bool gAppPumpStepSet = (moho::sAppPumpStep = &AppPumpStep, true);
} // namespace

/**
 * Destroys all managed dialog/frame windows and unlinks their registry slots.
 */
void moho::WINX_Exit()
{
  if (WWinLogWindow* const logWindow = sLogWindowTarget.dialog; logWindow != nullptr) {
    delete logWindow; // ~WWinLogWindow detaches it from the target
  }

  // The managed frames (managedFrames) were the emitter editors.
  WEmitterEditor::DestroyAll();
}

/**
 * Initializes splash PNG handler state, clears any existing splash object,
 * then loads and creates a splash-screen runtime when the file is available.
 */
void moho::WINX_InitSplash(
  const scfa::StrArg filename
)
{
  platform::window::HideSplash();

  int splashWidth = 1024;
  int splashHeight = 768;
  RECT desktopRect{};
  if (::GetWindowRect(nullptr, &desktopRect) != 0) {
    splashWidth = desktopRect.right - desktopRect.left;
    if (splashWidth >= 1600) {
      splashWidth = 1600;
    }
    // top - bottom, so the height comes out as 1200.
    splashHeight = desktopRect.top - desktopRect.bottom;
    if (splashHeight < 1200) {
      splashHeight = 1200;
    }
  }

  (void)platform::window::ShowSplash(filename, splashWidth, splashHeight);
}

/**
 * Lazily allocates the global log window object and stores it under the
 * shared log-window target lock.
 */
void moho::WINX_PrecreateLogWindow()
{
  if (sLogWindowTarget.dialog != nullptr) {
    return;
  }

  WWinLogWindow* const createdLogWindow = new WWinLogWindow();
  fa::mutex::scoped_lock lock(sLogWindowTarget.lock);
  sLogWindowTarget.dialog = createdLogWindow;
}

/**
 * Added in our engine implementation (issue #412): Dialog::ShowModal's loop for the developer windows on Dear ImGui.
 * The window system's events go through the shell as in the main loop, and the developer windows are drawn.
 */
void moho::WINX_RunModal(
  const std::function<bool()>& done
)
{
  while (!done()) {
    if (gShellApp == nullptr) {
      return;
    }
    while (gShellApp->Pending()) {
      gShellApp->Dispatch();
    }
    if (!ShellGetApp().KeepGoing()) {
      return;
    }
    platform::tools::RenderAll();
    ::Sleep(5);
  }
}

/**
 * Deletes the active splash-screen object through its deleting-dtor slot and
 * clears the global splash pointer.
 */
void moho::WINX_ExitSplash()
{
  platform::window::HideSplash();
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif
