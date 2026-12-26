// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (see FrameSampler.h).

#include "scfa/core/diagnostics/FrameSampler.h"
#include "platform/EnvNames.h"

#if !SCFA_PLATFORM_WINDOWS
// The sampler suspends the main thread and walks its stack with DbgHelp: Windows only. The Linux
// client (issue #255) marks frames for nothing.
void scfa::diag::FrameSamplerMark() {}
#else

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <DbgHelp.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <print>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "scfa/core/diagnostics/CrashHooks.h"
#include "scfa/core/diagnostics/FrameSampler.h"
#include "scfa/core/utils/Logging.h"

namespace scfa::diag
{
  bool DiagSymbolsReady();

  namespace
  {
    constexpr std::size_t kMaxDepth = 48;
    constexpr std::size_t kRingSamples = 8192; // ~8 s at one sample a millisecond
    constexpr std::size_t kTopInclusive = 28;
    constexpr std::size_t kTopSelf = 12;
    constexpr std::size_t kTopCallerLeaves = 6; // the leaves whose caller chains are printed
    constexpr std::size_t kChainsPerLeaf = 3;
    constexpr std::uint32_t kCallerChainDepth = 10;
#if SCFA_ARCH_X64
    // A deeper stack is cut after kStackCopyWords: the walk stops there and keeps the frames it has. Behind the copy
    // lie kStackCopyRoom zero words, so unwinding a little past its end reads Rip 0, not heap data.
    constexpr std::size_t kStackCopyWords = 256 * 1024 / sizeof(std::uintptr_t);
    constexpr std::size_t kStackCopyRoom = 64;
#endif

    struct Sample
    {
      LONGLONG time = 0;
      std::uint32_t depth = 0;
      std::uintptr_t frames[kMaxDepth] = {};
    };

    struct Window
    {
      LONGLONG start = 0;
      LONGLONG end = 0;
      double milliseconds = 0.0;
    };

    struct SamplerState
    {
      double thresholdMs = 0.0;
      HANDLE target = nullptr;
      HANDLE wake = nullptr;
      LONGLONG frequency = 1;
      LONGLONG lastMark = 0;
      std::mutex sampling; // held while the target is suspended; taken for good when the process exits
#if SCFA_ARCH_X64
      ULONG_PTR stackLow = 0; // the target's stack
      ULONG_PTR stackHigh = 0;
      std::vector<std::uintptr_t> stackCopy = std::vector<std::uintptr_t>(kStackCopyWords + kStackCopyRoom);
#endif
      std::vector<Sample> ring = std::vector<Sample>(kRingSamples);
      std::atomic<std::uint64_t> written{0}; // samples taken so far (ring index = written % size)
      std::mutex windowsLock;
      std::deque<Window> windows;
      std::unordered_map<std::uintptr_t, std::pair<std::uintptr_t, std::string>>
        symbols;                                             // address -> function start, name
      std::string dumpPath;                                  // SCFA_FRAME_SAMPLER_DUMP, empty when off
      int dumpPhase = 0;                                     // the phase `folded` counts belong to
      std::unordered_map<std::string, std::uint32_t> folded; // whole stack, root first -> samples
    };

    SamplerState& State()
    {
      static SamplerState* const state = new SamplerState(); // never destroyed: the thread outlives statics
      return *state;
    }

    [[nodiscard]] LONGLONG Now() noexcept
    {
      LARGE_INTEGER value{};
      ::QueryPerformanceCounter(&value);
      return value.QuadPart;
    }

#if SCFA_ARCH_X64
    /**
     * Copies the suspended target's used stack, from Rsp up; returns the words copied, 0 when Rsp is not on that stack.
     * Another thread's stack has AddressSanitizer's redzones: not instrumented, and `volatile` keeps it from becoming
     * a memcpy, which the sanitizer intercepts.
     */
    [[clang::no_sanitize("address")]] std::size_t CopyStack(
      SamplerState& state,
      const CONTEXT& context
    )
    {
      if (context.Rsp < state.stackLow || context.Rsp >= state.stackHigh || context.Rsp % 8 != 0) {
        return 0U;
      }
      const auto* const from = reinterpret_cast<const volatile std::uintptr_t*>(context.Rsp);
      const std::size_t words =
        std::min<std::size_t>((state.stackHigh - context.Rsp) / sizeof(std::uintptr_t), kStackCopyWords);
      std::uintptr_t* const to = state.stackCopy.data();
      for (std::size_t index = 0; index < words; ++index) {
        to[index] = from[index];
      }
      return words;
    }

    /** Points what points into the copied part of the stack, in the copy and in the registers, at the copy. */
    void MoveToCopy(
      SamplerState& state,
      CONTEXT& context,
      const std::size_t words
    )
    {
      const std::uintptr_t from = context.Rsp;
      const std::uintptr_t to = reinterpret_cast<std::uintptr_t>(state.stackCopy.data());
      const auto move = [from, to, bytes = words * sizeof(std::uintptr_t)](auto& value) {
        if (value - from < bytes) {
          value += to - from;
        }
      };
      std::for_each_n(state.stackCopy.data(), words, move);
      std::fill_n(state.stackCopy.data() + words, kStackCopyRoom, 0U);
      for (DWORD64* const value :
           {&context.Rsp,
            &context.Rbp,
            &context.Rbx,
            &context.Rsi,
            &context.Rdi,
            &context.R8,
            &context.R9,
            &context.R10,
            &context.R11,
            &context.R12,
            &context.R13,
            &context.R14,
            &context.R15}) {
        move(*value);
      }
    }
#endif

    /**
     * Walks the stack from `context`; on x64 the stack is the copy that ends at `stackEnd`. Counts into the caller's
     * `depth`, and is not inlined, so that the frames walked before a fault stay.
     */
    [[gnu::noinline]] void Walk(
      CONTEXT& context,
      [[maybe_unused]] const std::uintptr_t* const stack,
      [[maybe_unused]] const std::uintptr_t* const stackEnd,
      std::uintptr_t* const frames,
      std::uint32_t& depth
    )
    {
#if SCFA_ARCH_X64
      // An Rsp past the end says that Rip was read from behind the copy.
      while (depth < kMaxDepth && context.Rip != 0 && context.Rsp <= reinterpret_cast<DWORD64>(stackEnd)) {
        frames[depth++] = static_cast<std::uintptr_t>(context.Rip);
        if (context.Rsp < reinterpret_cast<DWORD64>(stack) || context.Rsp + 8 > reinterpret_cast<DWORD64>(stackEnd)) {
          break;
        }
        DWORD64 imageBase = 0;
        PRUNTIME_FUNCTION const function = ::RtlLookupFunctionEntry(context.Rip, &imageBase, nullptr);
        if (function == nullptr) {
          // A leaf function: the return address is at the top of the stack.
          context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
          context.Rsp += 8;
          continue;
        }
        void* handlerData = nullptr;
        DWORD64 establisherFrame = 0;
        (void)::RtlVirtualUnwind(
          UNW_FLAG_NHANDLER, imageBase, context.Rip, function, &context, &handlerData, &establisherFrame, nullptr
        );
      }
#else
      frames[0] = static_cast<std::uintptr_t>(context.Eip);
      depth = 1U;
#endif
    }

    /** Walk under SEH: a stack in an unusual state must cost the sample, not the process. */
    std::uint32_t GuardedWalk(
      CONTEXT& context,
      const std::uintptr_t* const stack,
      const std::uintptr_t* const stackEnd,
      std::uintptr_t* const frames
    )
    {
      std::uint32_t depth = 0;
      __try {
        Walk(context, stack, stackEnd, frames, depth);
      } __except (EXCEPTION_EXECUTE_HANDLER) {}
      return depth;
    }

    void TakeSample(
      SamplerState& state
    )
    {
      CONTEXT context{};
      context.ContextFlags = CONTEXT_FULL;
      const std::uint64_t index = state.written.load(std::memory_order_relaxed);
      Sample& sample = state.ring[index % kRingSamples];
      bool read = false;
#if SCFA_ARCH_X64
      std::size_t words = 0;
#endif
      {
        const std::lock_guard<std::mutex> sampling(state.sampling);
        if (::SuspendThread(state.target) == static_cast<DWORD>(-1)) {
          return;
        }
        sample.time = Now();
        // Until the resume take no other lock, allocate nothing and log nothing: the target may hold the heap lock, the
        // loader lock or ntdll's function table lock, which unwinding needs. So x64 copies the stack and walks the
        // copy.
        read = ::GetThreadContext(state.target, &context) != FALSE;
#if SCFA_ARCH_X64
        words = read ? CopyStack(state, context) : 0U;
#endif
        (void)::ResumeThread(state.target);
      }
#if SCFA_ARCH_X64
      sample.depth = 0U;
      if (words != 0U) {
        MoveToCopy(state, context, words);
        const std::uintptr_t* const stack = state.stackCopy.data();
        sample.depth = GuardedWalk(context, stack, stack + words, sample.frames);
      }
#else
      sample.depth = read ? GuardedWalk(context, nullptr, nullptr, sample.frames) : 0U;
#endif
      state.written.store(index + 1U, std::memory_order_release);
    }

    const std::pair<std::uintptr_t, std::string>& Resolve(
      SamplerState& state,
      const std::uintptr_t address
    )
    {
      auto found = state.symbols.find(address);
      if (found != state.symbols.end()) {
        return found->second;
      }
      std::pair<std::uintptr_t, std::string> entry{address, {}};
      if (DiagSymbolsReady()) {
        alignas(SYMBOL_INFO) unsigned char storage[sizeof(SYMBOL_INFO) + 256] = {};
        auto* const symbol = reinterpret_cast<SYMBOL_INFO*>(storage);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = 255;
        DWORD64 offset = 0;
        if (::SymFromAddr(::GetCurrentProcess(), address, &offset, symbol) != FALSE) {
          entry.first = static_cast<std::uintptr_t>(symbol->Address);
          entry.second = symbol->Name;
        }
      }
      if (entry.second.empty()) {
        char described[420] = {};
        DiagDescribeAddress(reinterpret_cast<const void*>(address), described, sizeof(described));
        entry.second = described;
      }
      return state.symbols.emplace(address, std::move(entry)).first->second;
    }

    void Report(
      SamplerState& state,
      const Window& window
    )
    {
      std::unordered_map<std::uintptr_t, std::uint32_t> inclusive;
      std::unordered_map<std::uintptr_t, std::uint32_t> self;
      std::unordered_map<std::uintptr_t, const std::string*> names;
      std::uint32_t samples = 0;
      const std::uint64_t written = state.written.load(std::memory_order_acquire);
      const std::uint64_t first = written > kRingSamples ? written - kRingSamples : 0U;
      // Per leaf function, how often each chain of its callers appears: where the time goes.
      std::unordered_map<std::uintptr_t, std::unordered_map<std::string, std::uint32_t>> callers;
      std::unordered_set<std::uintptr_t> seen;
      for (std::uint64_t index = first; index < written; ++index) {
        const Sample& sample = state.ring[index % kRingSamples];
        if (sample.time < window.start || sample.time > window.end || sample.depth == 0U) {
          continue;
        }
        ++samples;
        seen.clear();
        std::string chain;
        std::uint32_t chained = 0;
        std::uintptr_t previous = 0;
        for (std::uint32_t depth = 0; depth < sample.depth; ++depth) {
          const auto& resolved = Resolve(state, sample.frames[depth]);
          names[resolved.first] = &resolved.second;
          if (depth == 0U) {
            ++self[resolved.first];
          } else if (chained < kCallerChainDepth && resolved.first != previous) {
            chain += " < ";
            chain += resolved.second;
            ++chained;
          }
          previous = resolved.first;
          if (seen.insert(resolved.first).second) {
            ++inclusive[resolved.first];
          }
        }
        ++callers[Resolve(state, sample.frames[0]).first][chain];
      }
      scfa::Logf("[FRAMESAMPLE] frame of %.1f ms: %u samples", window.milliseconds, samples);
      if (samples == 0U) {
        return;
      }
      const auto print =
        [&](const char* const kind, std::unordered_map<std::uintptr_t, std::uint32_t>& counts, const std::size_t top) {
        std::vector<std::pair<std::uint32_t, std::uintptr_t>> sorted;
        sorted.reserve(counts.size());
        for (const auto& [function, count] : counts) {
          sorted.emplace_back(count, function);
        }
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
          return a.first > b.first;
        });
        for (std::size_t index = 0; index < sorted.size() && index < top; ++index) {
          scfa::Logf(
            "[FRAMESAMPLE]   %s %5.1f%% %4u  %s",
            kind,
            100.0 * sorted[index].first / samples,
            sorted[index].first,
            names[sorted[index].second]->c_str()
          );
        }
      };
      print("incl", inclusive, kTopInclusive);
      print("self", self, kTopSelf);

      std::vector<std::pair<std::uint32_t, std::uintptr_t>> leaves;
      for (const auto& [function, count] : self) {
        leaves.emplace_back(count, function);
      }
      std::sort(leaves.begin(), leaves.end(), [](const auto& a, const auto& b) {
        return a.first > b.first;
      });
      for (std::size_t leaf = 0; leaf < leaves.size() && leaf < kTopCallerLeaves; ++leaf) {
        std::vector<std::pair<std::uint32_t, const std::string*>> chains;
        for (const auto& [chain, count] : callers[leaves[leaf].second]) {
          chains.emplace_back(count, &chain);
        }
        std::sort(chains.begin(), chains.end(), [](const auto& a, const auto& b) {
          return a.first > b.first;
        });
        for (std::size_t index = 0; index < chains.size() && index < kChainsPerLeaf; ++index) {
          scfa::Logf(
            "[FRAMESAMPLE]   path %4u  %s%s",
            chains[index].first,
            names[leaves[leaf].second]->c_str(),
            chains[index].second->c_str()
          );
        }
      }
    }

    /** Adds the newest sample's stack to the phase's counts, root first, one entry per function. */
    void FoldLastSample(
      SamplerState& state
    )
    {
      const std::uint64_t written = state.written.load(std::memory_order_acquire);
      if (written == 0U) {
        return;
      }
      const Sample& sample = state.ring[(written - 1U) % kRingSamples];
      if (sample.depth == 0U) {
        return;
      }
      std::string stack;
      std::uintptr_t previous = 0;
      for (std::uint32_t depth = sample.depth; depth-- > 0U;) {
        const auto& resolved = Resolve(state, sample.frames[depth]);
        if (resolved.first == previous) {
          continue; // a second return address in the same function
        }
        previous = resolved.first;
        if (!stack.empty()) {
          stack += ';';
        }
        for (const char c : resolved.second) {
          stack += c == ';' ? ':' : c;
        }
      }
      ++state.folded[stack];
    }

    /** Appends the finished phase's counts to `<path>.<phase>.folded` and clears them. */
    void FlushFolded(
      SamplerState& state
    )
    {
      if (state.folded.empty()) {
        return;
      }
      const std::string path = state.dumpPath + "." + std::to_string(state.dumpPhase) + ".folded";
      std::FILE* file = nullptr;
      if (::fopen_s(&file, path.c_str(), "ab") == 0 && file != nullptr) {
        for (const auto& [stack, count] : state.folded) {
          std::println(file, "{} {}", stack, count);
        }
        std::fclose(file);
      }
      scfa::Logf(
        "[FRAMESAMPLE] phase %d: %zu stacks written to %s", state.dumpPhase, state.folded.size(), path.c_str()
      );
      state.folded.clear();
    }

    DWORD WINAPI SamplerThread(
      LPVOID
    )
    {
      SamplerState& state = State();
      {
        char value[MAX_PATH]{};
        std::size_t length = 0U;
        if (::getenv_s(&length, value, sizeof(value), SCFA_ENV("FRAME_SAMPLER_DUMP")) == 0 && length > 1U) {
          state.dumpPath = value;
        }
      }
      (void)::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
      // A one-millisecond sleep needs the one-millisecond timer resolution.
      using TimeBeginPeriod = UINT(WINAPI*)(UINT);
      if (HMODULE const winmm = ::LoadLibraryA("winmm.dll"); winmm != nullptr) {
        if (
          auto const begin = reinterpret_cast<TimeBeginPeriod>(::GetProcAddress(winmm, "timeBeginPeriod"));
          begin != nullptr
        ) {
          (void)begin(1U);
        }
      }
      while (true) {
        if (::WaitForSingleObject(state.wake, 1U) == WAIT_OBJECT_0) {
          std::deque<Window> pending;
          {
            const std::lock_guard<std::mutex> lock(state.windowsLock);
            pending.swap(state.windows);
          }
          for (const Window& window : pending) {
            Report(state, window);
          }
        }
        if (!state.dumpPath.empty()) {
          const int phase = *static_cast<volatile const int*>(&dbg_FrameSamplerPhase);
          if (phase != state.dumpPhase) {
            FlushFolded(state);
            state.dumpPhase = phase;
          }
          TakeSample(state);
          if (phase != 0) {
            FoldLastSample(state);
          }
          continue;
        }
        TakeSample(state);
      }
    }
  } // namespace

  void FrameSamplerMark()
  {
    static const double threshold = [] {
      char value[16]{};
      std::size_t length = 0U;
      if (::getenv_s(&length, value, sizeof(value), SCFA_ENV("FRAME_SAMPLER")) != 0 || length == 0U) {
        return 0.0;
      }
      return std::atof(value);
    }();
    if (threshold <= 0.0) {
      return;
    }

    SamplerState& state = State();
    const LONGLONG now = Now();
    if (state.target == nullptr) {
      LARGE_INTEGER frequency{};
      ::QueryPerformanceFrequency(&frequency);
      state.frequency = frequency.QuadPart;
      state.thresholdMs = threshold;
      if (
        ::DuplicateHandle(
          ::GetCurrentProcess(),
          ::GetCurrentThread(),
          ::GetCurrentProcess(),
          &state.target,
          THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION,
          FALSE,
          0U
        ) == FALSE
      ) {
        state.target = nullptr;
        return;
      }
      state.wake = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
      (void)DiagSymbolsReady();
#if SCFA_ARCH_X64
      ::GetCurrentThreadStackLimits(&state.stackLow, &state.stackHigh);
#endif
      // atexit handlers run before the C runtime loads a DLL for its end and before ExitProcess ends the other
      // threads, so from here on no sample can leave this thread suspended.
      (void)std::atexit([] {
        State().sampling.lock();
      });
      HANDLE const thread = ::CreateThread(nullptr, 0U, &SamplerThread, nullptr, 0U, nullptr);
      if (thread != nullptr) {
        (void)::CloseHandle(thread);
      }
      state.lastMark = now;
      scfa::Logf("[FRAMESAMPLE] sampling this thread, reporting frames of %.0f ms and more", threshold);
      return;
    }

    const double milliseconds =
      1000.0 * static_cast<double>(now - state.lastMark) / static_cast<double>(state.frequency);
    if (milliseconds >= state.thresholdMs) {
      {
        const std::lock_guard<std::mutex> lock(state.windowsLock);
        state.windows.push_back(Window{state.lastMark, now, milliseconds});
      }
      (void)::SetEvent(state.wake);
    }
    state.lastMark = now;
  }
} // namespace scfa::diag
#endif // SCFA_PLATFORM_WINDOWS
