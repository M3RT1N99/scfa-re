// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (dedicated-server plan WPL.5): the crash diagnostics of
// scfa/core/diagnostics (CrashHooks.h, CrashReport.h, ProbeWatch.h) for the Linux build, in
// place of CrashHooks.cpp, CrashReport.cpp and ProbeWatch.cpp, which are built on dbghelp,
// vectored exception handlers, minidumps and the debug registers.
//
// What is kept: scfa_diag.log beside the executable, fatal signals and std::terminate written
// as a text report (reason, the faulting thread's stack, the registered sections) to
// scfa_crash_latest.txt and scfa_crash_<time>.txt beside the executable, and the report's path
// on stderr. The signal then goes to what took it before the engine: the system's core dump, or
// Android's record of the crash. Memory watches and code probes are not available.

#if !SCFA_PLATFORM_WINDOWS

#include "scfa/core/diagnostics/BuildInfo.h"
#include "scfa/core/diagnostics/CrashHooks.h"
#include "scfa/core/diagnostics/CrashReport.h"
#include "scfa/core/diagnostics/ProbeWatch.h"
#include "scfa/core/utils/BackgroundLogFile.h"
#include "scfa/core/utils/Global.h"
#include "platform/posix/Backtrace.h"
#include "platform/posix/SystemPosix.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>

#include <csignal>
#include <print>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace
{
  constexpr std::size_t kPathBytes = 4096;
  constexpr int kMaxFrames = 64;

  struct CrashSection
  {
    const char* name = nullptr;
    scfa::diag::CrashSectionWriter writer = nullptr;
    int priority = 0;
  };

  std::array<CrashSection, 8> gSections{};
  int gSectionCount = 0;
  /// The report writer's state, as in CrashReport.cpp: idle, writing, or done for a fatal error (then a nested
  /// fault and the faults after it write nothing). A failed assertion's report (scfa::TakeAssertFailureReport) goes
  /// back to idle, as the game goes on. A fatal fault on another thread meanwhile waits for either, as it ends the
  /// process.
  enum class ReportState : int
  {
    Idle,
    Writing,
    FatalWritten,
  };
  std::atomic<ReportState> gReportState{ReportState::Idle};
  thread_local bool tWritingReport = false; // this thread writes the report now (a nested fault)
  thread_local bool tInFatalSignal = false; // this thread's fatal signal was taken (OnFatalSignal)

  char gExeDir[kPathBytes]{};
  char gDiagLogPath[kPathBytes]{};
  char gReportPath[kPathBytes]{};
  char gLatestReportPath[kPathBytes]{};
  char gDumpPath[kPathBytes]{};

  /// The directory of the running executable, with a trailing '/'.
  const char* ExeDir()
  {
    if (gExeDir[0] == '\0') {
#if SCFA_PLATFORM_ANDROID // the client is a library in the app's process, where /proc/self/exe is the app runtime
      // The program path the app named (SystemPosix.h), found here once before a fatal signal can ask:
      // InstallCrtDiagnosticHooks writes its line to the log beside it.
      const std::string exe = platform::posix::ExecutablePath();
      const std::size_t slash = exe.rfind('/');
      std::snprintf(
        gExeDir, sizeof(gExeDir), "%s", slash != std::string::npos ? exe.substr(0, slash + 1).c_str() : "./"
      );
#else
      char exe[kPathBytes]{};
      const ssize_t length = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
      if (length > 0) {
        exe[length] = '\0';
        char* const slash = std::strrchr(exe, '/');
        if (slash != nullptr) {
          slash[1] = '\0';
        }
        std::snprintf(gExeDir, sizeof(gExeDir), "%s", exe);
      } else {
        std::snprintf(gExeDir, sizeof(gExeDir), "./");
      }
#endif
    }
    return gExeDir;
  }

  void AppendToFile(
    const char* const path,
    const char* const text,
    const std::size_t length
  )
  {
    const int fd = ::open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0) {
      return;
    }
    std::size_t written = 0;
    while (written < length) {
      const ssize_t put = ::write(fd, text + written, length - written);
      if (put <= 0) {
        break;
      }
      written += static_cast<std::size_t>(put);
    }
    (void)::close(fd);
  }

  void WriteStack(
    std::FILE* const sink,
    const int skipFrames
  )
  {
    void* frames[kMaxFrames]{};
    const int count = platform::posix::Backtrace(frames, kMaxFrames);
    for (int index = skipFrames; index < count; ++index) {
      char line[1024]{};
      scfa::diag::DiagDescribeAddress(frames[index], line, sizeof(line));
      // As a C string: std::format prints a char array whole, its NULs included.
      std::println(sink, "  #{:02} {} {}", index - skipFrames, frames[index], static_cast<const char*>(line));
    }
  }

  constexpr std::array kFatalSignals{SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
  using SignalHandler = void (*)(int, siginfo_t*, void*);

  /// What took each of them before the engine: on Android the system's own handler, which writes its record of the
  /// crash and lets Android know of one, elsewhere the default action or a memory checker.
  std::array<struct sigaction, kFatalSignals.size()> gEarlierActions{};

  void OnFatalSignal(int signalNumber, siginfo_t* info, void* context);
  void OnEarlyFatalSignal(int signalNumber, siginfo_t* info, void* context);

  /// SA_NODEFER: a fault in the handler itself comes to the handler too. The kernel would end the process at once for
  /// one that is blocked.
  void TakeFatalSignals(
    const SignalHandler handler,
    const int flags
  )
  {
    struct sigaction action{};
    action.sa_sigaction = handler;
    action.sa_flags = SA_SIGINFO | SA_NODEFER | flags;
    sigemptyset(&action.sa_mask);
    for (std::size_t index = 0; index < kFatalSignals.size(); ++index) {
      struct sigaction earlier{};
      if (
        ::sigaction(kFatalSignals[index], &action, &earlier) == 0 && earlier.sa_sigaction != &OnFatalSignal &&
        earlier.sa_sigaction != &OnEarlyFatalSignal
      ) {
        gEarlierActions[index] = earlier;
      }
    }
  }

  /// Gives the signal to what took it before the engine, once the handler that calls this has returned: to the code it
  /// interrupted, so that the stack is the crash's own. A fault happens again by itself there, with its address; what
  /// was sent (abort's) is sent again.
  void PassOn(
    const int signalNumber,
    const siginfo_t* const info
  )
  {
    const auto found = std::find(kFatalSignals.begin(), kFatalSignals.end(), signalNumber);
    (void)::sigaction(signalNumber, &gEarlierActions[static_cast<std::size_t>(found - kFatalSignals.begin())], nullptr);
    if (info->si_code <= 0) {
      sigset_t only{};
      sigemptyset(&only);
      sigaddset(&only, signalNumber);
      (void)::pthread_sigmask(SIG_BLOCK, &only, nullptr); // until the handler returns
      (void)::raise(signalNumber);
    }
  }

  const char* SignalName(
    const int signalNumber
  )
  {
    switch (signalNumber) {
    case SIGSEGV:
      return "SIGSEGV (segmentation fault)";
    case SIGBUS:
      return "SIGBUS (bus error)";
    case SIGFPE:
      return "SIGFPE (arithmetic exception)";
    case SIGILL:
      return "SIGILL (illegal instruction)";
    case SIGABRT:
      return "SIGABRT (abort)";
    default:
      return "fatal signal";
    }
  }

  void OnFatalSignal(
    const int signalNumber,
    siginfo_t* const info,
    void*
  )
  {
    if (!tInFatalSignal) { // else what follows failed itself, and what it has written is all there will be
      tInFatalSignal = true;
      char reason[256]{};
      std::snprintf(reason, sizeof(reason), "%s at address %p", SignalName(signalNumber), info->si_addr);
      scfa::diag::CrashReportContext context{};
      context.reason = reason;
      scfa::diag::HandleFatalPath(context);
    }
    PassOn(signalNumber, info);
  }

  /// Until InstallCrtDiagnosticHooks runs (static initialisation, early startup): the signal
  /// and the raw stack on stderr, async-signal-safe.
  void OnEarlyFatalSignal(
    const int signalNumber,
    siginfo_t* const info,
    void*
  )
  {
    char line[128];
    const int length = std::snprintf(
      line,
      sizeof(line),
      "fatal signal %d at address %p before the diagnostic hooks; stack:\n",
      signalNumber,
      info->si_addr
    );
    (void)::write(2, line, static_cast<std::size_t>(length));
    void* frames[kMaxFrames];
    const int count = platform::posix::Backtrace(frames, kMaxFrames);
    platform::posix::BacktraceSymbolsFd(frames, count, 2);
    PassOn(signalNumber, info);
  }

  // Priority 100: before the reflection pre-registration phase (101, StaticInitPhase.h).
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wprio-ctor-dtor"
  __attribute__((constructor(100))) void InstallEarlyFatalSignalTrace()
  {
    TakeFatalSignals(&OnEarlyFatalSignal, SA_RESETHAND);
  }
#pragma clang diagnostic pop

  void OnTerminate()
  {
    scfa::diag::CrashReportContext context{};
    context.reason = "std::terminate";
    scfa::diag::HandleFatalPath(context);
    std::abort();
  }
} // namespace

namespace scfa::diag
{
  void InstallCrtDiagnosticHooks(
    const CrtDiagOptions& options
  )
  {
    (void)options; // CRT heap validation is MSVC's.

    // An alternate stack, so a stack overflow can still be reported.
    static std::array<char, 64 * 1024> sAlternateStack{};
    stack_t alternate{};
    alternate.ss_sp = sAlternateStack.data();
    alternate.ss_size = sAlternateStack.size();
    (void)::sigaltstack(&alternate, nullptr);

    // glibc loads its unwinder at the first call, which takes memory: here, not in a crash that broke the heap.
    void* frame = nullptr;
    (void)platform::posix::Backtrace(&frame, 1);

    TakeFatalSignals(&OnFatalSignal, SA_ONSTACK);
    std::set_terminate(&OnTerminate);
    DiagLine("diagnostic hooks installed (POSIX: fatal signals, std::terminate)");
  }

  const char* DiagLogPath()
  {
    if (gDiagLogPath[0] == '\0') {
      std::snprintf(gDiagLogPath, sizeof(gDiagLogPath), "%sscfa_diag.log", ExeDir());
    }
    return gDiagLogPath;
  }

  void DiagLine(
    const char* const format,
    ...
  )
  {
    char line[2048]{};
    const std::time_t now = std::time(nullptr);
    std::tm parts{};
    (void)::localtime_r(&now, &parts);
    int length = static_cast<int>(std::strftime(line, sizeof(line), "%Y-%m-%d %H:%M:%S ", &parts));

    va_list arguments;
    va_start(arguments, format);
    const int body =
      std::vsnprintf(line + length, sizeof(line) - static_cast<std::size_t>(length) - 1, format, arguments);
    va_end(arguments);
    if (body > 0) {
      length = std::min<int>(length + body, static_cast<int>(sizeof(line)) - 2);
    }
    line[length++] = '\n';
    AppendToFile(DiagLogPath(), line, static_cast<std::size_t>(length));
  }

  void DiagLogStack(
    const char* const tag
  )
  {
    DiagLine("stack (%s):", tag != nullptr ? tag : "");
    void* frames[kMaxFrames]{};
    const int count = platform::posix::Backtrace(frames, kMaxFrames);
    for (int index = 1; index < count; ++index) {
      char line[1024]{};
      DiagDescribeAddress(frames[index], line, sizeof(line));
      DiagLine("  #%02d %s", index - 1, line);
    }
  }

  void DiagDescribeAddress(
    const void* const address,
    char* const out,
    const std::size_t outBytes
  )
  {
    if (out == nullptr || outBytes == 0) {
      return;
    }
    Dl_info info{};
    if (::dladdr(address, &info) == 0 || info.dli_fname == nullptr) {
      std::snprintf(out, outBytes, "%p", address);
      return;
    }
    const char* const slash = std::strrchr(info.dli_fname, '/');
    const char* const module = slash != nullptr ? slash + 1 : info.dli_fname;
    const auto offset = reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(info.dli_fbase);
    if (info.dli_sname != nullptr) {
      const auto symbolOffset =
        reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(info.dli_saddr);
      std::snprintf(
        out,
        outBytes,
        "%s+0x%zx [%s+0x%zx]",
        module,
        static_cast<std::size_t>(offset),
        info.dli_sname,
        static_cast<std::size_t>(symbolOffset)
      );
    } else {
      std::snprintf(out, outBytes, "%s+0x%zx", module, static_cast<std::size_t>(offset));
    }
  }

  bool DiagSymbolsReady()
  {
    return true;
  }

  void AddCrashSection(
    const char* const name,
    const CrashSectionWriter writer,
    const int priority
  )
  {
    if (name == nullptr || writer == nullptr || gSectionCount >= static_cast<int>(gSections.size())) {
      return;
    }
    int at = gSectionCount;
    while (at > 0 && gSections[at - 1].priority > priority) {
      gSections[at] = gSections[at - 1];
      --at;
    }
    gSections[at] = CrashSection{name, writer, priority};
    ++gSectionCount;
  }

  namespace
  {
    /// `<exe dir>/scfa_crash_YYYYMMDD_HHMMSS.txt`, `_assert.txt` for a failed assertion's report (the game goes on
    /// after one, so the crash after it keeps it), and the dump beside it with the same stem.
    void NameReport(
      const bool assertion
    )
    {
      const std::time_t now = std::time(nullptr);
      std::tm parts{};
      (void)::localtime_r(&now, &parts);
      char stamp[32]{};
      (void)std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &parts);
      const char* const suffix = assertion ? "_assert" : "";
      std::snprintf(gReportPath, sizeof(gReportPath), "%sscfa_crash_%s%s.txt", ExeDir(), stamp, suffix);
      std::snprintf(gDumpPath, sizeof(gDumpPath), "%sscfa_crash_%s%s.dmp", ExeDir(), stamp, suffix);
    }
  } // namespace

  const char* CrashReportPath()
  {
    if (gReportPath[0] == '\0') {
      NameReport(false);
    }
    return gReportPath;
  }

  const char* CrashLatestReportPath()
  {
    if (gLatestReportPath[0] == '\0') {
      std::snprintf(gLatestReportPath, sizeof(gLatestReportPath), "%sscfa_crash_latest.txt", ExeDir());
    }
    return gLatestReportPath;
  }

  const char* CrashDumpPath()
  {
    if (gDumpPath[0] == '\0') {
      NameReport(false);
    }
    return gDumpPath;
  }

  bool WriteCrashReport(
    const CrashReportContext& context
  )
  {
    const auto takeWriter = [] {
      ReportState expected = ReportState::Idle;
      return gReportState.compare_exchange_strong(expected, ReportState::Writing);
    };
    if (!takeWriter()) {
      if (tWritingReport) {
        return false; // a nested fault inside the writer
      }
      // Another thread writes a report: wait for it (up to 5 s), as the caller may end the process. After an
      // assertion's this one follows, after a fatal one none.
      const timespec tenMilliseconds{0, 10'000'000};
      for (int waited = 0; waited < 500 && gReportState.load() == ReportState::Writing; ++waited) {
        (void)::nanosleep(&tenMilliseconds, nullptr);
      }
      if (!takeWriter()) {
        return false;
      }
    }
    // Taken only once this call owns the writer, so a refused report takes nothing.
    const bool assertion = scfa::TakeAssertFailureReport();
    tWritingReport = true;
    struct StateOnExit
    {
      ReportState next;
      ~StateOnExit()
      {
        tWritingReport = false;
        gReportState.store(next);
      }
    } const stateOnExit{assertion ? ReportState::Idle : ReportState::FatalWritten};
    NameReport(assertion);

    // Straight into the newest report's file, the one players send: should the writer fail on the way, its lines are
    // there. The report's own file is copied from it.
    const char* const reportPath = CrashReportPath();
    std::FILE* const sink = std::fopen(CrashLatestReportPath(), "w");
    if (sink == nullptr) {
      return false;
    }
    std::setvbuf(sink, nullptr, _IOLBF, 0);

    const std::time_t now = std::time(nullptr);
    std::println(sink, "FAF crash report (POSIX)");
    std::print(sink, "time: {}", std::ctime(&now));
    std::println(sink, "process: {}", static_cast<int>(::getpid()));
    std::println(sink, "reason: {}", context.reason != nullptr ? context.reason : "(unknown)");

    const CrashSectionInfo info{};
    int section = 0;
    for (; section < gSectionCount && gSections[section].priority < kAfterModulesPriority; ++section) {
      std::println(sink, "\n== {} ==", gSections[section].name);
      gSections[section].writer(sink, info);
    }
    std::println(sink, "\n== Stack ==");
    WriteStack(sink, 1);
    for (; section < gSectionCount; ++section) {
      std::println(sink, "\n== {} ==", gSections[section].name);
      gSections[section].writer(sink, info);
    }
    std::fclose(sink);

    if (std::FILE* const source = std::fopen(CrashLatestReportPath(), "r")) {
      if (std::FILE* const copy = std::fopen(reportPath, "w")) {
        char buffer[4096];
        std::size_t got = 0;
        while ((got = std::fread(buffer, 1, sizeof(buffer), source)) > 0) {
          (void)std::fwrite(buffer, 1, got, copy);
        }
        std::fclose(copy);
      }
      std::fclose(source);
    }
    DiagLine("crash report written: %s (%s)", reportPath, context.reason != nullptr ? context.reason : "");
    return true;
  }

  void WriteEnvironmentReport(
    std::FILE* const sink
  )
  {
    std::println(sink, "Commit    : {}", BuildIdentity());
    char exe[kPathBytes]{};
    const ssize_t exeLength = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    std::println(sink, "exe       : {}", exeLength > 0 ? exe : "(unknown)");
    if (std::FILE* const cmdline = std::fopen("/proc/self/cmdline", "rb")) {
      char args[kPathBytes]{};
      const std::size_t got = std::fread(args, 1, sizeof(args) - 1, cmdline);
      std::fclose(cmdline);
      for (std::size_t i = 0; i + 1 < got; ++i) {
        if (args[i] == '\0') {
          args[i] = ' ';
        }
      }
      std::println(sink, "cmdline   : {}", static_cast<const char*>(args));
    }
    utsname system{};
    if (::uname(&system) == 0) {
      std::println(sink, "OS        : {} {} {}", system.sysname, system.release, system.machine);
    }
    std::println(sink, "CPUs      : {} logical", ::sysconf(_SC_NPROCESSORS_ONLN));
    if (std::FILE* const cpuinfo = std::fopen("/proc/cpuinfo", "r")) {
      char line[4096];
      bool model = false;
      bool flags = false;
      while ((!model || !flags) && std::fgets(line, sizeof(line), cpuinfo) != nullptr) {
        if (!model && std::strncmp(line, "model name", 10) == 0) {
          std::print(sink, "CPU model : {}", std::strchr(line, ':') != nullptr ? std::strchr(line, ':') + 2 : line);
          model = true;
        } else if (!flags && std::strncmp(line, "flags", 5) == 0) {
          std::print(sink, "CPU flags : {}", std::strchr(line, ':') != nullptr ? std::strchr(line, ':') + 2 : line);
          flags = true;
        }
      }
      std::fclose(cpuinfo);
    }
    const long pages = ::sysconf(_SC_PHYS_PAGES);
    const long pageSize = ::sysconf(_SC_PAGESIZE);
    if (pages > 0 && pageSize > 0) {
      std::println(sink, "RAM       : {} MB total", static_cast<long long>(pages) * pageSize / (1024LL * 1024LL));
    }
  }

  void WriteModuleList(
    std::FILE* const sink
  )
  {
    std::FILE* const maps = std::fopen("/proc/self/maps", "r");
    if (maps == nullptr) {
      return;
    }
    char line[kPathBytes];
    char last[kPathBytes]{};
    while (std::fgets(line, sizeof(line), maps) != nullptr) {
      const char* const path = std::strchr(line, '/');
      if (path != nullptr && std::strcmp(path, last) != 0) {
        std::snprintf(last, sizeof(last), "%s", path);
        std::fputs(path, sink);
      }
    }
    std::fclose(maps);
  }

  void HandleFatalPath(
    const CrashReportContext& context
  )
  {
    // First what takes no memory, as the crash may have broken the heap, which the report needs: the reason and this
    // thread's stack, then the log's last lines into its file.
    DiagLine("crash: %s", context.reason != nullptr ? context.reason : "(unknown)");
    DiagLogStack("crash");
    scfa::FlushBackgroundLog();
    if (WriteCrashReport(context)) {
      ShowCrashReportDialog(CrashReportPath());
    }
  }

  bool WriteCrashMinidump(
    _EXCEPTION_POINTERS* const exceptionInfo
  )
  {
    (void)exceptionInfo;
    return false;
  }

  void NoteSimLuaError(
    const char* const message
  )
  {
    (void)message; // The minidump-on-Lua-error aid is Windows only.
  }

  void CopyCrashReportToClipboard() {}

  void ShowCrashReportDialog(
    const char* const reportPath
  )
  {
    std::println(stderr, "FAF crashed; report: {}", reportPath != nullptr ? reportPath : "(none)");
  }

  bool ParseWatchSpec(
    const char* const spec
  )
  {
    DiagLine("memory watch \"%s\" ignored: not available on this platform", spec != nullptr ? spec : "");
    return false;
  }

  bool ParseProbeSpec(
    const char* const spec
  )
  {
    DiagLine("code probe \"%s\" ignored: not available on this platform", spec != nullptr ? spec : "");
    return false;
  }

  bool ParseFadepProbeRequest(
    const char* const text
  )
  {
    (void)text;
    return false;
  }

  void InstallProbeWatchHandler() {}

  void WriteProbeWatchSection(
    std::FILE* const sink,
    const CrashSectionInfo& info
  )
  {
    (void)info;
    std::println(sink, "(memory watches and code probes are not available on this platform)");
  }

  void ProbeWatchSelfTest() {}
} // namespace scfa::diag

#endif // !defined(_WIN32)
