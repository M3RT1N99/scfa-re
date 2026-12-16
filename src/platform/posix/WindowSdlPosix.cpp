// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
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
#include <jni.h>
#endif

#include <Windows.h>

#include "platform/Process.h"
#include "platform/Window.h"
#include "platform/posix/Win32WindowPosix.h"
#include "platform/sdl/SetFocusRaise.h"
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
    const int hotspotX,
    const int hotspotY
  )
  {
    SDL_Surface* const surface = SDL_CreateSurface(32, 32, SDL_PIXELFORMAT_ARGB8888);
    if (surface == nullptr) {
      return nullptr;
    }
    // B,G,R,A bytes are ARGB8888 words on a little-endian machine; rows arrive bottom-up.
    for (int row = 0; row < 32; ++row) {
      auto* const destination =
        reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(surface->pixels) + row * surface->pitch);
      const unsigned int* const source = bgraBottomUp + (31 - row) * 32;
      for (int column = 0; column < 32; ++column) {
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

#if SCFA_PLATFORM_ANDROID // an app starts no programs: the system opens pages, the app shares logs and updates itself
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

  // Calls the game's activity's (android/app's GameActivity) method `name` of `signature` with `call`, which gets the
  // JNI environment, the activity and the method, from any thread SDL's JNI attaches.
  template <class Call>
  bool CallActivity(
    const char* const name,
    const char* const signature,
    Call&& call
  )
  {
    auto* const env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity()); // a local reference, released below
    if (env == nullptr || activity == nullptr) {
      return false;
    }
    const jclass type = env->GetObjectClass(activity);
    const jmethodID method = env->GetMethodID(type, name, signature);
    const bool found = method != nullptr;
    if (found) {
      call(env, activity, method);
    }
    const bool failed = env->ExceptionCheck() == JNI_TRUE;
    if (failed) {
      env->ExceptionClear();
    }
    env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
    return found && !failed;
  }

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

  /// What goes on once the player has left the app (platform::background::Set), and whether they are in it.
  platform::background::Need gGoesOn = platform::background::Need::Nothing;
  bool gPlayerIsHere = true;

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
        scfa::Logf("The player is back in the app at %s", clock);
      } else {
        scfa::Logf("The player left the app at %s: %s", clock, GoesOnText());
      }
    }
    return true;
  }

  std::string InstallPackageHook(
    const char* const utf8Apk
  )
  {
    // The game's activity (GameActivity.installUpdate) checks the APK and hands it to the system's installer on a
    // thread of its own: null when it took it, else why not.
    std::string why = "the app didn't take the update";
    const bool called = CallActivity(
      "installUpdate",
      "(Ljava/lang/String;)Ljava/lang/String;",
      [&why, utf8Apk](JNIEnv* const env, const jobject activity, const jmethodID method) {
      const jstring path = env->NewStringUTF(utf8Apk);
      if (path == nullptr) {
        return; // CallActivity clears what it threw
      }
      const auto answer = static_cast<jstring>(env->CallObjectMethod(activity, method, path));
      env->DeleteLocalRef(path);
      if (env->ExceptionCheck() == JNI_TRUE) {
        return;
      }
      if (answer == nullptr) {
        why.clear();
        return;
      }
      if (const char* const text = env->GetStringUTFChars(answer, nullptr); text != nullptr) {
        why = text;
        env->ReleaseStringUTFChars(answer, text);
      }
      env->DeleteLocalRef(answer);
    }
    );
    return called ? why : std::string("the app didn't take the update");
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
#if SCFA_PLATFORM_ANDROID // an app starts no programs: the system opens pages, takes the logs and installs updates
    platform::process::gOpenInBrowserHook = &OpenInBrowserHook;
    platform::process::gShareLogsHook = &ShareLogsHook;
    platform::process::gInstallPackageHook = &InstallPackageHook;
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
    platform::window::GetBounds(window, &x, &y, &width, &height);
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
#endif
