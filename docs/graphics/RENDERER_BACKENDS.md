# Renderer backends

The engine draws through `scfa::gal`, the GPG abstraction layer. The shipped binary had Direct3D 9 (default) and Direct3D 10 (`/D3D10`); this fork adds Direct3D 11, Direct3D 12 and Vulkan, and by default takes the newest one that starts.

*Snapshot: 24/10/2026.*

| Switch | Backend | Effects | Code |
|---|---|---|---|
| `/d3d9` | Direct3D 9 | D3DX9 effect framework | `src/scfa/gal/backends/d3d9` |
| `/D3D10` | Direct3D 10, as shipped | D3DX10 | `src/scfa/gal/backends/d3d10` |
| `/d3d11` | Direct3D 11 | Effects 11 (FX11), `fx_5_0` | `src/scfa/gal/backends/d3d11` |
| `/d3d12` | Direct3D 12 | FAF effect layer, DXIL via DXC | `src/scfa/gal/backends/d3d12` |
| `/vulkan` | Vulkan 1.3, or 1.1 with two extensions | FAF effect layer, SPIR-V via DXC | `src/scfa/gal/backends/vulkan` |

## Choosing the renderer

Players pick it under Options, Video, **Graphics API**: Automatic, Direct3D 9, Direct3D 11, Direct3D 12 or Vulkan. The choice is stored as the option `graphics_api` (`auto`, `d3d9`, `d3d11`, `d3d12`, `vulkan`; default `auto`) in the profile's options, like `vsync`.

| Choice | Renderers tried, in order |
|---|---|
| `auto`, unset, unknown value (x64) | Direct3D 12, Vulkan, Direct3D 11, Direct3D 9 |
| `auto`, unset, unknown value (x86) | Direct3D 11, Vulkan, Direct3D 12, Direct3D 9 (see [Known issues](#known-issues)) |
| `d3d12` / `vulkan` / `d3d11` | That one, then Direct3D 9 |
| `d3d9` | Direct3D 9 |

- **Command line wins:** `/d3d9`, `/d3d11`, `/d3d12`, `/vulkan` override the option the same way; `/D3D10` is tried alone.
- **Fallback:** a renderer counts once its device is created and set up. One that cannot start is logged with the reason, and the next is tried with the same window settings (`CScApp::CreateDevice`, order from `RendererAttemptOrder`).
- **Restart needed:** the option is read once at startup (`OPTIONS_GetString`), so changing it raises the options screen's standard "requires a restart" dialog (`restart = true`), whose OK saves and exits. Switching renderers without a restart is not supported. The existing device rebind (`CD3DDevice::InitContext`, used for resolution, vsync and anti-aliasing changes and for a lost device) resets the *same* gal device, recreating only what a Direct3D 9 reset loses and keeping file textures, static buffers and compiled effects.
- **Window title** names the renderer in use (`Forged Alliance [Vulkan] ...`; no tag for Direct3D 9). `/title <label>` appends a label, to tell side-by-side test windows apart.
- **Testing the chain:** `SCFA_GAL_FAIL_SETUP=1` fails every newer backend; a list such as `d3d12,vulkan` fails only those (Direct3D 12 and Vulkan read the list, Direct3D 11 only `1`).

The log shows each step:

```
graphics_api option: auto
renderer: trying Direct3D 12
GAL Exception: ...                      (the reason it failed)
Direct3D 12 is unavailable; falling back to Vulkan
renderer: trying Vulkan
Vulkan: ready (...)
```

### Where the option comes from

The options entry comes from the engine's own Lua, never from edits to FAF's gamedata:

- **Source:** `data/scfa/` holds engine-owned scripts that extend gamedata scripts. The build packs it with the interface textures into `scfa.nx2`, which the Windows executables carry inside them (issue #700, `cmake/ScfaDataArchive.cmake`), and also copies it next to the executable (`src/CMakeLists.txt`); `build.ps1` copies it into the run folder.
- **Mount:** at startup the engine mounts the `scfa.nx2` it carries (unpacked once under `%LOCALAPPDATA%\scfa-re`) at `/scfa` and registers it as a hook directory. In a development build a `<exe folder>/scfa` folder replaces it, so an edited script is used without building again; a release build always uses its own data and logs a warning when a folder is there. Executables without the data (Linux, macOS, Android) mount the folder. This comes after the init file's own `path` and `hook` entries (`AppendEngineHookFolder` in `src/moho/misc/StartupHelpers.cpp`). The engine does this itself because the init files (`init_faf.lua` and the rest) belong to the FAF client.
- **Hook:** a hook file is appended to the gamedata file of the same path, so `scfa/lua/options/options.lua` runs at the end of `/lua/options/options.lua` and inserts the entry after Vertical Sync. The log says `engine hooks: ... mounted at /scfa` and `Hooked /lua/options/options.lua with /scfa/lua/options/options.lua`.
- **Modules:** files that only the hooks import (the replay timeline and its controls) lie under `data/scfa/modules/`, a path no gamedata file has. Under `lua/` they would be taken as hooks of a FAF file of the same name and appended to it.
- **In FAF's Lua:** the same options and screens are to come with FAF's own Lua behind `GetEngineInfo`, which only this engine has (issue #327). When FAF's files carry them, the hooks here leave them out:
  - an option whose key is already in the tab;
  - the timeline when `/lua/ui/game/replay_timeline.lua` exists (the engine builds no second bar; its hook of that file passes FAF's calls to the engine's own bar, which is the same bar as FAF's copy since issue #712);
  - the rejoin screen when `uimain.lua` defines `UpdateRejoinScreen`;
  - the Connectivity rows when `disconnect.lua` defines its own `GetSessionClients`.

## Effects: one source, translated at load time

The game's `.fx` files are user data. They are never copied into this repository; the ports below run on them at load time.

1. **Preprocess** with the Direct3D 10 macros (`technique` becomes `technique10`, `vs_3_0` becomes `vs_4_0`, and so on) and `d3d10states.compat` prepended (`CD3DEffectTechnique`), using `D3DPreprocess` from d3dcompiler_47.
2. **Override layer** (`backends/d3d11/EffectSourceD3D11.cpp`) rewrites the D3D9-isms the effects still have: D3D9 pass states become state objects, `sampler1D` and `tex1D` become 2D, shader inputs are re-linked, and the D3D9 fixed-function vertex shader is emulated for pre-transformed vertices. Fixes go here, never into the gamedata.
3. **Direct3D 11** compiles the result as `fx_5_0` and loads it into Effects 11.
4. **Direct3D 12 and Vulkan** hand it to the FAF effect layer (`src/scfa/gal/effects`):
   - `EffectDescription`: techniques, passes, annotations (constant expressions folded), blend, depth-stencil and rasterizer states, sampler states, and parameters with their defaults.
   - `ModernHlsl`: plain HLSL. Techniques and states are removed; the FX9 sampler model becomes `Texture2D`/`TextureCube`/`Texture3D` plus `SamplerState` on fixed registers; parameters a function writes get local copies; stage boundaries get `SV_` semantics. One wrapper entry point per (stage, function, compile-time arguments). The predicted `$Globals` layout matches DXC's reflection for every entry point.
   - `ShaderCompiler`: DXC (`dxcompiler.dll`), shader model 6.0, `-HV 2018 -Zpr`, producing DXIL or SPIR-V (`-fvk-use-dx-layout`).
   - `EffectParameters`: the `$Globals` image, written with Direct3D 9 / Effects 11 setter semantics and snapshotted when a pass begins.
   - `EffectRuntime`: the gal `Effect`/`EffectTechnique`/`EffectVariable` shared by both backends. Vulkan links stages by location while DXC numbers each shader's interface on its own, so `SpirvReflect` matches vertex inputs and the vertex-to-pixel interface by HLSL semantic. Shaders compile on first use and are cached in `%LOCALAPPDATA%\FAForever\ShaderCache` (or `SCFA_SHADER_CACHE_DIR`).

**Why DXC:** Slang and DXC were both tried on the real effects. Both reject raw FX9 texture/sampler syntax, so a modernisation pass is needed either way. After that pass DXC compiled all 339 entry points of the 11 effects to DXIL and to SPIR-V; Slang failed most entries of `water2`, `particle` and `terrain`, mostly on implicit vector truncation and writes to globals, which FXC-era HLSL relies on.

### D3D9 behaviour restored

The D3D10 state packs lost some of what D3D9 did; the newer backends restore it:

- **Clear** covers the viewport (clipped to the targets), not the whole target.
- **Viewport reset:** binding a different colour target resets the viewport to the whole target (D3D9's `SetRenderTarget`). The engine clears the shadow map before it sets a viewport; without the reset, part of it keeps stale depth.
- **Depth clipping** is always on (`d3d10states.compat` turns it off, which lets shadow casters outside the light's range clamp onto the map).
- **Depth bias:** the compat file's fractional `DepthBias` values are D3D9 depth-range fractions, converted to 24-bit depth steps (fxc truncates them to 0, and the ground decals then z-fight the terrain).
- **Alpha blending:** the alpha channel blends with the colour factors (D3D9 had separate alpha blending off). The compat file sets `SrcBlendAlpha = ONE`, `DestBlendAlpha = ZERO` on every state, which overwrites the frame's alpha, and that alpha is the glow mask: the commander's warp-in light then lit its whole quad as a hard-edged rectangle.
- **Pixel centres:** Direct3D 9 puts them on integer coordinates, Direct3D 10+ and Vulkan on halves, and the engine draws for D3D9 (the UI projection `CD3DPrimBatcher::SetToViewport` shifts quads by -0.5 pixel). Every backend therefore moves the native viewport origin by +0.5 pixel (`Direct3D9PixelCentreShift`); without it UI text sampled between texels and looked doubled. The fixed-function emulation's `scfa_ViewportSize` takes the same shift.

  The D3D10 fixed-function vertex shaders that effects define themselves (frame.fx's `FixedFuncVS` and `FixedFuncBloomVS`, terrain.fx's `FixedFuncVS`) already add D3D10's half pixel, so the effect translator wraps them to take the shift back off (`CancelViewportShiftInEffectFixedFunction`). Without that the bloom drifted down and right by half a texel per blur pass. The translator's own emulation already maps into the shifted viewport and is not wrapped.
- **Alpha test:** effects still set `AlphaTestEnable`, `AlphaFunc` and `AlphaRef` in their passes, inside `#ifndef DIRECT3D10`, and FAF's water shader relies on it (`HighFidelityPS` returns the land mask in alpha, and `NotEqual 0` discards it). The effect layer reads these states from the original source (`ApplyDirect3D9PassStates`) and the pixel entry discards as D3D9 did, on the 8-bit alpha. The effects' own `AlphaTestD3D10` helper, which D3D9 never ran, is emptied. Without the alpha test the water drew over the land as grey polygons when zoomed out.
- **Technique begin state** culls nothing, as Direct3D 9's does (`PipelineStateD3D9::BeginTechnique`); the D3D10 pack culls back faces. A pass that sets no cull mode draws with it: the low and medium fidelity water passes are such passes, and with culling their map-sized quad was dropped, which left the seabed showing untinted, dark, and without wave crests.
- **Shader math** as shader model 2/3 compiled it: `sqrt`/`rsqrt` of `|x|`, and `pow` of `|x|` (sign kept for odd integer exponents). Shader model 4 and 6 return NaN for a negative operand, and a NaN blended into a target stores zero. Direct3D 12 and Vulkan get this from `#define` macros that DXC expands. Direct3D 11 compiles with fxc, whose preprocessor leaves a macro alone when its replacement contains its own name (`#define sqrt(x) sqrt(abs(x))` did nothing there), so the translator emits helper functions (`scfa_sqrt`, `scfa_rsqrt`, `scfa_pow`, defined before the macros that name them). Before this the UEF shield was black on Direct3D 11: its normal reconstruction `sqrt(1 - dot(xy, xy))` is negative for its secondary texture.
- **Missing vertex inputs** (ones a vertex format lacks) read as zero.
- **Feedback:** a pass that samples the target it draws into reads zero, as on D3D10/11.

## GPU-driven paths

The GPU-driven renderers (strategic icons with GPU classification, fog of war, instance streams) use the small binding model in `src/scfa/gal/GpuDriven.h`: one constant block, four read buffers, two textures, two write buffers and one sampler. Every newer backend implements all of it.

| | Programs | Binding |
|---|---|---|
| Direct3D 11 | d3dcompiler `vs/ps/cs_5_0` | Registers b0, t0..t5, u0..u1, s0 directly |
| Direct3D 12 | DXC `vs/ps/cs_6_0` (`ShaderCompiler::CompileRaw`) | One root signature per sampler kind: root CBV b0, SRV table t0..t5, UAV table u0..u1, static sampler s0; `ExecuteIndirect` for indirect draws (`d3d12/GpuDrivenD3D12.cpp`) |
| Vulkan | DXC SPIR-V with `-fvk-b-shift 0 -fvk-t-shift 1 -fvk-u-shift 7 -fvk-s-shift 9` | One descriptor set, bindings 0..9; `vkCmdDrawIndirect`; compute outside the rendering scope (`vulkan/GpuDrivenVulkan.cpp`) |

GPU timestamps feed `RenderProfiler` (`SCFA_GPU_PROFILE=<frames>`). `SCFA_ICON_GPU_CHECK=<n>` compares every n-th GPU-classified icon frame with the CPU path, record by record.

### Turning the paths on

Each path has a console variable with three values:

- `-1` (default, auto: on only where the backend reports both the features the path needs and the path's verified bit);
- `0` (off: the original draw path);
- `1` (force on wherever the features exist, for testing a backend before it is verified).

Two `gal::Device` queries decide it (`src/moho/render/GpuPathSettings.cpp`):

- **`GetGpuDrivenFeatures()`**: what the backend can do (`GpuDrivenFeature` bits: vertex pulling, compute, indirect draws, timestamps, buffer copy).
- **`GetGpuDrivenVerified()`**: the `GpuDrivenPath` bits the backend has passed parity on. The base `Device` returns 0, so a backend that does not override it draws everything the original way under auto.

| Console variable | Path bit | Needs |
|---|---|---|
| `ren_GpuIcons` | `kGpuPathStrategicIcons` | Vertex pulling |
| `ren_GpuIconClassify` | `kGpuPathIconClassify` | Vertex pulling, compute, indirect draws (also needs `ui_IconRecords`) |
| `ren_GpuFog` | `kGpuPathFogOfWar` | Vertex pulling |
| `ren_GpuSelectBrackets` | `kGpuPathSelectBrackets` | Vertex pulling |
| `ren_ParticleBatch` | `kGpuPathParticleBatch` | Nothing (the particles are gathered in memory) |
| `ren_ParticleVertices` | `kGpuPathParticleVertices` | `ren_ParticleBatch`, and particle.fx in the Direct3D 10 dialect (Direct3D 11, 12 and Vulkan) |
| `ren_GpuProjectileIcons` | `kGpuPathProjectileIcons` | Vertex pulling |
| `ren_GpuShapes` | `kGpuPathWorldShapes` | Vertex pulling |
| `ren_GpuRanges` | `kGpuPathRanges` | Vertex pulling |
| `ren_GpuText` | `kGpuPathMsdfText` | Vertex pulling |
| `ren_GpuFontCook` | `kGpuPathMsdfCook` | Vertex pulling, compute |

- **Direct3D 9** reports no features, so every path that needs one is off there whatever its variable says. `ren_ParticleBatch` needs none: 1 turns it on there too, and nothing has compared its picture on that backend.
- **Direct3D 11, 12 and Vulkan** report all features and every verified bit except four:
  - `kGpuPathMsdfCook`, which they report only for an NVIDIA adapter (`kPciVendorNvidia`) until its atlases are compared on AMD and Intel GPUs too (issue #309; elsewhere fonts cook on the CPU);
  - `kGpuPathParticleBatch`, which Direct3D 12 and Vulkan report for a discrete card, Vulkan on Android too, and Direct3D 11 does not. A paused A/B of a large battle (`tests/featab/steps_pbpause.lua`) differs in no pixel of the world. Where the card limits the frame the path costs about 1 % of its time on a GTX 1060, and an integrated GPU's frames are of that kind. On Vulkan the upload of a frame with new particles ends the render pass, which a tile-based GPU pays for, but a Mali-G77 gains far more by the fewer draws. On Direct3D 11 the same A/B shows the same picture and the path saves time on a TITAN RTX, but the automatic setting does not read the kind of card on that backend yet;
  - `kGpuPathParticleVertices`, which Vulkan reports on Android alone: it saves the price a tile-based GPU has for each instance;
  - `kGpuPathRanges`: its paused A/B is pixel-identical on Direct3D 12 and Vulkan (`tools/scenarios/1p-ringgpu-main.yaml`, `1p-ringgpu-vulkan.yaml`), but with `range_ViewCull` on it makes the range pass slower, not faster (see [Switches](../reference/SWITCHES.md)).
- **Verifying a path:** a backend turns a path on by default by adding its bit to `GetGpuDrivenVerified()` once it passes that path's checks (the self-check readback where one exists, and a same-process screenshot A/B against the variable at 0); no variable or default changes.
- **Log:** the resolved state is logged once at startup and by `ren_Info`, as `GPU-driven paths: ren_GpuIcons=auto:on, ...`.
- `ui_IconRecords`, `ren_CacheFogFootprint` and `ren_FogCover` are CPU-side and on by default on every backend. All of these variables are also listed in [Switches](../reference/SWITCHES.md).

## Toolchain setup

Configuring the CMake build fetches all three into `dependencies/` (`cmake/ScfaDependencies.cmake`):

- **FX11 (Direct3D 11):** git submodule `dependencies/FX11`, of `microsoft/FX11`. The engine compiles FX11's sources directly (C++17, two-phase lookup off).
- **DXC (Direct3D 12, Vulkan):** the [DirectXShaderCompiler release](https://github.com/microsoft/DirectXShaderCompiler/releases) (`LIBRARY dxc` of [`tools.cmake`](../../cmake/settings/tools.cmake)), unpacked to `dependencies/dxc`. At run time the game loads `dxcompiler.dll` and `dxil.dll` (the DXIL signer) from its own directory, from `SCFA_DXC_DIR`, or else from the copy the executable carries (issue #315). The build packs both DLLs into the exe (10.4 MB compressed on x64), and the first start of Direct3D 12 or Vulkan unpacks them into `%LOCALAPPDATA%\scfa-re\dxc-<hash>\`. DLLs next to the executable win, so a different DXC can be tried without a rebuild.
- **Vulkan headers (Vulkan):** git submodule `dependencies/vulkan`, of `KhronosGroup/Vulkan-Headers`. The game loads `vulkan-1.dll` (installed with the GPU driver) at run time and links no import library, so x86 and x64 both build from the headers alone.

### Runtime requirements

Both are optional; without them the game falls back to Direct3D 9.

- **D3DX11:** `/d3d11`, `/d3d12` and `/vulkan` decode textures with D3DX11 (`d3dx11_43.dll`, from the DirectX End-User Runtime of June 2010), as the shipped D3D10 path did with D3DX10. Direct3D 12 and Vulkan run it on a private WARP device (`backends/common/ImageCodec`).

  Without `d3dx11_43.dll`, Direct3D 12 and Vulkan decode with DirectXTex instead (`backends/common/ImageCodecDirectXTex.cpp`, issue #318). It gives the same formats, sizes and mip counts, and every level a file has byte for byte. The levels D3DX11 builds for a file without them come out within about 30-48 dB of D3DX11's (the two filter and BC-encode differently), and screenshots differ less than two D3DX11 runs of the same scene. A picture on which the 64-bit `d3dx11_43.dll` faults while it builds those levels, as the original game's `EnvCube_Scx1Proto02.dds`, goes the same way, on Direct3D 11 too (`backends/common/D3dx11Texture.cpp`).

  Wine's own `d3dx11_43.dll` decodes from version 11.0 on and doesn't save; Direct3D 12 and Vulkan write the DDS files they need themselves when it says so. `/d3d11` doesn't start on Wine 11.0 as it comes: Wine's compiler refuses its built-in effect, and that backend calls D3DX11's save directly.
- **Direct3D 12** needs Windows 10 (d3d12.dll is loaded at run time).
- **Vulkan** needs a driver with timeline semaphores and scalar block layout (`$Globals` keeps Direct3D's packing), which are part of Vulkan 1.3 and extensions of 1.1 and 1.2. The backend is written for 1.3; on an older driver, as many phones and tablets have, `Vulkan11.cpp` puts render passes and Vulkan 1.0's barriers, submissions and timestamps in the place of dynamic rendering and synchronization2. Without BC textures (phones' GPUs mostly) BC1 to BC3, the game's DXT1 to DXT5, decode on the CPU into R8G8B8A8 images (`backends/common/BlockCompression.cpp`), and other BC formats don't load. It runs windowed or borderless only (no exclusive full screen).

## Known issues

- **Direct3D 12 in the 32-bit build, NVIDIA** (seen on a TITAN RTX, driver 32.0.15.7270): after minutes of play the GPU takes an SM MMU fault (`Graphics SM Warp Exception ... MMU Fault`, Xid 13 in the System event log) and the device is removed as hung (`0x887A0006`). It shows on any draw or dispatch (the bloom extract `frame.fx:TCopyGlowingStuff` and `StrategicIconClassify` most often), right after a submission split mid-frame by upload pressure, and is much more frequent with `SCFA_GAL_UPLOAD_SUBMIT_KB=1024`. The debug layer, GPU-based validation and anything that slows the CPU hide it; the x64 build of the same code runs the same load cleanly. No application error was found (see the investigation notes in the commit), so `auto` starts the 32-bit build with Direct3D 11. It stays available with `/d3d12` or `graphics_api = d3d12`.
- **Vulkan on NVIDIA:** `PrintWindow(PW_RENDERFULLCONTENT)` on the game window (some capture tools do this) makes `PeekMessage` report a message that `GetMessage` then never returns. The engine's loop (`WIN_AppExecute`, as shipped: `Pending()` then `Dispatch()`) sleeps in `GetMessage` until the next input, so the game stands still until the mouse moves. Any posted message wakes it; the test scripts post `WM_NULL` after each capture.
- **`/D3D10` crashes at startup** on both x86 and x64, as shipped: `DeviceD3D10::SetupDXGIDevice` copies an `AdapterD3D10` without AddRef, so the temporary's destructor releases the adapter and its outputs, which the code then uses after they are freed. It is left as the binary had it.

## Vsync and swap-chain handling

Reports of crashes on vsync changes and presents on NVIDIA and Intel led to a read-through of every swap-chain path. The only GPU available for testing was an AMD RX 7900 XTX, so what follows says what was run and what was only reasoned.

**What changed**

- **D3D11 and D3D12: a Reset rebuilds only what changed** (`dxgi/DxgiSwapChainPolicy.h`, `PlanReset`). Vsync is only the present interval: when no chain differs (vsync, anti-aliasing, the same resolution set again) the back buffers stay and the Reset only hands back the start-up state. A windowed size change is a `ResizeBuffers`; a window-mode change (the head's full-screen flag, the full-screen size or refresh rate) builds a new chain, because the tearing flag and the display mode are fixed when it is made. A minimised window keeps its chain.
- **A failed `ResizeBuffers` no longer throws from `CreateRenderTargets`.** `SwapChain::Reconfigure` retries once after the GPU is drained (D3D12: two submissions and a fence wait; D3D11: `ClearState` + `Flush`), then creates a new chain. A full-screen chain that cannot be made falls back to a windowed one, and as a last resort the previous chain is built again. Only when none can be made does the Reset throw (the engine's `InitContext` catches it as before). A removed device is passed to the existing recovery (D3D12: reason, DRED breadcrumbs, `scfa::Die`; D3D11: reason, exit).
- **Present results are classified** (`ClassifyPresent`). `DXGI_STATUS_OCCLUDED` is a success code: nothing waits, and the log says once when the window is occluded and when it is visible again. `DXGI_ERROR_MODE_CHANGE_IN_PROGRESS` and `WAS_STILL_DRAWING` drop the frame. `DXGI_ERROR_INVALID_CALL` with the tearing flag is retried once without it and tearing is then off for that chain. Without the flag the chain is rebuilt through the engine's own Reset (`TestCooperativeLevel` answers 1, `CD3DDevice::Paint` rebinds the context), three times at most for that head (the other heads keep their chains), then it throws as before. Device removed / reset / hung / driver error end in the existing recovery.
- **Chain creation drops optional flags before giving up.** A driver that refuses ALLOW_TEARING gets the same model without it before the next model is tried. The tearing flag stays consistent: it is set only for a windowed chain, `ResizeBuffers` passes the creation flags, the present flag is used only without vsync and outside exclusive full screen (asked from DXGI, because DXGI can leave exclusive mode by itself).
- **Vulkan:** the swap-chain code builds on the scaled present (`ren_VulkanScaledPresent`, on by default), where an out-of-date or suboptimal chain is made again at the window's size without the engine's help, and on the surface lifecycle (`VulkanSurfaceLifecycle.h`). A lost surface (`VK_ERROR_SURFACE_LOST_KHR` from an acquire, a present or a surface query, or a chain that could not be made again) is let go at the next `TestCooperativeLevel`, which takes the next one.

  Added: a minimised window (surface extent 0 x 0) keeps its swap chain instead of creating one with no area. A head that draws straight into the swap-chain images (`ren_VulkanScaledPresent 0`, or a surface format without blit support) is left as upstream has it. It follows the window through the engine's own Reset on a resize, and an out-of-date result from an acquire or a present asks for nothing more. The present-mode choice stays upstream's ladder (a refused mode falls to the next, ending with FIFO).

  When every mode is refused, the chain is created once more without the old chain; a lost surface goes to the surface lifecycle instead. Vulkan fixes the present mode when the chain is made, so a Reset rebuilds a head's chain only when its size, the head's size or the first present mode vsync asks for differs. A vsync-only Reset with nothing different rebuilds nothing, as on D3D11 and D3D12.
- **Copy boxes (D3D11, D3D12, Vulkan).** D3D9's `StretchRect` and `UpdateSurface` fail a copy whose source box or destination reaches past a surface; the engine's refraction copy of a split-screen view passes the view rectangle, which can be a row taller than the window. D3D11 passed the box to `CopySubresourceRegion` as given (undefined past a surface), D3D12 made the command list invalid, and Vulkan's `vkCmdCopyImage` takes only boxes inside both images.

  All three direct copies (`StretchRect` of equal size, `UpdateSurface` with and without a source rectangle, Vulkan's unscaled `CopyImage`, as a copy or, between R8G8B8A8 and B8G8R8A8 images, as a blit of the same size) now cut the box to both surfaces with one helper (`backends/common/CopyRegion.h`, host tests in `tests/gal/CopyRegionTests.cpp`). A copy with nothing left is skipped.

  Seen once, on Direct3D 12 with the window started as `/windowed 1280 720` (a back-buffer copy of 721 rows into a 720-row surface); not reproduced on NVIDIA with split screen on and off at 1280x720, where no copy was trimmed. Which engine caller produces the rectangle is still open.
- **Direct3D 9:** the present interval is a field of `D3DPRESENT_PARAMETERS`, so a vsync change needs `IDirect3DDevice9::Reset` by API design, and there is no flip chain, tearing flag or `ResizeBuffers` to get wrong. The Reset array of present parameters leaked on every call (the binary never freed it); it is freed now. A failed `Reset` is logged with its HRESULT and throws as the binary does.

**Verified on AMD (RX 7900 XTX, `/d3d12debug`, `/d3d11debug`, windowed 1600 x 900, `adaptive_acid_lakes`)**: on Direct3D 12, 11 and 9, Vertical Sync switched with `SC_VerticalSync` from a UI script four times, then 16 times in 4 s, then a maximise/restore pair twice (four `ResizeBuffers` between 1600 x 900 and 2560 x 1351 on D3D11 and D3D12), minimise and restore, and rapid window-size changes. Result: no crash, no debug-layer or validation message about back buffers or swap chains, and the vsync-only Resets rebuild nothing on D3D11 and D3D12 (and the log says so).

The full-screen entry of the Options screen (the console command it runs, `SC_PrimaryAdapter <width>,<height>,<hz>` and `windowed`) on the same machine, `/d3d12debug` and `/d3d11debug`, windowed 1600 x 900 start: **the display mode did not change** (2560 x 1440 at 240 Hz before, during and after, read from the video controller).

`SetFullscreenState(TRUE)` is refused with `DXGI_ERROR_INVALID_CALL` (0x887A0001) on both APIs, because the chain's window is a child window of the engine's viewport; the log now says so once, and a refused chain is named `windowed (full screen refused)`.

What the switch does is rebuild the chain at the chosen size (1920 x 1080, 1280 x 720, then 1920 x 1080 again, then `windowed`). The window frame follows that size and stays a window in the corner of the monitor it is on, it does not cover the screen. (This run was made before #481: `windowed` then gave the engine's 1024 x 768 window and the frame sat at the top left of the desktop. With #481 `windowed` restores the saved `Windows.Main` size and position, 1024 x 768 only when none is saved, and the frame goes to the corner of its own monitor.) Alt-tab away and back keeps the game running without a Reset and without a debug-layer message.

Real full screen on D3D11 and D3D12 is not part of this change. The pure decisions (`ClassifyPresent`, `PresentFlags`, `PlanReset`) have host tests: `scfa test release -R dxgi` on Windows.

**Verified on NVIDIA (TITAN RTX, driver 572.70, x64 Release, a replay in a 1600 x 900 window)**: vsync toggled 8 times, then the window resized to 1280 x 720 and 1800 x 1000, minimised for 6 s, restored, maximised and restored. Direct3D 12 (debug layer) and Direct3D 11 (debug layer): a vsync-only Reset keeps the chain, a resize is one `ResizeBuffers`, minimising makes no Reset and no new chain, and the debug layer says nothing about swap chains, presents or back buffers.

Direct3D 12: a change of `graphics_Fidelity` (0, 2, 1) rebuilt the terrain and water each time, and split screen on and off at 1280 x 720 trimmed no copy of 120,000. Vulkan (scaled and unscaled present): each vsync toggle makes the chain again (FIFO or mailbox, fixed when the chain is made), each resize one chain at the new size; with `SCFA_GAL_SURFACE_LOSS=15` (the surface taken away every 15 s) the game kept drawing to the end.

**Reasoned only**:

- exclusive full screen on D3D11 and D3D12 (never entered: the chain stays windowed);
- the path where DXGI leaves exclusive mode by itself (alt-tab out of a granted exclusive chain);
- the tearing retry after `INVALID_CALL`;
- the `ResizeBuffers` retry and the chain recreation and the recovery from a refused present (no present failed in any run);
- the per-head counting with two screens;
- the hybrid-GPU present path (an Intel iGPU driving the display from an NVIDIA dGPU);
- a window moved to an output of another adapter;
- the occluded-present path;
- Intel GPUs;
- the Linux client;
- Direct3D 9 (the Reset array is freed, which the binary check shows is safe).

If a crash on those still shows up, the log names the HRESULT and the step.

## Diagnostics

| Switch / variable | Effect |
|---|---|
| `/d3d11debug`, `/d3d12debug`, `/vulkandebug` | API debug or validation layer; its warnings go to the game log |
| `/d3d12gbv` | Direct3D 12: the debug layer with GPU-based validation (very slow) |
| `/d3d12dred` | Direct3D 12: device removed extended data. On a device loss the log shows the breadcrumbs of the lists the GPU had started (each with the technique or GPU program it belongs to), numbered markers the GPU writes around every draw, dispatch and copy (the first unfinished one names the command that faulted or hung), and the allocation a page fault hit |
| `/d3d11blt` | Direct3D 11: legacy blt-model swap chain |
| `SCFA_GAL_MEMORY_LOG=<seconds>` | Direct3D 12: logs the backend's CPU copies, upload pages, upload-pressure submissions, passes carried into the next submission, submissions in flight and the address space left |
| `SCFA_GAL_UPLOAD_SUBMIT_KB=<n>` | Direct3D 12: submits the recorded commands after every n KB of uploads (default 48 MB on x86, 96 MB on x64), which exercises the mid-frame submission paths |
| `SCFA_GAL_SHADER_DIR=<folder>` | Direct3D 12: a GPU program whose name has a file `<name>.hlsl` in the folder is compiled from that file instead of its built-in source, so a shader can be tuned without a rebuild. The log names each program taken from a file; one that does not compile is logged and the program is missing for that run |
| `SCFA_CRASH_NO_DIALOG=1` | The crash report and minidump are written, but no dialog waits for a click (unattended test runs) |
| `SCFA_GAL_FAIL_SETUP=1`, `=d3d12,vulkan` | Device creation fails (every newer backend, or the listed ones), which exercises the renderer fallback |
| `SCFA_GAL_SURFACE_LOSS=<seconds>` | Vulkan: each window surface goes after that many seconds, and the window has none for a second after it, the route an Android activity's surface takes when the activity goes to the back and comes again: the game draws nothing until the head has the next surface (`TestCooperativeLevel`) |
| `SCFA_IMAGECODEC_DIRECTXTEX=1` | Direct3D 12 and Vulkan: textures decode and encode with DirectXTex even when `d3dx11_43.dll` is installed, the route players without the DirectX runtime take (issue #318) |
| `SCFA_IMAGECODEC_OWN_DDS=1` | Direct3D 12 and Vulkan: DDS files are always written by the engine, not D3DX11, which exercises on Windows the route Wine takes |
| `SCFA_GAL_NO_BC=1` | Vulkan: the device is made without BC textures, and BC1 to BC3 textures decode on the CPU, the route a GPU without them takes |
| `SCFA_GAL_VULKAN_11=1` | Vulkan: the device is used as one with Vulkan 1.1 alone, the route an older driver takes |
| `SCFA_GAL_DUMP_DIR`, `SCFA_GAL_DUMP_SECONDS` | Writes the back buffer as BMP every N seconds; for a picture of a resolution of its own what the window gets, bars included |
| `SCFA_GAL_DUMP_MS` | With `SCFA_GAL_DUMP_DIR`: an interval in milliseconds instead (clips of a moving effect); the files are then numbered 0, 1, 2, ... |
| `SCFA_GAL_TRACE_START`, `SCFA_GAL_TRACE_FRAMES` | Logs every gal call of those frames |
| `SCFA_GAL_TRACE_FILE` | Direct3D 12: traces the frame after that file appears |
| `SCFA_GAL_NO_BGRA=1` | Vulkan: the window surface's B8G8R8A8 format is left out and the swap chain takes R8G8B8A8, the route Android's window surfaces take: copies between the back buffer and B8G8R8A8 images blit, readbacks swap red and blue |
| `SCFA_GAL_SKIP_TECHNIQUES=";A;B;"` | Draws the named techniques with no passes |
| `SCFA_GAL_SOLID_PS=1` | Direct3D 12: every pass in magenta (geometry check) |
| `SCFA_GAL_CLEAR_TEST=1` | Direct3D 12: clears in green (present-path check) |
| `SCFA_GAL_NAN_CHECK=1` | Direct3D 12, Vulkan: NaN or infinite pixel colours draw in magenta |
| `SCFA_GAL_D3D10_ALPHA_BLEND=1`, `SCFA_GAL_D3D10_MATH=1`, `SCFA_GAL_D3D10_DEPTH_CLIP=1`, `SCFA_GAL_D3D10_PIXEL_CENTRES=1`, `SCFA_GAL_D3D10_CULL=1` | Direct3D 12, Vulkan (and 11 for the cull): keep the D3D10 packs' alpha blend, shader model 6 math, depth-clip setting, pixel centres or back-face culling at technique begin instead of the D3D9 behaviour |
| `SCFA_EFFECT_DUMP_DIR` | Writes each effect's original source, translated source and generated HLSL (local files only); on Direct3D 11 `<effect>.d3d11.fx`, the text handed to D3DCompile |
| `SCFA_SHADER_PRECOMPILE=1` | Compiles every entry point when an effect loads |
| `SCFA_DRAW_STATS_LOG=N` | Logs the average frame time over N frames |

## Render features (settings per graphics API)

Rule: a visual feature the engine adds on top of the shipped renderer works on every render API according to what that API can do, and its setting in Options, Video exists only where the running API supports it. Such a feature is registered once in `src/moho/render/RenderFeatures.{h,cpp}` (`render::RegisterFeature`) with its title, tip, console variable, levels (states), default, whether it needs a restart, and for each API (D3D9, D3D10, D3D11, D3D12, Vulkan) whether it is supported, why not, the highest level and the default on that API:

- `data/scfa/lua/options/optionslogic.lua` (a hook appended to the game's `/lua/options/optionslogic.lua`) builds one Video entry per supported feature when the options data is asked for after the device exists (the options module can load earlier, while the Graphics API option is read, so the entries are synced once per API), after the Graphics API entry. The entry's setter runs the feature's console variable with the level; the profile stores the key of the chosen state.
- The Lua global `GetRenderFeatures()` returns `{ api, features = { { key, title, tip, console, default, restart, states } }, unsupported = { { key, title, reason } }, device = { class, reason, olderProfile, options } }` for the running API (`api == ''` before the device exists).
- `device` is the class of the device (`moho/render/DeviceClass.{h,cpp}`: lowest, low, medium or high; `ren_DeviceClass` in [SWITCHES.md](../reference/SWITCHES.md)), and `device.options` every option that doesn't start on the same state in all four, with the state for each. A feature's `default` is already the class's own; the hook gives the game's own options theirs and, when a profile comes to a device of another class, moves the options the player left alone. A new starting value is one line in the table of `DeviceClass.cpp`.
- The engine asks `render::FeatureLevel(key, api)` for the level the player chose (the profile option, else the API's default) and calls `render::ApplyStartupSettings()` once after the device is created: a feature's `apply` callback receives the level.
- Changing the Graphics API takes a restart; the list is built for the new API after it.

The registry lives next to the Lua blocks of `data/scfa/lua/options/options.lua` (shadow cascades, ray-traced ambient light, ambient occlusion, Water Quality, ...), which show their entry whenever their console command exists. The two do not clash: a feature whose key is already an option of the tab is left out by `optionslogic.lua`, so each option shows once and a profile that stores the key keeps working. A new engine feature that is hardware dependent goes through the registry; the existing Lua blocks stay as they are.

Registered features:

| Feature (option key) | D3D10 | D3D11 | D3D12 | Vulkan |
|---|---|---|---|---|
| Dynamic Lights (`dynlights_quality`, Off / Low / Medium / High / Ultra; off to on rebuilds the mesh, terrain and water effects once in the running game and makes the terrain renderers again, no restart: about 0.2 s on Direct3D 12 and Vulkan; Direct3D 11 compiles the three lit effects on worker threads while the game goes on and the swap takes under 0.1 s; [DYNAMIC_LIGHTS.md](DYNAMIC_LIGHTS.md)) | no: does not start | yes | yes | yes |
| Shadow Filtering (`shadow_filtering`, formerly `shadow_filter`, Off / Low / Medium / High / Ultra, default Low; applies at once, the first switch on rebuilds the mesh and terrain effects like Dynamic Lights does; [SHADOW_FILTERING.md](SHADOW_FILTERING.md)) | no: does not start | yes | yes | yes |
| Hill Shadows (`hill_shadows`, Off / On, default On; live; [SHADOW_FILTERING.md](SHADOW_FILTERING.md)) | no: does not start | yes | yes | yes |
| Ambient Occlusion (`ambient_occlusion`, Off / Standard / Low / Medium / High; applies at once; default Standard on Direct3D 12 and Vulkan, Off on Direct3D 11, where Standard draws Low; [AMBIENT_OCCLUSION.md](AMBIENT_OCCLUSION.md)) | no: does not start | yes (GTAO) | yes | yes |
| Large Particle Quality (`particle_quality`, Full / Half / Quarter resolution, default Half; live) | no: does not start | yes | yes | yes |
| Soft Particles (`soft_particles`, Off / Low / High, default Low; live) | no: does not start | yes | yes | yes |
| Frame Rate Limit (`fps_limit`, Off / 30 / 60 / 90 / 120 / 144 / 165 / 200 / 240, default Off; live) | no: does not start | yes | yes | yes |
| Units Behind Terrain (`hidden_units`, Off / Outline / Silhouette, default Silhouette; live; [below](#units-behind-terrain)) | no: does not start | yes | yes | yes |

Dynamic Lights and the Lua block "Explosion and weapon lights" (`dynamic_lights_optin`, upstream's screen-space effect lights) never run together: while Dynamic Lights is on and its effects are patched, the other one collects and draws nothing.

The particle features need the patched `particle.fx`, `EffectVariable::SetDepthStencil` (a sampled depth in an effect) and `Device::CopyDepthStencil` of the backend; they are not offered on a backend that lacks either.

A state can carry the `value` sent to the console variable (default: the level index), a feature can name the entry it is listed `after`, and `numericKeys` makes the state keys numbers, as options that existed before the registry stored them.

`src/moho/render/ImageQualityFeatures.cpp` registers the image-quality entries that way (`fxaa_on`, `sharpen_level`, `grade_on`, `bloom_wide_level`, `texture_anisotropy`, `render_scale`), keeping the option keys and number keys of the Lua blocks they replaced, so a saved profile selects the same state.

The same file registers the options upstream added as Lua blocks: `taa` (`ren_Taa`), `atmosphere` (`ren_Atmosphere`), `ray_water_optin` (`ren_RayWaterReflections`) and `ray_bounce_optin` (`ren_RayBounce`), with the keys and values they had. All four are Direct3D 12 and Vulkan only (not listed on Direct3D 11, where the command exists but its pass does not run), and the two ray entries are listed only on a device that traces rays (`Feature::needsRayTracing`).

A state key that is a whole number is a number in the options layer even without `numericKeys` (the ambient occlusion entry's "0" and "-1", which the old On / Off toggle stored as numbers).

Order in Options > Video: an entry is listed after the entry it names in `after` (a neighbour from FAF's own file, or another feature, which is then placed first). One that names none, or whose neighbour is not on the tab, goes after the Graphics API entry, in registration order. The features that are not image quality follow each other in one chain, Dynamic Lights, Shadow Filtering, Hill Shadows, Ambient Occlusion (and, with the particle changes, Large Particle Quality, Soft Particles, Frame Rate Limit). So the order does not depend on which source file registers first; Render Scale follows Texture filtering.

## Image quality: anti-aliasing, sharpening, grade, texture filtering, render scale

All of it is render only (nothing reads or writes sim state) and honours `SCFA_NO_RENDER_ADDITIONS=1` where it is a post pass.

- **Post pipeline.** `WRenViewport::RenderWorldViewPostEffects` runs once per world view, before the view's overlay pass. The head is copied into the view's refraction target and drawn back through the anti-aliasing (`FxaaRenderer`, or `SmaaRenderer` for `ren_Fxaa 2`) and then `PostRenderer` (sharpening `ren_Sharpen` and the grade `ren_Grade`: 1 vibrance, 2 film, one pass), each inside the view's viewport and colour only. Strategic icons, range rings, the cartographic views and the interface stay pixel-exact. The programs use the GPU-driven model (`GpuDriven.h`), so one HLSL source serves Direct3D 11, 12 and Vulkan; `GpuBindings::targets` (a colour target read as a texture in t4..t5) is implemented by all three. `ren_Fxaa` is 0 off, 1 FXAA, 2 SMAA 1x.
- **SMAA** is a lightweight form (`SmaaShader.h`): edge detection, blend weights from a closed-form coverage (no area or search textures), neighbourhood blending; no diagonal search and no corner rounding. Its two working targets are the size of the head copy; a view smaller than the head clears them first (the weight search reads past the view's rectangle).
- **Render scale** (`ren_RenderScale`, upstream's float 0.5 to 1, the share of the view the world is drawn at; the option keys 100, 85, 75, 67, 50 are upstream's). In full screen on macOS it is a share of the size chosen in Primary Adapter ([Display](../playing/DISPLAY.md#macos-the-display-keeps-its-mode)), and Default is worked out from that size in place of the window's. Below 0 is Default, where the Medium and High classes of a computer start (`DefaultRenderShare`): 75 % of each side of the window, but at least 1920 pixels on the long side and 1080 on the short one, and never more than the window has. 3840x2160 gives 2880x1620, 2560x1440 gives 1920x1080. A size the player chose always wins. 0 is Automatic: the share that leaves about 1.5 million pixels (`AutomaticRenderScale`), worked out for every frame from the view's size, as a phone can change its screen's resolution at any time. With temporal anti-aliasing running (`ren_Taa`, Direct3D 12 and Vulkan) its resolve rebuilds the full view from the smaller picture.

  Everywhere else (`ren_Taa` off, Direct3D 11) `moho/render/RenderScale.{h,cpp}` and `scfa/gal/RenderScalePass.{h,cpp}` do it spatially: `WRenViewport::Render` swaps the head's colour and depth lanes and the viewport's frame-copy and normal targets for smaller ones for the world loop.

  Each view is upscaled into the back buffer when its world is done, and the post effects of that view then run on the upscaled image at the window's size, followed by the overlay: the order is world, upscale, anti-aliasing and sharpening, overlay. `ren_RenderScaleSharpness` is taken as 0 while `ren_Sharpen` is above 0, so the image is sharpened once. Range rings widen by 1 / scale so they stay lines.

  With a frame rate to hold (`ren_RenderScaleFps`; on Android Automatic holds the frame rate limit) the targets keep the setting's size and the world is drawn into their top-left part, as large as `REN_DynamicRenderScale` says for the frame.
- **Post effects verified 2026-11-12** (`fix/postshadow`, RX 7900 XTX, `adaptive_acid_lakes`, game paused, frames matched to their setting by the marker the test camera draws, not by capture order). *Sharpening:* the frame difference to Off at `ren_Sharpen` 0.5 and 1 is 3.08 and 6.12 levels on Direct3D 12 and Vulkan (3.10 and 6.16 on Direct3D 11), repeated in the order 0, 0.5, 1, 0, 1, 0.5, 0 with identical values: monotonic on all three.

  An earlier Vulkan capture that read 7.2 for 0 to 0.5 and 3.3 for 0 to 1 was a capture artifact. The first frame after a console change still shows the previous state (and the dump counted frames by file number, which runs ahead of the step on some APIs). No state is left unset by the pass.

  *Anti-aliasing on thin lines* (antenna rods and a radar mast, crops, same frame): the edge energy (mean absolute neighbour difference) kept against Off is 83 % with FXAA and 94 % with SMAA on the rods, 85 % and 93 % over the view, on Direct3D 12, Vulkan and Direct3D 11 (Direct3D 11: 82 / 94 and 87 / 94 %).

  *Cost* (`SCFA_GPU_PROFILE`, per pass GPU ms, 1600x900, three runs each, other games running at the same time, so the whole-frame GPU time moved by +-1 ms between runs and is not quoted; the pass scopes include the head copy): `Fxaa` 0.04 to 0.08 (Direct3D 12), 0.06 to 0.08 (Vulkan), 0.03 to 0.05 (Direct3D 11); `Smaa` 0.06 to 0.10, 0.06 to 0.07, 0.03 to 0.05; `Post` (sharpening and grade) 0.03 to 0.05, 0.03 to 0.04, 0.014 to 0.02. With SMAA and Post together the two add.

  Direct3D 11 does report pass GPU times (the head copy of its post passes is inside them), against the older note that it does not.

  *Old profile:* a profile holding the numeric keys `fxaa_on 2`, `sharpen_level 3`, `grade_on 0`, `bloom_wide_level 1`, `texture_anisotropy 3`, `render_scale 67` applies `ren_Fxaa 2`, `ren_Sharpen 1`, `ren_Grade 0`, `ren_BloomWide 1` (0 on Direct3D 11, where the entry is not offered), `ren_TextureAnisotropy 16`, `ren_RenderScale 0.67` on all three APIs. `ambient_occlusion` held as the old number 0 was not applied before the options layer fix (AMBIENT_OCCLUSION.md).

  *Split screen* (Home key action `SplitMapGroup(true)`, 1280x720, FXAA / SMAA / sharpening / render scale 0.75 and 0.5, all three APIs): the world view is processed, the second view of the split (the map, a cartographic view) is not touched by the post passes, no artefact at the seam, and `SplitMapGroup(false)` restores the single view.

  **Icons at a render scale below 1 (fixed 2026-11-12, `fix/left`):** in a split screen the strategic icons, life bars and rings were drawn about 1 / scale times too wide, in x only, at a render scale below 1 (0.5: twice as wide and twice as far apart; the second, cartographic view showed them too, drawn into the first view's half of the window). At scale 1 and in a single view they were right.

  Cause: the scaled world pass puts the native head back (`REN_EndScaledWorld`) and the upscale draws into it, and binding the head resets the device's viewport to the whole head. The view's overlay pass builds its pixel projection for the view's rectangle (`MakeViewportPixelProjection`), so with a view that is half the window the projection was stretched over the whole window. In a single view (view = head) nothing showed.

  `RenderWorldView` now sets the viewport to the view's rectangle again after the scaled view is resolved (`SetViewportToLocalScreen`); at scale 1 nothing changes.

  Measured (split screen from the Home key action, the static test scene, 1600x900, game paused, count and bounding box of the pure red icon pixels in each half, scale 1 / 0.75 / 0.5 / 1): perspective half 5433 / 5410 / 5389 / 5433 px, the same box (38,18)-(505,536) at every scale. Cartographic half: 3202 px, box (916,33)-(1472,636) at every scale. The figures are identical on Direct3D 11, 12 and Vulkan (the few pixels of difference in the perspective half are the scaled world under the icons). Before the fix (Direct3D 11): perspective half 13840 px, box to x 791, at 0.5.
- **Texture filtering** (`ren_TextureAnisotropy`): one rule (`effects::TakesTextureAnisotropy`: trilinear, wrapping in both directions, texture not named `*lookup*`) on all three APIs. Direct3D 12 and Vulkan build their sampler tables with it; Direct3D 11 swaps the Effects 11 sampler states (`EffectSamplersD3D11`), which is done lazily at the next `BeginTechnique` after the switch changed.

## Large particles in a lower-resolution target

The explosions of the game are a few hundred quads of 100,000 pixels and more drawn over each other with blending: 100 and more screens of overdraw, which costs blend and fill bandwidth and nothing else. Quads of `ren_ParticleLowResSize` (320) pixels and more are drawn into a half (or quarter) resolution target and composited onto the scene; everything smaller is drawn at full resolution.

- **Where:** `src/moho/particles/ParticleLowRes.{h,cpp}` (runtime), `ParticleEffectPatch.{h,cpp}` (source patch of `particle.fx`), hooks in `CWorldParticles::RenderEffects` (each bucket goes through `particlelowres::RenderBucket`), `ParticleRenderBuckets.cpp` (`PrepareParticleBucket`, `DrawParticleBucket`, the large-quad estimate) and `CD3DEffect::InitEffectFromFile` (the patch, cached as `particle.lowres.<engine version>`).

  The effect is patched only while Soft Particles is on or Large Particle Quality is on with a viewport that can take the path (`particlelowres::PatchWanted`). `particlelowres::ApplyLive`, called at the start of every frame, builds it again with or without the patch when that changes (a resize to or from a viewport of `ren_ParticleLowResMinViewport` Mpix, an option switched), and with both options off the effect, its shaders and its cost are upstream's. If the file does not look as expected, or the patched effect does not build, the original is used and the log says why.
- **Shader:** `WorldVS` and `WorldVSAlign` collapse the quads of the other size class when `LRParams.x` is not 0, so one instanced draw of a bucket can be issued twice from the same data. Every ADD, ALPHABLEND and PREMODALPHA world-particle technique gets a `<name>_LR` twin that accumulates (colour S, coverage A) into the low-resolution target, depth tested by the hardware against a downsample of the scene depth, in drawing order. An "over" layer does S = c*a + S*(1-a), A = a + A*(1-a), an ADD layer S += c*a. Any mix composes exactly (scene' = S + scene*(1-A)) up to the 8 bit clamping. `LRDownsample2/4` and `LRComposite` (depth-aware upsample) are full-screen techniques of the same patch.
- **Runtime:** per bucket (in the buckets' own order) the large quads are drawn into a cleared accumulation target, composited over the rectangle of those quads (`LRRect`), then the small quads of the same bucket are drawn at full resolution. The next bucket follows. (One composite per run of buckets, with all small quads after it, changed the draw order between buckets and made the picture 1.8 levels brighter in green and 3.9 in blue on Direct3D 12 and Vulkan; see the 2026-11-12 verification below.) MODULATE*, REFRACT and TLight buckets are not touched.

  The accumulation target is B8G8R8A8, and a half float one while the scene is (`ren_Hdr`), so fire stays brighter than white.

  A CPU copy of each uploaded particle's vertex shader inputs, kept beside its pooled buffer, estimates which quads are large and how many pixels they cover (a particle whose largest size is too small for the distance it starts at is passed over without working out its position). A bucket takes the path only when it holds `ren_ParticleLowResMinMpix` (150) million pixels of large quads, covers its rectangle `ren_ParticleLowResMinOverdraw` (14) times over, and the viewport has `ren_ParticleLowResMinViewport` (5) Mpix. Everything else, and frames without a big explosion, take the old path unchanged.
- **Depth:** the scene depth stays a depth output; a copy made once per `RenderEffects` call (`Device::CopyDepthStencil`) is sampled through `EffectVariable::SetDepthStencil`.
- **Setting:** Options > Video > Large Particle Quality (Full / Half / Quarter), `ren_ParticleLowRes` 0 / 1 / 2, `ren_ParticleLowResSize`, `ren_ParticleLowResMinMpix`, `ren_ParticleLowResMinOverdraw`, `ren_ParticleLowResMinViewport`, `/noparticlelowres`; `SCFA_NO_RENDER_ADDITIONS=1` turns it off too. The passes show up as `LRDepth`, `LRAccum` and `LRComposite` in `SCFA_GPU_PROFILE`.
- **Host test:** `scfa_particle_tests` (the patch on a minimal source, and on the real `particle.fx` when `SCFA_STOCK_FX_DIR` names a folder with it).

**Measured 2026-12-03** (TITAN RTX, Direct3D 12, 1920x1080, a paused commander explosion, the path forced with the three `ren_ParticleLowResMin*` at 0, `SCFA_GPU_PROFILE`, other games on the machine, so read +-0.05 ms): `EffParticles` with Soft Particles Low costs 1.21 ms at Full, 0.92 at Half and 0.75 at Quarter with the camera in the explosion (zoom 25), 0.61 / 0.60 / 0.56 at zoom 70 and 0.35 / 0.40 / 0.40 at zoom 150. With Soft Particles Off it costs at Full 0.67, 0.37 and 0.21 (master: 0.71, 0.39, 0.21). Half and Quarter change 0.00 to 0.14 % of the pixels by more than 8 levels against Full. The dated sections below are from before the review of December 2026 (aligned particles all counted as large, a soft edge of one depth for every size, a depth read on every pixel): their costs and images are of that code, their method still holds.

**Verified 2026-11-12** (RX 7900 XTX, driver 32.0.32015.7029, windowed, `adaptive_acid_lakes` seed 7, a UEF strategic missile on dry land, the game paused at 29 s inside the fireball so every frame is the same one, the setting switched live with the console variable; the machine was not quiet, another session's game ran during the timings, so read the milliseconds as +-0.3):

- **Image, all three APIs, 1600x900, path forced with `ren_ParticleLowResMinMpix 0`** (the fireball alone is under the 30 Mpix gate at this size). Mean largest-channel difference of Full against Half (0-255): Direct3D 11 0.31 (0.15 % of the pixels differ by more than 24), Direct3D 12 2.96 (0.31 %), Vulkan 2.43 (0.01 %); Half against Quarter 0.15 to 0.36. On Direct3D 12 and Vulkan the low-resolution frame is about 1.6 levels brighter in green and 4 in blue over the fireball than the full-resolution one, a broad shift and no edge artifact. The build of the same code before it was ported onto this tree (the `soft-particles` branch executable) shows the same on Direct3D 12 (2.06), so the port did not move it. Cause found afterwards (see **Fix 2026-11-12** below): not the 8 bit accumulation but the draw order.
- **GPU time, Direct3D 12, `SCFA_GPU_PROFILE=300`, `sc_FrameTimeClamp 0` and `ren_FpsLimit 0` (vsync stays on, the frames are 4 to 5 ms), nuke frame paused:** at 3840x2160, camera zoom 22 the `EffParticles` pass costs 1.49 to 1.55 ms at Full, 1.05 to 1.28 ms at Half (of which `LRDepth` 0.07, `LRAccum` 0.43 to 0.45, `LRComposite` 0.26 to 0.42) and 0.76 to 1.11 ms at Quarter. The frame's GPU time 4.3 to 4.7 ms at Full, 3.1 to 3.7 at Half, 2.6 to 3.7 at Quarter.

  At 2560x1440, camera zoom 45, where the same estimate also takes the path, `EffParticles` goes from 0.73 ms (Full) to 0.95 to 1.09 ms (Half, Quarter) and the frame's GPU time stays within noise (3.85 and 3.72 against 3.62 to 3.69). The extra passes (about 0.3 ms at 1440p) pay only when the overdraw is large, so `ren_ParticleLowResMinMpix` (30, chosen at 1600x900) may want to grow with the resolution. That is not tuned here. At 1600x900 the fireball alone stays under the gate and the path does not run.
- **Not verified:** other GPU vendors, a battle with many explosions, split screen, a resolution change in the running game, `ren_CopyWrittenOnly` together with the low-resolution path (the instance buffer is drawn twice per bucket without a write between, which the copy-written-only logic allows, but no frame was compared), exclusive full screen. Direct3D 11 GPU timestamps are not available, so its cost is not measured.

**Fix 2026-11-12, brightness (same scene, 1600x900, forced with `ren_ParticleLowResMinMpix 0`, `ren_ParticleLowResMinOverdraw 0`, `ren_ParticleLowResMinViewport 0`):** the shift is the draw order.

With `ren_ParticleLowResSize` 1 (every quad is large, no small quads to reorder) Full and Half agree on Direct3D 12 to +-0.01 signed. With a size of 100 to 700 they differ by +1.0 to +1.8 in green and +1.6 to +3.9 in blue, and a test mode that draws the large quads and then the small ones at full resolution (no low-resolution target) gives the same +1.2 / +2.8. The run-wide composite put every small quad of a run above every large quad. Now every bucket composites before its own small quads.

Full against Half (mean signed RGB difference over the picture; mean largest-channel difference, 0-255), three setups of soft particles each: Direct3D 12 (+0.03 -0.29 -0.50; 1.14), Vulkan (+0.02 -0.20 -0.39; 0.98), Direct3D 11 (+0.01 -0.02 -0.03; 0.37); Full against Quarter the same within 0.05. Before: Direct3D 12 (-0.06 +1.76 +3.90; 4.36), Vulkan (-0.07 +1.30 +2.96; 3.30).

The remainder (about half a level in blue on Direct3D 12 / Vulkan) is the order of small and large quads inside one bucket, which one composite cannot keep; the thin horizontal streaks of the difference image are resolution detail.

Two frames of one setting differ by 0.00. (Odd, not explained: two runs with `SCFA_GPU_PROFILE=300` showed no Full-against-Half shift at all with the old code, while a run with `SCFA_GPU_PROFILE=100000` and the four runs without the profiler did; the pause tick and the frame itself differ between runs, so these are not comparable with the others.)

**Gate 2026-11-12:** the old gate (30 Mpix per run, chosen at 1600x900) gave no gain at 2560x1440.

`EffParticles` GPU ms, Direct3D 12, nuke frame paused, camera zoom 14 / 22 / 45 / 90, Full against Half (forced path, other sessions' games ran at the same time, so read +-0.3 ms):

- 1600x900 (large quads 130 / 78 / 18 / 4 Mpix by the estimate) Full 0.59 / 0.78 / 0.41 / 0.26, Half 1.67 / 1.75 / 0.94 / 1.01: always slower;
- 2560x1440 (334 / 231 / 80 / 13 Mpix) Full 1.16 / 1.00 / 1.1 / 0.42, Half 1.06 and 0.91 / 1.30 / 1.52 / 0.60: slower except the biggest;
- 3840x2160 requested (the window came out as 5.43 Mpix; 550 / 413 / 194 / 59 Mpix) Full 1.75 / 1.59 / 1.02 / 0.62, Half 1.02 / 0.99 / 0.92 / 0.72, Quarter 0.73 / 0.76 / 0.82 / 0.72.

The fill of 100 Mpix costs about 0.3 ms on this card; the passes cost about 0.4 to 0.6 ms plus 0.015 ms per Mpix of rectangle, so the gain needs a lot of overdraw and a large viewport.

The rule above (per bucket 150 Mpix, 14 times its rectangle, viewport 5 Mpix) never takes the path at 1600x900 or 2560x1440 (identical to Full, by construction). At the 5.43 Mpix window it gave, over two runs, Full 1.65 / 1.68 / 1.92 / 2.07 (zoom 14), 1.45 / 1.48 / 1.60 / 1.54 (zoom 22) against Half 1.34 / 1.31 / 1.41 / 1.14 and 0.95 / 1.07 / 1.51 / 1.32, Quarter 0.82 / 1.20 and 0.79 / 1.24. Below the thresholds (zoom 45, 90) the frames are the Full frames.

The thresholds are for this card class (fast ROPs, large cache); a slower card gains earlier and can lower them. Not verified: a quiet machine (other sessions' games ran), Direct3D 11 timings (no GPU timestamps), Vulkan timings.

**Re-tuning the gate for another GPU, and the order inside one bucket (2026-11-12, `fix/left`).** The three thresholds were tuned on one card (RX 7900 XTX), so they are starting values. To re-tune without rebuilding, set them with the environment variables or `/con` (the table in SWITCHES.md) and compare the pass cost with the path forced on and off on a paused frame (one nuke, camera zooms 14 / 22 / 45 / 90, the resolutions the card is used at; nothing else may run on the machine, the timings move by a third of a millisecond with another game running):
1. `SCFA_GPU_PROFILE=300`, `sc_FrameTimeClamp 0`, `ren_FpsLimit 0`. Read the `EffParticles` GPU milliseconds with `ren_ParticleLowRes 0` (Full), then 1 (Half) and 2 (Quarter) with `ren_ParticleLowResMinMpix 0`, `ren_ParticleLowResMinOverdraw 0` and `ren_ParticleLowResMinViewport 0`, so that the path runs whenever there is a large quad.
2. Two numbers come out of that table. The fill price `f`: Full's cost divided by the large-quad pixels (the estimate; on the RX 7900 XTX about 0.003 ms per million pixels). The fixed price `c0`: what Half costs on a frame whose large quads are few (`LRDepth` + `LRAccum` + `LRComposite`, 0.4 to 0.6 ms) plus 0.015 ms per million pixels of the composited rectangle.
3. `ren_ParticleLowResMinMpix` is `c0 / f` (here 0.5 / 0.003, about 150): below that many million pixels of large quads a bucket does not pay for its extra passes. `ren_ParticleLowResMinOverdraw` is the break-even overdraw (the rectangle price over the fill price, here 0.015 / 0.003 = 5) with a margin (14 ships). `ren_ParticleLowResMinViewport` is the smallest viewport at which the biggest explosion you care about gains at all (5 million pixels here). A card with slower blending or less cache (higher `f`) gains earlier, so all three go down. A card on which Half never wins at 5 million pixels wants `ren_ParticleLowRes 0` as its default and a large `ren_ParticleLowResMinViewport`.
4. Check the picture, not only the time (below): the thresholds change which buckets are drawn low, and a wrong estimate costs time, never pixels.

*Order inside one bucket (left as it is).* A bucket's pooled buffers draw large quads into the accumulation target, composite, then draw the small quads of the same buffers at full resolution. So within one buffer every small quad comes above every large one whatever their spawn order. Putting them back in order would take one composite per change of size class along the buffer's instances.

The class of a quad is decided exactly only in the vertex shader. The CPU copy that the gate keeps is an estimate (on purpose: a wrong estimate costs time, never pixels), and splitting draws by it would turn an estimate error into an order error you can see. Doing it exactly needs a GPU-side classification pass or a sort of the instances by class (changing the draw order of every other quad), and each composite costs 0.26 to 0.42 ms at 3840x2160. The residual it leaves is below one level (-0.2 to -0.3 per channel on smoke wisps on all three APIs, below), so it is not worth that.

*Smoke-only check (same paused frame, 1600x900, forced path with `ren_ParticleLowResSize` 40 so that the smoke wisps of a nuke's shock wave count as large, no fireball in the frame, game paused at 42 s, target 150,150, camera zoom 45; mean signed RGB difference of Half and Quarter against Full over the 1600 x 740 world area; the full-resolution frame against itself in the same run as the noise floor).* Half against Full: Direct3D 11 (-0.31 -0.22 -0.21; mean largest-channel difference 1.21, 0.02 % of the pixels above 24), Direct3D 12 (-0.33 -0.24 -0.25; 1.20, 0.09 %), Vulkan (-0.30 -0.23 -0.19; 1.19, 0.02 %). Quarter against Full, in the same order: (-0.55 -0.41 -0.34; 1.70, 0.49 %), (-0.56 -0.43 -0.42; 1.67, 0.48 %), (-0.52 -0.42 -0.33; 1.64, 0.42 %). Quarter against Half is about -0.2 in each channel.

Full against Full again: 0.00 on Direct3D 11 and Vulkan, +0.02 on Direct3D 12 (0.07 % of the pixels above 24: animated effects). The residual is the same on all three APIs, Direct3D 11 included, and it is a slight darkening of the soft wisps in every channel. That points to the 8 bit accumulation target rounding the low coverage of the wisps (`c * a` truncated per layer) rather than to the order of the quads, which would not be API specific and would not be of one sign.

The two were not told apart (a half float accumulation target would settle it, at twice the bandwidth of that pass). The figure is below one level at the mean, and the Quarter frame's 0.4 to 0.5 % of pixels above 24 are the resolution of its soft edges.

**Portability review, NVIDIA / Intel (read from the code 2026-11-12, nothing of it run on such a GPU):**
- *Depth format.* The scene depth copy and the low-resolution depth are sampled depth targets: D24S8 where the device has it (D3D12; Vulkan asks `vkGetPhysicalDeviceFormatProperties`, D24S8 on NVIDIA / Intel, D32S8 on AMD). `CopyDepthStencil` needs identical formats and sizes and turns the path off (log line) when it cannot copy. The composite's depth weights compare view distances worked out from the stored depth (`LRViewZ`), which D24 holds with less precision than D32 far away; the tolerance (1.5 % of the distance) was tuned on AMD's D32S8 in Vulkan and on D24S8 in D3D12, both fine.
- *Implicit derivatives after `discard`.* The composite read its depth texture with `tex2D` after a `discard`; on NVIDIA / Intel the surviving invocations are not a full quad and the implicit level is undefined. Fixed (explicit `tex2Dlod`). Every other particle texture read is unconditional or already `tex2Dlod`.
- *Depth export.* `LRDownsample2/4` write the depth from the pixel shader with colour writes masked (disables early depth tests, full-screen quad at low resolution only); legal everywhere, slower on old Intel parts.
- *8 bit accumulation.* The accumulation target is B8G8R8A8: blending on 8 bit rounds differently per vendor (the Direct3D 12 / Vulkan residual of -0.3 / -0.5 in green / blue against Full may change sign elsewhere). A half float target would remove the question at twice the bandwidth of that pass.
- *Alpha blending with colour factors* (the Direct3D 9 rule the effect translation applies): the alpha factors are mapped to alpha forms (`AlphaFactor`); `*_COLOR` factors are not legal for alpha on Direct3D 12 and Vulkan, so a missed mapping would be a validation error there.
- *NaN positions.* The vertex shaders return a zero position for culled quads (no NaN), and the flash pull moves a particle at most half of the way to the camera, so one at the camera divides by nothing.
- *Barriers.* The low-resolution depth is a depth attachment in `LRAccum` and a sampled texture in `LRComposite`, the scene depth is never sampled directly; these are different passes with transitions in the backends, not simultaneous read-only/attachment use.

## Soft particles

Smoke, fire and explosion quads are flat cards: where one cuts into the ground, a unit or the water it leaves a hard line. Soft particles fade the quad's alpha by the distance between its own depth and the scene depth behind it, so the line becomes a gradient. Option: Options > Video > Soft Particles (Off / Low / High, default Low), console variable `ren_SoftParticles` 0 / 1 / 2.

- **Shader** (the same load-time patch of `particle.fx`): the ADD, ALPHABLEND and PREMODALPHA world-particle techniques (and the `_LR` twins) use `WorldPSSoft` / `WorldPSSoftPremod` in place of `WorldPS`. They scale the alpha (the whole colour for PREMODALPHA, whose alpha is in the colour) by a smoothstep of (scene view depth minus fragment view depth) over the soft-edge distance. The flat techniques (`TRampFlat`, `TRampAnimateFlat`) lie on the ground by design and stay hard-edged; they and every other patched technique skip texels fainter than `ren_ParticleDiscard` (`WorldPSFaint`, `FaintDiscard`).
- **Distance per level:** a quarter (Low) or a half (High) of the particle's half size, at most 1 (Low) or 3 (High) world units, times `ren_SoftParticleScale`. One distance for every size faded hits on the ground and thin beams away.
- **Depth:** the same sampled copy of the scene depth the low-resolution path uses, taken lazily just before the first eligible bucket that has particles is drawn and kept bound until the end of the call. The `_LR` twins look the copy up at the full-resolution pixel their low-resolution pixel is centred on.
- **Cost:** one depth lookup and a few ALU operations per particle pixel, and one copy of the depth per frame that draws particles.

**Verified 2026-11-12** (same scene and machine as above, 1600x900, Off against High on the paused nuke frame, mean largest-channel difference 0-255): Direct3D 12 2.0 (1.8 % of the pixels differ by more than 24), Direct3D 11 2.0 (1.9 %), Vulkan 2.1 (3.2 %). Two frames of one setting differ by 0.01 to 0.06. The difference lies where the fireball's quads meet the ground: the stair-step bands of the Off frame become a smooth gradient on all three APIs. Cost (Direct3D 12, 1600x900): the depth copy `SoftDepth` 0.010 to 0.025 ms, `EffParticles` about +0.03 to +0.05 ms (0.436 to 0.482 ms). Not verified: smoke over water with a unit in it (a lake scene), a Low against High comparison by eye, other GPUs.


## Frame rate limit

A cap on the frames per second, for power, heat and fan noise, and against the coil whine some graphics cards make at a few hundred frames per second. It is the main loop's own mechanism. `CScApp::Main` returns to the message pump with `WIN_SetWakeupTimer` for the rest of the frame when less than the shortest frame time has passed. `sc_FrameTimeCarry` gives a late wake-up (the timer sleeps in whole milliseconds) back to the next frame, at most half a frame, so the rate holds on average. The pump keeps running while the loop waits, so input and window messages are never held for a frame.

- **Where:** `src/moho/render/FrameLimiter.{h,cpp}` decides the shortest frame: `FrameLimiterShortestFrameMs()` is 1000 / the limit while a limit is set, else `sc_FrameTimeClamp` (4 ms, 250 FPS). A limit above 250 FPS therefore lets the loop run faster than `sc_FrameTimeClamp` does.
- **Setting:** Options > Video > Frame Rate Limit (Off, 30, 60, 90, 120, 144, 165, 200, 240; Off is `sc_FrameTimeClamp`: 250 FPS, or what FAF's Frametime slider set), `ren_FpsLimit` (the level), `ren_MaxFps N` (any value, wins over the level) or `/maxfps N` on the command line.
- **Vsync:** with vsync on, the display's refresh rate paces the frames too; a limit that divides the refresh rate keeps them evenly spaced, and a limit above it changes nothing.
- **A phone's game mode:** *battery saver*, which the player sets for this game in Android's game dashboard, holds the limit to 30 whatever the settings say; *standard* and *performance* leave it to them. `platform/Power.h` asks the phone once a second, so it takes effect beside the running game.
- **Needs** the 1 ms timer resolution the movie manager raises at start (see `/hrtimer` in [SWITCHES.md](../reference/SWITCHES.md)); without it a frame waits a whole system tick.

**Verified 2026-11-12** (RX 7900 XTX, windowed 1600x900, a static scene, a 240 Hz display with vsync on, no frame dumps; frame times are those of `WaitFrames(1)` in the interface thread, 8 s per setting, in milliseconds; "Off" is the 250 FPS clamp held back to 240 by vsync):

| Setting | Direct3D 12 mean (sd) | Direct3D 11 mean (sd) | Vulkan mean (sd) |
|---|---|---|---|
| 30 fps | 33.334 (0.26) | 33.334 (0.28) | 33.334 (0.30) |
| 45 fps (`ren_MaxFps 45`) | 22.222 (0.26) | 22.223 (0.24) | 22.222 (0.24) |
| 60 fps | 16.667 (0.18), 1st / 99th percentile 16.19 / 17.11 | 16.667 (0.21) | 16.667 (0.21) |
| 120 fps | 8.333 (0.11) | 8.333 (0.12) | 8.333 (0.16) |
| 144 fps | 6.961 (0.70, one 30 ms hitch) | 6.944 (0.14) | 6.944 (0.17) |
| 240 fps | 4.184 (0.67, one 21 ms hitch) | 4.167 (0.09) | 4.167 (0.16) |
| 60 fps, `sc_FrameTimeCarry 0` | 16.677 (0.17) | 16.686 (0.18) | 16.681 (0.16) |
| 30 fps, `sc_FrameTimeCarry 0` | 33.361 (0.26) | 33.356 (0.28) | 33.356 (0.26) |

The rate holds to the millisecond on all three APIs. The 1 ms wake-up granularity shows as a spread of 0.2 to 0.3 ms (1st to 99th percentile within +-0.6 ms of the mean at 60), so a finer wait than the carry is not needed. Carry brings the mean to the ideal (the 60 fps mean is 0.01 ms long without it) at no visible cost in spread. The uncapped case on Direct3D 12 spreads more (sd 0.5 to 0.8, frames of 2 and 4 ms alternating) than on the other two; the limiter is not involved there (its clamp is below the vsync interval), and the cause was not investigated.

**Looked at again 2026-11-12** (20 s per setting, frame times of `WaitFrames(1)`, hitches = frames over 12 ms logged with their time; another session's game and compile jobs ran on the machine). At 144 fps the median frame is 6.943 ms on both Direct3D 12 and 11 (the limiter's 1000/144), at 240 4.166 ms (the limit is 4.167), uncapped 4.14 / 4.17. The pacing is exact.

The hitches come in bursts a second or two long (Direct3D 12 at 240 fps: 20 hitches of 12 to 45 ms between 9.2 and 10.5 s, none in the other 18 s; uncapped 5.4 to 7.3 s). They are in the uncapped runs too, where the limiter does nothing. Direct3D 11 has them as well, fewer (67 hitches against 159 over the 120 s of the six settings, maximum 21 to 37 ms against 21 to 45 ms; standard deviation 0.6 to 1.3 ms against 1.0 to 2.1).

Direct3D 12 waits in `Present` for the frame two behind (`WaitForSerial`), so GPU time another process takes shows in its frame times more than in Direct3D 11's. Not the limiter, nothing changed; to separate the driver from the machine it needs a run with nothing else on the GPU. Not verified: input latency at 30 fps (the pump is never blocked, so it should be one frame at most; not measured), a window on a monitor of another refresh rate, split screen, a display without vsync.


## Units behind terrain

A unit that stands behind a hill or a cliff is out of sight: only its strategic icon and its health bar say it is there. With this option the ground no longer hides it: its contour is drawn on the hill in a light line (Outline), over a darkened shape of the unit (Silhouette). Option: Options > Video > Units Behind Terrain (Off / Outline / Silhouette, default Silhouette), console variable `ren_HiddenUnits` 0 / 1 / 2. The Graphics preset sets it: Off in Original, which keeps the shipped picture, Silhouette in Balanced and Ultra; a profile saved on Original gets Off once (`fafstart.lua`, `MigrateSavedDefaults`). It draws only meshes the view already draws, so a unit the player has no sight of is not shown, and it is render only.

- **Where:** `src/moho/render/HiddenUnits.{h,cpp}` (the pass), `HiddenUnitsShader.h` (its HLSL and constants, shared with the tests), `MeshRenderer::RenderUnitDepth` (the unit meshes), called from the world view in `WRenViewport.cpp` right after the terrain and before the first mesh.
- **Unit depth:** the on-screen meshes whose material is a unit's (the effect's `cartographicTechnique` annotation names `CartographicUnit` or `CartographicBuild`; trees, rocks, wrecks, shields and order markers are not) are drawn once more with the material's own depth technique of `mesh.fx` (`Depth` and its variants, which all write the clip-space z as a colour). They go into a half-float target of the pass's own, against a depth buffer of its own. The nearest unit surface per pixel is left; 0 means no unit. A unit technique that casts no shadow has no depth technique or no depth stage (Seraphim units at low fidelity, Aeon units under construction); those are drawn with the plain `Depth` technique, so the option does not depend on the faction or the fidelity. A unit under construction shows its whole shape.
- **What else counts as a unit:** the rule is the shader, not the blueprint. In FAF's data 33 map props use a unit shader (civilian cars, buses, fences, docks, street lights) and so do three projectiles (the Seraphim experimental strategic missile among them); they are outlined behind a hill like units. So are the shield meshes of the Seraphim commander and support commander, which follow the unit's shape. At low fidelity FAF's shader file marks two more shaders as a unit's: an arrow marker mesh and two rock props use them and are outlined at that fidelity only.
- **What it does not do:** only the ground hides a unit for this pass. A unit behind a building, a wall section or another unit is not drawn: the pass runs before any mesh, against the ground's depth alone. It is skipped in the map editor, which has no option to turn it off, and in orthographic views. Grass, snow, ambient occlusion and the clouds' shadows are drawn after it and fall on the shapes as on the ground; range rings are drawn under the shapes, except with those ground passes on, when the rings come last.
- **Paint:** one full-screen triangle on the frame, drawn while the frame's depth holds the ground alone. The pixel shader outputs the unit's depth, moved towards the eye by a margin, as the pixel's depth, and the hardware depth test is `Greater`: the pixel passes only where the unit lies behind the ground by more than the margin. A passing pixel is a line pixel when one of its 8 neighbours (one pixel away per 1080 lines of view height) has no unit or a unit farther away by more than 0.6 world units plus 1.2 % of the distance, which also draws the contour of a near unit against a far one. The pixel one further in is a softer line (40 % of it). Every other one is a fill pixel, which Outline leaves alone and Silhouette covers with a flat dark grey at 60 %.
- **Margin:** `ren_HiddenUnitsBias` (1 world unit along the view) plus 0.4 % of the distance. It keeps out what merely touches the ground: tracks, a unit on a slope seen from above.
- **Buried parts:** a foundation on a slope reaches several units into the ground, and the margin alone left stray lines under a building in plain view. The shader rebuilds the pixel's place in the world from the unit's depth (the eye-relative inverse view-projection, `EyeRelative.h`) and compares its height with the map's there (`GroundHeights`, the heightfield copy the grass and the craters use). A pixel more than 0.05 world units plus 0.1 % of its distance under its own ground is left out. On maps wider than 1,025 samples the copy is coarser than the map, so the comparison is looser there.
- **Why there in the frame:** painted on the ground before any mesh, the shapes are covered by everything drawn later exactly as the ground is: units and trees in front, water, effects, the fog of war. No copy of the scene depth is read, and no effect of the game is patched, so the pass is the same on Direct3D 11, Direct3D 12 and Vulkan. The alpha channel of the frame (the glow amount the bloom reads) is not written.
- **Cost:** one more depth-only draw of the unit meshes on screen and one full-screen triangle with 17 texture loads and one height lookup per pixel that has a unit; nothing at all while the option is off or no unit on screen is behind the ground.

  That is asked first, on the processor (`HiddenUnitsCover.h`): a box round the unit against the height field's tiers of lowest and highest heights, and where that isn't enough the lines of sight from up to 16 points of its ground. At most 64 units of a view are asked in a frame, in turn, so in a view of 600 units a shape can come 10 frames late; a hidden sliver narrower than the points lie apart can go unseen.

  With the option on the height copy (`GroundHeights`) is kept up to date also when grass and craters, its other users, are off: packed once per map and again at most every 500 ms while the ground changes. On Direct3D 12 and Vulkan the depth draw waits for a pipeline the driver has not built yet (`ren_AsyncPipelines`, as the mesh pass does): that unit's shape appears a frame or two later instead of the frame stopping for the compile.
- **Checked (2026-12-24):** 13 tests (`scfa_hidden_units_tests`; the 6 that run the shader need Direct3D's software device, so they run on Windows only and in no CI job), the preset and options rows in `scfa_visual_preset_tests`, `scfa_visual_preset_registry_tests` and `scfa_lua_tests`.

  In the game on Seton's Clutch with two experimentals, tanks and buildings behind a ridge: Direct3D 12, Vulkan and Direct3D 11 draw the same shapes (22,006, 22,466 and 22,741 changed pixels of a 1920x1080 frame at Silhouette). Units and a factory on a slope in plain view are unchanged. Seraphim units at low fidelity and an Aeon building on its construction shader are drawn like the rest. The same holds with `ren_Hdr`, with `ren_Taa` (a slightly softer line) and with the world drawn at 67 % (`ren_RenderScale`, looked at in window captures because frame dumps draw at full size), and on an 81 km map, where the height copy is four times coarser.

  Cost on Direct3D 12 at 1920x1080 on a TITAN RTX with 204 units on screen: 0.30 to 0.80 ms of GPU time and 0.14 to 0.16 ms of CPU time a frame in 19 draws; the frame's total did not move outside its own noise. An enemy group the player's army has no sight of is not drawn, and is drawn once the player's scouts see it. With the units walking and `ren_Taa` on, the shapes leave no trail. Not measured: a weak or integrated graphics card, 4K, split screen. With the graphics debug layers (`/vulkandebug`, `/d3d12debug`, `/d3d11debug`) the pass adds no message to what a build without it logs.
- **Side effects to know:** the pass fills the materials' cached depth technique, as the sun shadow pass and the water feed do. With sun shadows off and `ren_DynLightsShadows` on, on-screen units therefore count as shadow casters of dynamic lights, as they do with sun shadows on. And with the option on, the height copy is packed and uploaded again when the ground changes (a foundation, a crater), at most twice a second; the time of one such refresh is not measured.

## Stratum mask resolution

The map file stores the stratum masks (the two textures that blend the eight terrain layers) at whatever size the mapper saved them. `CWldTerrainRes::Finalize` used to copy both into new dynamic sheets of exactly half the map's size (`(heightfield width - 1) / 2`), and that copy is a resample on every API. So a mask saved at a higher resolution was reduced to that preset: a 40 km map (2048 cells) kept 1024 of its 2048, an 81 km map 2048 of 4096.

- **Now** (`src/moho/terrain/StratumMaskSize.h`, per axis): the masks keep the size they were saved with (both get the larger of the two: `mStratumMaskWidth` / `Height` describe both, and the mask readers and writers rely on it). They are never less than half the map's size (a coarser mask is raised to it, as before) and never more than `max(2048, 2 x map cells)`, with the ceiling `ren_StratumMaskMax` (8192; 4096 in the 32-bit game, which has no room for more). So 2048 is allowed on any map (10 km, 20 km), 4096 only on a 40 km map or larger, and 8192 only on an 81 km map. The extra resolution is memory (an 8192 mask is 256 MB, two of them 512 MB) that a smaller map cannot use. The rules are `static_assert`s in the header and a host test (`scfa_stratum_mask_tests`). The log has one line per map: `Terrain: stratum masks WxH (saved in the map as ...; half the map is ..., the most ...)`.
- **`ren_StratumMaskMax 0`** gives back the shipped sizes (half the map). The value is read as the terrain finishes loading, so it applies to the next map.
- **`SCFA_STRATUM_MASK_TEST=1`** replaces the loaded masks with a fine test pattern before the copy (the loaded sheets are not lockable, so a lockable sheet of the same size takes their place as the copy's source). The pattern is 64-texel tiles, each with one-texel vertical stripes, one-texel horizontal stripes, a four-texel checker or a one-texel diagonal hatch. It stands in for a mapper's detailed mask and shows the resolution the copy keeps.
- **Not changed:** the water map and the water masks stay at half the map's size, and the editing calls (`UpdateStratumMask`, `GetStratumMask`) take their rectangle from that size.

**Verified 2026-11-12** (windowed 1600x900, `MKLOUD1`, an 81 km map whose masks are saved at 4096 x 4096, `SCFA_STRATUM_MASK_TEST=1`, camera at four zoom levels over the same ground): `ren_StratumMaskMax 0` logs `stratum masks 2048x2048 and 2048x2048 (saved in the map as 4096x4096 ...)` and the one-texel pattern is averaged away. The default logs `4096x4096 and 4096x4096`, the map loads and renders on Direct3D 11, 12 and Vulkan, and the stripes, checker and hatch are in the picture on all three.

Direct3D 12, the two builds of the setting against each other: mean largest-channel difference 10 to 14 levels, 13 to 23 % of the pixels over 24, at the closer zooms. Not verified: an 8192 mask (no such map at hand), a 10 km or 20 km map with a 2048 mask in the game (the size rule is covered by the host test only), video memory and load time at 4096 (two 4096 masks are 128 MB of sheets), the water map (unchanged).

