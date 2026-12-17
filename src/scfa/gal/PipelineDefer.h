// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation.
//
// `ren_AsyncPipelines`: a Direct3D 12 or Vulkan pipeline the driver hasn't built yet for a draw inside a
// PipelineDeferScope is built on a worker thread, and the draw is skipped until it is ready (a frame or two later),
// instead of the driver compiling it on the render thread. A compile there took 0.2-0.7 s when a unit type or a
// shader variant (ray-traced shadows turned on) first came into view, a visible freeze. Only the world's per-frame
// draws open the scope (meshes, the terrain and its decals): a draw that happens once (a thumbnail, a map bake)
// keeps building its pipeline in place, since skipping it would lose it.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <string>
#include <unordered_map>
#include <utility>

#include "platform/PlatformDefines.h"

#include "platform/PlatformDefines.h"

namespace scfa::gal
{
  /** `ren_AsyncPipelines`: 1 (the default) builds missing mesh pipelines on worker threads, 0 in place. */
  inline bool gAsyncPipelines = true;

  /**
   * The background builds run one after the other: on a phone, whose driver may need the memory of several for one, and
   * where PipelineBuildWatch.h can then tell which one it was.
   */
  inline constexpr bool kOnePipelineAtATime = SCFA_PLATFORM_ANDROID != 0;

  /** Pipelines building at once at most; a draw that finds them all busy is skipped and asks again next frame. */
  inline constexpr unsigned kMaxPendingPipelines = 4U;

  /** How many PipelineDeferScope are open (render thread only). */
  inline int gPipelineDeferDepth = 0;

  /** Draws that waited for their pipeline, in this frame so far and in the last one (render thread). */
  inline std::uint32_t gDeferredDraws = 0U;
  inline std::uint32_t gLastFrameDeferredDraws = 0U;

  /** Whether the pipelines known from earlier games (PipelineList.h) are still being built ahead (render thread). */
  inline bool gPipelineListBuilding = false;

  /**
   * `ren_PipelineSettle`: 1 (the default) builds missing pipelines in place for a few frames after the world's
   * pipelines were all replaced at once - an effect created or rebuilt (Dynamic Lights, Shadow Filtering, Detailed
   * water and the other live options that patch the mesh, terrain or water effects), or the world frame changing
   * format (HDR lighting on or off). Waiting then skipped nearly every world draw: one frame showed the ground and
   * units black, and the next ~20 left out trees and units while four pipelines built at a time. In place (up to
   * kPipelineSettleBudgetUs a frame), that is one longer frame instead. 0 lets those draws wait as any other.
   */
  inline bool gPipelineSettle = true;

  /** Frames in which a world draw builds a missing pipeline in place: the frame of the change and the next. */
  inline constexpr int kPipelineSettleFrames = 2;
  inline std::atomic<int> gPipelineSettleFramesLeft{0};

  /**
   * Time a settling frame may spend building pipelines in place (or waiting for a worker's). Pipelines an earlier
   * session made come from the disk cache in about a millisecond (HDR lighting on: no frame over 100 ms), but the
   * first Dynamic Lights switch on a machine compiles about a hundred, 5.5 s in place. Past the budget the draws wait
   * for workers again, so the terrain (drawn first) and most units are there and the rest come in a few frames later.
   */
  inline constexpr std::int64_t kPipelineSettleBudgetUs = 250000;
  inline std::int64_t gPipelineSettleSpentUs = 0; // this frame (render thread)

  /** Pipelines building at once while settling: the draws past the budget get theirs a few frames sooner. */
  inline constexpr unsigned kMaxPendingPipelinesSettling = 16U;

  /** The world's pipelines were all replaced (an effect created, the world frame's format changed). */
  inline void SettlePipelines() noexcept
  {
    gPipelineSettleFramesLeft.store(kPipelineSettleFrames, std::memory_order_relaxed);
  }

  [[nodiscard]] inline bool PipelinesSettling() noexcept
  {
    return gPipelineSettle && gPipelineSettleFramesLeft.load(std::memory_order_relaxed) > 0;
  }

  /** At the end of each frame (render thread). */
  inline void EndPipelineSettleFrame() noexcept
  {
    gLastFrameDeferredDraws = std::exchange(gDeferredDraws, 0U);
    gPipelineSettleSpentUs = 0;
    int left = gPipelineSettleFramesLeft.load(std::memory_order_relaxed);
    while (left > 0 && !gPipelineSettleFramesLeft.compare_exchange_weak(left, left - 1, std::memory_order_relaxed)) {}
  }

  /** How many builds may run at once now. */
  [[nodiscard]] inline unsigned MaxPendingPipelines() noexcept
  {
    return PipelinesSettling() ? kMaxPendingPipelinesSettling : kMaxPendingPipelines;
  }

  /** Counts a settling frame's time in an in-place build or a wait for a worker's (render thread). */
  struct PipelineSettleTimer
  {
    PipelineSettleTimer() noexcept
      : mActive(PipelinesSettling())
      , mStart(mActive ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{})
    {}
    ~PipelineSettleTimer()
    {
      if (mActive) {
        gPipelineSettleSpentUs +=
          std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - mStart).count();
      }
    }
    PipelineSettleTimer(const PipelineSettleTimer&) = delete;
    PipelineSettleTimer& operator=(const PipelineSettleTimer&) = delete;

  private:
    bool mActive;
    std::chrono::steady_clock::time_point mStart;
  };

  /** While one is alive, draws on the render thread may wait for their pipeline. */
  struct PipelineDeferScope
  {
    PipelineDeferScope() noexcept
    {
      ++gPipelineDeferDepth;
    }
    ~PipelineDeferScope()
    {
      --gPipelineDeferDepth;
    }
    PipelineDeferScope(const PipelineDeferScope&) = delete;
    PipelineDeferScope& operator=(const PipelineDeferScope&) = delete;
  };

  [[nodiscard]] inline bool PipelinesMayDefer() noexcept
  {
    return gAsyncPipelines && gPipelineDeferDepth > 0 &&
      !(PipelinesSettling() && gPipelineSettleSpentUs < kPipelineSettleBudgetUs);
  }

  /** A finished build's pipeline; a null one when the build threw (it is then kept as a failure, like one the driver
   * refused), so a worker's exception never reaches the draw that takes it. */
  template <class Handle>
  [[nodiscard]] Handle TakeBuiltPipeline(
    std::future<Handle>& build
  ) noexcept
  {
    try {
      return build.get();
    } catch (...) {
      return Handle{};
    }
  }

  /**
   * Moves every finished build from `pending` into `built`. A build stays in `pending` until a draw asks for its key
   * again.
   */
  template <class Handle>
  void CollectFinishedPipelines(
    std::unordered_map<std::string, std::future<Handle>>& pending,
    std::unordered_map<std::string, Handle>& built
  )
  {
    for (auto entry = pending.begin(); entry != pending.end();) {
      if (entry->second.valid() && entry->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        ++entry;
        continue;
      }
      if (entry->second.valid()) {
        built.emplace(entry->first, TakeBuiltPipeline(entry->second));
      }
      entry = pending.erase(entry);
    }
  }
} // namespace scfa::gal
