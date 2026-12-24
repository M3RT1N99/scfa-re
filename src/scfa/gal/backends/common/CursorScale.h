// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Added in our engine implementation (issue #879): the game's cursor at another size than its texture's. The window
// system draws the cursor over the picture, so where the display shows the picture scaled the cursor has to grow with
// it. No device and no window here, so that a test can call it.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace scfa::gal
{
  /** The side of a cursor texture, in pixels. */
  inline constexpr int kCursorSide = 32;

  /** The side of the cursor where a pixel of the picture is `scale` of the window system's units wide. */
  [[nodiscard]] inline int ScaledCursorSide(
    const float scale
  ) noexcept
  {
    constexpr int kLeastSide = 8;
    constexpr int kMostSide = 256; // Windows' largest cursor
    return std::clamp(static_cast<int>(std::lround(static_cast<float>(kCursorSide) * scale)), kLeastSide, kMostSide);
  }

  /** The hotspot's pixel in a cursor of `side`. */
  [[nodiscard]] constexpr int ScaledCursorHotspot(
    const int hotspot,
    const int side
  ) noexcept
  {
    return (2 * hotspot + 1) * side / (2 * kCursorSide);
  }

  /**
   * A cursor's 32x32 pixels (8 bits a channel, alpha the highest byte) as `side` x `side`, between four pixels each.
   * The colours count by their alpha: a transparent pixel's black would darken the cursor's edge.
   */
  [[nodiscard]] inline std::vector<std::uint32_t> ScaleCursorPixels(
    const std::span<const std::uint32_t> pixels,
    const int side
  )
  {
    if (side == kCursorSide) {
      return {pixels.begin(), pixels.end()};
    }
    std::vector<std::uint32_t> scaled(static_cast<std::size_t>(side) * static_cast<std::size_t>(side));
    const auto sourceAt = [side](const int at, int& first, int& second, float& share) {
      const float middle = std::clamp(
        (static_cast<float>(at) + 0.5f) * static_cast<float>(kCursorSide) / static_cast<float>(side) - 0.5f,
        0.0f,
        static_cast<float>(kCursorSide - 1)
      );
      first = static_cast<int>(middle);
      second = std::min(first + 1, kCursorSide - 1);
      share = middle - static_cast<float>(first);
    };
    for (int y = 0; y < side; ++y) {
      int top = 0;
      int bottom = 0;
      float down = 0.0f;
      sourceAt(y, top, bottom, down);
      for (int x = 0; x < side; ++x) {
        int left = 0;
        int right = 0;
        float across = 0.0f;
        sourceAt(x, left, right, across);
        float alpha = 0.0f;
        float colours[3]{};
        const auto add = [&](const int column, const int row, const float weight) {
          const std::uint32_t pixel = pixels[static_cast<std::size_t>(row * kCursorSide + column)];
          const float weighted = weight * static_cast<float>(pixel >> 24U);
          alpha += weighted;
          for (int channel = 0; channel < 3; ++channel) {
            colours[channel] += weighted * static_cast<float>((pixel >> (8 * channel)) & 0xFFU);
          }
        };
        add(left, top, (1.0f - across) * (1.0f - down));
        add(right, top, across * (1.0f - down));
        add(left, bottom, (1.0f - across) * down);
        add(right, bottom, across * down);
        std::uint32_t pixel = static_cast<std::uint32_t>(std::lround(alpha)) << 24U;
        if (alpha > 0.0f) {
          for (int channel = 0; channel < 3; ++channel) {
            pixel |= static_cast<std::uint32_t>(std::lround(colours[channel] / alpha)) << (8 * channel);
          }
        }
        scaled[static_cast<std::size_t>(y * side + x)] = pixel;
      }
    }
    return scaled;
  }
} // namespace scfa::gal
