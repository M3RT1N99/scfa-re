// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Engine addition (issue #480): the touch layer (docs/TOUCH_CONTROLS.md "Fingers as a mouse", "Griff"). It takes SDL's
// finger events on the main thread before the engine translates them (src/platform/sdl/TouchSdl.h), and gives the game
// what a mouse would (TouchMouse.h), the menus' lists a finger's drag (TouchMenus.h) and the touch scheme Griff's
// gestures (GriffInput.h). While it takes fingers, SDL's mouse made of a finger stays out of the engine, so a tap is
// not also a click; a mouse, a pen and the keyboards keep SDL's own way. FAF's UI draws all Griff shows
// (data/scfa/modules/lua/ui/griff).

namespace moho::touch
{
  // Whether fingers are the layer's at all, and how a game takes them: as the mouse the game was made for, or Griff.
  enum class Scheme
  {
    kOff,
    kMouse,
    kGriff,
  };

  // The scheme from now on: a gesture under way ends, and with kOff fingers are SDL's mouse, as on a desktop. Griff
  // until FAF's options say otherwise (Touch_SetScheme). Main thread.
  void SetScheme(Scheme scheme);
  [[nodiscard]] Scheme SchemeNow();

  // The layer takes the fingers where the window system's touch host runs (platform::window::touch::SetFingerHandler).
  // Once, as the window system starts; main thread.
  void Install();
} // namespace moho::touch
