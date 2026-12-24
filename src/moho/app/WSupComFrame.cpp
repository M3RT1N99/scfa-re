// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/app/AppPrivate.h"
#include "moho/app/CScApp.h"
#include "platform/Window.h"

#include "scfa/core/time/Timer.h"
#include "moho/app/WinApp.h"

namespace
{
  // Displays come, go and change their modes over several events; full screen follows once they stop for so long
  // (WSupComFrame::FollowDisplay).
  constexpr float kDisplaySettleMs = 300.0f;
  bool sDisplayPending = false;
  scfa::time::Timer sDisplayTimer;

#if SCFA_PLATFORM_POSIX
  // A tiling window manager or a drag sends a size change every frame; the device follows once
  // they stop for kResizeSettleMs (WSupComFrame::ApplyPendingResize). A bind the device refuses is
  // tried again kResizeRetries times, then left until the next size change.
  constexpr float kResizeSettleMs = 150.0f;
  constexpr int kResizeRetries = 10;
  bool sResizePending = false;
  int sResizeFailures = 0;
  scfa::time::Timer sResizeTimer;
#endif

  // The system-menu items CScApp's AppendLuaDebuggerSystemMenu adds.
  constexpr int kSupComFrameSysCommandToggleLogDialog = 1;
  constexpr int kSupComFrameSysCommandLuaDebugger = 2;

  constexpr const char* kSupComFrameXPreferenceKey = "Windows.Main.x";
  constexpr const char* kSupComFrameYPreferenceKey = "Windows.Main.y";
  constexpr const char* kSupComFrameWidthPreferenceKey = "Windows.Main.width";
  constexpr const char* kSupComFrameHeightPreferenceKey = "Windows.Main.height";
  constexpr const char* kSupComFrameMaximizedPreferenceKey = "Windows.Main.maximized";
  constexpr const char* kSupComFrameToggleLogDialogCommand = "WIN_ToggleLogDialog";
  constexpr const char* kSupComFrameLuaDebuggerCommand = "SC_LuaDebugger";
  constexpr const char* kSupComFrameCursorLockPreferenceKey = "lock_fullscreen_cursor_to_window";

  /**
   * Clamps SupCom frame client dimensions to drag minima, propagates size to the active viewport, then rebuilds one GAL
   * context head and reinitializes D3D device state.
   */
  bool SyncSupComFrameClientSizeAndViewport(
    WSupComFrame& frame
  )
  {
    int width = 0;
    int height = 0;
    frame.GetClientSize(&width, &height);

#if SCFA_PLATFORM_POSIX
    if (width <= 0 || height <= 0) {
      return false;
    }
#else
    if (width < moho::wnd_MinDragWidth) {
      width = moho::wnd_MinDragWidth;
    }
    if (height < moho::wnd_MinDragHeight) {
      height = moho::wnd_MinDragHeight;
    }

    frame.SetClientSize(width, height);
#endif
    if (moho::ren_Viewport != nullptr) {
      moho::ren_Viewport->SetSize(-1, -1, width, height, SHELL_SIZE_USE_EXISTING);
    }

    scfa::gal::Device* const galDevice = scfa::gal::Device::GetInstance();
    if (galDevice == nullptr) {
      return false;
    }

    scfa::gal::DeviceContext* const activeContext = galDevice->GetDeviceContext();
    if (activeContext == nullptr) {
      return false;
    }

    scfa::gal::DeviceContext context(*activeContext);
    if (context.GetHeadCount() > 0) {
      scfa::gal::Head& head = context.GetHead(0);
      head.mWidth = width;
      head.mHeight = height;
    }

    moho::CD3DDevice* const d3dDevice = moho::D3D_GetDevice();
    if (d3dDevice == nullptr) {
      return false;
    }

    d3dDevice->Clear();
    if (!d3dDevice->InitContext(&context)) {
      return false;
    }
    // A head that draws into its window's images has the size the window's surface tells, which can lag behind.
    const scfa::gal::Head& head = galDevice->GetDeviceContext()->GetHead(0);
    return head.mWidth == static_cast<std::uint32_t>(width) && head.mHeight == static_cast<std::uint32_t>(height);
  }

  /**
   * Applies cursor clipping for active SupCom frame focus: locks to what the main window shows (APP_LockCursor) when
   * one windowed head is active and the cursor-lock option is enabled, otherwise clears clip bounds.
   */
  void UpdateSupComCursorClipForActivation()
  {
    scfa::gal::Device* const galDevice = scfa::gal::Device::GetInstance();
    if (galDevice == nullptr) {
      return;
    }

    scfa::gal::DeviceContext* const activeContext = galDevice->GetDeviceContext();
    if (activeContext == nullptr) {
      return;
    }

    scfa::gal::DeviceContext context(*activeContext);
    if (context.GetHeadCount() <= 0) {
      return;
    }

    const scfa::gal::Head& head = context.GetHead(0);
    if (
      context.GetHeadCount() == 1 && head.mWindowed && moho::OPTIONS_GetInt(kSupComFrameCursorLockPreferenceKey) == 1 &&
      moho::sMainWindow != nullptr
    ) {
      moho::APP_LockCursor(*moho::sMainWindow);
    } else {
      ::ClipCursor(nullptr);
    }
  }

  // Added in our engine implementation (issue #879): the lock follows the picture as its area in the frame changes, and
  // the frame as it follows the display.
  void KeepCursorLock()
  {
    const auto* const frame = dynamic_cast<const WSupComFrame*>(moho::sMainWindow);
    if (frame != nullptr && frame->IsApplicationActive()) {
      UpdateSupComCursorClipForActivation();
    }
  }

  // True while the device's head 0 is a window (not full screen) the frame's size should follow. Head::mWindowed is the
  // full-screen flag (CScApp::CreateAppFrame picks the full-screen frame style when it is set).
  [[nodiscard]] bool DeviceFollowsFrame()
  {
    if (moho::sDeviceLock || moho::ren_Viewport == nullptr || !scfa::gal::Device::IsReady()) {
      return false;
    }
    scfa::gal::Device* const galDevice = scfa::gal::Device::GetInstance();
    scfa::gal::DeviceContext* const activeContext = galDevice != nullptr ? galDevice->GetDeviceContext() : nullptr;
#if SCFA_PLATFORM_ANDROID // an app's head fills the screen, yet its window may only get there after the start
    // A tablet's system bars are still up when the device is made.
    return activeContext != nullptr && activeContext->GetHeadCount() > 0;
#else
    return activeContext != nullptr && activeContext->GetHeadCount() > 0 && !activeContext->GetHead(0).mWindowed;
#endif
  }

  // The device's head 0 size, or -1 when there is no device.
  void DeviceHeadSize(
    int& width,
    int& height
  )
  {
    width = -1;
    height = -1;
    scfa::gal::Device* const galDevice = scfa::gal::Device::GetInstance();
    scfa::gal::DeviceContext* const activeContext = galDevice != nullptr ? galDevice->GetDeviceContext() : nullptr;
    if (activeContext != nullptr && activeContext->GetHeadCount() > 0) {
      width = activeContext->GetHead(0).mWidth;
      height = activeContext->GetHead(0).mHeight;
    }
  }
} // namespace

/**
 * Creates the frame (named wxFrameNameStr, the title widened from UTF-8), clears the two maximize-sync flags, limits
 * dragging to wnd_MinDragWidth x wnd_MinDragHeight and puts the IDI_WIN_FAICON resource icon on it.
 */
WSupComFrame::WSupComFrame(
  const char* const title,
  const ShellPoint& position,
  const ShellSize& size,
  const long style
)
  : ShellFrame(nullptr, -1, scfa::STR_Utf8ToWide(title).c_str(), position, size, style)
{
  mPendingMaximizeSync = 0;
  mPersistedMaximizeSync = 0;
  SetSizeHints(moho::wnd_MinDragWidth, moho::wnd_MinDragHeight);
  SetIcon(ShellIcon(SHELL_T("IDI_WIN_FAICON"), SHELL_BITMAP_TYPE_ICO_RESOURCE));
  platform::window::SetPictureMovedHandler(&KeepCursorLock);
}

// The deleting destructor is the compiler's.
BEGIN_EVENT_TABLE(
  WSupComFrame,
  ShellFrame
)
EVT_CLOSE(
  WSupComFrame::OnCloseWindow
)
EVT_MOVE(
  WSupComFrame::OnMove
)
EVT_SIZE(
  WSupComFrame::OnSize
)
EVT_ACTIVATE(
  WSupComFrame::OnActivate
)
END_EVENT_TABLE()

/**
 * Exits the wx main loop when the frame is iconized; otherwise requests the
 * Moho escape dialog.
 */
void WSupComFrame::OnCloseWindow(
  ShellCloseEvent& event
)
{
  (void)event;

  if (IsIconized()) {
    gShellApp->ExitMainLoop();
    return;
  }

  (void)moho::ShowEscapeDialog(true);
}

/**
 * Persists SupCom frame position lanes to user preferences while device-lock
 * is disabled and the frame is not iconized.
 */
void WSupComFrame::OnMove(
  ShellMoveEvent& event
)
{
  (void)event;
  if (moho::sDeviceLock || IsIconized() || !DeviceFollowsFrame()) {
    return;
  }

  moho::IUserPrefs* const preferences = moho::USER_GetPreferences();
  if (preferences == nullptr) {
    return;
  }

  // x goes to Windows.Main.x and y to Windows.Main.y. An earlier revision
  // swapped them; CScApp::CreateDevice reads the keys straight back, so every
  // launch re-applied the swap until the window opened off every monitor.
  preferences->SetInteger(fa::string(kSupComFrameXPreferenceKey), GetPosition().x);
  preferences->SetInteger(fa::string(kSupComFrameYPreferenceKey), GetPosition().y);
}

/**
 * The size half of WSupComFrame::MSWWindowProc. The window system reports the finished size (one
 * event for a drag, WindowSdl.cpp); the frame follows it while the device is windowed.
 */
void WSupComFrame::OnSize(
  ShellSizeEvent& event
)
{
  (void)event;
#if SCFA_PLATFORM_POSIX
  // ApplyPendingResize follows the size from the main loop once the changes stop.
  if (this == moho::sMainWindow) {
    sResizePending = true;
    sResizeFailures = 0;
    sResizeTimer.Reset();
  }
#else
  (void)FollowClientSize();
#endif
}

#if SCFA_PLATFORM_POSIX
void WSupComFrame::ApplyPendingResize()
{
  if (!sResizePending) {
    return;
  }
  const float elapsedMs = sResizeTimer.ElapsedMilliseconds();
  if (moho::sDeviceLock || elapsedMs < kResizeSettleMs) {
    // The main loop may wait for messages without a timeout (an idle menu, a paused game): ask it
    // to come back when the size has settled.
    moho::WIN_SetWakeupTimer(moho::sDeviceLock ? kResizeSettleMs : kResizeSettleMs - elapsedMs);
    return;
  }
  auto* const frame = dynamic_cast<WSupComFrame*>(moho::sMainWindow);
  if (frame == nullptr) {
    sResizePending = false;
    return;
  }
  if (frame->FollowClientSize() || ++sResizeFailures > kResizeRetries) {
    sResizePending = false;
    return;
  }
  // The device didn't take the size (a lost or busy swap chain): try again after another wait.
  sResizeTimer.Reset();
  moho::WIN_SetWakeupTimer(kResizeSettleMs);
}
#endif

void WSupComFrame::FollowDisplay()
{
  if (platform::window::TakeScreenChange()) {
    sDisplayPending = true;
    sDisplayTimer.Reset();
  }
  if (!sDisplayPending) {
    return;
  }
  const float elapsedMs = sDisplayTimer.ElapsedMilliseconds();
  if (moho::sDeviceLock || elapsedMs < kDisplaySettleMs) {
    moho::WIN_SetWakeupTimer(moho::sDeviceLock ? kDisplaySettleMs : kDisplaySettleMs - elapsedMs);
    return;
  }
  sDisplayPending = false;
  if (moho::sMainWindow == nullptr || !scfa::gal::Device::IsReady()) {
    return;
  }
  const scfa::gal::DeviceContext* const context = scfa::gal::Device::GetInstance()->GetDeviceContext();
  if (context == nullptr || !moho::APP_ScalesPictures(*context)) {
    return;
  }
  platform::window::CoverDisplay(moho::sMainWindow->GetPlatformWindow());
  moho::APP_FitFullscreenHeadToFrame();
  KeepCursorLock();
}

bool WSupComFrame::FollowClientSize()
{
  if (!DeviceFollowsFrame() || IsIconized()) {
    return true;
  }

  int headWidth = 0;
  int headHeight = 0;
  DeviceHeadSize(headWidth, headHeight);
  const ShellSize clientSize = GetClientSize();
  const bool maximized = IsMaximized();
  const bool sizeChanged = clientSize.x != headWidth || clientSize.y != headHeight;
  if (!sizeChanged && (maximized ? 1 : 0) == mPersistedMaximizeSync) {
    return true;
  }

  [[maybe_unused]] const bool bound = !sizeChanged || SyncSupComFrameClientSizeAndViewport(*this);
#if SCFA_PLATFORM_POSIX
  if (!bound) {
    return false;
  }
#endif

  moho::IUserPrefs* const preferences = moho::USER_GetPreferences();
  if (preferences != nullptr) {
    if (!maximized) {
      const ShellSize savedSize = GetClientSize();
      preferences->SetInteger(fa::string(kSupComFrameWidthPreferenceKey), savedSize.x);
      preferences->SetInteger(fa::string(kSupComFrameHeightPreferenceKey), savedSize.y);
    }
    preferences->SetBoolean(fa::string(kSupComFrameMaximizedPreferenceKey), maximized);
  }
  mPersistedMaximizeSync = maximized ? 1 : 0;
  mPendingMaximizeSync = 0;
  return true;
}

/**
 * WM_ACTIVATEAPP in WSupComFrame::MSWWindowProc.
 */
void WSupComFrame::OnActivate(
  ShellActivateEvent& event
)
{
  const bool isActive = event.GetActive();
  mIsApplicationActive = isActive ? 1 : 0;
  if (isActive) {
    UpdateSupComCursorClipForActivation();
  } else {
    ::ClipCursor(nullptr);
  }
}

/**
 * WM_SYSCOMMAND in WSupComFrame::MSWWindowProc: the log window and the Lua
 * debugger items of the system menu.
 */
void WSupComFrame::OnSystemCommand(
  const int command
)
{
  if (command == kSupComFrameSysCommandToggleLogDialog) {
    moho::CON_Execute(kSupComFrameToggleLogDialogCommand);
  } else if (command == kSupComFrameSysCommandLuaDebugger) {
    moho::CON_Execute(kSupComFrameLuaDebuggerCommand);
  }
}
