// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issues #256, #407): what the SDL3 window layer
// (src/platform/sdl/WindowSdl.cpp) needs on POSIX systems. The engine's Win32 window, cursor and
// message-box calls go to the POSIX <Windows.h> (src/platform/posix/Win32WindowPosix.cpp), which
// answers from the state published here and acts through the hooks set here.

#include "platform/sdl/WindowSdlPlatform.h"

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#if SCFA_PLATFORM_ANDROID // the app's Java side shares the logs (ShareLogsHook)
#include <thread>
#include "platform/posix/AndroidActivity.h"
#endif

#include <Windows.h>

#include "platform/Process.h"
#include "platform/Window.h"
#include "platform/posix/Win32WindowPosix.h"
#include "platform/sdl/SetFocusRaise.h"
#if SCFA_PLATFORM_MACOS // the Vulkan library
#include "platform/posix/SystemPosix.h"
#endif
#if SCFA_PLATFORM_ANDROID // the activity's numbers for the touch layer's millimetre, the player's leaving the app
#include "platform/Background.h"
#include "platform/sdl/TouchSdl.h"
#include "platform/touch/ScreenSize.h"
#include "scfa/core/utils/Logging.h"
#endif

namespace
{
  [[nodiscard]] SDL_Window* AsWindow(
    void* const handle
  )
  {
    return static_cast<SDL_Window*>(handle);
  }

  // --- The Win32 calls routed here (Win32WindowPosix.h) ------------------------------------

  void WarpCursor(
    const int x,
    const int y
  )
  {
    (void)SDL_WarpMouseGlobal(static_cast<float>(x), static_cast<float>(y));
  }

  bool Focus(
    void* const window
  )
  {
    return platform::window::sdl::FocusWindow(window, SDL_GetKeyboardFocus(), [](void* const raised) {
      (void)SDL_RaiseWindow(AsWindow(raised));
    });
  }

  void ShowWindowCommand(
    void* const window,
    const int command
  )
  {
    if (window == nullptr) {
      return;
    }
    switch (command) {
    case SW_HIDE:
      (void)SDL_HideWindow(AsWindow(window));
      break;
    case SW_MINIMIZE:
    case SW_SHOWMINIMIZED:
      (void)SDL_MinimizeWindow(AsWindow(window));
      break;
    case SW_SHOWMAXIMIZED:
      (void)SDL_MaximizeWindow(AsWindow(window));
      break;
    case SW_RESTORE:
      (void)SDL_RestoreWindow(AsWindow(window));
      break;
    default:
      (void)SDL_ShowWindow(AsWindow(window));
      break;
    }
  }

  void SetWindowPosition(
    void* const window,
    const int x,
    const int y,
    const int width,
    const int height,
    const unsigned int flags
  )
  {
    if (window == nullptr) {
      return;
    }
    if ((flags & SWP_NOMOVE) == 0u) {
      (void)SDL_SetWindowPosition(AsWindow(window), x, y);
    }
    if ((flags & SWP_NOSIZE) == 0u) {
      (void)SDL_SetWindowSize(
        AsWindow(window),
        platform::window::sdl::PixelsToWindowUnits(AsWindow(window), width),
        platform::window::sdl::PixelsToWindowUnits(AsWindow(window), height)
      );
    }
  }

  // The first window made is the main one, the cursor clip's window.
  SDL_Window* gMainWindow = nullptr;

  void ClipCursor(
    const bool clip,
    const int left,
    const int top,
    const int right,
    const int bottom
  )
  {
    if (gMainWindow == nullptr) {
      return;
    }
    if (!clip) {
      (void)SDL_SetWindowMouseRect(gMainWindow, nullptr);
      return;
    }
    int windowX = 0;
    int windowY = 0;
    (void)SDL_GetWindowPosition(gMainWindow, &windowX, &windowY);
    const SDL_Rect rect{left - windowX, top - windowY, right - left, bottom - top};
    (void)SDL_SetWindowMouseRect(gMainWindow, &rect);
  }

  void SetTitleHook(
    void* const window,
    const char* const utf8Title
  )
  {
    platform::window::SetTitle(window, utf8Title);
  }

  void ScreenSaver(
    const bool allowed
  )
  {
    (void)(allowed ? SDL_EnableScreenSaver() : SDL_DisableScreenSaver());
  }

  void* CreateCursor(
    const unsigned int* const bgraBottomUp,
    const int size,
    const int hotspotX,
    const int hotspotY
  )
  {
    SDL_Surface* const surface = SDL_CreateSurface(size, size, SDL_PIXELFORMAT_ARGB8888);
    if (surface == nullptr) {
      return nullptr;
    }
    // B,G,R,A bytes are ARGB8888 words on a little-endian machine; rows arrive bottom-up.
    for (int row = 0; row < size; ++row) {
      auto* const destination =
        reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(surface->pixels) + row * surface->pitch);
      const unsigned int* const source = bgraBottomUp + (size - 1 - row) * size;
      for (int column = 0; column < size; ++column) {
        destination[column] = source[column];
      }
    }
    SDL_Cursor* const cursor = SDL_CreateColorCursor(surface, hotspotX, hotspotY);
    SDL_DestroySurface(surface);
    return cursor;
  }

  void DestroyCursor(
    void* const cursor
  )
  {
    SDL_DestroyCursor(static_cast<SDL_Cursor*>(cursor));
  }

  void SetCursorHook(
    void* const cursor
  )
  {
    (void)SDL_SetCursor(cursor != nullptr ? static_cast<SDL_Cursor*>(cursor) : SDL_GetDefaultCursor());
  }

  void ShowCursorHook(
    const bool shown
  )
  {
    (void)(shown ? SDL_ShowCursor() : SDL_HideCursor());
  }

  bool MessageBoxHook(
    void* const window,
    const char* const utf8Text,
    const char* const utf8Caption,
    const bool yesNo
  )
  {
    return platform::window::ShowMessageBox(window, utf8Caption, utf8Text, yesNo);
  }

  bool OpenUrlHook(
    const char* const utf8Url
  )
  {
    return SDL_OpenURL(utf8Url);
  }

#if SCFA_PLATFORM_ANDROID // an app starts no programs: the system opens pages, the app shares the logs (Process.h)
  bool OpenInBrowserHook(
    const char* const utf8Url
  )
  {
    // SDL opens pages on its main thread, the game's; FAF's sign-in asks from a thread of its own (OnlineLauncher.cpp).
    struct Request
    {
      const char* url = nullptr;
      bool opened = false;
    } request{utf8Url};
    const auto open = [](void* const data) {
      auto* const asked = static_cast<Request*>(data);
      asked->opened = SDL_OpenURL(asked->url);
    };
    return SDL_RunOnMainThread(open, &request, true) && request.opened;
  }

  using platform::android::CallActivity;

  bool ShareLogsHook()
  {
    // The game's activity (GameActivity.shareLogs) gathers the logs on a thread of its own and opens the share sheet;
    // the call only hands it the job.
    bool taken = false;
    const bool called =
      CallActivity("shareLogs", "()Z", [&taken](JNIEnv* const env, const jobject activity, const jmethodID method) {
      taken = env->CallBooleanMethod(activity, method) == JNI_TRUE;
    });
    return called && taken;
  }

  /** The launcher's worker owns the Java Process until it exits, even when the game closes during generation. */
  std::expected<int, std::string> GenerateMapHook(
    const std::string& jar,
    const std::string& name,
    const std::string& maps,
    const std::string& log,
    const std::atomic<bool>& stop
  )
  {
    std::expected<int, std::string> result = std::unexpected("couldn't start the app's map generator");
    const bool called = CallActivity(
      "startMapGenerator",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/Process;",
      [&](JNIEnv* const env, const jobject activity, const jmethodID method) {
      if (env->PushLocalFrame(12) < 0) {
        return;
      }
      const jobject process = env->CallObjectMethod(
        activity,
        method,
        env->NewStringUTF(jar.c_str()),
        env->NewStringUTF(name.c_str()),
        env->NewStringUTF(maps.c_str()),
        env->NewStringUTF(log.c_str())
      );
      if (process != nullptr) {
        const jclass type = env->GetObjectClass(process);
        const auto alive = env->GetMethodID(type, "isAlive", "()Z");
        const auto kill = env->GetMethodID(type, "destroyForcibly", "()Ljava/lang/Process;");
        const auto wait = env->GetMethodID(type, "waitFor", "()I");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(3);
        while (env->CallBooleanMethod(process, alive) == JNI_TRUE) {
          if (stop || std::chrono::steady_clock::now() > deadline) {
            env->CallObjectMethod(process, kill);
            env->CallIntMethod(process, wait);
            result = std::unexpected(stop ? "stopped" : "FAF's map generator took longer than 3 minutes");
            env->PopLocalFrame(nullptr);
            return;
          }
          std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        result = env->CallIntMethod(process, wait);
      }
      env->PopLocalFrame(nullptr);
    }
    );
    if (!called) {
      return std::unexpected("Android couldn't run the map generator");
    }
    return result;
  }

  /// What goes on once the player has left the app (platform::background::Set), and whether they are in it.
  platform::background::Need gGoesOn = platform::background::Need::Nothing;
  bool gPlayerIsHere = true;
  bool gPlayerCameBack = false; ///< since TakeGraphicsReset asked last

  [[nodiscard]] const char* GoesOnText()
  {
    using platform::background::Need;
    switch (gGoesOn) {
    case Need::Moment:
      return "nothing is under way yet";
    case Need::Kept:
      return "the game waits";
    case Need::Work:
      return "loading or a download goes on";
    case Need::Network:
      return "the network goes on";
    default:
      return "nothing goes on";
    }
  }

  // The player leaves the app or comes back. The engine's log says when, with the phone's time: a game Android ended in
  // between stops in the middle of whatever it did. SDL gives these events to its watchers alone, on the game's thread,
  // before it holds that thread.
  bool SDLCALL OnLeaving(
    void*,
    SDL_Event* const event
  )
  {
    if (event->type == SDL_EVENT_DID_ENTER_BACKGROUND || event->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
      const std::time_t now = std::time(nullptr);
      std::tm local{};
      (void)::localtime_r(&now, &local);
      char clock[16] = {};
      (void)std::strftime(clock, sizeof(clock), "%H:%M:%S", &local);
      gPlayerIsHere = event->type == SDL_EVENT_DID_ENTER_FOREGROUND;
      if (gPlayerIsHere) {
        gPlayerCameBack = true;
        scfa::Logf("The player is back in the app at %s", clock);
      } else {
        scfa::Logf("The player left the app at %s: %s", clock, GoesOnText());
      }
    }
    return true;
  }
#endif

  bool EventsPending()
  {
    return platform::window::HasEvents();
  }
} // namespace

namespace platform::window::sdl
{
  void OnInit()
  {
    // Issue #478: a second press counts as a double click only within 2 of the first, Windows'
    // default double-click box (4 x 4, SM_CXDOUBLECLK) that the game was made with. SDL's own
    // radius is 32, so two quick clicks on neighbouring list rows made a double click.
    (void)SDL_SetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS, "2");
#if SCFA_PLATFORM_MACOS // MoltenVK comes with the client
    // SDL loads Vulkan by itself for the first window. By its own names it finds MoltenVK only in the working folder or
    // in an app bundle's Frameworks, so without this the game opens no window from another folder. The hint
    // overrides the environment's SDL_VULKAN_LIBRARY too: the engine doesn't read it, and both must load the same one.
    (void)SDL_SetHintWithPriority(SDL_HINT_VULKAN_LIBRARY, platform::posix::VulkanLibrary().c_str(), SDL_HINT_OVERRIDE);
#endif
#if SCFA_PLATFORM_ANDROID // a phone is played with the fingers
    // SDL's mouse of the first finger has no right button and no camera: the touch host and its
    // layer make the fingers the mouse or the touch scheme Griff instead (src/platform/sdl/TouchSdl.h).
    (void)SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
#endif
    platform::posix::gWarpCursorHook = &WarpCursor;
    platform::posix::gFocusHook = &Focus;
    platform::posix::gShowWindowHook = &ShowWindowCommand;
    platform::posix::gSetWindowPosHook = &SetWindowPosition;
    platform::posix::gClipCursorHook = &ClipCursor;
    platform::posix::gSetWindowTitleHook = &SetTitleHook;
    platform::posix::gScreenSaverHook = &ScreenSaver;
    platform::posix::gCreateCursorHook = &CreateCursor;
    platform::posix::gDestroyCursorHook = &DestroyCursor;
    platform::posix::gSetCursorHook = &SetCursorHook;
    platform::posix::gShowCursorHook = &ShowCursorHook;
    platform::posix::gMessageBoxHook = &MessageBoxHook;
    platform::posix::gOpenUrlHook = &OpenUrlHook;
    platform::posix::gWindowEventsPendingHook = &EventsPending;
#if SCFA_PLATFORM_ANDROID // an app starts no programs: the system opens pages and takes the logs
    platform::process::gOpenInBrowserHook = &OpenInBrowserHook;
    platform::process::gShareLogsHook = &ShareLogsHook;
    platform::process::gGenerateMapHook = &GenerateMapHook;
    (void)SDL_AddEventWatch(&OnLeaving, nullptr);
    platform::background::Set(platform::background::Need::Moment); // the engine's own start, until its first frame
#endif
  }

  void OnShutdown()
  {
    platform::posix::gWindowEventsPendingHook = nullptr;
    gMainWindow = nullptr;
  }

  void OnCreateProperties(
    const unsigned int properties
  )
  {
    // The Vulkan backend makes its surface from the SDL window here (VulkanSurface.cpp).
    (void)SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, true);
#if SCFA_PLATFORM_ANDROID // an app's one window is the whole screen
    // Full screen hides the system's bars over it; the game's head has the display's size (CScApp's SetUpHeads).
    (void)SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, true);
#endif
  }

  void OnWindowCreated(
    SDL_Window* const window
  )
  {
    if (gMainWindow == nullptr) {
      gMainWindow = window;
    }
  }

  void OnWindowDestroyed(
    SDL_Window* const window
  )
  {
    if (gMainWindow == window) {
      gMainWindow = nullptr;
    }
    platform::posix::ForgetWindow(window);
  }

  // What GetWindowRect, GetClientRect and the cursor's screen position answer from.
  void OnWindowRectChanged(
    SDL_Window* const window
  )
  {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    OwnBounds(window, &x, &y, &width, &height);
    platform::posix::SetWindowScreenRect(window, x, y, x + width, y + height);
  }

  void OnWindowMinimized(
    SDL_Window* const window,
    const bool minimized
  )
  {
    platform::posix::SetWindowMinimized(window, minimized);
  }

  void OnFocusChanged(
    SDL_Window* const window
  )
  {
    platform::posix::SetFocusedWindow(window);
  }

  void OnDisplaysChanged()
  {
    int count = 0;
    SDL_DisplayID* const displays = SDL_GetDisplays(&count);
    std::vector<int> rects;
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    // The primary first, as SetMonitors expects.
    for (int pass = 0; pass < 2 && displays != nullptr; ++pass) {
      for (int index = 0; index < count; ++index) {
        if ((pass == 0) != (displays[index] == primary)) {
          continue;
        }
        SDL_Rect bounds{};
        if (SDL_GetDisplayBounds(displays[index], &bounds)) {
          rects.insert(rects.end(), {bounds.x, bounds.y, bounds.x + bounds.w, bounds.y + bounds.h});
        }
      }
    }
    SDL_free(displays);
    platform::posix::SetMonitors(rects.data(), static_cast<int>(rects.size() / 4u));
  }

  void OnKey(
    const int virtualKey,
    const bool down
  )
  {
    platform::posix::SetKeyDown(virtualKey, down);
  }

  void NameNextSave(
    const char* const utf8Name
  )
  {
#if SCFA_PLATFORM_ANDROID // SDL's save dialog is the app's to name (GameActivity.nameNextSave)
    (void)CallActivity(
      "nameNextSave",
      "(Ljava/lang/String;)V",
      [utf8Name](JNIEnv* const env, const jobject activity, const jmethodID method) {
      const jstring name = env->NewStringUTF(utf8Name);
      env->CallVoidMethod(activity, method, name);
      env->DeleteLocalRef(name);
    }
    );
#else
    (void)utf8Name; // SDL gives the dialog its name (PickFile)
#endif
  }

  void Buzz()
  {
#if SCFA_PLATFORM_ANDROID // a phone's vibration is the app's (GameActivity.buzz)
    (void)CallActivity("buzz", "()V", [](JNIEnv* const env, const jobject activity, const jmethodID method) {
      env->CallVoidMethod(activity, method);
    });
#endif
  }

  float ScreenMillimetres()
  {
#if SCFA_PLATFORM_ANDROID // the display's numbers are the app's to say (GameActivity.screenNumbers)
    platform::touch::screen_size::Display display;
    (void)CallActivity(
      "screenNumbers", "()[F", [&display](JNIEnv* const env, const jobject activity, const jmethodID method) {
      const auto numbers = static_cast<jfloatArray>(env->CallObjectMethod(activity, method));
      if (env->ExceptionCheck() == JNI_TRUE || numbers == nullptr) {
        return; // CallActivity clears what the call threw
      }
      if (env->GetArrayLength(numbers) >= 5) {
        jfloat said[5] = {};
        env->GetFloatArrayRegion(numbers, 0, 5, said);
        display.activeModePixels = static_cast<int>(said[0]);
        display.largestModePixels = static_cast<int>(said[1]);
        display.realDpi = said[2];
        display.logicalPixels = static_cast<int>(said[3]);
        display.logicalDpi = static_cast<int>(said[4]);
      }
      env->DeleteLocalRef(numbers);
    }
    );
    return static_cast<float>(platform::touch::screen_size::ShortSideMm(display));
#else
    return 0.0f;
#endif
  }

  bool IsSystemShortcut(
    const int virtualKey,
    const unsigned int sdlModifiers
  )
  {
#if SCFA_PLATFORM_MACOS // Command-key shortcuts belong to macOS and the app menu
    // Command itself still reaches the game (its key state, a binding of its own); what is pressed
    // while it is held doesn't, so Cmd+S never fires the game's S binding.
    return (sdlModifiers & SDL_KMOD_GUI) != 0u && virtualKey != VK_LWIN && virtualKey != VK_RWIN;
#else
    (void)virtualKey;
    (void)sdlModifiers;
    return false;
#endif
  }

  void OnCursorMoved(
    const int screenX,
    const int screenY
  )
  {
    platform::posix::SetCursorScreenPos(screenX, screenY);
  }

  void* NativeHandleOf(
    SDL_Window* const window
  )
  {
    return window;
  }

  // The window system sizes a full-screen window with its display.
  void CoverDisplay(
    SDL_Window*
  )
  {}

  bool GetSettingsSize(
    std::uint32_t,
    int&,
    int&
  )
  {
    return false;
  }

  // No child windows: the engine's child windows share their parent's (Shell.cpp).
  SDL_Window* CreateChild(
    SDL_Window* const parent,
    const int x,
    const int y,
    const int width,
    const int height
  )
  {
    (void)parent;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    return nullptr;
  }

  bool IsChild(
    SDL_Window* const window
  )
  {
    (void)window;
    return false;
  }

  SDL_Window* ParentOf(
    SDL_Window* const child
  )
  {
    (void)child;
    return nullptr;
  }

  void SetClipChildren(
    SDL_Window* const window,
    const bool clip
  )
  {
    (void)window;
    (void)clip;
  }

  void SetDialogFrame(
    SDL_Window* const window
  )
  {
    // The window manager draws the frame; a transient-for window (ToolWindow::SetOwner) is
    // usually given a dialog's frame already.
    (void)window;
  }

  bool SetChildBounds(
    SDL_Window* const window,
    const int x,
    const int y,
    const int width,
    const int height
  )
  {
    (void)window;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    return false;
  }

  bool GetChildBounds(
    SDL_Window* const window,
    int* const x,
    int* const y,
    int* const width,
    int* const height
  )
  {
    (void)window;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    return false;
  }

  void DestroyChildNative(
    void* const native
  )
  {
    (void)native;
  }

  void SetKeyboardFocus(
    SDL_Window* const window
  )
  {
    // The desktop gives the keyboard to the window the user picks.
    (void)window;
  }

  void AddSystemMenuItem(
    SDL_Window* const window,
    const int command,
    const char* const utf8Label
  )
  {
    // No caption menu on these desktops.
    (void)window;
    (void)command;
    (void)utf8Label;
  }
} // namespace platform::window::sdl

#if SCFA_PLATFORM_ANDROID // the app's Java side: the surface marks its touch events (GameSurface.java), KeepRunning
// The game's surface (android/app's GameSurface) marks what SDL does not pass on of its touch events, on the thread
// that gives SDL the fingers, around SDL's own events of that touch event (platform/sdl/TouchSdl.h).
extern "C" JNIEXPORT void JNICALL Java_dev_draiget_scfare_GameSurface_moveDone(
  JNIEnv*,
  jclass
)
{
  platform::window::touch::MarkMoveDone();
}

extern "C" JNIEXPORT void JNICALL Java_dev_draiget_scfare_GameSurface_palm(
  JNIEnv*,
  jclass,
  const jint pointer
)
{
  // SDL's finger is Android's pointer id + 1 (SDL_androidtouch.c, Android_OnTouch).
  platform::window::touch::MarkPalm(static_cast<std::uint64_t>(pointer) + 1);
}

void platform::background::Set(
  const Need need
)
{
  if (need == gGoesOn) {
    return;
  }
  gGoesOn = need;
  if (!gPlayerIsHere) {
    scfa::Logf("The player is away: %s", GoesOnText());
  }
  // SDL holds the game's thread once the player has left the app, unless the hint says no; it reads it at every pump
  // (dependencies/patches/sdl3_3_4_18_scfa_android_background.md).
  const bool held = need == Need::Nothing || need == Need::Kept;
  (void)SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, held ? "1" : "0");
  // And the app sees to it that Android leaves the game its process and its network (KeepRunning.java).
  (void)CallActivity("keepRunning", "(I)V", [need](JNIEnv* const env, const jobject activity, const jmethodID method) {
    env->CallVoidMethod(activity, method, static_cast<jint>(need));
  });
}

bool platform::background::PlayerIsHere() noexcept
{
  return gPlayerIsHere;
}

bool platform::background::TakeGraphicsReset()
{
  if (!gPlayerCameBack) {
    return false;
  }
  gPlayerCameBack = false;
  bool asked = false;
  (void)CallActivity(
    "takeGraphicsReset", "()Z", [&asked](JNIEnv* const env, const jobject activity, const jmethodID method) {
    asked = env->CallBooleanMethod(activity, method) == JNI_TRUE;
  }
  );
  return asked;
}
#endif
