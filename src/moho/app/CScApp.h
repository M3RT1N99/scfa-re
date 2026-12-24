// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "scfa/core/time/Timer.h"
#include "scfa/gal/DeviceContext.hpp"
#include "moho/app/IWinApp.h"
#include "moho/app/AppRuntimeTypes.h"

class ShellPoint;
class ShellWindow;

namespace moho
{
  /**
   * Added in our engine implementation: clamps `inOutPosition` so that a window of dimensions `width`x`height` does not
   * end up entirely off-screen or invisible on the nearest monitor.
   */
  void ClampPositionToMonitor(ShellPoint* inOutPosition, std::uint32_t width, std::uint32_t height);

  /**
   * Added in our engine implementation (issue #566): the display, numbered from 1 as platform::window::ListDisplays
   * lists them.
   */
  [[nodiscard]] int APP_ChosenDisplay();
  void APP_SetChosenDisplay(int number);

  /**
   * Added in our engine implementation (issue #879): whether this device shows a full-screen picture of another size
   * than the display's in the display's own mode (`wnd_ScaledFullscreen`): one head, on Direct3D 11, 12 or Vulkan.
   */
  [[nodiscard]] bool APP_ScalesPictures(const scfa::gal::DeviceContext& context);
  /**
   * Added in our engine implementation (issue #879): whether full screen at head 0's size is such a picture on the
   * display `platformWindow` is on (platform::window::IsScaledPicture).
   */
  [[nodiscard]] bool APP_ScalesFullscreen(const scfa::gal::DeviceContext& context, void* platformWindow);

  /**
   * Added in our engine implementation (issues #566 and #879): gives the device's head 0 and the viewport what fits the
   * frame now, in borderless full screen: the frame's size, or a picture of the resolution asked for, scaled to it.
   * Nothing in any other mode, and nothing is made anew where it fits already.
   */
  void APP_FitFullscreenHeadToFrame();
  /** The same, with the resolution asked for: 0, 0 for the display's own. */
  void APP_FitFullscreenHeadToFrame(std::uint32_t askedWidth, std::uint32_t askedHeight);

  /**
   * Added in our engine implementation (issue #879): keeps the cursor on the picture `frame` shows, or without one on
   * all of the frame (the option `lock_fullscreen_cursor_to_window`).
   */
  void APP_LockCursor(const ShellWindow& frame);

  /**
   * Added in our engine implementation: a window size the profile holds that no player can have made
   * (IsWindowSizeOnDesktop) becomes the size of a first start.
   */
  void APP_CheckProfileWindowSize(int* width, int* height);

  /**
   * Added in our engine implementation (issue #566): Alt+Enter, between a window and full screen
   * (`ScfaToggleFullscreen` in Lua).
   */
  void APP_ToggleFullscreen();

  /**
   * Added in our engine implementation (the map editor, src/editor): when not empty, the renderers
   * `CScApp::CreateDevice` tries, in this order, in place of the `graphics_api` option and the
   * command-line switches, with no Direct3D 9 or 10 fallback after them. Empty in the game, which
   * keeps its own order.
   */
  extern std::vector<scfa::gal::DeviceApi> gAppRenderers;

  /**
   * Added in our engine implementation (the map editor): when set, `CScApp::CreateDevice` makes one
   * maximized, movable, resizable window whatever the display options say (`primary_adapter` full
   * screen, a second adapter, `/windowed`, `/fullscreen`). False in the game.
   */
  extern bool gAppWindowed;

  /**
   * Added in our engine implementation (the map editor's particle preview): when set, a frame without a session gives
   * the renderer a clock of its own, 10 ticks a second from the first such frame, never going back, so particles the
   * editor hands to the world particle renderer age and expire (without a session the game's clock is tick 0 every
   * frame). False in the game.
   */
  extern bool gAppIdleClock;

  /**
   * Added in our engine implementation (the map editor): called by `CScApp::CreateAppFrame` just before the device is
   * created, with the context and the top-level frame's window.
   */
  extern void (*gAppBeforeDeviceCreate)(scfa::gal::DeviceContext& context, void* frameWindow);
} // namespace moho

class CScApp final : public moho::IWinApp
{
public:
  struct RollingFrameRates
  {
    float vals[10];
    std::int32_t start;
    std::int32_t end;

    /**
     * Flushes the ring and resets start/end indexes to zero.
     */
    void Reset();

    /**
     * Writes one sample into the ring, advances the head when the buffer is
     * full, advances the tail, and returns the integer carry from end+1.
     */
    std::int32_t Push(float deltaSeconds);

    /**
     * Copies the active ring window to a scratch buffer, sorts it,
     * and returns the middle sample.
     */
    [[nodiscard]]
    float Median() const;

    /// Added in our engine implementation (`wld_FrameClock`): the mean of the
    /// samples `Median` looks at.
    [[nodiscard]] float Mean() const;
  };

  /**
   * Initializes core CScApp runtime fields after IWinApp base construction.
   */
  CScApp();

  /**
   * Clears rolling framerate state, then tears down IWinApp base state.
   */
  ~CScApp() override;

  /**
   * App-specific startup phase called from WIN_AppExecute.
   */
  bool Init() override;

  /**
   * App per-frame driver phase called from WIN_AppExecute.
   */
  void Main() override;

  /**
   * App shutdown teardown phase called from WIN_AppExecute.
   */
  void Destroy() override;

  /**
   * Builds gal::DeviceContext heads from command-line/preferences and
   * drives startup adapter/fidelity initialization.
   */
  bool CreateDevice();

  /**
   * Creates primary/secondary frame windows, viewport bindings, and D3D
   * bootstrap handoff for the startup render path.
   */
  bool CreateAppFrame(
    const fa::string& title,
    bool maximized,
    const ShellPoint& position,
    scfa::gal::DeviceContext& context
  );

  /**
   * Returns whether low-level keyboard suppression should be active.
   * Requires a ready render device, a windowed head and a live frame.
   */
  bool AppDoSuppressWindowsKeys() const override;

public:
  // In FA complete-object layout. Constructor leaves this slot untouched.
  std::uint32_t unknown40;
  // (SPI_SETSCREENSAVEACTIVE value restored in Destroy).
  std::uint32_t usingScreensaver;
  std::uint8_t initialized;
  std::uint8_t isMinimized;
  std::uint8_t reserved4A[2];
  WSupComFrame* supcomFrame;
  // The second head's frame, a WSupComFrame like the first
  // (CreateAppFrame builds it through the same constructor).
  WSupComFrame* frame;
  // First-frame timing gate
  std::uint8_t firstFramePending;
  std::uint8_t reserved55[3];
  scfa::time::Timer curTime;
  RollingFrameRates framerates;
};
