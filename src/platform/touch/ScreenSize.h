// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Engine addition (issue #480): a phone screen's short side in millimetres, by which the touch controls measure a
// finger (docs/TOUCH_CONTROLS.md "Fingers as a mouse"). A phone set to a lower resolution, such as HD+, draws a smaller
// screen on its panel: its active display mode goes down with it, and the real density it reports may stay the panel's
// or follow the mode. So the size is worked out from the active mode and from the largest one, and the one nearer what
// the logical size, a rough one, says the panel is is taken. Some phones report a density far from the truth, and then
// the logical size is all there is.

#include <cmath>

namespace platform::touch::screen_size
{
  // What the system says of its display, each a short side.
  struct Display
  {
    int activeModePixels = 0;  // the display mode in use
    int largestModePixels = 0; // the largest mode the display has
    double realDpi = 0;        // the density it reports for the panel
    int logicalPixels = 0;     // the logical screen
    int logicalDpi = 0;        // and its density
  };

  // How much larger a phone's panel is than its logical screen, which runs small: the S22 Ultra's by a fifth, in all of
  // its resolutions. Without this the S22 Ultra in FHD+ at its panel's density would be wrong: 1080 pixels at 501 dpi
  // make 55 mm, which is nearer the logical 61 than the true 73 is. With it the choice holds for a panel from 1.0 to
  // 1.3 times the logical size at a mode of 3/4 of the largest, and from 0.8 to 1.5 times at 1/2.
  constexpr double kPanelPerLogical = 1.15;
  constexpr double kMmPerInch = 25.4;

  // The short side in mm; 0 where the system said nothing to go by.
  [[nodiscard]] inline double ShortSideMm(
    const Display& display
  )
  {
    if (display.logicalPixels <= 0 || display.logicalDpi <= 0) {
      return 0;
    }
    const auto modeMm = [&display](const int pixels) {
      return display.realDpi > 0 ? pixels * kMmPerInch / display.realDpi : 0;
    };
    const double logical = display.logicalPixels * kMmPerInch / display.logicalDpi;
    const double panel = logical * kPanelPerLogical;
    const double active = modeMm(display.activeModePixels);
    const double largest = modeMm(display.largestModePixels);
    const double real = std::abs(active - panel) <= std::abs(largest - panel) ? active : largest;
    return real >= logical / 2 && real <= logical * 2 ? real : logical;
  }
} // namespace platform::touch::screen_size
