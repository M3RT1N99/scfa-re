// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Added in our engine implementation (issue #480): a finger's input for the engine (TouchMouse.cpp), what the touch
// layer (TouchLayer.cpp) gives as a mouse's, in the picture's pixels, as tasks on the main thread in the order it was
// given (src/platform/sdl/TouchSdl.h). Any thread.

#include "platform/touch/Numbers.h"

struct lua_State;

namespace moho::touch::mouse
{
  void MouseMove(int x, int y);
  /// `button`: host::kButtonLeft and the rest.
  void MouseButton(int button, bool down, int x, int y);
  /// A finger's button (host::TouchButton): where a building's ghost waits, its press does not place the building.
  void TouchButton(int button, bool down, int x, int y);
  /// A finger rested: the right button goes down until TouchButton lets it go, unless the finger reads a control's tip
  /// (HeldTip::RestPresses).
  void RestPress(int x, int y);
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
  /// The same for a finger in the menus: one that stopped a gliding list clicks nothing
  /// (moho::touch::menus::FingerStoppedList).
  void MenuTap(int x, int y, int reach, int smallSide);
  /// A finger's press for a drag, the left button's, where a tap's click would go.
  void PressNear(int x, int y, int reach, int smallSide);
  /// A finger's click of the right button, on the small control it meant.
  void RightClickNear(int x, int y, int reach, int smallSide);
  /// No finger is on the glass: the pointer leaves what it is over, unless a finger came since.
  void PointerLeave();
  /// The same, a while after the last finger lifted (TouchInput::kLeaveMilliseconds): a hover tip the finger held on
  /// the screen keeps the pointer until the next finger comes or the tip goes (src/platform/touch/HeldTip.h). `lift`
  /// is when the finger lifted, by the clock TipShown gets: the finger's own time, as a page that loads can bring the
  /// main thread to the lift and to this much later.
  void PointerLeaveAfterLift(platform::touch::Millis lift);
  /// A finger came down, ahead of what it sends (PointerLeave).
  void PointerStay();
  /// FAF's UI says whether a hover tip shows, and whether its control's right click does something of its own
  /// (Touch_TipShown), at `time`. None shows once the UI went, whatever it said (CUIManager::SetNewLuaState). On the
  /// main thread.
  void TipShown(bool shown, bool rightClicks, platform::touch::Millis time);
  /// Whether a finger that rested on a control only read its tip, and clicks nothing (HeldTip::ReadsTip). On the main
  /// thread.
  [[nodiscard]] bool RestReadsTip();
  /// Whether the script function at `index`, a control's handler of a click, reads the right button
  /// (Touch_ReadsRightButton): its own code names a field Right, as event.Modifiers.Right does. A handler that names a
  /// control's edge counts too. One that leaves the click to another function doesn't, nor does what is no script
  /// function.
  [[nodiscard]] bool ReadsRightButton(lua_State* lua, int index);
} // namespace moho::touch::mouse
