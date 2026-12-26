// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The debugging probes and memory watches (src/scfa/core/diagnostics/ProbeWatch.cpp, armed in the game by /w, /p,
// scfa_watch, scfa_probe and FADeepProbe requests from Lua): the spec parsers turn down what they can't arm, a watch on
// a variable reports the write to it, and the crash report's section lists it. Windows only: watches use the debug
// registers, as in the game. Probes (an int3 written into code) are not run here: one on a function of this test
// program stopped the process, which wasn't looked into yet.

#if SCFA_PLATFORM_WINDOWS

#include "scfa/core/diagnostics/CrashReport.h"
#include "scfa/core/diagnostics/ProbeWatch.h"

#include <gtest/gtest.h>

#include <Windows.h>

#include <cstdint>
#include <cstdio>
#include <future>
#include <regex>
#include <string>
#include <thread>

namespace
{
  /** Two values side by side in memory. */
  struct Neighbours
  {
    std::uint32_t watched; ///< What the watch covers and its report shows.
    std::uint32_t behind;  ///< Never 0, so that a report which reads on into it shows another value.
  };
  /** Aligned to 8 bytes, so that a read which is too wide stays inside it. */
  alignas(8) volatile Neighbours gPair = {0, 7};

  std::string Hex(
    const std::uintptr_t value
  )
  {
    char text[32] = {};
    (void)std::snprintf(text, sizeof(text), "%llX", static_cast<unsigned long long>(value));
    return text;
  }

  std::string Section()
  {
    std::FILE* const sink = std::tmpfile();
    if (sink == nullptr) {
      return {};
    }
    scfa::diag::CrashSectionInfo info{};
    scfa::diag::WriteProbeWatchSection(sink, info);
    std::fflush(sink);
    std::rewind(sink);
    std::string text;
    char buffer[512];
    while (std::fgets(buffer, sizeof(buffer), sink) != nullptr) {
      text += buffer;
    }
    std::fclose(sink);
    return text;
  }

  /** What the log holds since <address> was last armed as the first watch; it keeps earlier tests' reports too. */
  std::string LogSinceArmed(
    const std::uintptr_t address
  )
  {
    const std::string section = Section();
    const std::size_t armed = section.rfind(Hex(address) + " armed (watch 0)");
    return (armed != std::string::npos) ? section.substr(armed) : std::string();
  }

  /** The page the next write's report finds unreadable. */
  void* gPageToClose = nullptr;

  LONG CALLBACK ClosePageBeforeTheReport(
    EXCEPTION_POINTERS* const info
  )
  {
    if (info->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP) {
      DWORD before = 0;
      (void)::VirtualProtect(gPageToClose, 1, PAGE_NOACCESS, &before);
    }
    return EXCEPTION_CONTINUE_SEARCH;
  }

  /** Whether a debug register of the thread is on; only another thread can read them. */
  bool AnyWatchIsOn(
    const DWORD watchedThread = ::GetCurrentThreadId()
  )
  {
    CONTEXT context{};
    context.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    BOOL read = FALSE;
    std::thread([&] {
      const HANDLE thread = ::OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, watchedThread);
      if (thread != nullptr && ::SuspendThread(thread) != static_cast<DWORD>(-1)) {
        read = ::GetThreadContext(thread, &context);
        (void)::ResumeThread(thread);
      }
      (void)::CloseHandle(thread);
    }).join();
    EXPECT_NE(read, FALSE);
    return (context.Dr7 & 0xFF) != 0;
  }

  /** A watch left on would stop whatever uses its memory after the test. */
  struct ProbeWatch : testing::Test
  {
    void TearDown() override
    {
      scfa::diag::ClearWatches();
      EXPECT_FALSE(AnyWatchIsOn());
    }
  };
} // namespace

TEST_F(
  ProbeWatch,
  SpecsItCannotArmAreTurnedDown
)
{
  EXPECT_FALSE(scfa::diag::ParseWatchSpec(nullptr));
  EXPECT_FALSE(scfa::diag::ParseWatchSpec(""));
  EXPECT_FALSE(scfa::diag::ParseProbeSpec(nullptr));
  EXPECT_FALSE(scfa::diag::ParseProbeSpec(""));
  EXPECT_FALSE(scfa::diag::ParseProbeSpec("0"));
  EXPECT_FALSE(scfa::diag::ParseProbeSpec(":ecx+474")); // an expression without an address
  EXPECT_FALSE(scfa::diag::ParseFadepProbeRequest(nullptr));
  EXPECT_FALSE(scfa::diag::ParseFadepProbeRequest("FADeepProbe nothing"));
  EXPECT_FALSE(scfa::diag::ParseFadepProbeRequest("something else"));
}

TEST_F(
  ProbeWatch,
  AWatchReportsTheWrite
)
{
  scfa::diag::InstallProbeWatchHandler();

  // The watch, armed the way a FADeepProbe request from Lua arms it, by an address inside the watched dword.
  const std::uintptr_t watched = reinterpret_cast<std::uintptr_t>(&gPair.watched);
  ASSERT_TRUE(scfa::diag::ParseFadepProbeRequest(("FADeepProbe watchaddr " + Hex(watched + 1)).c_str()));
  EXPECT_TRUE(AnyWatchIsOn());
  gPair.watched = 0x42;
  reinterpret_cast<volatile std::uint8_t*>(&gPair.watched)[3] = 1; // the last byte it covers
  gPair.behind = 8;                                                // not covered

  // The values are those of the watched dword alone: https://github.com/Draiget/scfa-re/issues/919
  const std::string section = Section();
  EXPECT_NE(section.find("watch " + Hex(watched) + ": 2 report(s)"), std::string::npos) << section;
  const std::string log = LogSinceArmed(watched);
  const std::string line = Hex(watched) + " write by [0-9A-F]+, ";
  EXPECT_TRUE(std::regex_search(log, std::regex(line + "value 42, report 1\n"))) << section;
  EXPECT_TRUE(std::regex_search(log, std::regex(line + "value 1000042, report 2\n"))) << section;
}

// A request it cannot arm still replaces the watches before it, on the other threads as well.
TEST_F(
  ProbeWatch,
  ARequestThatArmsNothingTakesTheOldWatchOffEveryThread
)
{
  std::promise<DWORD> started;
  std::promise<void> end;
  std::thread other([&] {
    started.set_value(::GetCurrentThreadId());
    end.get_future().wait();
  });
  const DWORD otherId = started.get_future().get();

  EXPECT_TRUE(scfa::diag::ParseWatchSpec(Hex(reinterpret_cast<std::uintptr_t>(&gPair.watched)).c_str()));
  EXPECT_TRUE(AnyWatchIsOn());
  EXPECT_TRUE(AnyWatchIsOn(otherId));
  EXPECT_FALSE(scfa::diag::ParseWatchSpec(","));
  EXPECT_FALSE(AnyWatchIsOn());
  EXPECT_FALSE(AnyWatchIsOn(otherId));

  end.set_value();
  other.join();
}

// Each of the four debug registers covers its own 4 bytes and nothing behind them.
TEST_F(
  ProbeWatch,
  FourWatchesEachCoverTheirOwnBytes
)
{
  scfa::diag::InstallProbeWatchHandler();

  alignas(8) static volatile Neighbours pairs[4] = {};
  std::string spec;
  for (const volatile Neighbours& pair : pairs) {
    spec += (spec.empty() ? "" : ",") + Hex(reinterpret_cast<std::uintptr_t>(&pair.watched));
  }
  ASSERT_TRUE(scfa::diag::ParseWatchSpec(spec.c_str()));
  for (volatile Neighbours& pair : pairs) {
    reinterpret_cast<volatile std::uint8_t*>(&pair.watched)[3] = 1; // the last byte it covers
    pair.behind = 8;                                                // not covered
  }

  const std::string section = Section();
  for (const volatile Neighbours& pair : pairs) {
    const std::string address = Hex(reinterpret_cast<std::uintptr_t>(&pair.watched));
    EXPECT_NE(section.find("watch " + address + ": 1 report(s)"), std::string::npos) << section;
  }
}

// An offset from an address that is no multiple of 4: the start of the watch lies before that address.
TEST_F(
  ProbeWatch,
  AWatchThatStartsBeforeItsBaseIsNamedByItsAddress
)
{
  scfa::diag::InstallProbeWatchHandler();

  const std::uintptr_t watched = reinterpret_cast<std::uintptr_t>(&gPair.watched);
  ASSERT_TRUE(scfa::diag::ParseWatchSpec((Hex(watched + 3) + "+0").c_str()));
  gPair.watched = 0x43;

  const std::string log = LogSinceArmed(watched);
  EXPECT_TRUE(std::regex_search(log, std::regex("\n" + Hex(watched) + " write by [0-9A-F]+, value 43, "))) << log;
}

// Memory that goes away between the write and its report: the report shows 0, and the program goes on.
TEST_F(
  ProbeWatch,
  AReportOnMemoryThatIsGoneDoesNotCrash
)
{
  scfa::diag::InstallProbeWatchHandler();

  gPageToClose = ::VirtualAlloc(nullptr, 1, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
  ASSERT_NE(gPageToClose, nullptr);
  const std::uintptr_t watched = reinterpret_cast<std::uintptr_t>(gPageToClose);
  ASSERT_TRUE(scfa::diag::ParseWatchSpec(Hex(watched).c_str()));
  void* const first = ::AddVectoredExceptionHandler(1, &ClosePageBeforeTheReport);
  ASSERT_NE(first, nullptr);
  *static_cast<volatile std::uint32_t*>(gPageToClose) = 0x42;
  (void)::RemoveVectoredExceptionHandler(first);
  (void)::VirtualFree(gPageToClose, 0, MEM_RELEASE);

  const std::string log = LogSinceArmed(watched);
  EXPECT_TRUE(std::regex_search(log, std::regex(Hex(watched) + " write by [0-9A-F]+, value 0, report 1\n"))) << log;
}

// The game's own end-to-end check (/crashtest watch): arms a watch on a local and writes it.
TEST_F(
  ProbeWatch,
  SelfTestRunsThroughTheWholeWatchPath
)
{
  scfa::diag::InstallProbeWatchHandler();
  scfa::diag::ProbeWatchSelfTest();
  EXPECT_FALSE(AnyWatchIsOn()) << "the self-test left its watch on a stack slot that other code uses now";
  const std::string section = Section();
  EXPECT_NE(section.find("selftest: wrote, scratch=42"), std::string::npos) << section;
  EXPECT_NE(section.find("value 42, report 1", section.rfind("selftest: writing 0x42")), std::string::npos) << section;
}

#endif
