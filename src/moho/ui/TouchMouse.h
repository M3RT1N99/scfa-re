// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Engine addition (issue #480): a finger's input for the engine (TouchMouse.cpp), what the touch layer (TouchLayer.cpp)
// gives as a mouse's, in the picture's pixels, as tasks on the main thread in the order it was given
// (src/platform/sdl/TouchSdl.h). Any thread.

namespace moho::touch::mouse
{
  void MouseMove(int x, int y);
  /// `button`: host::kButtonLeft and the rest.
  void MouseButton(int button, bool down, int x, int y);
  /// A finger's button (host::TouchButton): where a building's ghost waits, its press does not place the building.
  void TouchButton(int button, bool down, int x, int y);
  /// `delta` in WHEEL_DELTA units of 120 per notch, positive away from the user; less than 32768 at a time.
  void MouseWheel(int delta, int x, int y);
  /// Whether a building's ghost waits to be placed: fingers then move it (TouchInput). On the main thread.
  [[nodiscard]] bool PlacingBuilding();
  /// A finger tapped near a building's ghost: a tap on the UI is the UI's, a ghost under the UI is not there to be
  /// tapped.
  void TapNearGhost(int fingerX, int fingerY, int ghostX, int ghostY);
  /// A finger gave up the line of buildings it was drawing.
  void CancelLine();
  /// A finger's tap, the left button's click on the small control it meant; `reach` and `smallSide` in the picture's
  /// pixels.
  void Tap(int x, int y, int reach, int smallSide);
  /// A finger's press for a drag, the left button's, where a tap's click would go.
  void PressNear(int x, int y, int reach, int smallSide);
  /// A finger's click of the right button, on the small control it meant.
  void RightClickNear(int x, int y, int reach, int smallSide);
  /// No finger is on the glass: the pointer leaves what it is over, unless a finger came since.
  void PointerLeave();
  /// A finger came down, ahead of what it sends (PointerLeave).
  void PointerStay();
} // namespace moho::touch::mouse
