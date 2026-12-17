// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation (`ren_BackgroundShaders`): the order in which the shader workers take their jobs.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <utility>

namespace scfa::gal::effects
{
  /** What a job is for; the workers take the first kind that has one. */
  enum class ShaderTurn : std::uint8_t
  {
    CacheRead, // reads an effect's compiled shaders from their files
    Awaited,   // compiles one a listed pipeline waits for (PipelineList.h)
    Rest,      // compiles one nothing has asked for yet
  };

  /** The workers' jobs: by turn, and within it in the order they came. Their lock guards it. */
  class ShaderJobQueue
  {
  public:
    using Job = std::function<void()>;

    void Push(
      const ShaderTurn turn,
      Job job
    )
    {
      mJobs[static_cast<std::size_t>(turn)].push_back(std::move(job));
    }

    [[nodiscard]] bool Empty() const noexcept
    {
      return std::ranges::all_of(mJobs, IsEmpty);
    }

    /** The next job. The queue isn't empty. */
    [[nodiscard]] Job Pop()
    {
      std::deque<Job>& jobs = *std::ranges::find_if_not(mJobs, IsEmpty);
      Job job = std::move(jobs.front());
      jobs.pop_front();
      return job;
    }

  private:
    // A lambda, as the standard library's member functions may not have their address taken.
    static constexpr auto IsEmpty = [](const std::deque<Job>& jobs) noexcept {
      return jobs.empty();
    };

    std::array<std::deque<Job>, 3> mJobs; // by ShaderTurn
  };
} // namespace scfa::gal::effects
