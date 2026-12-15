// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Engine addition (issue #480): what the touch controls ask of the world view (docs/TOUCH_CONTROLS.md), defined in
// CUIWorldViewEvents.cpp. Places are the window's pixels. What the last frame saw holds on any thread; the rest looks
// at FAF's UI and runs on the main thread.

namespace moho
{
  // Whether a building's ghost waits to be placed, as the last frame saw it.
  [[nodiscard]] bool UI_PlacingBuilding() noexcept;
  // Whether a game goes on behind the game's UI, as the last frame saw it: not in the menus, and not on the score
  // screen.
  [[nodiscard]] bool UI_GamePlaying() noexcept;
  // Whether a press here would come to a world view, not stay with the UI over it.
  [[nodiscard]] bool UI_WorldViewAt(float x, float y);
  // Whether a building's ghost waits now at this place over the world, where the pointer is with it.
  [[nodiscard]] bool UI_GhostWaitsAt(float x, float y);
  // Where a finger's tap here clicks (docs/TOUCH_CONTROLS.md "Tap help"): the small control it meant, if one is within
  // `reach`, at the pixel of it nearest to the tap; otherwise where it landed. False where nothing is to be clicked:
  // only a window's title or edge is there.
  [[nodiscard]] bool UI_TapTarget(float x, float y, float reach, float smallSide, float* targetX, float* targetY);
  // Gives up the line of buildings being drawn, if one is, with nothing built and no preview left.
  void UI_CancelBuildDrag();
} // namespace moho
