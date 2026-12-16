// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <algorithm>
#include <cmath>

// Added in our engine implementation: the backdrop mode. The in-game launcher shows a battle behind its pages
// (data/scfa/modules/lua/ui/launcher/battle.lua); drawn as a game, at the window's size and as many frames as vsync
// allows, it kept a graphics card as busy as a real game while the player only read the launcher. While the launcher
// covers the battle it sets ren_Backdrop, and the world is drawn at fewer frames (ren_BackdropFps) and a smaller render
// scale (ren_BackdropScale); Watch the battle and the end of the battle clear it. It only applies while a game session
// runs, and every session starts with it off, so a game the player plays is never held back by it.
namespace moho
{
  // ren_Backdrop: 1 while the launcher covers a battle (the launcher sets and clears it).
  extern int ren_Backdrop;
  // ren_BackdropFps: the frame rate limit in backdrop mode; 0 = none. /backdropfps N on the command line. Default 30.
  extern float ren_BackdropFps;
  // ren_BackdropScale: the render scale in backdrop mode (0.5 to 1; 1 = the player's own). /backdropscale N (percent)
  // on the command line. Default 0.5.
  extern float ren_BackdropScale;

  // Whether backdrop mode applies now: ren_Backdrop set and a game session running.
  [[nodiscard]] bool REN_BackdropActive();

  // `limit` (frames per second, 0 = none) with backdrop mode's limit applied.
  [[nodiscard]] float REN_BackdropFrameLimit(float limit);

  // The render scale a view of this size is drawn at: ren_RenderScale (0: Automatic, by the size), or backdrop mode's
  // when that is smaller.
  [[nodiscard]] float REN_RequestedRenderScale(float width, float height);

  // A game session starts: backdrop mode is off until the launcher asks for it again.
  void REN_ResetBackdrop();

  /** The frame limit (frames per second, 0 = none) for `limit` and a backdrop limit, with backdrop mode `active`. */
  [[nodiscard]] inline float REN_BackdropFrameLimitFor(
    const bool active,
    const float limit,
    const float backdropFps
  ) noexcept
  {
    if (!active || !(backdropFps > 0.0f) || !std::isfinite(backdropFps)) {
      return limit;
    }
    return limit > 0.0f ? std::min(limit, backdropFps) : backdropFps;
  }

  /** The render scale for the player's `renderScale` and a backdrop scale, with backdrop mode `active`. */
  [[nodiscard]] inline float REN_BackdropScaleFor(
    const bool active,
    const float renderScale,
    const float backdropScale
  ) noexcept
  {
    if (!active || !std::isfinite(backdropScale)) {
      return renderScale;
    }
    // Below 0.5 the render scale takes 0.5 anyway; a backdrop scale of 1 or more leaves the player's own.
    return std::min(renderScale, std::max(backdropScale, 0.5f));
  }
} // namespace moho
