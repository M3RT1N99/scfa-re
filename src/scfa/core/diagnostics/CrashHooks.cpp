// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "platform/EnvNames.h"

#include <crtdbg.h>
#include <csignal>
#include <dbghelp.h>

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

#include "scfa/core/diagnostics/CrashHooks.h"
#include "scfa/core/diagnostics/CrashReport.h"
#include "scfa/core/diagnostics/FirstUseText.h"

namespace scfa::diag
{
  namespace
  {

    // ---------------------------------------------------------------------
    // CRT / SEH diagnostic hooks.
    //
    // The debug CRT aborts inside ucrtbased with a stack the debugger cannot
    // walk (every frame resolves to data or to a non-return address), so the
    // one thing that actually names the fault -- the CRT's own report text,
    // e.g. "HEAP CORRUPTION DETECTED: after Normal block (#NNNN)" or an
    // invalid-parameter expression -- is discarded. These two hooks copy it
    // into scfa_diag.log beside the other probes.
    //
    // `/heapcheck` additionally turns on _CRTDBG_CHECK_ALWAYS_DF, which
    // validates the whole CRT heap on every allocation and free.
    //
    // Note this only covers the *CRT* heap. `scfa/core/utils/Global.cpp` replaces
    // `malloc`/`free` with the engine's own small-block allocator, so most engine
    // allocations never reach the CRT heap at all. The switch for that one is the
    // environment variable SCFA_HEAPWATCH=1, which makes the allocator's existing
    // stamp/validate probe watch every size class instead of the single stale
    // class it was pinned to. For an engine-side corruption that is the switch
    // that matters; this one is the backstop for whatever does reach the CRT.
    // ---------------------------------------------------------------------

    constinit FirstUseText<MAX_PATH * 2> gDiagLogPath;

    void WriteDiagLogPath(
      char* const out,
      const std::size_t bytes
    ) noexcept
    {
      char exePath[MAX_PATH] = {};
      const DWORD written = ::GetModuleFileNameA(nullptr, exePath, static_cast<DWORD>(sizeof(exePath)));
      if (written == 0u || written >= sizeof(exePath)) {
        (void)::strcpy_s(out, bytes, "scfa_diag.log");
        return;
      }
      char* const lastSlash = std::strrchr(exePath, '\\');
      if (lastSlash != nullptr) {
        *(lastSlash + 1) = '\0';
      } else {
        exePath[0] = '\0';
      }
      (void)::sprintf_s(out, bytes, "%sscfa_diag.log", exePath);
    }

  } // namespace

  // The log sits beside the executable, not in whatever the process happened to
  // make its working directory, so it can actually be found and handed over.
  const char* DiagLogPath()
  {
    return gDiagLogPath.Get(&WriteDiagLogPath);
  }

  void DiagLine(
    const char* const format,
    ...
  )
  {
    std::FILE* sink = nullptr;
    if (::fopen_s(&sink, DiagLogPath(), "a") != 0 || sink == nullptr) {
      return;
    }

    std::va_list args;
    va_start(args, format);
    (void)std::vfprintf(sink, format, args);
    va_end(args);

    (void)std::fputc(0x0A, sink);
    (void)std::fclose(sink);
  }

  // ---------------------------------------------------------------------
  // Self-symbolising backtrace.
  //
  // The reported fault is an abort raised on the sim thread from inside
  // ucrtbased, and the debugger cannot walk out of it: ucrtbased ships no
  // symbols here, so every frame above the break resolves to data or to a
  // non-return address and the one useful thing -- which engine call asked the
  // CRT to do something illegal -- is lost.
  //
  // The process does not need the debugger for that. main.exe is built with a
  // PDB and dbghelp.lib is already linked, so it can resolve its own return
  // addresses to function + file:line. Capturing the stack *inside* the handler
  // also beats reading it afterwards: the handler runs on the faulting thread
  // before any unwinding, so the frames above it are the real ones.
  // ---------------------------------------------------------------------

  bool DiagSymbolsReady()
  {
    // Asked for by any thread and by crash handlers, so nobody waits for the one that loads the symbols: until they
    // are in, the others get "no" and name an address by its module and offset. dbghelp takes one call at a time.
    enum : int
    {
      kUntried,
      kLoading,
      kFailed,
      kLoaded,
    };
    constinit static std::atomic<int> sState{kUntried};
    int state = sState.load(std::memory_order_acquire);
    if (state == kUntried && sState.compare_exchange_strong(state, kLoading, std::memory_order_acquire)) {
      (void)::SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS);
      // WinApp.cpp already initialises dbghelp for the crash reporter. A second
      // call fails with ERROR_INVALID_PARAMETER and that is fine - the handle is
      // already usable, so treat "already initialised" as success.
      const bool loaded =
        ::SymInitialize(::GetCurrentProcess(), nullptr, TRUE) != FALSE || ::GetLastError() == ERROR_INVALID_PARAMETER;
      state = loaded ? kLoaded : kFailed;
      sState.store(state, std::memory_order_release);
    }
    return state == kLoaded;
  }

  namespace
  {

  } // namespace

  void DiagDescribeAddress(
    const void* const address,
    char* const out,
    const std::size_t outBytes
  )
  {
    const auto raw = reinterpret_cast<DWORD64>(address);

    // Module + RVA always works, even with no symbols, and is what makes an
    // unresolved frame decodable offline against the map file.
    char moduleName[MAX_PATH] = "?";
    DWORD64 moduleBase = 0;
    HMODULE module = nullptr;
    if (
      ::GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        static_cast<LPCSTR>(address),
        &module
      ) != FALSE &&
      module != nullptr
    ) {
      moduleBase = reinterpret_cast<DWORD64>(module);
      char fullPath[MAX_PATH] = {};
      if (::GetModuleFileNameA(module, fullPath, static_cast<DWORD>(sizeof(fullPath))) != 0u) {
        const char* const slash = std::strrchr(fullPath, '\\');
        (void)::strcpy_s(moduleName, sizeof(moduleName), (slash != nullptr) ? (slash + 1) : fullPath);
      }
    }

    char symbolText[300] = {};
    if (DiagSymbolsReady()) {
      alignas(SYMBOL_INFO) unsigned char storage[sizeof(SYMBOL_INFO) + 256] = {};
      auto* const symbol = reinterpret_cast<SYMBOL_INFO*>(storage);
      symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
      symbol->MaxNameLen = 255;

      DWORD64 symbolOffset = 0;
      if (::SymFromAddr(::GetCurrentProcess(), raw, &symbolOffset, symbol) != FALSE) {
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD lineOffset = 0;
        // `_TRUNCATE`, never `sprintf_s`: a decorated template name runs to
        // `MaxNameLen` (255) and `line.FileName` is a full source path, so the
        // two of them overflow `symbolText` routinely. `sprintf_s` treats that
        // as an invalid parameter and aborts the process -- which is how a
        // perfectly loggable access violation turned into a CRT assertion box
        // with the real fault's stack already discarded.
        if (::SymGetLineFromAddr64(::GetCurrentProcess(), raw, &lineOffset, &line) != FALSE) {
          (void)::_snprintf_s(
            symbolText,
            sizeof(symbolText),
            _TRUNCATE,
            " %s+0x%llX (%s:%lu)",
            symbol->Name,
            symbolOffset,
            (line.FileName != nullptr) ? line.FileName : "?",
            line.LineNumber
          );
        } else {
          (void)::_snprintf_s(symbolText, sizeof(symbolText), _TRUNCATE, " %s+0x%llX", symbol->Name, symbolOffset);
        }
      }
    }

    (void)::_snprintf_s(
      out,
      outBytes,
      _TRUNCATE,
      "%08llX %s+0x%llX%s",
      raw,
      moduleName,
      (moduleBase != 0) ? (raw - moduleBase) : 0ull,
      symbolText
    );
  }

  void DiagLogStack(
    const char* const tag
  )
  {
    void* frames[40] = {};
    const USHORT captured = ::RtlCaptureStackBackTrace(1, 40, frames, nullptr);

    DiagLine("[STACK] %s tid=%lu frames=%u", tag, ::GetCurrentThreadId(), static_cast<unsigned>(captured));
    for (USHORT i = 0; i < captured; ++i) {
      char described[420] = {};
      DiagDescribeAddress(frames[i], described, sizeof(described));
      DiagLine("[STACK]   #%02u %s", static_cast<unsigned>(i), described);
    }
  }

  namespace
  {

    [[maybe_unused]] int CrtReportToDiagLog(
      const int reportType,
      char* const message,
      int* const returnValue
    )
    {
      static const char* const kKind[] = {"WARN", "ERROR", "ASSERT"};
      const char* const kind = (reportType >= 0 && reportType < 3) ? kKind[reportType] : "?";
      DiagLine("[CRTDIAG] %s: %s", kind, (message != nullptr) ? message : "(null)");
      DiagLogStack("crt-report");

      if (returnValue != nullptr) {
        *returnValue = 0; // do not force a breakpoint; let the CRT proceed
      }
      return 0; // fall through to the CRT's own reporting too
    }

    void DiagAbortSignalHandler(
      int
    )
    {
      DiagLine("[CRTDIAG] abort() raised");
      DiagLogStack("abort");
      // abort() is a process-killing path too (the CRT raises it for the
      // debug-heap reports and for failed runtime checks; /crashtest watch
      // ends in one). The full fatal path: report, dump, dialog.
      CrashReportContext reportContext{};
      reportContext.reason = "abort() raised (CRT fatal or runtime check)";
      HandleFatalPath(reportContext);
    }

    void DiagTerminateHandler()
    {
      DiagLine("[CRTDIAG] std::terminate (uncaught exception or noexcept violation)");
      DiagLogStack("terminate");
      // The full fatal path: report, dump, dialog. After the dialog closes,
      // let the CRT's own terminate run so behaviour is unchanged.
      CrashReportContext reportContext{};
      reportContext.reason = "std::terminate (uncaught exception or noexcept violation)";
      HandleFatalPath(reportContext);
      (void)std::signal(SIGABRT, SIG_DFL);
      std::abort();
    }

    void DiagPureCallHandler()
    {
      DiagLine("[CRTDIAG] pure virtual call");
      DiagLogStack("purecall");
      CrashReportContext reportContext{};
      reportContext.reason = "pure virtual call";
      HandleFatalPath(reportContext);
    }

    /// SCFA_LOGTHROW is set. Read before the handler that asks for it is installed.
    std::atomic<bool> gLogThrows{false};

    /// Whether one more may be logged of the `limit` that `logged` counts.
    bool TakeFromBudget(
      std::atomic<int>& logged,
      const int limit
    )
    {
      return logged.load(std::memory_order_relaxed) < limit && logged.fetch_add(1, std::memory_order_relaxed) < limit;
    }

    // First-chance, log-only. Always continues the search, so the debugger still
    // receives every exception exactly as before.
    LONG CALLBACK DiagVectoredHandler(
      EXCEPTION_POINTERS* const info
    )
    {
      if (info == nullptr || info->ExceptionRecord == nullptr) {
        return EXCEPTION_CONTINUE_SEARCH;
      }

      const DWORD code = info->ExceptionRecord->ExceptionCode;
      constexpr DWORD kCppException = 0xE06D7363u;

      // A C++ throw is an ordinary control-flow event in this engine, so it is
      // opt-in (SCFA_LOGTHROW=1) - useful for pinning the bad_alloc, far too noisy
      // by default.
      constinit static std::atomic<int> sThrowsLogged{0};
      constinit static std::atomic<int> sFaultsLogged{0};

      if (code == kCppException) {
        if (!gLogThrows.load(std::memory_order_relaxed) || !TakeFromBudget(sThrowsLogged, 40)) {
          return EXCEPTION_CONTINUE_SEARCH;
        }
        DiagLine("[FAULT] C++ throw");
        DiagLogStack("throw");
        return EXCEPTION_CONTINUE_SEARCH;
      }

      if (
        code != EXCEPTION_BREAKPOINT && code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
        code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_STACK_OVERFLOW
      ) {
        return EXCEPTION_CONTINUE_SEARCH;
      }

      if (!TakeFromBudget(sFaultsLogged, 12)) {
        return EXCEPTION_CONTINUE_SEARCH;
      }

      char detail[160] = {};
      if (code == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2) {
        const ULONG_PTR kind = info->ExceptionRecord->ExceptionInformation[0];
        const ULONG_PTR target = info->ExceptionRecord->ExceptionInformation[1];
        (void)::sprintf_s(
          detail,
          sizeof(detail),
          " %s address %08IX",
          (kind == 0) ? "reading" : ((kind == 1) ? "writing" : "executing"),
          target
        );
      }

      DiagLine(
        "[FAULT] code=0x%08lX at %08IX%s",
        code,
        reinterpret_cast<std::uintptr_t>(info->ExceptionRecord->ExceptionAddress),
        detail
      );
      DiagLogStack("fault");
      return EXCEPTION_CONTINUE_SEARCH;
    }

    void CrtInvalidParameterToDiagLog(
      const wchar_t* const expression,
      const wchar_t* const function,
      const wchar_t* const file,
      const unsigned int line,
      const std::uintptr_t
    )
    {
      DiagLine(
        "[CRTDIAG] invalid parameter: expr=%ls function=%ls file=%ls line=%u",
        (expression != nullptr) ? expression : L"(none)",
        (function != nullptr) ? function : L"(none)",
        (file != nullptr) ? file : L"(none)",
        line
      );
    }

  } // namespace

  void InstallCrtDiagnosticHooks(
    const CrtDiagOptions& options
  )
  {
    // All made before any handler is in, so a crash only reads them.
    (void)DiagLogPath();
    (void)CrashLatestReportPath();
    gLogThrows.store(::GetEnvironmentVariableA(SCFA_ENV("LOGTHROW"), nullptr, 0) != 0u, std::memory_order_relaxed);
    (void)_CrtSetReportHook(&CrtReportToDiagLog);
    (void)_set_invalid_parameter_handler(&CrtInvalidParameterToDiagLog);

    // Every route the CRT can take to kill the process, each one logging the
    // stack of whoever asked for it. The vectored handler is first-chance and
    // always continues the search, so a debugger still sees everything.
    (void)::AddVectoredExceptionHandler(1UL, &DiagVectoredHandler);
    (void)std::signal(SIGABRT, &DiagAbortSignalHandler);
    (void)std::set_terminate(&DiagTerminateHandler);
    (void)_set_purecall_handler(&DiagPureCallHandler);
    (void)_set_abort_behavior(0U, _WRITE_ABORT_MSG); // no modal box on abort

    DiagLine("[CRTDIAG] ==== run start, pid=%lu ====", ::GetCurrentProcessId());

    if (options.enableHeapCheck) {
      // _CRTDBG_CHECK_ALWAYS_DF walks every live block on every alloc and free.
      // On this engine that never gets past mounting the archives, so the
      // interval is selectable: SCFA_HEAPCHECK_EVERY=1/16/128/1024 (default
      // 1024) still narrows an overrun to the allocations either side of it,
      // at a cost the run survives.
      char interval[16]{};
      const DWORD intervalLen = ::GetEnvironmentVariableA(SCFA_ENV("HEAPCHECK_EVERY"), interval, sizeof(interval));
      int checkFlag = _CRTDBG_CHECK_EVERY_1024_DF;
      const char* checkName = "every 1024 allocations";
      if (intervalLen != 0U && intervalLen < sizeof(interval)) {
        if (std::strcmp(interval, "1") == 0) {
          checkFlag = _CRTDBG_CHECK_ALWAYS_DF;
          checkName = "on every alloc/free";
        } else if (std::strcmp(interval, "16") == 0) {
          checkFlag = _CRTDBG_CHECK_EVERY_16_DF;
          checkName = "every 16 allocations";
        } else if (std::strcmp(interval, "128") == 0) {
          checkFlag = _CRTDBG_CHECK_EVERY_128_DF;
          checkName = "every 128 allocations";
        }
      }

      [[maybe_unused]] int flags = _CrtSetDbgFlag(_CRTDBG_REPORT_FLAG);
      flags |= _CRTDBG_ALLOC_MEM_DF | checkFlag;
      (void)_CrtSetDbgFlag(flags);
      DiagLine("[CRTDIAG] /heapcheck on: validating the heap %s", checkName);
    }
  }

} // namespace scfa::diag
