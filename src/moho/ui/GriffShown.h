// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Engine addition (issue #480): what the touch scheme Griff shows that the touch layer and the game know of
// (docs/TOUCH_CONTROLS.md "Griff", src/moho/ui/GriffShown.cpp): the numbers of each piece, which FAF's UI draws in
// FAF's look each frame (data/scfa/modules/lua/ui/griff/griffmap.lua, Griff_Shown).

#include <vector>

namespace moho::griff::shown
{
  /// The pieces. The touch layer says the handle as the screen keeps it, a resting finger's ring, a stroke and Box's
  /// box over deposits, in the picture's pixels (TouchLayer.cpp); the game what a rest found, which the ring's look
  /// shows (Griff.cpp).
  enum Piece : int
  {
    kHandle = 0,
    kRing = 1,
    kStroke = 2,
    kBox = 3,
    kRest = 4,
    kPieces = 5,
  };

  /// A piece's numbers from now on; none: it does not show. Any thread.
  void Set(Piece piece, std::vector<float> values);
} // namespace moho::griff::shown
