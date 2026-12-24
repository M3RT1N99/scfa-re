// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/app/ResolutionCommands.h"

#include <Windows.h>

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "scfa/gal/Device.hpp"
#include "scfa/core/utils/Logging.h"
#include "scfa/gal/DeviceContext.hpp"
#include "scfa/gal/PlacedResources.h"
#include "moho/app/CScApp.h"
#include "moho/app/AppRuntimeTypes.h"
#include "moho/console/CConCommand.h"
#include "moho/console/CConFunc.h"
#include "moho/lua/CScrLuaObjectFactory.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/render/d3d/CD3DDevice.h"
#include "moho/render/WRenViewport.h"
#include "moho/ui/CUIManager.h"
#include "moho/ui/IUIManager.h"
#include "platform/PictureFit.h"
#include "platform/Window.h"
#include "platform/shell/gdicmn.h"
#include "platform/shell/toplevel.h"

namespace
{
  /// Help text of the `SC_PrimaryAdapter` console command.
  constexpr const char* kConsoleStartupSCPrimaryAdapterDescription = "";

  moho::CConFunc gCConFunc_SC_PrimaryAdapter(
    "SC_PrimaryAdapter",
    kConsoleStartupSCPrimaryAdapterDescription,
    &moho::SC_PrimaryAdapter
  );

  /// Help text of the `SC_VerticalSync` console command.
  constexpr const char* kConsoleStartupSCVerticalSyncDescription = "";

  moho::CConFunc
    gCConFunc_SC_VerticalSync("SC_VerticalSync", kConsoleStartupSCVerticalSyncDescription, &moho::SC_VerticalSync);

  /// Help text of the `SC_ToggleCursorClip` console command.
  constexpr const char* kConsoleStartupSCToggleCursorClipDescription =
    "Set the cursor clip to either the pre-launch clip or the current clip";

  moho::CConFunc gCConFunc_SC_ToggleCursorClip(
    "SC_ToggleCursorClip",
    kConsoleStartupSCToggleCursorClipDescription,
    &moho::SC_ToggleCursorClip
  );

  /// Help text of the `SC_SecondaryAdapter` console command.
  constexpr const char* kConsoleStartupSCSecondaryAdapterDescription = "";

  moho::CConFunc gCConFunc_SC_SecondaryAdapter(
    "SC_SecondaryAdapter",
    kConsoleStartupSCSecondaryAdapterDescription,
    &moho::SC_SecondaryAdapter
  );

  /** Added in our engine implementation (issue #566). */
  moho::CConFunc gCConFunc_SC_Display(
    "SC_Display",
    "SC_Display <n>: full screen on display n (from 1), 0 for the display the window is on",
    &moho::SC_Display
  );

  /// Style bits observed at the "argument is literally `windowed`" branch's
  /// `SetWindowStyleFlag` call site: decodes to
  /// `wxCAPTION | wxCLIP_CHILDREN | wxSYSTEM_MENU | wxMINIMIZE_BOX | wxMAXIMIZE_BOX | wxRESIZE_BORDER`
  /// - a real bordered, resizable frame.
  constexpr long kBorderedAdapterStyle = 0x20400E40;

  /// Style bits observed at the "argument is anything else" branch's
  /// `SetWindowStyleFlag` call site: decodes to `wxBORDER_NONE | wxSYSTEM_MENU`
  /// - a borderless popup-style frame used for an explicit `width,height,fps`
  /// resolution request.
  constexpr long kBorderlessAdapterStyle = 0x200800;

  // Added in our engine implementation (issue #879): see APP_ScalesPictures.
  bool wnd_ScaledFullscreen = true;
  moho::TConVar<bool> gTConVar_wnd_ScaledFullscreen(
    "wnd_ScaledFullscreen",
    "Direct3D 11, 12 and Vulkan: full screen at a resolution below the display's leaves the display in its own mode "
    "and scales the picture to it (1, the default), or switches the display to that resolution (0). Read when the game "
    "goes full screen.",
    &wnd_ScaledFullscreen
  );

  // Added in our engine implementation (issue #879): the resolution full screen was last asked for; 0, 0 for the
  // display's own (Borderless window).
  platform::window::PixelSize sAskedPicture{};
  // The frame's size the device's heads were last made for, where head 0 is scaled to it.
  platform::window::PixelSize sScaledToFrame{};

  /** The display `platformWindow` is on. */
  [[nodiscard]] std::optional<platform::window::DisplayInfo> DisplayUnder(
    platform::window::Handle const platformWindow
  )
  {
    std::vector<platform::window::DisplayInfo> displays = platform::window::ListDisplays();
    const int display = platform::window::DisplayOfWindow(platformWindow);
    if (display < 1 || display > static_cast<int>(displays.size())) {
      return std::nullopt;
    }
    return std::move(displays[static_cast<std::size_t>(display - 1)]);
  }

  /**
   * Added in our engine implementation (issue #879): the frame covers its display, which keeps its mode. Head 0 of
   * `context` gets the size it draws there, and the viewport shows that: a picture of the resolution asked for, scaled
   * to the frame (APP_ScalesFullscreen), or the frame's own pixels.
   */
  void FitHeadToFrame(
    ShellTopLevelWindow& frame,
    scfa::gal::DeviceContext& context
  )
  {
    int screenX = 0;
    int screenY = 0;
    platform::window::PixelSize covered{};
    platform::window::Handle const platformWindow = frame.GetPlatformWindow();
    if (!platform::window::GetFullscreenArea(platformWindow, screenX, screenY, covered.width, covered.height)) {
      return;
    }
    frame.SetClientArea(screenX, screenY, covered.width, covered.height);
    scfa::gal::Head& head = context.GetHead(0);
    head.mWidth = static_cast<std::uint32_t>(sAskedPicture.width);
    head.mHeight = static_cast<std::uint32_t>(sAskedPicture.height);
    head.mScaled = moho::APP_ScalesFullscreen(context, platformWindow);
    if (!head.mScaled) {
      head.mWidth = static_cast<std::uint32_t>(covered.width);
      head.mHeight = static_cast<std::uint32_t>(covered.height);
    }
    const platform::window::PixelSize picture = head.mScaled ? sAskedPicture : platform::window::PixelSize{};
    moho::ren_Viewport->SetPicture(picture.width, picture.height);
    sScaledToFrame = head.mScaled ? covered : platform::window::PixelSize{};
  }

  constexpr const char* kPreviousWidthPrefKey = "Windows.Main.Previous.width";
  constexpr const char* kPreviousHeightPrefKey = "Windows.Main.Previous.height";
  constexpr const char* kSupComFrameXPreferenceKey = "Windows.Main.x";
  constexpr const char* kSupComFrameYPreferenceKey = "Windows.Main.y";
  constexpr const char* kSupComFrameWidthPreferenceKey = "Windows.Main.width";
  constexpr const char* kSupComFrameHeightPreferenceKey = "Windows.Main.height";
  constexpr const char* kLockFullscreenCursorOptionKey = "lock_fullscreen_cursor_to_window";
} // namespace

namespace moho
{
  /**
   * Handles the `primary_adapter` console command (display resolution / fullscreen / windowed mode switch).
   */
  void SC_PrimaryAdapter(
    const fa::vector<fa::string>& args
  )
  {
    // Added in our engine implementation (moho::gAppWindowed): the map editor keeps its own window;
    // the game's display option (Options, Video, primary adapter) would make it a borderless or
    // fixed-size frame.
    if (gAppWindowed) {
      scfa::Logf("SC_PrimaryAdapter: the map editor keeps its window");
      return;
    }
#if SCFA_PLATFORM_ANDROID // an app keeps the whole screen at its own size (CScApp's SetUpHeads)
    // Added in our engine implementation (the Android client): no option changes the display's
    // mode or the window.
    scfa::Logf("SC_PrimaryAdapter: the game keeps the whole screen");
    return;
#endif

    scfa::gal::Device* const deviceInstance = scfa::gal::Device::GetInstance();
    CD3DDevice* const device = D3D_GetDevice();

    scfa::gal::DeviceContext deviceContext(*deviceInstance->GetDeviceContext());
    scfa::gal::Head& head = deviceContext.GetHead(0);

    sDeviceLock = true;

    const fa::string* const valueToken = ConCommandArg(args, 1);

    // `overridden` is a sentinel meaning some other path already applied an
    // explicit resolution override; this invocation is then a no-op beyond
    // the device-lock toggle.
    if (args.size() == 2u && valueToken != nullptr && valueToken->view() != "overridden") {
      // The main window is the SupCom frame: slot 131 below is
      // TopLevelWindowMSW::Maximize, not a viewport hook.
      ShellTopLevelWindow* const mainWindow = static_cast<ShellTopLevelWindow*>(sMainWindow);

      // `head.mWindowed` is set from the *inverse* of the "argument equals
      // `windowed`" test, and it is reused with that same polarity for the
      // cursor-clip gate near the end of this function.
      head.mWindowed = (valueToken->view() != "windowed");
      head.mScaled = false;
      ren_Viewport->SetPicture(0, 0); // unless FitHeadToFrame sets one
      head.mWidth = static_cast<std::uint32_t>(wnd_DefaultCreateWidth);
      head.mHeight = static_cast<std::uint32_t>(wnd_DefaultCreateHeight);
      // Added in our engine implementation (issue #566): `borderless` is full screen at the
      // display's own mode.
      const bool borderlessAsked = valueToken->view() == "borderless";
      const bool singleHead = deviceContext.GetHeadCount() == 1;
      platform::window::Handle const platformWindow = mainWindow->GetPlatformWindow();

      if (head.mWindowed) {
        mainWindow->SetWindowStyleFlag(kBorderlessAdapterStyle);
        mainWindow->Maximize(false);

        // Added in our engine implementation (issue #566): full screen goes on the display the Display
        // option chose; without a choice it stays on the display the window is on. A window held in full
        // screen leaves it to move.
        const int chosenDisplay = singleHead ? platform::window::ResolveDisplay(APP_ChosenDisplay()) : 0;
        if (
          APP_ChosenDisplay() != 0 && chosenDisplay != 0 &&
          platform::window::DisplayOfWindow(platformWindow) != chosenDisplay
        ) {
          platform::window::SetFullscreen(platformWindow, false);
          platform::window::MoveToDisplay(platformWindow, chosenDisplay);
        }

        bool scaled = false;
        if (borderlessAsked) {
          sAskedPicture = {};
          // Leaves a mode of the game's own first (a no-op otherwise).
          (void)platform::window::SetFullscreenMode(platformWindow, 0, 0, 0);
          if (const auto display = DisplayUnder(platformWindow); display) {
            head.mWidth = static_cast<std::uint32_t>(display->pixelWidth);
            head.mHeight = static_cast<std::uint32_t>(display->pixelHeight);
            head.framesPerSecond = static_cast<std::uint32_t>(std::max(0, display->refreshHz));
          }
        } else {
          ResolutionTriple parsedResolution{};
          (void)CFG_ParseResolutionTriple(valueToken->c_str(), &parsedResolution);
          head.mWidth = static_cast<std::uint32_t>(parsedResolution.width);
          head.mHeight = static_cast<std::uint32_t>(parsedResolution.height);
          head.framesPerSecond = static_cast<std::uint32_t>(parsedResolution.framesPerSecond);
          sAskedPicture = {static_cast<int>(head.mWidth), static_cast<int>(head.mHeight)};
          scaled = APP_ScalesFullscreen(deviceContext, platformWindow);
        }

        // Changed in our engine implementation (issue #505): where the picture is not scaled (issue #879), a resolution
        // that isn't the display's own switches the display to it, and the window covers the display. The flip swap
        // chains of Direct3D 12 and Vulkan never change the mode, so the frame was left a small borderless window in
        // the display's corner. At the display's own size the window covers it as is. Two heads keep the borderless
        // frames: a window with a mode of its own is minimised when the other one takes the keyboard.
        const bool ownMode = singleHead && !borderlessAsked && !scaled &&
          platform::window::SetFullscreenMode(
                               platformWindow,
                               static_cast<int>(head.mWidth),
                               static_cast<int>(head.mHeight),
                               static_cast<int>(head.framesPerSecond)
          );

        // Changed in our engine implementation (issue #566): without a mode of its own one head goes borderless
        // full screen through the window system, which covers the display on Wayland too (a program can't place
        // its windows there), and takes the size it got. Direct3D 9 (exclusive full screen) and two heads keep
        // the frame placed below.
        bool desktopFullscreen = false;
        if (!ownMode && singleHead && deviceContext.mDeviceType != scfa::gal::DeviceApi::Direct3D9) {
          desktopFullscreen = platform::window::SetDesktopFullscreen(platformWindow);
          if (desktopFullscreen) {
            FitHeadToFrame(*mainWindow, deviceContext);
          }
        }

        // Added in our engine implementation: position fullscreen window on the monitor containing the
        // window. Asked after the mode call: leaving a mode of its own can move the displays.
        const HWND windowHandle = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(mainWindow->GetHandle()));
        if (!ownMode && !desktopFullscreen) {
          int monitorX = 0;
          int monitorY = 0;
          if (windowHandle != nullptr) {
            const HMONITOR monitor = ::MonitorFromWindow(windowHandle, MONITOR_DEFAULTTONEAREST);
            MONITORINFO monitorInfo{};
            monitorInfo.cbSize = sizeof(monitorInfo);
            if (monitor != nullptr && ::GetMonitorInfoW(monitor, &monitorInfo) != FALSE) {
              monitorX = static_cast<int>(monitorInfo.rcMonitor.left);
              monitorY = static_cast<int>(monitorInfo.rcMonitor.top);
            }
          }
          mainWindow->SetSize(monitorX, monitorY, static_cast<int>(head.mWidth), static_cast<int>(head.mHeight));
          if (windowHandle != nullptr) {
            ::SetWindowPos(windowHandle, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
          }
        }
      } else {
        // Changed in our engine implementation (issue #505): give the display its desktop mode back before the
        // frame gets its border.
        platform::window::SetFullscreen(mainWindow->GetPlatformWindow(), false);
        mainWindow->SetWindowStyleFlag(kBorderedAdapterStyle);

        IUserPrefs* const preferences = USER_GetPreferences();
        const std::int32_t defaultWidth = static_cast<std::int32_t>(wnd_DefaultCreateWidth);
        const std::int32_t defaultHeight = static_cast<std::int32_t>(wnd_DefaultCreateHeight);
        std::int32_t savedWidth = defaultWidth;
        std::int32_t savedHeight = defaultHeight;
        if (preferences != nullptr) {
          savedWidth = preferences->GetInteger(
            fa::string(kPreviousWidthPrefKey),
            preferences->GetInteger(fa::string(kSupComFrameWidthPreferenceKey), defaultWidth)
          );
          savedHeight = preferences->GetInteger(
            fa::string(kPreviousHeightPrefKey),
            preferences->GetInteger(fa::string(kSupComFrameHeightPreferenceKey), defaultHeight)
          );
        }
        APP_CheckProfileWindowSize(&savedWidth, &savedHeight);
        head.mWidth = static_cast<std::uint32_t>(savedWidth);
        head.mHeight = static_cast<std::uint32_t>(savedHeight);
        head.framesPerSecond = 0;

        // Added in our engine implementation: restore and clamp window position when
        // returning to windowed mode.
        int posX = INT_MIN;
        int posY = INT_MIN;
        if (preferences != nullptr) {
          posX = preferences->GetInteger(fa::string(kSupComFrameXPreferenceKey), INT_MIN);
          posY = preferences->GetInteger(fa::string(kSupComFrameYPreferenceKey), INT_MIN);
        }

        const HWND windowHandle = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(mainWindow->GetHandle()));
        if (posX != INT_MIN && posY != INT_MIN) {
          ShellPoint pos(posX, posY);
          moho::ClampPositionToMonitor(&pos, head.mWidth, head.mHeight);
          mainWindow->SetSize(pos.x, pos.y, static_cast<int>(head.mWidth), static_cast<int>(head.mHeight));
        } else {
          mainWindow->SetClientSize(static_cast<int>(head.mWidth), static_cast<int>(head.mHeight));
        }
        if (windowHandle != nullptr) {
          ::SetWindowPos(windowHandle, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
        }
      }

      mainWindow->Refresh(true, nullptr);
      ren_Viewport->SetSize(
        -1, -1, static_cast<int>(head.mWidth), static_cast<int>(head.mHeight), SHELL_SIZE_USE_EXISTING
      );

      device->Clear();
      (void)device->InitContext(&deviceContext);

      if (deviceContext.GetHeadCount() == 1 && head.mWindowed && OPTIONS_GetInt(kLockFullscreenCursorOptionKey) == 1) {
        APP_LockCursor(*mainWindow);
      } else {
        ::ClipCursor(nullptr);
      }
    }

    sDeviceLock = false;
  }

  /**
   * See header. Mirrors `SC_PrimaryAdapter`'s device-context-copy/`sDeviceLock`/`Clear`+`InitContext` idiom above;
   * unlike that command.
   */
  void SC_VerticalSync(
    const fa::vector<fa::string>& args
  )
  {
    scfa::gal::Device* const deviceInstance = scfa::gal::Device::GetInstance();
    CD3DDevice* const device = D3D_GetDevice();
    scfa::gal::DeviceContext deviceContext(*deviceInstance->GetDeviceContext());

    sDeviceLock = true;

    if (args.size() == 2u) {
      deviceContext.mVSync = std::atoi(args[1].c_str()) == 1;
      device->Clear();
      (void)device->InitContext(&deviceContext);
    }

    sDeviceLock = false;
  }

  /**
   * See header.
   */
  void SC_ToggleCursorClip(
    const fa::vector<fa::string>& args
  )
  {
    if (args.size() > 2u) {
      return;
    }

    const fa::string* const modeToken = ConCommandArg(args, 1u);
    if (modeToken != nullptr && modeToken->view() == "0") {
      ::ClipCursor(nullptr);
      return;
    }

    scfa::gal::Device* const deviceInstance = scfa::gal::Device::GetInstance();
    if (deviceInstance == nullptr) {
      return;
    }

    scfa::gal::DeviceContext* const deviceContext = deviceInstance->GetDeviceContext();
    if (deviceContext == nullptr || deviceContext->GetHeadCount() != 1) {
      return;
    }

    const scfa::gal::Head& head = deviceContext->GetHead(0);
    if (!head.mWindowed || sMainWindow == nullptr) {
      return;
    }

    APP_LockCursor(*sMainWindow);
  }

  /**
   * See header.
   */
  void SC_SecondaryAdapter(
    const fa::vector<fa::string>& args
  )
  {
    if (args.size() != 2u) {
      return;
    }

    const fa::string* const modeToken = ConCommandArg(args, 1u);
    const bool adapterNotCommandLineOverridden = modeToken != nullptr && modeToken->view() == "true";
    SetupSecondaryAdapterSettings(adapterNotCommandLineOverridden);
  }

  /**
   * Added in our engine implementation (issue #566): `SC_Display <n>`, what the Display option sets: the display,
   * numbered from 1 (0: the one the window is on), the game goes full screen on.
   */
  void SC_Display(
    const fa::vector<fa::string>& args
  )
  {
    const fa::string* const valueToken = ConCommandArg(args, 1);
    if (args.size() != 2u || valueToken == nullptr) {
      scfa::Logf("SC_Display: display %d", APP_ChosenDisplay());
      return;
    }
    const int number = std::max(0, std::atoi(valueToken->c_str()));
    APP_SetChosenDisplay(number);
    SetupPrimaryAdapterSettings();
    if (gAppWindowed || number == 0 || sMainWindow == nullptr || !scfa::gal::Device::IsReady()) {
      return;
    }
    const scfa::gal::DeviceContext* const context = scfa::gal::Device::GetInstance()->GetDeviceContext();
    if (context == nullptr || context->GetHeadCount() != 1) {
      return;
    }
    auto* const mainWindow = static_cast<ShellTopLevelWindow*>(sMainWindow);
    platform::window::Handle const platformWindow = mainWindow->GetPlatformWindow();
    if (platform::window::DisplayOfWindow(platformWindow) == platform::window::ResolveDisplay(number)) {
      return;
    }
    if (!context->GetHead(0).mWindowed) {
      platform::window::MoveToDisplay(platformWindow, number);
      return;
    }
    // Full screen: the mode it was asked for, again, on the other display.
    fa::string mode = OPTIONS_GetString("primary_adapter");
    ResolutionTriple parsed{};
    if (
      sAdapterNotCLOverridden == 0 || !(mode.view() == "borderless" || CFG_ParseResolutionTriple(mode.c_str(), &parsed))
    ) {
      mode.assign_owned("borderless");
    }
    fa::vector<fa::string> again;
    again.push_back(fa::string("SC_PrimaryAdapter"));
    again.push_back(mode);
    SC_PrimaryAdapter(again);
  }

  bool APP_ScalesPictures(
    const scfa::gal::DeviceContext& context
  )
  {
    using scfa::gal::DeviceApi;
    const DeviceApi api = context.mDeviceType;
    return wnd_ScaledFullscreen && context.GetHeadCount() == 1 && context.GetHead(0).mWindowed &&
      (api == DeviceApi::Direct3D11 || api == DeviceApi::Direct3D12 ||
       (api == DeviceApi::Vulkan && scfa::gal::gVulkanScaledPresent));
  }

  bool APP_ScalesFullscreen(
    const scfa::gal::DeviceContext& context,
    void* const platformWindow
  )
  {
    if (!APP_ScalesPictures(context)) {
      return false;
    }
    const auto display = DisplayUnder(platformWindow);
    if (!display) {
      return false;
    }
    using platform::window::PixelSize;
    const PixelSize asked{static_cast<int>(context.GetHead(0).mWidth), static_cast<int>(context.GetHead(0).mHeight)};
    // The resolutions a player chooses from count a Retina display's points; its own is the display as it is.
    return asked != PixelSize{display->modeWidth, display->modeHeight} &&
      platform::window::IsScaledPicture(
             asked, {display->pixelWidth, display->pixelHeight}, {display->settingsWidth, display->settingsHeight}
      );
  }

  void APP_LockCursor(
    const ShellWindow& frame
  )
  {
    RECT area{};
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    if (platform::window::GetPictureArea(x, y, width, height)) {
      area = RECT{x, y, x + width, y + height};
    } else if (
      ::GetWindowRect(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(frame.GetHandle())), &area) == FALSE
    ) {
      return;
    }
    (void)::ClipCursor(&area);
  }

  void APP_FitFullscreenHeadToFrame()
  {
    if (sMainWindow == nullptr || ren_Viewport == nullptr || !scfa::gal::Device::IsReady()) {
      return;
    }
    scfa::gal::DeviceContext* const active = scfa::gal::Device::GetInstance()->GetDeviceContext();
    CD3DDevice* const device = D3D_GetDevice();
    if (device == nullptr || active == nullptr || active->GetHeadCount() != 1 || !active->GetHead(0).mWindowed) {
      return;
    }
    const platform::window::PixelSize scaledTo = sScaledToFrame;
    scfa::gal::DeviceContext context(*active);
    FitHeadToFrame(*static_cast<ShellTopLevelWindow*>(sMainWindow), context);
    const scfa::gal::Head& current = active->GetHead(0);
    const scfa::gal::Head& head = context.GetHead(0);
    if (
      head.mWidth == current.mWidth && head.mHeight == current.mHeight && head.mScaled == current.mScaled &&
      sScaledToFrame == scaledTo
    ) {
      return;
    }
    ren_Viewport->SetSize(
      -1, -1, static_cast<int>(head.mWidth), static_cast<int>(head.mHeight), SHELL_SIZE_USE_EXISTING
    );
    const bool wasLocked = sDeviceLock;
    sDeviceLock = true;
    device->Clear();
    (void)device->InitContext(&context);
    sDeviceLock = wasLocked;
    scfa::Logf("display: full-screen head follows the frame, %ux%u", head.mWidth, head.mHeight);
  }

  void APP_FitFullscreenHeadToFrame(
    const std::uint32_t askedWidth,
    const std::uint32_t askedHeight
  )
  {
    sAskedPicture = {static_cast<int>(askedWidth), static_cast<int>(askedHeight)};
    APP_FitFullscreenHeadToFrame();
  }

  void APP_ToggleFullscreen()
  {
    if (gAppWindowed || !scfa::gal::Device::IsReady() || g_UIManager == nullptr || g_UIManager->mLuaState == nullptr) {
      return;
    }
    const scfa::gal::DeviceContext* const context = scfa::gal::Device::GetInstance()->GetDeviceContext();
    if (context == nullptr || context->GetHeadCount() != 1) {
      return;
    }
    // The choice is the player's: it goes through the options (data/scfa/lua/options/optionslogic.lua), which
    // remember the full-screen mode to come back to and save the new one, unless the command line set the mode.
    const bool fullscreen = context->GetHead(0).mWindowed;
    const std::string script = std::string("import('/lua/options/optionslogic.lua').ScfaToggleFullscreen(") +
      (fullscreen ? "true" : "false") + ", " + (sAdapterNotCLOverridden != 0 ? "true" : "false") + ")";
    (void)SCR_LuaDoString(script.c_str(), g_UIManager->mLuaState);
  }
} // namespace moho

namespace
{
} // namespace
