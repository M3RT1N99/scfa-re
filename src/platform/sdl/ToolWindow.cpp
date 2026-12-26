// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issue #412): see ToolWindow.h.

#include "platform/sdl/ToolWindow.h"

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <vector>

#include <SDL3/SDL.h>

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

#include "scfa/core/utils/Logging.h"
#include "platform/Window.h"
#include "platform/sdl/ToolWindowOwner.h"
#include "platform/sdl/WindowSdlPlatform.h"

namespace platform::tools
{
  namespace
  {
    std::vector<ToolWindow*> gToolWindows;
    bool gHookInstalled = false;

    // A font with more than ImGui's built-in Latin glyphs, for log lines and Lua sources in other
    // scripts: the first of the system's that exists. ImGui 1.92 makes glyphs as they are drawn.
    void AddSystemFont(
      ImGuiIO& io
    )
    {
      static const char* const kCandidates[] = {
#if SCFA_PLATFORM_WINDOWS
        "C:\\Windows\\Fonts\\consola.ttf",
        "C:\\Windows\\Fonts\\cour.ttf",
#else
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
        "/usr/share/fonts/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
#endif
      };
      for (const char* const path : kCandidates) {
        if (FILE* const file = std::fopen(path, "rb"); file != nullptr) {
          std::fclose(file);
          if (io.Fonts->AddFontFromFileTTF(path, 15.0f) != nullptr) {
            return;
          }
        }
      }
      (void)io.Fonts->AddFontDefault();
    }
    // A frame at most this often while the window gets input, and for content changes alone.
    constexpr Uint64 kInputFrameMs = 16u;
    constexpr Uint64 kContentFrameMs = 100u;
    // How long after an event the window keeps the input rate: ImGui's tooltip delay (0.4 s by
    // default) and hover states need frames with no event of their own.
    constexpr Uint64 kInputSettleMs = 1000u;
    // ImGui applies a scroll request or a new layout one frame after the one that asked.
    constexpr int kContentFrames = 2;

    // Whether SDL minimizes this window as soon as another one takes the keyboard: full screen in a display mode of its
    // own. Not on Wayland, and on X11 not under a Wayland desktop, where a mode is only made to look like one.
    [[nodiscard]] bool MinimizesOnFocusLoss(
      SDL_Window* const window
    )
    {
      if (
        window == nullptr || (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) == 0 ||
        SDL_GetWindowFullscreenMode(window) == nullptr
      ) {
        return false;
      }
      const std::string_view driver = SDL_GetCurrentVideoDriver();
      return driver != "wayland" && (driver != "x11" || SDL_getenv("WAYLAND_DISPLAY") == nullptr);
    }
  } // namespace

  // The window system's hook (WindowSdlPlatform.h): an event for a tool window goes to its ImGui.
  bool HandleToolEvent(
    const void* const sdlEvent
  )
  {
    const auto& event = *static_cast<const SDL_Event*>(sdlEvent);
    SDL_Window* const window = SDL_GetWindowFromEvent(&event);
    if (window == nullptr) {
      return false;
    }
    for (ToolWindow* const tool : gToolWindows) {
      if (tool->mWindow != window) {
        continue;
      }
      if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        tool->OnCloseRequested();
        return true;
      }
      ImGuiContext* const previous = ImGui::GetCurrentContext();
      ImGui::SetCurrentContext(tool->mContext);
      // The release of the key that closes the window too: until ImGui hears of it, the key is held for it.
      (void)ImGui_ImplSDL3_ProcessEvent(&event);
      const bool isKey = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP;
      const bool closed = isKey && tool->FollowClosingKey(event.key);
      ImGui::SetCurrentContext(previous);
      if (closed) {
        return true;
      }
      // Input, a resize or an expose: draw at the input rate for a while.
      tool->mInputUntilTicks = SDL_GetTicks() + kInputSettleMs;
      return true;
    }
    return false;
  }

  ToolWindow::ToolWindow(
    const char* const utf8Title,
    const int width,
    const int height
  )
  {
    if (!platform::window::IsInitialized()) {
      return;
    }
    mWindow =
      SDL_CreateWindow(utf8Title != nullptr ? utf8Title : "", width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
    if (mWindow == nullptr) {
      scfa::Warnf("Tool window \"%s\": %s", utf8Title != nullptr ? utf8Title : "", SDL_GetError());
      return;
    }
    // SDL's software renderer, not its default GPU one: a GPU renderer opens a second graphics device
    // (Direct3D 11 on Windows) next to the game's, and an injected overlay can crash creating it (#418).
    mRenderer = SDL_CreateRenderer(mWindow, SDL_SOFTWARE_RENDERER);
    if (mRenderer == nullptr) {
      scfa::Warnf("Tool window \"%s\": no renderer: %s", utf8Title != nullptr ? utf8Title : "", SDL_GetError());
      SDL_DestroyWindow(mWindow);
      mWindow = nullptr;
      return;
    }
    // The game sets the pace; a tool window never waits for the display.
    (void)SDL_SetRenderVSync(mRenderer, 0);
    (void)SDL_StartTextInput(mWindow);

    ImGuiContext* const previous = ImGui::GetCurrentContext();
    mContext = ImGui::CreateContext();
    ImGui::SetCurrentContext(mContext);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    // Lines and circles lie where they did before Dear ImGui 1.93. https://github.com/ocornut/imgui/issues/9504
    io.ConfigDebugDrawListDefaultsToStrokeLegacy = true;
    // An idle window isn't drawn, so a blinking caret would stop in whichever phase it was.
    io.ConfigInputTextCursorBlink = false;
    ImGui::StyleColorsDark();
    // SDL_SOFTWARE_RENDERER samples SDL_RenderGeometry with nearest-neighbor filtering,
    // whereas ImGui's smooth lines are textures that require bilinear filtering (otherwise 1px lines
    // such as InputText carets get a stray pixel hook at one end). Without them lines have hard edges.
    io.Fonts->Flags |= ImFontAtlasFlags_NoBakedLines;
    AddSystemFont(io);
    (void)ImGui_ImplSDL3_InitForSDLRenderer(mWindow, mRenderer);
    (void)ImGui_ImplSDLRenderer3_Init(mRenderer);
    ImGui::SetCurrentContext(previous);

    if (!gHookInstalled) {
      platform::window::sdl::SetToolEventHook(&HandleToolEvent);
      gHookInstalled = true;
    }
    gToolWindows.push_back(this);
  }

  ToolWindow::~ToolWindow()
  {
    gToolWindows.erase(std::remove(gToolWindows.begin(), gToolWindows.end(), this), gToolWindows.end());
    if (mContext != nullptr) {
      ImGuiContext* const previous = ImGui::GetCurrentContext();
      ImGui::SetCurrentContext(mContext);
      ImGui_ImplSDLRenderer3_Shutdown();
      ImGui_ImplSDL3_Shutdown();
      ImGui::DestroyContext(mContext);
      ImGui::SetCurrentContext(previous == mContext ? nullptr : previous);
      mContext = nullptr;
    }
    if (mRenderer != nullptr) {
      SDL_DestroyRenderer(mRenderer);
      mRenderer = nullptr;
    }
    if (mWindow != nullptr) {
      SDL_DestroyWindow(mWindow);
      mWindow = nullptr;
    }
  }

  void ToolWindow::Show(
    const bool show
  )
  {
    mShown = show;
    if (mWindow == nullptr) {
      return;
    }
    if (show) {
      SyncOwner(true);
      (void)SDL_ShowWindow(mWindow);
      (void)SDL_RaiseWindow(mWindow);
      mLastFrameTicks = 0;
      mInputUntilTicks = SDL_GetTicks() + kInputSettleMs;
      Render();
    } else {
      (void)SDL_HideWindow(mWindow);
    }
  }

  void ToolWindow::Raise()
  {
    if (mWindow != nullptr) {
      (void)SDL_RaiseWindow(mWindow);
    }
  }

  // The window closes as the key comes up, not as it goes down. The keyboard then goes to the game, and SDL forgets the
  // keys that are held when it does: a key still down would repeat there as one just pressed, open the window again,
  // and so on for as long as it is held. For the same reason a key that repeats here, held since it opened the window,
  // does not close it. Only Windows tells SDL's first event of such a key from a press (WindowSdlWindows.cpp);
  // elsewhere one held for just one repeat does close it.
  bool ToolWindow::FollowClosingKey(
    const SDL_KeyboardEvent& key
  )
  {
    if (key.down) {
      std::uint32_t modifiers = 0;
      const int virtualKey = platform::window::sdl::EngineKeyOf(key, modifiers);
      mClosingKey = !key.repeat && virtualKey != 0 && ClosesWithKey(virtualKey, modifiers) ? key.scancode : 0;
      mKeyboardAtClosingKey = SDL_GetKeyboardFocus();
      return false;
    }
    if (mClosingKey == 0 || key.scancode != mClosingKey) {
      return false;
    }
    mClosingKey = 0;
    if (SDL_GetKeyboardFocus() != mKeyboardAtClosingKey) {
      return false; // SDL let go of the key as this window lost the keyboard: the player is in another one by now
    }
    // The owner first: a program gives its own windows the keyboard only while one of them has it. It is minimized
    // where it went for this window (MinimizesOnFocusLoss).
    if (SDL_Window* const owner = SDL_GetWindowFromID(mOwnerId); owner != nullptr) {
      if ((SDL_GetWindowFlags(owner) & SDL_WINDOW_MINIMIZED) != 0) {
        (void)SDL_RestoreWindow(owner);
      }
      (void)SDL_RaiseWindow(owner);
    }
    OnCloseRequested();
    return true;
  }

  void ToolWindow::SetOwner(
    void* const owner
  )
  {
    if (mWindow == nullptr) {
      return;
    }
    // SDL makes it the owner of a top-level window (GWLP_HWNDPARENT on Windows, transient-for
    // elsewhere). platform::window::Destroy lets go of the owned windows before the owner goes.
    // It takes it now only when shown (ToolWindowOwner.h).
    mOwnerId = owner != nullptr ? SDL_GetWindowID(static_cast<SDL_Window*>(owner)) : 0;
    SyncOwner(mShown);
  }

  void ToolWindow::SyncOwner(
    const bool shown
  )
  {
    // By id: the owner can be destroyed while this window is hidden.
    SDL_Window* const given = mOwnerId != 0 ? SDL_GetWindowFromID(mOwnerId) : nullptr;
    SDL_Window* const current = SDL_GetWindowParent(mWindow);
    mStandsAlone = MinimizesOnFocusLoss(given);
    SDL_Window* const owner = OwnerNow(shown, given, current, mStandsAlone);
    if (owner != current && !SDL_SetWindowParent(mWindow, owner)) {
      scfa::Warnf("Tool window \"%s\": no owner: %s", SDL_GetWindowTitle(mWindow), SDL_GetError());
    }
  }

  void ToolWindow::SetDialogFrame()
  {
    if (mWindow != nullptr) {
      platform::window::sdl::SetDialogFrame(mWindow);
    }
  }

  void ToolWindow::SetTitle(
    const char* const utf8Title
  )
  {
    if (mWindow != nullptr) {
      (void)SDL_SetWindowTitle(mWindow, utf8Title != nullptr ? utf8Title : "");
    }
  }

  void ToolWindow::Render()
  {
    if (!mShown || mRenderer == nullptr) {
      return;
    }
    if ((SDL_GetWindowFlags(mWindow) & SDL_WINDOW_MINIMIZED) != 0) {
      return;
    }
    // A frame only when one is due: each is drawn on the CPU over the whole client area, and the
    // main loop calls this every game frame.
    const Uint64 now = SDL_GetTicks();
    const Uint64 sinceLast = now - mLastFrameTicks;
    bool due = mLastFrameTicks == 0;
    if (!due && now < mInputUntilTicks) {
      due = sinceLast >= kInputFrameMs;
    }
    if (!due && mPendingFrames > 0) {
      due = sinceLast >= kContentFrameMs;
    }
    if (!due && mIdleRefreshMs != 0u) {
      due = sinceLast >= mIdleRefreshMs;
    }
    if (!due) {
      return;
    }
    mLastFrameTicks = now;
    if (mPendingFrames > 0) {
      --mPendingFrames;
    }

    ImGuiContext* const previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(mContext);
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    const ImGuiViewport* const viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    if (ImGui::Begin("##tool", nullptr, kFlags)) {
      Draw();
    }
    ImGui::End();
    ImGui::PopStyleVar();

    ImGui::Render();
    const ImGuiIO& io = ImGui::GetIO();
    (void)SDL_SetRenderScale(mRenderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    (void)SDL_SetRenderDrawColor(mRenderer, 30, 30, 30, 255);
    (void)SDL_RenderClear(mRenderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), mRenderer);
    (void)SDL_RenderPresent(mRenderer);
    ImGui::SetCurrentContext(previous);
  }

  void ToolWindow::RequestRedraw()
  {
    mPendingFrames = kContentFrames;
  }

  void ToolWindow::SetBounds(
    const int x,
    const int y,
    const int width,
    const int height
  )
  {
    if (mWindow == nullptr) {
      return;
    }
    int top = 0;
    int left = 0;
    int bottom = 0;
    int right = 0;
    (void)SDL_GetWindowBordersSize(mWindow, &top, &left, &bottom, &right);
    if (width > 0 || height > 0) {
      int currentWidth = 0;
      int currentHeight = 0;
      (void)SDL_GetWindowSize(mWindow, &currentWidth, &currentHeight);
      const int clientWidth = width > 0 ? width - left - right : currentWidth;
      const int clientHeight = height > 0 ? height - top - bottom : currentHeight;
      (void)SDL_SetWindowSize(
        mWindow, clientWidth > 0 ? clientWidth : currentWidth, clientHeight > 0 ? clientHeight : currentHeight
      );
    }
    if (x != -1 || y != -1) {
      int currentX = 0;
      int currentY = 0;
      (void)SDL_GetWindowPosition(mWindow, &currentX, &currentY);
      (void)SDL_SetWindowPosition(mWindow, x != -1 ? x + left : currentX, y != -1 ? y + top : currentY);
    }
  }

  bool ToolWindow::GetBounds(
    int& x,
    int& y,
    int& width,
    int& height
  ) const
  {
    if (mWindow == nullptr) {
      return false;
    }
    int top = 0;
    int left = 0;
    int bottom = 0;
    int right = 0;
    (void)SDL_GetWindowBordersSize(mWindow, &top, &left, &bottom, &right);
    (void)SDL_GetWindowPosition(mWindow, &x, &y);
    (void)SDL_GetWindowSize(mWindow, &width, &height);
    x -= left;
    y -= top;
    width += left + right;
    height += top + bottom;
    return true;
  }

  void RenderAll()
  {
    // A window's Tick or Draw may open or close tool windows.
    const std::vector<ToolWindow*> windows = gToolWindows;
    const auto stillOpen = [](ToolWindow* const tool) {
      return std::find(gToolWindows.begin(), gToolWindows.end(), tool) != gToolWindows.end();
    };
    for (ToolWindow* const tool : windows) {
      if (stillOpen(tool)) {
        tool->Tick();
      }
    }
    for (ToolWindow* const tool : windows) {
      if (stillOpen(tool)) {
        // The owner may have gone into a display mode of its own, or left it (Alt+Enter).
        if (
          tool->mShown && tool->mOwnerId != 0 &&
          MinimizesOnFocusLoss(SDL_GetWindowFromID(tool->mOwnerId)) != tool->mStandsAlone
        ) {
          tool->SyncOwner(true);
        }
        tool->Render();
      }
    }
  }
} // namespace platform::tools
