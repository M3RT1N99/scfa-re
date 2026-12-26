// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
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
#include "scfa/core/diagnostics/CommandLineRedact.h"
#include "scfa/core/diagnostics/CrashHooks.h"
#include "scfa/core/diagnostics/CrashReport.h"
#include "scfa/core/diagnostics/FirstUseText.h"
#include "scfa/core/diagnostics/ProbeWatch.h"
#include "scfa/core/diagnostics/ReportNames.h"
#include "scfa/core/utils/BackgroundLogFile.h"
#include "scfa/core/utils/Global.h"
#include "platform/CommandLineQuote.h"
#include "platform/posix/Backtrace.h"
#include "platform/posix/SystemPosix.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cinttypes>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <string_view>

#include <csignal>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace
{
  constexpr std::size_t kPathBytes = 4096;
  constexpr int kMaxFrames = 64;
  constexpr char kNowhere[] = "/dev/null";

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

  constinit scfa::diag::ReportNames<kPathBytes> gReportNames;
  constinit scfa::diag::FirstUseText<kPathBytes> gLatestReportPath;
  constinit scfa::diag::FirstUseText<kPathBytes> gProgramPath;
  constinit scfa::diag::FirstUseText<kPathBytes> gCommandLine;

  /// The running program's path, empty when unknown.
  const char* ProgramPath()
  {
    return gProgramPath.Get([](char* const out, const std::size_t bytes) {
      (void)platform::posix::ReadExecutablePath(out, bytes);
    });
  }

  /// Where the program writes its reports, with a trailing '/'.
  std::string_view ReportFolder()
  {
    return scfa::diag::ReportFolderOf(ProgramPath());
  }

  /// A text put together in a buffer of its own; what doesn't fit is left out.
  template <std::size_t Bytes>
  struct FixedText
  {
    char text[Bytes];
    std::size_t length = 0;

    void Append(
      const std::string_view piece
    )
    {
      const std::size_t taken = std::min(piece.size(), Bytes - length);
      std::memcpy(text + length, piece.data(), taken);
      length += taken;
    }
  };

  /// Writes the process's arguments into `out` as one line, each quoted as GetCommandLine quotes it, so a path with a
  /// space stays one word. Values of secret options (tokens, the launcher's nonce) are [redact]: players share reports.
  void WriteCommandLine(
    char* const out,
    const std::size_t bytes
  )
  {
    char args[kPathBytes];
    const std::size_t got = platform::posix::ReadArguments(args, sizeof(args));
    FixedText<3 * kPathBytes> line; // the most is for empty arguments: one byte each, shown as `""` and a space
    for (std::size_t at = 0; at < got;) {
      const std::size_t length = ::strnlen(args + at, got - at);
      if (at != 0) {
        line.Append(" ");
      }
      platform::AppendQuotedArgument(std::string_view(args + at, length), [&line](const char c) {
        line.Append(std::string_view(&c, 1));
      });
      at += length + 1;
    }
    FixedText<kPathBytes> shown;
    scfa::diag::RedactCommandLine(
      std::string_view(line.text, line.length),
      [](const char* const piece, const std::size_t length, void* const context) {
      static_cast<FixedText<kPathBytes>*>(context)->Append(std::string_view(piece, length));
    },
      &shown
    );
    std::snprintf(out, bytes, "%.*s", static_cast<int>(shown.length), shown.text);
  }

  /// The command line as a report shows it, empty when unknown.
  const char* CommandLine()
  {
    return gCommandLine.Get(&WriteCommandLine);
  }

  constinit scfa::diag::FirstUseText<kPathBytes> gDiagLogPath;

  void WriteDiagLogPath(
    char* const out,
    const std::size_t bytes
  ) noexcept
  {
    char path[kPathBytes];
    const std::size_t length = platform::posix::ReadExecutablePath(path, sizeof(path));
    const std::string_view folder = scfa::diag::ReportFolderOf(std::string_view(path, length));
    std::snprintf(out, bytes, "%.*sscfa_diag.log", static_cast<int>(folder.size()), folder.data());
  }

  void WriteAll(
    const int fd,
    const char* const text,
    const std::size_t length
  )
  {
    std::size_t written = 0;
    while (written < length) {
      const ssize_t put = ::write(fd, text + written, length - written);
      if (put <= 0) {
        break;
      }
      written += static_cast<std::size_t>(put);
    }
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
    WriteAll(fd, text, length);
    (void)::close(fd);
  }

  /// The stream that reports are written through. Opening one takes memory, which a crash may have broken, so it is
  /// opened at the start, onto nothing, and pointed at a report's file when there is one. Null when that failed.
  std::atomic<std::FILE*> gReportStream{nullptr};
  char gReportStreamBuffer[4096];

  void PrepareReportStream()
  {
    if (gReportStream.load(std::memory_order_acquire) != nullptr) {
      return;
    }
    if (std::FILE* const stream = std::fopen(kNowhere, "w")) {
      std::setvbuf(stream, gReportStreamBuffer, _IOLBF, sizeof(gReportStreamBuffer)); // each line is out at once
      (void)::fcntl(fileno(stream), F_SETFD, FD_CLOEXEC);
      gReportStream.store(stream, std::memory_order_release);
    }
  }

  /// What `stream` writes from now on goes to `path`, emptied first; false when that can't be opened.
  bool PointStreamAt(
    std::FILE* const stream,
    const char* const path
  )
  {
    const int file = ::open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (file < 0) {
      return false;
    }
    const bool pointed = ::dup2(file, fileno(stream)) >= 0;
    (void)::fcntl(fileno(stream), F_SETFD, FD_CLOEXEC); // dup2 leaves it off
    (void)::close(file);
    std::clearerr(stream);
    return pointed;
  }

  void CopyFile(
    const char* const from,
    const char* const to
  )
  {
    const int source = ::open(from, O_RDONLY | O_CLOEXEC);
    if (source < 0) {
      return;
    }
    const int copy = ::open(to, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (copy >= 0) {
      char buffer[4096];
      ssize_t got = 0;
      while ((got = ::read(source, buffer, sizeof(buffer))) > 0) {
        WriteAll(copy, buffer, static_cast<std::size_t>(got));
      }
      (void)::close(copy);
    }
    (void)::close(source);
  }

  /// A text file read line by line in a crash handler, where std::fopen may not be called.
  class LineReader
  {
  public:
    explicit LineReader(
      const char* const path
    )
      : mFile(::open(path, O_RDONLY | O_CLOEXEC))
    {}

    ~LineReader()
    {
      if (mFile >= 0) {
        (void)::close(mFile);
      }
    }

    LineReader(const LineReader&) = delete;
    LineReader& operator=(const LineReader&) = delete;

    /// As std::fgets: the next line with its line break, in pieces when it is longer than `line`.
    template <std::size_t Bytes>
    bool Next(
      char (&line)[Bytes]
    )
    {
      std::size_t length = 0;
      while (length < Bytes - 1 && (mAt < mGot || Fill())) {
        line[length++] = mBuffer[mAt++];
        if (line[length - 1] == '\n') {
          break;
        }
      }
      line[length] = '\0';
      return length != 0;
    }

  private:
    bool Fill()
    {
      const ssize_t got = mFile >= 0 ? ::read(mFile, mBuffer, sizeof(mBuffer)) : 0;
      mAt = 0;
      mGot = got > 0 ? static_cast<std::size_t>(got) : 0;
      return mGot != 0;
    }

    int mFile;
    std::size_t mAt = 0;
    std::size_t mGot = 0;
    char mBuffer[1024];
  };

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
      const auto address = reinterpret_cast<std::uintptr_t>(frames[index]);
      std::fprintf(sink, "  #%02d 0x%" PRIxPTR " %s\n", index - skipFrames, address, line);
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
    // All made here, so a crash only reads them.
    (void)CommandLine();
    (void)DiagLogPath();
    (void)CrashLatestReportPath();
    PrepareReportStream();
    ::tzset(); // reads the time zone's file, which takes memory; localtime_r may leave that to its first call

    TakeFatalSignals(&OnFatalSignal, SA_ONSTACK);
    std::set_terminate(&OnTerminate);
    DiagLine("diagnostic hooks installed (POSIX: fatal signals, std::terminate)");
  }

  const char* DiagLogPath()
  {
    return gDiagLogPath.Get(&WriteDiagLogPath);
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
    void WriteReportNames(
      ReportNames<kPathBytes>::Names& names,
      const bool assertion
    )
    {
      const std::time_t now = std::time(nullptr);
      std::tm parts{};
      (void)::localtime_r(&now, &parts);
      char stamp[32]{};
      (void)std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &parts);
      const char* const suffix = assertion ? "_assert" : "";
      const std::string_view folder = ReportFolder();
      const auto name = [&](char (&path)[kPathBytes], const char* const extension) {
        const int length = static_cast<int>(folder.size());
        std::snprintf(path, sizeof(path), "%.*sscfa_crash_%s%s%s", length, folder.data(), stamp, suffix, extension);
      };
      name(names.report, ".txt");
      name(names.dump, ".dmp");
    }

    const ReportNames<kPathBytes>::Names& NewestReportNames()
    {
      return gReportNames.Newest([](ReportNames<kPathBytes>::Names& names) {
        WriteReportNames(names, false);
      });
    }
  } // namespace

  const char* CrashReportPath()
  {
    return NewestReportNames().report;
  }

  const char* CrashLatestReportPath()
  {
    return gLatestReportPath.Get([](char* const out, const std::size_t bytes) {
      const std::string_view folder = ReportFolder();
      std::snprintf(out, bytes, "%.*sscfa_crash_latest.txt", static_cast<int>(folder.size()), folder.data());
    });
  }

  const char* CrashDumpPath()
  {
    return NewestReportNames().dump;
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
    const char* const reportPath = gReportNames
                                     .Name([assertion](ReportNames<kPathBytes>::Names& names) {
      WriteReportNames(names, assertion);
    }).report;

    // Straight into the newest report's file, the one players send: should the writer fail on the way, its lines are
    // there. The report's own file is copied from it. From here on nothing takes memory: the crash may have broken the
    // heap, or stopped a thread that holds its lock.
    std::FILE* sink = gReportStream.load(std::memory_order_acquire);
    const bool prepared = sink != nullptr && PointStreamAt(sink, CrashLatestReportPath());
    if (!prepared) {
      // No stream from the start (no hooks, no /dev/null, too many open files): one that takes memory beats no report.
      sink = std::fopen(CrashLatestReportPath(), "w");
      if (sink == nullptr) {
        return false;
      }
      std::setvbuf(sink, nullptr, _IOLBF, 0);
    }

    const std::time_t now = std::time(nullptr);
    std::tm parts{};
    (void)::localtime_r(&now, &parts);
    char when[32]{};
    (void)::asctime_r(&parts, when); // std::ctime's text, with its line break
    std::fprintf(sink, "FAF crash report (POSIX)\n");
    std::fprintf(sink, "time: %s", when);
    std::fprintf(sink, "process: %d\n", static_cast<int>(::getpid()));
    std::fprintf(sink, "reason: %s\n", context.reason != nullptr ? context.reason : "(unknown)");
    // Commit, exe, command line (secrets redacted), OS, CPUs, RAM: which build crashed where, as on Windows.
    WriteEnvironmentReport(sink);

    const CrashSectionInfo info{};
    int section = 0;
    for (; section < gSectionCount && gSections[section].priority < kAfterModulesPriority; ++section) {
      std::fprintf(sink, "\n== %s ==\n", gSections[section].name);
      gSections[section].writer(sink, info);
    }
    std::fprintf(sink, "\n== Stack ==\n");
    WriteStack(sink, 1);
    for (; section < gSectionCount; ++section) {
      std::fprintf(sink, "\n== %s ==\n", gSections[section].name);
      gSections[section].writer(sink, info);
    }
    if (prepared) {
      std::fflush(sink);
      (void)PointStreamAt(sink, kNowhere); // kept for the next report
    } else {
      std::fclose(sink);
    }

    CopyFile(CrashLatestReportPath(), reportPath);
    DiagLine("crash report written: %s (%s)", reportPath, context.reason != nullptr ? context.reason : "");
    return true;
  }

  void WriteEnvironmentReport(
    std::FILE* const sink
  )
  {
    std::fprintf(sink, "Commit    : %s\n", BuildIdentity());
    const char* const exe = ProgramPath();
    std::fprintf(sink, "exe       : %s\n", exe[0] != '\0' ? exe : "(unknown)");
    if (const char* const commandLine = CommandLine(); commandLine[0] != '\0') {
      std::fprintf(sink, "cmdline   : %s\n", commandLine);
    }
    utsname system{};
    if (::uname(&system) == 0) {
      std::fprintf(sink, "OS        : %s %s %s\n", system.sysname, system.release, system.machine);
    }
    std::fprintf(sink, "CPUs      : %ld logical\n", ::sysconf(_SC_NPROCESSORS_ONLN));
    LineReader cpuinfo("/proc/cpuinfo");
    char line[4096];
    bool model = false;
    bool flags = false;
    while ((!model || !flags) && cpuinfo.Next(line)) {
      if (!model && std::strncmp(line, "model name", 10) == 0) {
        std::fprintf(sink, "CPU model : %s", std::strchr(line, ':') != nullptr ? std::strchr(line, ':') + 2 : line);
        model = true;
      } else if (!flags && std::strncmp(line, "flags", 5) == 0) {
        std::fprintf(sink, "CPU flags : %s", std::strchr(line, ':') != nullptr ? std::strchr(line, ':') + 2 : line);
        flags = true;
      }
    }
    const long pages = ::sysconf(_SC_PHYS_PAGES);
    const long pageSize = ::sysconf(_SC_PAGESIZE);
    if (pages > 0 && pageSize > 0) {
      const long long megabytes = static_cast<long long>(pages) * pageSize / (1024LL * 1024LL);
      std::fprintf(sink, "RAM       : %lld MB total\n", megabytes);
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
    // First what needs the least, as the crash may have broken anything: the reason and this thread's stack, then the
    // log's last lines into its file.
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
    std::fprintf(stderr, "FAF crashed; report: %s\n", reportPath != nullptr ? reportPath : "(none)");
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

  void ClearWatches() {}

  void InstallProbeWatchHandler() {}

  void WriteProbeWatchSection(
    std::FILE* const sink,
    const CrashSectionInfo& info
  )
  {
    (void)info;
    std::fprintf(sink, "(memory watches and code probes are not available on this platform)\n");
  }

  void ProbeWatchSelfTest() {}
} // namespace scfa::diag

#endif // !defined(_WIN32)
