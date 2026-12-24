// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Added in our engine implementation (issues #256, #407): the native windows and their input, on
// every platform. One implementation on SDL3 (src/platform/sdl/WindowSdl.cpp), with what one
// system alone needs in src/platform/windows/WindowSdlWindows.cpp and
// src/platform/posix/WindowSdlPosix.cpp. The application shell (src/platform/shell) turns these
// events into the engine's window events.
//
// All calls are made on the main thread, as the window system requires.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <vector>

namespace platform::window
{
  // A native window: an SDL_Window*.
  using Handle = void*;

  enum class EventType : std::uint8_t
  {
    None, // nothing for the engine (an event the window system keeps to itself)
    CloseRequested,
    Moved,   // x, y: the window's new screen position
    Resized, // width, height: the new client size in pixels
    Minimized,
    Restored, // shown again after Minimized, or un-maximized
    Maximized,
    FocusGained,
    FocusLost,
    Exposed, // the window needs drawing
    MouseEnter,
    MouseLeave,
    MouseMove,  // x, y: client coordinates in pixels
    MouseDown,  // button, clicks (2 for a double click), x, y
    MouseUp,    // button, x, y
    MouseWheel, // wheel (notches, positive away from the user), x, y
    KeyDown,    // virtualKey, repeat
    KeyUp,      // virtualKey
    Text,       // codepoint: one typed character
    DisplaysChanged,
    SystemCommand, // command: an item the engine added to the window's system menu (AddSystemMenuItem)
    Quit,          // the system asks the program to end (Windows' WM_QUIT, a terminal's Ctrl+C)
  };

  // Mouse buttons, as the engine's mouse events number them (the 2.4.2 window library's numbers).
  enum MouseButton : int
  {
    kButtonLeft = 1,
    kButtonMiddle = 2,
    kButtonRight = 3,
  };

  enum Modifier : std::uint32_t
  {
    kModifierShift = 1u << 0,
    kModifierControl = 1u << 1,
    kModifierAlt = 1u << 2,
    kModifierMeta = 1u << 3,
  };

  enum ButtonsDown : std::uint32_t
  {
    kLeftDown = 1u << 0,
    kMiddleDown = 1u << 1,
    kRightDown = 1u << 2,
  };

  struct Event
  {
    EventType type = EventType::None;
    Handle window = nullptr;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int button = 0;
    int clicks = 0;
    float wheel = 0.0f;
    // A Windows virtual-key code (VK_*, 'A'..'Z', '0'..'9'): the engine's key bindings and
    // GetKeyState speak them. The side mouse buttons arrive as VK_XBUTTON1 and VK_XBUTTON2 key
    // presses.
    int virtualKey = 0;
    bool repeat = false;
    std::uint32_t codepoint = 0;
    std::uint32_t modifiers = 0;   // Modifier bits
    std::uint32_t buttonsDown = 0; // ButtonsDown bits, after this event
    int command = 0;               // SystemCommand's item
  };

  // Starts the window system; false (with the reason in the log) when there is none, as without a
  // display.
  [[nodiscard]] bool Init();
  void Shutdown();
  [[nodiscard]] bool IsInitialized();

  // A top-level window, hidden until Show. x, y: the frame's (outer) screen position; -1: centred. width, height: the
  // client size. bordered: false for a window with no caption or border, as the full-screen frame is.
  [[nodiscard]] Handle
  CreateTopLevel(const char* utf8Title, int x, int y, int width, int height, bool resizable, bool bordered);
  // Gives a top-level window a caption and border or takes them away, and lets it be resized or not. clipChildren:
  // drawing into the window leaves out its child windows' areas (Windows' WS_CLIPCHILDREN).
  void SetFrameStyle(Handle window, bool bordered, bool resizable, bool clipChildren);
  // A window inside `parent`'s client area at x, y (relative to it), shown, with input of its own, as the window
  // library's child windows were on Windows (the game's viewport, the map editor's view of it).
  [[nodiscard]] Handle CreateChild(Handle parent, int x, int y, int width, int height);
  void Destroy(Handle window);
  void Show(Handle window, bool show);
  void SetTitle(Handle window, const char* utf8Title);
  // -1 keeps a coordinate or a dimension. x, y: the screen position, or for a child window its
  // position in the parent's client area.
  void SetBounds(Handle window, int x, int y, int width, int height);
  void Maximize(Handle window);
  void Minimize(Handle window);
  void Restore(Handle window);
  void SetFullscreen(Handle window, bool fullscreen);
  // Full screen at a resolution other than the display's own, the display switches to it and the window covers it. The
  // desktop mode comes back when the window leaves it (SetFullscreen false, or this call with the desktop's size).
  bool SetFullscreenMode(Handle window, int width, int height, int refreshHz);
  void Raise(Handle window);
  // Screen position (of the client area) and client size in pixels; of the picture, where the window shows one
  // (SetPicture).
  void GetBounds(Handle window, int* x, int* y, int* width, int* height);

  // Added in our engine implementation (issue #879): the window shows a picture of `width` x `height` pixels, scaled to
  // the largest area that keeps its shape, with black bars beside it (PictureFit.h); 0, 0: its own pixels again. From
  // then on the window's client pixels are the picture's to the engine: GetBounds, the size events, the mouse and
  // SetTextInputArea speak of them. The motion of the relative mouse mode stays the display's: the same hand turns the
  // camera as far as without a picture. A child window is placed on the area itself, whatever SetBounds asks for, and
  // kept there: each look for events checks it against the parent's size. One window at a time.
  void SetPicture(Handle window, int width, int height);
  // Where the picture is on the screen, in the units of window positions. False, with the values as they were, without
  // one.
  bool GetPictureArea(int& x, int& y, int& width, int& height);
  // Called when that area changed because the window did, or a picture was set. One handler.
  using PictureMovedHandler = void (*)();
  void SetPictureMovedHandler(PictureMovedHandler handler);
  // A point on the screen to the picture's pixels, and back. False, with the point as it was, for a window without one.
  bool ScreenToPicture(Handle window, int& x, int& y);
  bool PictureToScreen(Handle window, int& x, int& y);
  // The picture's pixel nearest to a point on the screen that is on the picture or on a bar beside it. False elsewhere.
  bool ScreenToNearestPicturePixel(Handle window, int& x, int& y);
  [[nodiscard]] bool ShowsPicture();
  // How wide one of the picture's pixels is in the window system's units, which it counts a cursor in: pixels, or
  // points where the window has more than one pixel to a point. 1 without a picture.
  [[nodiscard]] float PictureScale();
  // The keyboard goes to this window (the window library's SetFocus); nothing where the window system decides.
  void SetKeyboardFocus(Handle window);

  // A top-level window's frame (outer) position on the screen, borders and caption included.
  void GetFramePosition(Handle window, int* x, int* y);
  void SetFramePosition(Handle window, int x, int y);
  // True while one of the program's windows has the keyboard.
  [[nodiscard]] bool HasKeyboardFocus();

  // What the renderers and the system's own window calls take: the HWND on Windows, the window
  // itself elsewhere (Vulkan makes its surface from the SDL_Window there). Null for null.
  [[nodiscard]] void* NativeHandle(Handle window);
  // The window whose NativeHandle is `native`, or null.
  [[nodiscard]] Handle FromNativeHandle(void* native);

  // Adds an item to the window's system menu (Windows' caption menu); choosing it sends a
  // SystemCommand event with `command`. Nothing where the desktop has no such menu.
  void AddSystemMenuItem(Handle window, int command, const char* utf8Label);

  // Current cursor in client pixels (on a bar beside a picture, the picture's nearest). False outside the client area
  // or without mouse/keyboard focus. Uses window-local input, including on Wayland where desktop cursor positions are
  // unavailable.
  [[nodiscard]] bool GetMousePosition(Handle window, int& x, int& y);

  // Continuous camera-drag input on the focused window; no desktop cursor warping.
  [[nodiscard]] bool SetRelativeMouseMode(bool enabled);
  // Consume motion in client pixels, retaining fractional pixels for the next sample.
  [[nodiscard]] bool GetRelativeMouseDelta(int& x, int& y);

  // Events, without waiting: HasEvents reads what the window system has queued.
  [[nodiscard]] bool HasEvents();
  // Added in our engine implementation: moves each time this process takes events from the window system (a poll, or
  // on Windows a message reaching one of our windows), after which the keyboard state GetKeyState reads can differ.
  [[nodiscard]] std::uint64_t EventsTakenCount() noexcept;
  // Moves that count: for code that lets the system take messages in a loop of its own (a message box).
  void NoteEventsTaken() noexcept;
  [[nodiscard]] bool PollEvent(Event& event);

  // Sees every event before PollEvent returns it; true keeps it from the engine. One filter.
  using EventFilter = bool (*)(const Event& event);
  void SetEventFilter(EventFilter filter);

  // Asked when the system wants the cursor set over a window's client area (Windows'
  // WM_SETCURSOR): true when the engine has set it, false to leave it to the window system.
  using CursorRequestHandler = bool (*)(Handle window);
  void SetCursorRequestHandler(CursorRequestHandler handler);

  // The system's folder picker (SDL_ShowOpenFolderDialog), titled `utf8Title`, starting in `utf8Path`. Any thread may
  // ask.
  bool PickFolder(const char* utf8Title, std::string& utf8Path);

  // The system's dialog for one file, without waiting for it (SDL_ShowSaveFileDialog, SDL_ShowOpenFileDialog): the
  // files with `extension`, called `utf8FilterName`; a save starts as `utf8Name` in the player's documents. From the
  // main thread. `answered` hears the file, empty where the player cancelled, or why there was no dialog, on a thread
  // of the window system's. False when no window system runs, and then nothing is answered.
  //
  // The file is for ReadPickedFile and WritePickedFile: on Android it is a document's link, no path.
  enum class FileDialog
  {
    kOpen,
    kSave,
  };
  using FileAnswered = std::function<void(const std::expected<std::string, std::string>& file)>;
  bool PickFile(
    FileDialog dialog,
    const char* utf8Name,
    const char* utf8FilterName,
    const char* extension,
    FileAnswered answered
  );
  // The whole file, an error when it has more than `most` bytes.
  [[nodiscard]] std::expected<std::string, std::string> ReadPickedFile(const std::string& file, std::size_t most);
  [[nodiscard]] std::expected<void, std::string> WritePickedFile(const std::string& file, const std::string& text);

  // The clipboard's text in UTF-8 (issue #409). Set is false when the window system refused it or
  // isn't running; Get is empty when the clipboard holds no text.
  bool SetClipboardText(const char* utf8Text);
  [[nodiscard]] std::string GetClipboardText();

  // A message box over `window` (null: no owner) (issue #411): an OK button, or Yes and No when `yesNo`, true when Yes
  // was chosen. Usable before the window system starts.
  bool ShowMessageBox(Handle window, const char* utf8Caption, const char* utf8Text, bool yesNo);

  // The size in pixels of the smallest rectangle around all displays. False when no display is known.
  bool GetDesktopSize(int* width, int* height);

  // The bounds, in screen pixels, of the first display that is not the primary one: where the game's second
  // head goes (its full-screen swap chain takes the display its window is on). False with one display.
  bool GetSecondaryDisplayBounds(int* x, int* y, int* width, int* height);

  // The primary display's usable size in screen pixels (without the task bar or dock): where a new window has room.
  // False when it isn't known (the window system not started yet).
  bool GetPrimaryUsableSize(int* width, int* height);

  // Issue #566: the displays, numbered from 1 in the window system's order (the order the Display option lists
  // them in). x, y, width, height: the bounds in screen coordinates (window positions); pixelWidth, pixelHeight
  // and refreshHz: the desktop mode; modeWidth, modeHeight: its size as ListDisplayModes and SetFullscreenMode count
  // it; settingsWidth, settingsHeight: the desktop's resolution in Windows' settings, in pixels, which differs from
  // the desktop mode while another program has switched the display (elsewhere it never does). Empty before Init.
  struct DisplayInfo
  {
    std::string name;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int pixelWidth = 0;
    int pixelHeight = 0;
    int modeWidth = 0;
    int modeHeight = 0;
    int settingsWidth = 0;
    int settingsHeight = 0;
    int refreshHz = 0;
    bool primary = false;
  };
  [[nodiscard]] std::vector<DisplayInfo> ListDisplays();
  // `number` when that display exists, else the primary display's number; 0 when no display is known.
  [[nodiscard]] int ResolveDisplay(int number);
  // The display that holds the point (screen coordinates), or the nearest one; 0 when none is known.
  [[nodiscard]] int DisplayAtPoint(int x, int y);
  // The display most of the window is on; 0 when not known.
  [[nodiscard]] int DisplayOfWindow(Handle window);

  // One full-screen mode, in the units SetFullscreenMode takes.
  struct DisplayMode
  {
    int width = 0;
    int height = 0;
    int refreshHz = 0;
  };
  // The full-screen modes of display `number` (0: the primary display), largest first. Empty when not known.
  [[nodiscard]] std::vector<DisplayMode> ListDisplayModes(int number);
  // Puts a top-level window on display `number`, centred on it. Nothing for an unknown display, and nothing
  // where the window system places windows itself (Wayland), except that full screen then follows the display.
  void MoveToDisplay(Handle window, int number);
  // Borderless full screen: the window covers the display it is on, at the display's own mode (no mode change;
  // a mode SetFullscreenMode set is left). True while it does.
  bool SetDesktopFullscreen(Handle window);

  // Added in our engine implementation (issue #879): where a window in that full screen stands, its position in screen
  // coordinates and its size in pixels, whatever picture it shows (SetPicture). False for a window that is not in it,
  // has the display in a mode of its own (SetFullscreenMode), or is minimized.
  bool GetFullscreenArea(Handle window, int& x, int& y, int& width, int& height);
  // Puts such a window over its display again, which may have another size by now, behind the windows it is behind:
  // Windows leaves that to the program, other systems do it themselves. Nothing for other windows.
  void CoverDisplay(Handle window);
  // Whether, since the last call, the events told of displays that came, went or changed (their mode, place or scale),
  // or of a window of ours that has another place or came back from the task bar.
  [[nodiscard]] bool TakeScreenChange();

  // How much larger than 96 DPI the system draws text and controls on the display the window is on (Windows' "Scale"
  // setting: 1.5 at 150 %, a Retina display's 2.0), as SDL_GetWindowDisplayScale gives it.
  [[nodiscard]] float DisplayScale(Handle window);

  // A borderless window centred on the primary display showing the PNG file scaled to
  // width x height, above other windows, until HideSplash. False when the file can't be read.
  bool ShowSplash(const char* utf8PngPath, int width, int height);
  void HideSplash();

  // Typed text is reported for this window from now on (on by default for every window), with the input method's
  // candidate window placed near the client rectangle given, in pixels.
  void SetTextInputArea(Handle window, int x, int y, int width, int height);
  // Whether one of the window's edit boxes has the keyboard, and whether the player just picked it (a click on it).
  // Where the player types on a keyboard on the screen (a phone's), typed text is reported only while one has.
  void SetTyping(Handle window, bool typing, bool picked);
} // namespace platform::window
