// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

#include "scfa/gal/backends/common/RenderScale.h"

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
  // ren_BackdropMotion: 1 while launcher UI animations or smooth scrolling are active: lifts ren_BackdropFps.
  extern int ren_BackdropMotion;
  // ren_BackdropFps: the frame rate limit in backdrop mode; 0 = none. /backdropfps N on the command line. Default 30.
  extern float ren_BackdropFps;
  // ren_BackdropScale: the render scale in backdrop mode (0.5 to 1; 1 = the player's own). /backdropscale N (percent)
  // on the command line. Default 0.5.
  extern float ren_BackdropScale;

  // Whether backdrop mode applies now: ren_Backdrop set and a game session running.
  [[nodiscard]] bool REN_BackdropActive();

  // `limit` (frames per second, 0 = none) with backdrop mode's limit applied.
  [[nodiscard]] float REN_BackdropFrameLimit(float limit);

  /**
   * @brief Sets the size the 3D picture is drawn at in full screen, in pixels; `0, 0` for the window's own.
   *
   * Where the display's mode stays as it is (`platform::window::ChangesDisplayMode`), a resolution the player chose
   * for full screen comes here. The interface keeps the window's size.
   * @see `scfa::gal::PictureShare` for a size of another shape than the window's.
   */
  void REN_SetPictureSize(int width, int height);

  /** @brief Reads the size REN_SetPictureSize set last: both sides, or `0, 0` where it was given less than two. */
  void REN_GetPictureSize(int* width, int* height);

  /** @brief That size as a share of a window of this size; 1 without one. */
  [[nodiscard]] scfa::gal::PictureSizeShare REN_PictureShare(int windowWidth, int windowHeight);

  /**
   * @brief The share of each side a view is drawn at: `ren_RenderScale`, or backdrop mode's when that is smaller.
   * @param viewWidth,viewHeight The view in pixels, which Automatic (0) goes by.
   * @param windowWidth,windowHeight The window the view is in, in pixels. What goes by the window's size gives two
   * views side by side the same share.
   */
  [[nodiscard]] float REN_RequestedRenderScale(float viewWidth, float viewHeight, int windowWidth, int windowHeight);

  // A game session starts: backdrop mode is off until the launcher asks for it again.
  void REN_ResetBackdrop();

  /**
   * The frame limit (frames per second, 0 = none) for `limit` and a backdrop limit, with backdrop mode `active`.
   * When `motionBoost` is true, the backdrop frame-rate cap is lifted while keeping the player's own limit.
   */
  [[nodiscard]] inline float REN_BackdropFrameLimitFor(
    const bool active,
    const float limit,
    const float backdropFps,
    const bool motionBoost = false
  ) noexcept
  {
    if (!active || motionBoost || !(backdropFps > 0.0f) || !std::isfinite(backdropFps)) {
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
