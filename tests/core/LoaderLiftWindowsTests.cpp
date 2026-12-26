// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// platform/LoaderLift.h on Windows, the priority read back from the system
// (https://github.com/Draiget/scfa-re/issues/1051).
#include "platform/PlatformDefines.h"

#if SCFA_PLATFORM_WINDOWS

#include <atomic>
#include <chrono>
#include <future>
#include <latch>
#include <memory>
#include <string>
#include <thread>
#include <typeinfo>
#include <utility>

#include <Windows.h>

#include <gtest/gtest.h>

#include "moho/resource/ResourceFactory.h"
#include "moho/resource/ResourceManager.h"
#include "moho/serialization/PrefetchHandleBase.h"
#include "platform/LoaderLift.h"
#include "scfa/core/reflection/Reflection.h"

namespace
{
  /** A loader of the given priority that sleeps on another thread until its end. */
  class SleepingLoader
  {
  public:
    explicit SleepingLoader(
      const int priority
    )
      : mThread([this, priority] {
        EXPECT_TRUE(::SetThreadPriority(::GetCurrentThread(), priority));
        mId = platform::LoaderId::Current();
        mReady.count_down();
        mEnd.wait();
      })
    {
      mReady.wait();
    }

    ~SleepingLoader()
    {
      mEnd.count_down();
      mThread.join();
    }

    SleepingLoader(const SleepingLoader&) = delete;
    SleepingLoader& operator=(const SleepingLoader&) = delete;

    [[nodiscard]] const platform::LoaderId& Id() const
    {
      return mId;
    }

    [[nodiscard]] int Priority()
    {
      return ::GetThreadPriority(mThread.native_handle());
    }

    void SetPriority(
      const int priority
    )
    {
      EXPECT_TRUE(::SetThreadPriority(mThread.native_handle(), priority));
    }

  private:
    platform::LoaderId mId;
    std::latch mReady{1};
    std::latch mEnd{1};
    std::thread mThread; // the last: it uses the rest
  };

  /** A thread of the given priority that waits for `loader` until told to leave, which it does by an exception. */
  class Waiter
  {
  public:
    Waiter(
      const platform::LoaderId& loader,
      const int priority
    )
      : mThread([this, &loader, priority] {
        EXPECT_TRUE(::SetThreadPriority(::GetCurrentThread(), priority));
        try {
          const platform::LoaderLift lift(loader);
          mWaits.count_down();
          mLeave.wait();
          throw 0;
        } catch (const int) { // the lift has ended by now
        }
      })
    {
      mWaits.wait();
    }

    void Leave()
    {
      mLeave.count_down();
      mThread.join();
    }

    Waiter(const Waiter&) = delete;
    Waiter& operator=(const Waiter&) = delete;

  private:
    std::latch mWaits{1};
    std::latch mLeave{1};
    std::thread mThread; // the last: it uses the rest
  };
} // namespace

TEST(
  LoaderLift,
  AnIdleLoaderHasTheWaitingThreadsPriorityForTheWait
)
{
  SleepingLoader loader(THREAD_PRIORITY_IDLE);
  EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_IDLE);
  Waiter waiter(loader.Id(), THREAD_PRIORITY_NORMAL);
  EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_NORMAL);
  waiter.Leave();
  EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_IDLE);
}

TEST(
  LoaderLift,
  ALoaderIsLiftedToTheHighestUntilTheLastOfTwoWaitingThreadsGoesOn
)
{
  for (const bool firstLeavesFirst : {true, false}) {
    for (const bool firstIsHigher : {true, false}) {
      SleepingLoader loader(THREAD_PRIORITY_IDLE);
      const int higher = THREAD_PRIORITY_ABOVE_NORMAL;
      const int lower = THREAD_PRIORITY_NORMAL;
      Waiter first(loader.Id(), firstIsHigher ? higher : lower);
      Waiter second(loader.Id(), firstIsHigher ? lower : higher);
      EXPECT_EQ(loader.Priority(), higher);
      (firstLeavesFirst ? first : second).Leave();
      EXPECT_EQ(loader.Priority(), higher);
      (firstLeavesFirst ? second : first).Leave();
      EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_IDLE);
    }
  }
}

TEST(
  LoaderLift,
  ALoaderOfHigherPriorityIsNotLowered
)
{
  SleepingLoader loader(THREAD_PRIORITY_ABOVE_NORMAL);
  Waiter waiter(loader.Id(), THREAD_PRIORITY_BELOW_NORMAL);
  EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_ABOVE_NORMAL);
  waiter.Leave();
  EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_ABOVE_NORMAL);
}

TEST(
  LoaderLift,
  APriorityThatNoLiftRaisedIsNotGivenBack
)
{
  SleepingLoader loader(THREAD_PRIORITY_BELOW_NORMAL);
  Waiter waiter(loader.Id(), THREAD_PRIORITY_BELOW_NORMAL);
  loader.SetPriority(THREAD_PRIORITY_NORMAL);
  waiter.Leave();
  EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_NORMAL);
}

TEST(
  LoaderLift,
  ALaterWaitingThreadRaisesWhatTheFirstOneDidNot
)
{
  for (const bool firstLeavesFirst : {true, false}) {
    SleepingLoader loader(THREAD_PRIORITY_IDLE);
    Waiter first(loader.Id(), THREAD_PRIORITY_IDLE);
    EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_IDLE);
    Waiter second(loader.Id(), THREAD_PRIORITY_NORMAL);
    EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_NORMAL);
    (firstLeavesFirst ? first : second).Leave();
    EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_NORMAL);
    (firstLeavesFirst ? second : first).Leave();
    EXPECT_EQ(loader.Priority(), THREAD_PRIORITY_IDLE);
  }
}

// Checks only that nothing crashes: there is no thread whose priority could be read.
TEST(
  LoaderLift,
  AnEndedLoaderAndNoLoaderAreLeftAlone
)
{
  platform::LoaderId ended;
  std::thread([&] {
    ended = platform::LoaderId::Current();
  }).join();
  const platform::LoaderLift gone(ended);
  const platform::LoaderLift nothing{platform::LoaderId()};
}

namespace
{
  struct LiftProbe
  {
    int value;
  };

  /** The resource type of the test's factory: the factory is found by it. */
  class LiftProbeTypeInfo final : public scfa::RType
  {
  public:
    LiftProbeTypeInfo()
    {
      scfa::PreRegisterRType(typeid(LiftProbe), this);
    }

    [[nodiscard]] const char* GetName() const override
    {
      return "scfa::LoaderLiftTestsProbe";
    }

    void Init() override
    {
      size_ = static_cast<int>(sizeof(LiftProbe));
      scfa::RType::Init();
      Finish();
    }
  };

  /** The preload stays on its thread until the test's go. */
  class LiftFactory final : public moho::ResourceFactory<LiftProbe>
  {
  public:
    std::shared_ptr<LiftProbe> LoadImpl(
      scfa::StrArg
    ) override
    {
      return std::make_shared<LiftProbe>();
    }

    std::shared_ptr<LiftProbe> PreloadImpl(
      scfa::StrArg
    ) override
    {
      thread = ::OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, ::GetCurrentThreadId());
      go.wait(false);
      return std::make_shared<LiftProbe>();
    }

    std::atomic<HANDLE> thread{nullptr};
    std::atomic<bool> go{false};
  };

  LiftProbeTypeInfo gLiftProbeType;
  LiftFactory gLiftFactory;

  constexpr std::chrono::seconds kHang{10};

  template <class Predicate>
  bool WaitFor(
    Predicate done
  )
  {
    const auto deadline = std::chrono::steady_clock::now() + kHang;
    while (!done()) {
      if (std::chrono::steady_clock::now() > deadline) {
        return false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
  }
} // namespace

// Through the engine's own wait: the prefetch thread is idle, and a request for the file it preloads waits for it.
TEST(
  LoaderLift,
  ThePrefetchThreadIsAsUrgentAsARequestThatWaitsForIt
)
{
  moho::RES_ActivatePendingFactories();
  gLiftFactory.thread = nullptr;
  gLiftFactory.go = false;
  // Every way out lets the preload go and puts the cvars back.
  struct SRestore
  {
    const int activityDelay = moho::res_PrefetcherActivityDelay;
    const int afterDelay = moho::res_AfterPrefetchDelay;

    ~SRestore()
    {
      gLiftFactory.go = true;
      gLiftFactory.go.notify_one();
      if (const HANDLE thread = gLiftFactory.thread.exchange(nullptr)) {
        (void)::CloseHandle(thread);
      }
      moho::res_PrefetcherActivityDelay = activityDelay;
      moho::res_AfterPrefetchDelay = afterDelay;
    }
  } const restore;
  moho::res_PrefetcherActivityDelay = 0; // the idle prefetcher waits seconds after the last load otherwise
  moho::res_AfterPrefetchDelay = 0;
  static int sRun = 0; // a file of its own for each repeat: a loaded one is not preloaded again
  const std::string path = "loader-lift-tests/" + std::to_string(sRun++) + ".probe";
  const moho::PrefetchHandleBase handle =
    moho::RES_GetResourceManager()->PrefetchResource(path.c_str(), scfa::RTypeOf<LiftProbe>());
  ASSERT_TRUE(
    WaitFor([] {
    return gLiftFactory.thread.load() != nullptr;
  })
  ) << "the prefetch thread did not start the preload";
  const HANDLE prefetcher = gLiftFactory.thread;
  EXPECT_EQ(::GetThreadPriority(prefetcher), THREAD_PRIORITY_IDLE);

  // detached, as in ResourceManagerTests: a request that hangs is reported instead of hanging the test
  std::promise<std::shared_ptr<void>> done;
  std::future<std::shared_ptr<void>> request = done.get_future();
  std::thread([done = std::move(done), path]() mutable {
    EXPECT_TRUE(::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_NORMAL));
    done.set_value(moho::RES_GetResource(path.c_str(), nullptr, scfa::RTypeOf<LiftProbe>()));
  }).detach();
  (void)WaitFor([prefetcher] {
    return ::GetThreadPriority(prefetcher) == THREAD_PRIORITY_NORMAL;
  });
  EXPECT_EQ(::GetThreadPriority(prefetcher), THREAD_PRIORITY_NORMAL);
  gLiftFactory.go = true;
  gLiftFactory.go.notify_one();
  ASSERT_EQ(request.wait_for(kHang), std::future_status::ready) << "the request did not end with the preload";
  EXPECT_NE(request.get(), nullptr);
  EXPECT_EQ(::GetThreadPriority(prefetcher), THREAD_PRIORITY_IDLE);
}

#endif
