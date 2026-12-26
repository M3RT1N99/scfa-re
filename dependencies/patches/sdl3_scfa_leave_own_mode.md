# SDL patch: a display goes back to the desktop's mode when a full-screen window with a mode of its own is left

Baseline: the release archive of SDL (`dependencies/SDL3`, its row in `cmake/settings/tools.cmake`). `cmake/ScfaDependencies.cmake` applies the patch at configure time, after `sdl3_scfa_android_background.patch`.

## Patch scope

| File | Change | Load-bearing? |
|---|---|---|
| `src/video/windows/SDL_windowsmodes.c` | `WIN_AddDisplay` keeps a display's list of modes while a full-screen window holds one of them | **Yes** on Windows: without it the monitor stays in the game's resolution after the player leaves the game |

## Why

SDL looks at the displays again whenever it makes a window (`SDL_CreateWindowWithProperties`) and whenever Windows reports a display change (`WM_DISPLAYCHANGE`). For a display it knows, `WIN_AddDisplay` then calls `SDL_ResetFullscreenDisplayModes`, which frees the list of modes and points `display->current_mode` at the desktop's mode, also while a full-screen window has the display in another one. When that window is minimized, `SDL_SetDisplayModeForDisplay` finds the desktop's mode "already" on and returns, so the display keeps the window's mode.

The game makes its log window, hidden, right after it went full screen (`WINX_PrecreateLogWindow`), so at each start with a resolution below the display's the first Alt+Tab left the monitor in the game's resolution. Coming back set the mode again, and from then on Alt+Tab worked, until the next window was made or the next display change was reported.

`SDL_SetDesktopDisplayMode` already leaves the desktop's mode alone while `fullscreen_active` is set; the patch does the same for the list. The list is read again at the next look after the window's mode is left. The mode `WIN_AddDisplay` read is freed then; it was lost before.

Not reported upstream yet.
