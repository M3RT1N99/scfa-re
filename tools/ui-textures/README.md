# ui-textures

Draws the engine's own interface textures from the design and packs them into `scfa-ui.nx2`, which the build puts next to the executable and the engine mounts at `/scfa` (`cmake/ScfaUiTextures.cmake`). The Windows executable also carries them inside, in `scfa.nx2` (`cmake/ScfaDataArchive.cmake`), which a release ships alone. Nothing made here is kept in the repository.

What the archive holds:

- `textures/ui/remaster/<faction>/...`: the battle interface for Options > Interface > Remastered UI look, under the names and sizes of the game's own textures, so the layout code places them as it places the originals (`data/scfa/modules/lua/ui/remaster/remaster.lua` looks them up while the option is on).
- `textures/ui/remaster/<faction>/frames/` and `modules/lua/ui/remaster/framespec.lua`: panels drawn at any size (the replay bar's glass, buttons and chips, windows), as fixed corners and stretchable strips that `remaster/frame.lua` lays out.
- `textures/ui/launcher/logo_<size>.dds`: the project's logo (`docs/images/logo.png`) for the launcher.

## Needs

Python 3 with Pillow and NumPy (`python -m pip install --upgrade pillow numpy`), each from `RELEASE` of [`tools.cmake`](../../cmake/settings/tools.cmake) on, and Chrome or Chromium (`CHROME` names it when it isn't in a usual place). `python build.py --check` says what is missing. The CMake option `SCFA_UI_TEXTURES` is `AUTO` (make it when these are there), `ON` (stop the configure without them) or `OFF`.

A policy of Windows can give Google Chrome one folder for its files (`UserDataDir`, for example for a separate browser profile). Such a Chrome cannot draw beside the one that is open: it ends with status 21. Then the build takes the headless Chrome of Playwright or Puppeteer, which has no such policy. `npx playwright install chromium-headless-shell` installs it.

One build folder draws the archive, and the user's other checkouts take it from the [shared cache](../../docs/reference/SWITCHES.md#shared-cache) until a file here, a version of these programs or the path of Chrome changes (`build.py --versions`).

## Files

| File | What |
|---|---|
| `design/` | The approved design: its SVG drawing code (`kit.js` palettes, shared parts and icons, `metal.js` windows and buttons, `screens.js` battle panels, `replay.js` the replay bar, `endscore.js`, `app.js`, `page.html`). Copied from the design's sources; change the design there and copy it again |
| `render.html`, `render.py` | Draw the design's screens in headless Chrome on a transparent page, as layers: every button in one state, faces without icons, icons alone, bars empty or full, or a list of frames. [Several Chromes](#how-many-chromes) draw at once, without a network and without a time limit: a page that fails stops the build with Chrome's own message |
| `extract.html`, `extract.py` | Take the design's controls out of its pages as SVG files, one for each texture, which the engine draws at the size that a control has on the screen |
| `test_render.py` | Tests of `render.py` with a stand-in for Chrome, and of `build.py --versions` |
| `maps/hud.json` | Which game texture covers which rectangle of the battle screen, with its size (and the sizes of skins whose original differs) and the files of its states. Made by `map_from_dump.py` from a control dump of the running game at 1920x1080 and UI scale 1.25, where the design's coordinates and the game's agree |
| `maps/frames.json` | The panels drawn at any size: a design expression of `X, Y, W, H`, a sample size, and how it is cut into fixed and stretched parts |
| `build.py` | Renders the layers per faction, cuts each texture from its rectangle (where rectangles overlap the smaller one owns the pixels), scales it to the game file's size, writes 32-bit DDS (`dds.py`) and packs the archive |

The textures are 32-bit, not DXT5 as most of the game's interface: block compression smeared the thin light tubes the design is made of.

## Running it

```
python tools/ui-textures/build.py                       # every map, into tmp/ui-textures
python tools/ui-textures/build.py frames                # only the frames
python tools/ui-textures/build.py --out DIR --archive scfa-ui.nx2
python tools/ui-textures/build.py --jobs 4              # as if the computer had 4 threads
python -m unittest discover -s tools/ui-textures
python tools/ui-textures/map_from_dump.py dump.txt hud_uef hud <game gamedata> <FAF gamedata>
```

A new battle part of the design needs its folder in `map_from_dump.py`'s `FOLDERS`, a fresh dump and the map made again. A part the game draws itself (text, unit pictures, the minimap) is left out of every layer in `render.html` (`NEVER`, `CONTENT`, `HIDE`, `HOLES`).

## How many Chromes

Each Chrome draws one page after another. There is one for every two jobs of the build, by default for every two threads of the computer, but no more than one for every 2 GB of its memory. The archive is the same with any number.

| Chromes on an Apple M4 with 10 threads and 24 GB, beside other builds (load 50 to 75) | Whole archive |
|---|---|
| a new one for each page, one at a time | 59 and 63 s |
| a new one for each page, 5 at a time, as on Windows | 26 s |
| 3 | 9.0 and 13.2 s |
| 5 | 9.0 to 10.6 s in five runs |
| 7 | 9.9 s twice |
| 10 | 11.3 and 12.3 s |

A Chrome is several processes, and `build.py` cuts and packs the pictures beside them, so more than one for two threads only waits. Ten of them and `build.py` took 6.4 GB.

- Guard: `test_render.py` fails when the number is fixed or no longer follows the threads, the jobs and the memory, and when a page gets a Chrome of its own where one could stay.
- To change it: time `build.py --jobs N` for several N on a busy computer, then change `at_once` in `render.py`, this section and the test together.

## A Chrome that is stuck

A Chrome can wait for something that never comes, and a build must neither wait for it for ever nor end one that is only slow because the computer is busy. So `render.py` looks at a Chrome that has not answered every 10 s. It counts as waiting when all of this is true:

- its processes used less than a quarter of a thread since the last look
- the computer had a thread to spare for them
- nothing new came from it: no answer, no output, no part of the picture

After 30 such looks in a row `render.py` writes down what each of its processes did, ends it and starts another one. It also starts another one when a Chrome crashes or ends with an error. When the second one fails too, the build fails with both reports. A page that is wrong in itself fails at once.

"No processor time at all" would find nothing: a headless Chrome 159 whose network process was stopped went on with its timers and used 3 % of a thread of an Apple M4. One that computes for ever is not found.

**Conclusion:** the time that a page takes ends no Chrome; only waiting without a reason does.

- What breaks without it: one stuck Chrome holds a build, or the nightly release, until somebody ends it.
- What tells: `test_render.py`, which has a Chrome hang, one that is slow, and one that hangs twice, with real processes on each system.
- To change it: stop a process of a real Chrome, read what the others still use, then change `LOOK`, `LOOKS` and `LEAST` in `render.py`, this section and the test together.
