# SDL 3.4.18 patch: the game in an Android phone's background

Baseline: the SDL 3.4.18 release archive (`dependencies/SDL3`, pinned by SHA256 in `cmake/ScfaDependencies.cmake`). `cmake/ScfaDependencies.cmake` applies the patch at configure time, after `sdl3_3_4_18_scfa_clipboard_window.patch`.

## Patch scope

| File | Change | Load-bearing? |
|---|---|---|
| `src/video/android/SDL_androidevents.c` | `SDL_HINT_ANDROID_BLOCK_ON_PAUSE` is read at every pump of a paused app, not once at the start | **Yes** on Android: without it the game either always stops when the player leaves the app, or never |
| the same | without the block, a pump that isn't to wait doesn't wait 100 ms | **Yes** on Android: a game that went on in the background ran at half its speed |
| the same | the sound pauses with the app, blocking or not | **Yes** on Android: a game that stops only after it has loaded would keep its sound on, as SDL pauses it on the way to the background alone |

## Why

SDL holds the program's thread while the app isn't on the screen (the hint's default), and reads the hint once. The game needs both: it stands still when the player leaves a running skirmish or a replay, and it goes on while it loads, downloads or plays with others (`src/platform/Background.h`, whose `Set` writes the hint).

Not for SDL itself: there the hint is documented to be set before the first event is read, and the 100 ms keep a program with no pace of its own from running hot in the background.
