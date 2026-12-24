# Display, full screen and graphics card

Where the game window goes, how it fills the screen, and which graphics card draws it (issue #566). Everything here is drawing only; the simulation, replays and desync checks are unaffected.

## Options (Options > Video)

| Option | Values | Applies |
|---|---|---|
| **Display** (`display_monitor`) | Automatic (the display the window is on), or a display by number, name and size | at once; the game moves to that display, in the mode it has |
| **Primary Adapter** (`primary_adapter`) | Windowed; **Borderless window** (full screen at the display's own resolution, no mode change); or a resolution of the chosen display (full screen; below the display's own, the picture is scaled to it, see [below](#full-screen-below-the-displays-resolution)) | at once |
| **Graphics card** (`graphics_adapter`) | Automatic, or a card by name | after a restart |

- **Alt+Enter** switches between a window and full screen on every renderer. Leaving full screen remembers its mode; going back takes it, or Borderless window the first time. The choice is saved in the profile.
- **A new profile** starts in a borderless window at the display's own resolution, so the display's mode does not change. FAF and the original game start a new profile in 1024x768 full screen, which changes it. A profile that already holds a mode keeps it. The original game's exe does not know the value Borderless window: started with a profile that holds it, it falls back to its own full-screen default.
- **The resolution list** on Direct3D 11, 12 and Vulkan is the chosen display's (or that of the display the window is on), as the window system reports it. Direct3D 9 and 10 keep their adapter's own list, because their exclusive full screen takes only a mode the adapter lists. Earlier builds listed only Windowed on Vulkan, so a player who chose Windowed could not go back to full screen.
- **Graphics card, Automatic** takes the faster card of a laptop with two GPUs:
  - Vulkan takes a discrete card before an integrated one. Earlier builds took the first card the system listed that could draw, which on such a laptop is often the integrated one.
  - Direct3D 11 and 12 (Windows) take the card DXGI ranks as the high-performance one (Windows 10 1803 and later). The log names it: `dxgi: DXGI's high-performance adapter is ...`. Earlier builds took the first card DXGI listed, the one Windows' own graphics setting for the program gives the game, which on such a laptop is often the integrated one. Where Windows has no such ranking, as on older versions, it is still the first card listed.

  To keep the integrated card, choose it by name. A card chosen by name holds for every renderer; when that card is missing, the renderer chooses as for Automatic. The game's log names the card in use (`Vulkan: device created on '...'`).
- **Linux laptops with two GPUs:** on Vulkan the log lists every card the system offers (`Vulkan: graphics card <n>: ...`), and whether each can draw to the game's window. When the dedicated card is not in that list, the game can't pick it: its Vulkan driver isn't installed, or isn't offered to the game. `vulkaninfo --summary` shows the same list outside the game. Starting the game (or the client that starts it) with `__NV_PRIME_RENDER_OFFLOAD=1 __VK_LAYER_NV_optimus=NVIDIA_only` (NVIDIA's own driver) or `DRI_PRIME=1` (Mesa drivers) makes the system offer the dedicated card first. Both also work with earlier builds, which took the first card listed.

## Full screen below the display's resolution

A resolution below the display's own is the size of the picture, not of the display (issues #505 and #879). The window covers the display, which keeps its resolution and refresh rate; the game draws and lays out its interface at the chosen size, and scales the picture to the display. So everything is larger, mods that don't follow UI Scale included, and leaving the game or coming back changes nothing on the screen: Alt+Tab goes to the other window at once, windows on another display stay as they are, and the log window opens over the game.

- **Shape:** a picture of another shape than the display's (1024x768 on a wide display) keeps it, with black bars beside it. A bar belongs to the picture's edge for the edge scroll; a click on it does nothing.
- **Mouse and cursor:** the mouse counts the picture's pixels, and the cursor is as much larger as the picture. The hand moves it as far as on the desktop.
- **UI Scale:** an interface that follows the display's scale (Windows' 150 %) takes 100 % here, as it does on a display switched to that resolution. The picture is larger already.
- **Refresh rate:** the display's own. The rate in the resolution's name only counts where the display's mode is switched.
- **Screenshots** have the picture's size.
- **Direct3D 11, 12 and Vulkan** do this, with one head. Direct3D 9 and 10 take the display for themselves and switch it, and so does a resolution above the desktop's.
- **A display that changes** while the game is in full screen, Borderless window included: once it stands still, the window covers it again and the picture is scaled to its new size, or shown as it is where that is the chosen one. So it does when another game, which had switched the display to a small mode, ends. Started while the display is in such a mode, the game leaves it alone: a chosen resolution that fits the desktop's own (Windows' settings) is scaled down until the display is back.
- **The old way:** `/con wnd_ScaledFullscreen=0` switches the display's mode on every renderer. The game is then minimized whenever another window takes the keyboard, so that the desktop gets its resolution back, and its log window stands on the desktop alone.

## Command line

| Switch | Does |
|---|---|
| `/windowed <w> <h>` | a window of that client size (pixels) |
| `/fullscreen <w> <h>` | full screen at that size, as a resolution in Primary Adapter |
| `/borderless` | full screen at the display's own resolution, no mode change |
| `/monitor <n>` (or `/display <n>`) | display `n`, counted from 1 in the Display option's order: full screen goes there; a window without `/position` opens centred on it |
| `/position <x> <y>` | a window's frame position in screen coordinates; for full screen, the display that holds the point (when `/monitor` is not given) |
| `/adapter <n>` | the graphics card by its index in the renderer's own list; overrides the Graphics card option |

A switch that sets the mode (`/windowed`, `/fullscreen`, `/borderless`) shows as "Command line override" in Primary Adapter; Alt+Enter still switches, for that session only.

Console: `SC_Display <n>` does what the Display option does; `SC_PrimaryAdapter borderless|windowed|<w>,<h>,<hz>` what Primary Adapter does.

## Where the settings are kept

The options are in `Game.prefs`: on Windows `%LOCALAPPDATA%\Gas Powered Games\Supreme Commander Forged Alliance\Game.prefs`, on Linux `$XDG_DATA_HOME/Gas Powered Games/Supreme Commander Forged Alliance/Game.prefs` (`~/.local/share/...` when `XDG_DATA_HOME` is not set), unless the game is started with `/prefs <file>`.

## How it works

- Displays and their modes come from SDL3 (`platform::window::ListDisplays`, `ListDisplayModes`, `src/platform/sdl/WindowSdl.cpp`).
- Full screen without a mode of its own (Borderless window, or a resolution equal to the display's) is the window system's borderless full screen (`SDL_SetWindowFullscreen` with no mode). It covers the display on Wayland as well, where a program can't place its windows. Direct3D 9 keeps its exclusive full screen, and two heads (Secondary Adapter) keep their borderless frames placed on each display.
- Full screen below the display's resolution is the same borderless full screen, with a picture in it: `platform::window::SetPicture` places the viewport on the area `src/platform/PictureFit.h` finds and takes the window's client pixels for the picture's (bounds, size events, the mouse, the text input's area). `Head::mScaled` tells the renderers. The images of the swap chain have the size of the viewport's window; Direct3D 11 and 12 draw the head into an image of its own and scale it into them (linear filter) as the frame ends, Vulkan as it copies the head to the window's image. DXGI could stretch images of the picture's size itself (`DXGI_SCALING_STRETCH`), but on a television whose signal was wider than the desktop (3840x2160 sent as 4096x2160) that left black bars after the start. On Linux and macOS the viewport shares the frame's window, so the bars are in the window's image. Each look for events checks the area against the window's size, so it needs no size event; the log names it whenever it changes (`display: a picture of ... stands at ...`), and the cursor's lock (`lock_fullscreen_cursor_to_window`) follows it.
- `WSupComFrame::FollowDisplay` sees to a changed display 300 ms after the last event of one: `platform::window::CoverDisplay` (Windows leaves a full-screen window as it was, other systems size it themselves), then `moho::APP_FitFullscreenHeadToFrame`, which also decides again whether the picture is scaled (`platform::window::IsScaledPicture`). A window with a display mode of its own is left as it is, so a mode the game sets itself starts nothing.
- Where the display's mode is switched, SDL has to remember the desktop's: `dependencies/patches/sdl3_3_4_18_scfa_leave_own_mode.md`.
- A window size in the profile larger than all displays together is not taken; the window opens as on a first start.
- A full-screen head does not follow the frame's size by itself, so after the window system sizes the frame the head and the viewport are given its client size, or the picture's (`moho::APP_FitFullscreenHeadToFrame`).
- `scfa::gal::AdapterChoice` tells the renderers whether `/adapter` chose the card (`DeviceContext::mAdapter` is 0 when it did not) or which card the option names.
