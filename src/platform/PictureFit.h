// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Added in our engine implementation (issue #879): where a picture of one size stands in a window of another, and which
// pixel of the one lies on which of the other. Full screen at a size below the display's leaves the display in its own
// mode: the window covers it, the game draws the smaller picture, and the picture is scaled to the window. No window
// and no device here, so that a test can call it.

#include <algorithm>
#include <cstdint>

namespace platform::window
{
  /** A picture of `pictureWidth` x `pictureHeight` pixels, shown over the window's pixels from x, y. */
  struct PictureFit
  {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int pictureWidth = 0;
    int pictureHeight = 0;

    [[nodiscard]] constexpr bool operator==(const PictureFit&) const = default;
  };

  struct PicturePoint
  {
    int x = 0;
    int y = 0;

    [[nodiscard]] constexpr bool operator==(const PicturePoint&) const = default;
  };

  struct PixelSize
  {
    int width = 0;
    int height = 0;

    [[nodiscard]] constexpr bool operator==(const PixelSize&) const = default;
  };

  /**
   * Whether full screen at the size `picture` is a picture scaled to the display, which keeps its mode: for a size that
   * fits into the display's, `display`. A larger one is a mode that only the display can show. But where another
   * program has switched the display, it gives back the resolution of the desktop's settings, `settings`, when it is
   * done: what fits into that is a picture too, scaled down until then.
   */
  [[nodiscard]] constexpr bool IsScaledPicture(
    const PixelSize picture,
    const PixelSize display,
    const PixelSize settings
  ) noexcept
  {
    const auto fitsInto = [picture](const PixelSize size) {
      return picture.width <= size.width && picture.height <= size.height;
    };
    return picture.width > 0 && picture.height > 0 && picture != display && (fitsInto(display) || fitsInto(settings));
  }

  /**
   * The largest area of the window with the picture's shape, in its middle. A window whose shape is the picture's to
   * the nearest pixel is filled, so an area made here holds the picture without bars.
   */
  [[nodiscard]] constexpr PictureFit FitPicture(
    const int windowWidth,
    const int windowHeight,
    const int pictureWidth,
    const int pictureHeight
  ) noexcept
  {
    if (windowWidth <= 0 || windowHeight <= 0 || pictureWidth <= 0 || pictureHeight <= 0) {
      return {0, 0, windowWidth, windowHeight, pictureWidth, pictureHeight};
    }
    const auto rounded = [](const std::int64_t size, const std::int64_t of, const std::int64_t to) {
      return static_cast<int>((2 * size * to + of) / (2 * of));
    };
    const int heightOfFullWidth = rounded(windowWidth, pictureWidth, pictureHeight);
    const int widthOfFullHeight = rounded(windowHeight, pictureHeight, pictureWidth);
    int width = windowWidth;
    int height = windowHeight;
    if (heightOfFullWidth != windowHeight && widthOfFullHeight != windowWidth) {
      if (heightOfFullWidth < windowHeight) {
        height = std::max(heightOfFullWidth, 1);
      } else {
        width = std::max(widthOfFullHeight, 1);
      }
    }
    return {(windowWidth - width) / 2, (windowHeight - height) / 2, width, height, pictureWidth, pictureHeight};
  }

  namespace detail
  {
    [[nodiscard]] constexpr std::int64_t FloorDivide(
      const std::int64_t value,
      const std::int64_t by
    ) noexcept
    {
      return value >= 0 ? value / by : -((-value + by - 1) / by);
    }

    // The pixel of a row of `to` that lies under the middle of pixel `value` of a row of `from`, both rows equally
    // long.
    [[nodiscard]] constexpr int PixelUnder(
      const int value,
      const int from,
      const int to
    ) noexcept
    {
      return from <= 0 ? value
                       : static_cast<int>(FloorDivide((2 * static_cast<std::int64_t>(value) + 1) * to, 2LL * from));
    }
  } // namespace detail

  /** The picture's pixel at a pixel of the window; below 0 and past the last pixel beside the picture. */
  [[nodiscard]] constexpr PicturePoint WindowToPicture(
    const PictureFit& fit,
    const int x,
    const int y
  ) noexcept
  {
    return {
      detail::PixelUnder(x - fit.x, fit.width, fit.pictureWidth),
      detail::PixelUnder(y - fit.y, fit.height, fit.pictureHeight)
    };
  }

  /** The window's pixel in the middle of a pixel of the picture. */
  [[nodiscard]] constexpr PicturePoint PictureToWindow(
    const PictureFit& fit,
    const int x,
    const int y
  ) noexcept
  {
    return {
      fit.x + detail::PixelUnder(x, fit.pictureWidth, fit.width),
      fit.y + detail::PixelUnder(y, fit.pictureHeight, fit.height)
    };
  }

  /** The picture's pixel nearest to one that may lie beside it, on a bar. */
  [[nodiscard]] constexpr PicturePoint NearestPicturePixel(
    const PictureFit& fit,
    const PicturePoint point
  ) noexcept
  {
    return {
      std::clamp(point.x, 0, std::max(fit.pictureWidth - 1, 0)),
      std::clamp(point.y, 0, std::max(fit.pictureHeight - 1, 0))
    };
  }
} // namespace platform::window
