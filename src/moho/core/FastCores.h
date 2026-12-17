// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace moho
{
  /**
   * Added in our engine implementation: the CPUs of a phone that a game runs best on, one bit each, by the kernel's
   * rating of every CPU's speed (cpu0's first): all but the slowest kind. 0 where there is nothing to choose: the
   * kernel rates none, the slowest are nearly as fast as the fastest, or most are of the slowest kind, and a game needs
   * those.
   */
  [[nodiscard]] constexpr std::uint64_t FastCores(
    const std::span<const unsigned> speeds
  ) noexcept
  {
    const std::size_t count = std::min<std::size_t>(speeds.size(), 64);
    if (count == 0) {
      return 0;
    }
    const auto [slowest, fastest] = std::ranges::minmax(speeds.first(count));
    if (3 * slowest > 2 * fastest) {
      return 0;
    }
    std::uint64_t fast = 0;
    for (std::size_t cpu = 0; cpu < count; ++cpu) {
      if (speeds[cpu] > slowest) {
        fast |= std::uint64_t{1} << cpu;
      }
    }
    return 2 * static_cast<std::size_t>(std::popcount(fast)) >= count ? fast : 0;
  }
} // namespace moho
