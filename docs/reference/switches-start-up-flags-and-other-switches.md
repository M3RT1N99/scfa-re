<!-- Made by tools/docs/switches.py from docs/reference/SWITCHES.md: run its `render`, don't edit. -->

# Switches: start-up flags and other switches

Each switch with the first sentence of its row. The whole row, with its measurements and the reason for its default, is in [SWITCHES.md](SWITCHES.md) (search for the name) and in [data/switches.json](data/switches.json). [All areas](switches-by-area.md).

| Switch | What it does |
|---|---|
| `/borderless` | Full screen at the display's own resolution, without a mode change (Primary Adapter: Borderless window)<br><sub>Default: off · At start: command line · Applies: startup</sub> |
| `/monitor <n>`<br>`/display <n>` | Display `n`, counted from 1 as Options > Video > Display lists them: full screen goes there, and a window without `/position` opens centred on it<br><sub>At start: command line · Applies: startup</sub> |
| `/movies` | Plays the logo and intro movies at startup<br><sub>Default: off · At start: command line · Applies: startup</sub> |
| `/noparticlelowres` | Does not patch `particle.fx`: neither the low-resolution particles, the soft particles nor `ren_ParticleDiscard` run<br><sub>Default: off · At start: command line · Applies: startup</sub> |
| `/position <x> <y>` | A window's frame position on the desktop<br><sub>Default: saved window position · At start: command line · Applies: startup</sub> |
| `/resetgraphics` | Puts the options of Options > Video, but for the displays, back to what the device starts on (`ren_DeviceClass`), once<br><sub>Default: off · At start: command line · Applies: startup</sub> |
| `SCFA_FLASH_PULL` | Small, short-lived billboards (muzzle flashes: under 2.5 units half size, under 6 game ticks of life) move toward the camera by this fraction of their half size, so the barrel they sit in does not cut them in half and ...<br><sub>Default: 0.9 · At start: environment · Applies: startup</sub> |
| `SCFA_LIGHT_TEXTURES_SYNC` | Dynamic lights: 1 reads the effect and unit textures the lights colour themselves from on the render thread, as before<br><sub>Default: off · At start: environment · Applies: startup</sub> |
| `SCFA_PARTICLE_LOWRES`<br>`SCFA_PARTICLE_LOWRES_SIZE`<br>`SCFA_PARTICLE_LOWRES_MINMPIX`<br>`SCFA_SOFT_PARTICLES`<br>`SCFA_SOFT_PARTICLE_SCALE`<br>`SCFA_PARTICLE_LOWRES_DEBUG` | Override the console variables above for A/B runs (they win over them)<br><sub>Default: unset · At start: environment · Applies: startup</sub> |
| `wnd_ScaledFullscreen` | Direct3D 11, 12 and Vulkan: full screen at a resolution below the display's leaves the display in its own mode and scales the picture to it, with black bars where the shapes differ<br><sub>Default: 1 · At start: `/con` · Applies: when the game goes full screen (at startup, Primary Adapter, Alt+Enter)</sub> |
