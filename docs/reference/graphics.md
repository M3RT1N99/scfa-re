<!-- Made by tools/docs/graphics.py from the source: run its `render`, don't edit. -->

# Graphics features

What this engine adds to the picture of the 2007 game, as the 51 rows it adds to Options > Video. Nearly every row turns one feature on or off or sets its level. All of it is drawing only: none changes what happens in a game, so players with different settings play together and replays stay the same.

- **Graphics preset** sets every row at once: Low is the picture of the original game, Ultra turns every addition on. [What each preset sets](#what-each-preset-sets) is the table at the end.
- A row exists only on the renderers that can draw it (Direct3D 11, Direct3D 12, Vulkan; Direct3D 9 keeps the original picture with a few additions). The default in **bold** is the one a new profile starts with on a strong graphics card; the engine sorts cards into four classes and a weaker one can start lower.
- *Switch* is the console variable behind a row, for the console or the command line. Many more switches have no row: [graphics switches by feature](switches-graphics.md).

## Screen and performance

| Option | What it does |
|---|---|
| Graphics preset<br>`scfa_visual_preset` | One choice for every graphics row below it. Low: the original game's look, lightest on the graphics card. Medium: the same look with smoother edges and sharper textures. High: adds the new lighting, water and effects. Ultra: everything at its best, for a strong graphics card. Custom: you changed a row by hand. At the first start the game picks one for this computer.<br><sub>Choices: Low, Medium, **High**, Ultra, Custom · On: Direct3D 9, Direct3D 11, Direct3D 12, Vulkan</sub> |
| Graphics API<br>`graphics_api` | The renderer the game draws with. Automatic uses the newest one this PC can start. Takes effect after a restart, as the renderer is made once, at the start, with every texture, model and shader for it; if the chosen renderer cannot start, the game uses Direct3D 9.<br><sub>Choices: **Automatic (newest available)**, Direct3D 9, Direct3D 11, Direct3D 12, Vulkan · Needs a restart</sub> |
| Graphics card<br>`graphics_adapter` | The graphics card the game draws with, for a PC with more than one (a laptop's integrated and discrete card). Automatic takes the fastest. Takes effect after a restart, as the renderer is made once, at the start, on its card. The game's log names the card in use.<br><sub>Choices: **Automatic (the fastest)** · Needs a restart</sub> |
| Display<br>`display_monitor` | Choices: **Automatic (where the window is)** |
| Frame Rate Limit<br>`fps_limit` | Caps the frames per second the game draws. A cap saves power, heat and fan noise, and avoids the coil whine some graphics cards make when they run at several hundred frames per second. With vsync on, a limit that divides the screen's refresh rate (a half or a quarter) keeps the frames evenly spaced. While a limit is set, the Frametime slider has no effect; Off follows the slider. Render only, never affects the game. Takes effect at once.<br><sub>Choices: **Off**, 30 fps, 60 fps, 90 fps, 120 fps, 144 fps, 165 fps, 200 fps, 240 fps · Switch: `ren_FpsLimit` · On: Direct3D 11, Direct3D 12, Vulkan · More: [RENDERER_BACKENDS.md](../graphics/RENDERER_BACKENDS.md#frame-rate-limit)</sub> |
| Render resolution<br>`render_scale` | Draws the world at a lower resolution and scales it up; with temporal anti-aliasing on, it rebuilds the full picture from the last frames. Faster on a slow graphics card, a little softer. The interface stays sharp. Automatic draws about 1.5 million pixels at most. Default draws 75% of each side, but at least 1920x1080, or the whole window when it is smaller.<br><sub>Choices: **Default**, Automatic, 100%, 85%, 75%, 67%, 50% · Switch: `ren_RenderScale` · On: Direct3D 11, Direct3D 12, Vulkan · More: [RENDERER_BACKENDS.md](../graphics/RENDERER_BACKENDS.md)</sub> |
| Hold frame rate<br>`render_scale_fps` | Holds this frame rate by drawing the 3D world at a lower resolution while the graphics card is too slow for it, and at the Render resolution chosen above again when it has time to spare. It never goes below half the window's width and height, and the interface and text stay sharp. Works with Temporal anti-aliasing on, or with a Render resolution below 100%. Render only, never affects the game. Takes effect at once.<br><sub>Choices: **Off**, 60 fps, 90 fps, 120 fps, 144 fps · Switch: `ren_RenderScaleFps` · On: Direct3D 12, Vulkan</sub> |

## Detail

| Option | What it does |
|---|---|
| Texture filtering<br>`texture_anisotropy` | Keeps ground and unit textures sharp when seen at a slant (anisotropic filtering). Direct3D 11, 12 and Vulkan only.<br><sub>Choices: Trilinear, 4x, **8x**, 16x · Switch: `ren_TextureAnisotropy` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Ground depth<br>`ground_relief` | Direct3D 12 and Vulkan: real depth in sand, rock and dirt near the camera: ripples, cracks and gaps between stones sink into the ground.<br><sub>Choices: On, **Off** · Switch: `ren_TerrainTessellation` · On: Direct3D 12, Vulkan</sub> |
| Ground splat limit<br>`splat_budget_tier` | Maximum ground splats drawn in each view, including tread marks. At Medium/High fidelity: Original 2,499; Enhanced 10,000; Very high 25,000; Extreme 50,000. At Low fidelity: 249; 1,000; 2,500; 5,000. Applies after pressing Apply or OK, without restarting. Higher limits use more memory and rendering time. Marks can still disappear when the selected limit or available memory is exceeded. This does not change splat lifetime or every type of decal.<br><sub>Choices: **Original**, Enhanced (about 4x), Very high (about 10x), Extreme (about 20x)</sub> |

## Lighting

| Option | What it does |
|---|---|
| Modern lighting<br>`modern_lighting` | Direct3D 11, 12 and Vulkan: units and ground lit in linear light, with the sky's light in the shade and on metal, exposure and a filmic curve. Best with HDR on. Off is the original lighting.<br><sub>Choices: On, **Off** · Switch: `ren_ModernLighting` · On: Direct3D 11, Direct3D 12, Vulkan · More: [MODERN_LIGHTING.md](../graphics/MODERN_LIGHTING.md)</sub> |
| HDR lighting<br>`hdr` | Direct3D 12 and Vulkan: the world is lit with room above white, so explosions, the sun and bright lights keep their detail. Soft changes only the brightest parts; Film shapes the whole picture like a film camera, which also shifts the colours of selection brackets and range rings.<br><sub>Choices: Soft, Film, **Off** · Switch: `ren_HdrCurve`, `ren_Hdr`</sub> |
| Automatic exposure<br>`hdr_auto_exposure` | Direct3D 11, 12 and Vulkan, with HDR lighting on: the picture brightens over about a second when the view turns murky (under cloud, in a dark map), as an eye does; bright views keep the map's own brightness. Off keeps the map's brightness everywhere.<br><sub>Choices: On, **Off** · Switch: `ren_HdrAutoExposure` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Exposure<br>`hdr_exposure_level` | Direct3D 11, 12 and Vulkan, with HDR lighting on: how bright the whole picture is. Each step is about a third brighter or darker than the one beside it. It works with Automatic exposure on or off: with that off, raise this on maps that look dark.<br><sub>Choices: Brightest, Brighter, Bright, **Normal**, Dark, Darker · Switch: `ren_HdrExposure` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Contrast<br>`hdr_contrast` | Direct3D 11, 12 and Vulkan, with HDR lighting on: how far apart the light and the dark parts of the world's picture are. The interface is not changed.<br><sub>Choices: Strongest, Strong, **Normal**, Soft · Switch: `ren_HdrContrast` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Ambient Occlusion<br>`ambient_occlusion` | Darkens creases and the ground under units. Direct3D 12 and Vulkan only; other renderers keep the original look.<br><sub>Choices: Off, **Standard**, Low, Medium, High · Switch: `ren_AmbientOcclusion` · On: Direct3D 11, Direct3D 12, Vulkan · Starts at Off on Direct3D 11 · More: [AMBIENT_OCCLUSION.md](../graphics/AMBIENT_OCCLUSION.md)</sub> |
| Ray-traced ambient light<br>`ray_traced_ao_optin` | The shading of nooks, the ground around buildings and units under each other, traced by ray instead of read from the screen. Needs a graphics card that can trace rays, on Direct3D 12 or Vulkan, and Ambient Occlusion on.<br><sub>Choices: On, **Off** · Switch: `ren_RayAo` · More: [AMBIENT_OCCLUSION.md](../graphics/AMBIENT_OCCLUSION.md)</sub> |
| Ray-traced bounce light<br>`ray_bounce_optin` | Light bounces once off the ground, cliffs and buildings onto what stands next to them, in their own colour.<br><sub>Choices: On, **Off** · Switch: `ren_RayBounce` · On: Direct3D 12, Vulkan · Needs a card that traces rays</sub> |
| Sun shafts and height fog<br>`atmosphere` | Direct3D 12 and Vulkan: a light haze over the low ground and water, lit by the sun, darker where hills shade it. Far land fades towards the sky near the horizon, but not in the map overview. Never thick enough to hide units.<br><sub>Choices: On, **Off** · Switch: `ren_Atmosphere` · On: Direct3D 12, Vulkan</sub> |

## Glow and colour

| Option | What it does |
|---|---|
| HDR bloom<br>`hdr_bloom` | Direct3D 12 and Vulkan, with HDR lighting and the wide bloom on: explosions, beams and other light brighter than white glow softly around their brightest parts. Off keeps the bloom as it was.<br><sub>Choices: On, **Off** · Switch: `ren_HdrBloom` · On: Direct3D 12, Vulkan</sub> |
| Wide glow<br>`bloom_wide_level` | A soft, wide halo around lights, explosions and shields, added to the bloom. Needs Bloom Render. Direct3D 12 and Vulkan only.<br><sub>Choices: **Off**, Normal, Strong · Switch: `ren_BloomWide` · On: Direct3D 12, Vulkan</sub> |
| Colour grading<br>`grade_on` | Livelier dull colours and slightly deeper contrast; team colours stay as they are. Film: calmer colours, like a photograph. Direct3D 11, 12 and Vulkan only.<br><sub>Choices: **On**, Off, Film · Switch: `ren_Grade` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |

## Effects

| Option | What it does |
|---|---|
| Explosion and weapon lights<br>`dynamic_lights_optin` | Direct3D 12 and Vulkan: explosions, muzzle flashes, engines, projectiles and beams light the ground and the units around them.<br><sub>Choices: On, **Off** · Switch: `ren_DynamicLights`</sub> |
| Dynamic Lights<br>`dynlights_quality` | Explosions, fire, plasma, beams, trails and glowing buildings light the ground, the water and the units around them, with shadows. Render only, never affects the game. While it is on, the simpler Explosion and weapon lights option does nothing. Turning it on the first time rebuilds the shaders (a fraction of a second on Direct3D 12 and Vulkan; Direct3D 11 compiles them in the background for about half a minute first); every change after that applies at once.<br><sub>Choices: **Off**, Low (big explosions), Medium, High, Ultra (everything) · Switch: `ren_DynLights` · On: Direct3D 11, Direct3D 12, Vulkan · More: [DYNAMIC_LIGHTS.md](../graphics/DYNAMIC_LIGHTS.md)</sub> |
| Large Particle Quality<br>`particle_quality` | Big explosions (nukes, experimentals, smoke and fire clouds) are drawn from the same particles, but the biggest ones into a smaller image that is blended onto the scene, which is much cheaper for the graphics card. Half resolution looks like full; Quarter resolution is for slower cards. Render only, never affects the game.<br><sub>Choices: Full resolution, **Half resolution**, Quarter resolution · Switch: `ren_ParticleLowRes` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Soft Particles<br>`soft_particles` | Smoke, fire and explosion particles fade out where they touch the ground, units or water instead of showing a hard line where the flat particle cuts into the surface. High fades over a wider distance. Cheap for the graphics card. Render only, never affects the game.<br><sub>Choices: Off, **Low**, High · Switch: `ren_SoftParticles` · On: Direct3D 11, Direct3D 12, Vulkan · More: [RENDERER_BACKENDS.md](../graphics/RENDERER_BACKENDS.md#soft-particles)</sub> |
| Fewer piled-up scorch marks<br>`splat_stack` | A unit under fire gets a scorch mark on the ground for every hit, which piles up into a black patch under it. On: at most three are drawn over one another at a spot.<br><sub>Choices: **Off**, On · Switch: `ren_SplatStack` · On: Direct3D 9, Direct3D 11, Direct3D 12, Vulkan</sub> |
| Glowing wrecks<br>`wreck_glow` | Fresh wrecks have melted metal that cools to dark in a few seconds, with burnt ground and torn pieces of metal round them.<br><sub>Choices: On, **Off** · Switch: `ren_WreckGlow` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Craters and burnt ground<br>`hit_marks` | Direct3D 12 and Vulkan: weapon hits leave craters and burnt ground that stay for five minutes.<br><sub>Choices: On, **Off** · Switch: `ren_HitMarks` · On: Direct3D 12, Vulkan</sub> |
| Shield waves<br>`shield_ripples` | Direct3D 11, 12 and Vulkan: a hit on a shield sends a wave over the dome. The waves of several hits add up and cancel like waves on water, and carry on into overlapping shields.<br><sub>Choices: On, **Off** · Switch: `ren_ShieldRipples` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Units Behind Terrain<br>`hidden_units` | Shows units that stand behind a hill or a cliff through the ground. Outline draws their contour, Silhouette also darkens their shape. Only units you can already see are drawn, so it gives no information the strategic icons don't. Render only, never affects the game. Takes effect at once.<br><sub>Choices: Off, Outline, **Silhouette** · Switch: `ren_HiddenUnits` · On: Direct3D 11, Direct3D 12, Vulkan · More: [RENDERER_BACKENDS.md](../graphics/RENDERER_BACKENDS.md#units-behind-terrain)</sub> |

## Shadows

| Option | What it does |
|---|---|
| Shadow Filtering<br>`shadow_filtering` | Soft, filtered shadows: a larger shadow map, a rotated-disk filter instead of the 5-tap lookup, and from High on shadows that soften with the distance to the object that casts them. From Low on, hills shade the ground behind them and a unit's shadow stops at the hill. Off keeps the shipped shadows, which go through hills. Render only, never affects the game; applies at once.<br><sub>Choices: Off (original), **Low**, Medium, High (soft shadows), Ultra (4096 map) · Switch: `ren_ShadowFilter` · On: Direct3D 11, Direct3D 12, Vulkan · More: [SHADOW_FILTERING.md](../graphics/SHADOW_FILTERING.md)</sub> |
| Sharper near shadows<br>`shadow_cascades` | Extra shadow detail close to the camera when it is tilted. Direct3D 12 and Vulkan only; other renderers keep the original shadows.<br><sub>Choices: **On**, Off · Switch: `ren_ShadowCascades` · On: Direct3D 12, Vulkan</sub> |
| Hill Shadows<br>`hill_shadows` | Hills and crater walls shade the ground and the units behind them. Where a map's sun stands low, that can be most of the ground. Off: only units, buildings and trees cast shadows, as in the original game; their shadows then also go through a hill. Needs Shadow Filtering or Dynamic Lights. Render only, never affects the game; applies at once.<br><sub>Choices: Off, **On** · Switch: `ren_ShadowHills` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Cloud shadows<br>`cloud_shadows` | Direct3D 12 and Vulkan, with the Sky option on With clouds: the clouds' shadows drift over the ground and the units, darkening the picture where they pass.<br><sub>Choices: Full, Light, **Off** · Switch: `ren_CloudShadows`</sub> |

## Water

| Option | What it does |
|---|---|
| Water Quality<br>`water_quality` | Reflection and refraction of the water. Low draws the mirrored units at half the screen size and filters their lookup, Medium also filters the refraction and softens the shoreline, High draws the reflection at 1.5 times the screen size. Changes apply at once. Off is the shipped look.<br><sub>Choices: Off (shipped), **Low (half size)**, Medium, High (1.5x) · Switch: `ren_WaterQuality` · On: Direct3D 11, Direct3D 12, Vulkan · More: [WATER_SIMULATION.md](../graphics/WATER_SIMULATION.md#water-quality)</sub> |
| Water Reflections<br>`water_reflections` | Seen from a low camera, the water reflects the terrain, buildings and units around it (screen-space reflections), not only the sky and the mirrored units. Changes apply at once.<br><sub>Choices: Off, **On** · Switch: `ren_WaterSSR` · On: Direct3D 11, Direct3D 12, Vulkan · More: [RAY_TRACING.md](../graphics/RAY_TRACING.md#water-reflections-ray-traced-and-screen-space)</sub> |
| Ray-traced water reflections<br>`ray_water_optin` | Lakes and the sea reflect the hills, ground and units around them, not only the sky.<br><sub>Choices: On, **Off** · Switch: `ren_RayWaterReflections` · On: Direct3D 12, Vulkan · Needs a card that traces rays · More: [RAY_TRACING.md](../graphics/RAY_TRACING.md)</sub> |
| Detailed water<br>`water_detail` | Direct3D 9, 12 and Vulkan, high fidelity: rolling waves, a sun path and sparkles on the water, clear shallows and foam at the shore.<br><sub>Choices: **On**, Off · Switch: `ren_WaterDetail` · On: Direct3D 9, Direct3D 12, Vulkan</sub> |
| Water Caustics<br>`water_caustics` | Moving light patterns on the sea bed seen through shallow water. They follow the wave simulation. Changes apply at once.<br><sub>Choices: Off, Low, **Medium**, High · Switch: `ren_WaterCaustics` · On: Direct3D 11, Direct3D 12, Vulkan · More: [WATER_REFLECTIONS.md](../graphics/WATER_REFLECTIONS.md)</sub> |
| Water Simulation<br>`water_sim` | Wind and shore waves, with splashes from shells and wrecks. Runs on the graphics card every frame. Off also turns off simulated foam and ship wakes. Fully applies at the next map load.<br><sub>Choices: **On**, Off · Switch: `ren_WaterSim` · On: Direct3D 11, Direct3D 12, Vulkan · More: [WATER_SIMULATION.md](../graphics/WATER_SIMULATION.md)</sub> |
| Simulated foam<br>`water_sim_foam` | Whitecaps and foam on breaking waves, wakes and splashes. Requires Water Simulation.<br><sub>Choices: **On**, Off · Switch: `ren_WaterSimShowFoam` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Ship wakes<br>`water_sim_wakes` | Waves at the bow and behind units moving through water. Off keeps the original unit effects. Existing waves fade away. Requires Water Simulation.<br><sub>Choices: **On**, Off · Switch: `ren_WaterSimHullWaves` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |

## Sky, grass and weather

| Option | What it does |
|---|---|
| Sky<br>`sky_sim` | Direct3D 12 and Vulkan: a sky lit by the map's sun, in the map's own colours, with or without clouds. Clouds show only above the horizon, never over the battlefield.<br><sub>Choices: With clouds, Clear, **Classic** · Switch: `ren_Clouds`, `ren_SkySim`</sub> |
| Grass<br>`grass_tufts` | Direct3D 12 and Vulkan: tufts of grass on grassy ground when the camera is close, coloured from the ground and stirring in the wind; farther off, the grassy ground is shaded as a meadow of lush and dry patches, so grass reads from high up. None on decals, cliffs, water or under units.<br><sub>Choices: On, **Off** · Switch: `ren_Grass` · On: Direct3D 12, Vulkan</sub> |
| Weather<br>`weather` | Direct3D 9, 12 and Vulkan: rain, snow or a storm on any map, seen only by you. Wet ground and snow build up over a minute. Fades out when zoomed far out so units stay easy to see. "From the map" shows the weather set by the author of the map; "Changing" lets rain come and go by itself.<br><sub>Choices: Rain, Snow, Storm, From the map, Changing, **Off** · Switch: `ren_Weather`</sub> |
| Day and night<br>`day_night` | The sun rises, sets and leaves a moonlit night during the game. From the map: only on maps whose author set a day. Always: on every map. Seen only by you; it never affects the game, and every player and replay sees the same hour.<br><sub>Choices: Always, From the map, **Off** · Switch: `ren_DayNight` · On: Direct3D 9, Direct3D 11, Direct3D 12, Vulkan</sub> |

## Edges and sharpness

| Option | What it does |
|---|---|
| Post-process anti-aliasing<br>`fxaa_on` | Smooths jagged edges on Direct3D 11, 12 and Vulkan. Other renderers ignore it.<br><sub>Choices: Off, **FXAA**, SMAA · Switch: `ren_Fxaa` · On: Direct3D 11, Direct3D 12, Vulkan</sub> |
| Temporal anti-aliasing<br>`taa` | Direct3D 12 and Vulkan: smooths edges and stops thin lines and far detail from crawling, by blending each frame with the last ones. Replaces FXAA while on.<br><sub>Choices: On, **Off** · Switch: `ren_Taa` · On: Direct3D 12, Vulkan · More: [RENDERER_BACKENDS.md](../graphics/RENDERER_BACKENDS.md)</sub> |
| Sharpening<br>`sharpen_level` | Brings back edge and texture detail that FXAA and scaling soften. Direct3D 11, 12 and Vulkan only.<br><sub>Choices: Off, Low, **Medium**, High · Switch: `ren_Sharpen` · On: Direct3D 11, Direct3D 12, Vulkan · More: [RENDERER_BACKENDS.md](../graphics/RENDERER_BACKENDS.md)</sub> |
| Fast scaling<br>`render_scale_fast` | With Render resolution on Automatic or below 100 %: one pass brings the world to the screen in place of the upscale, its sharpening and FXAA, much faster on a large screen such as a tablet's. The picture is a little softer and FXAA is left out; the interface stays sharp. SMAA, temporal anti-aliasing, colour grading or Sharpening above Low keep the usual passes.<br><sub>Choices: **On**, Off · Switch: `ren_RenderScaleFast`</sub> |

## What each preset sets

| Option | Low | Medium | High | Ultra |
|---|---|---|---|---|
| Texture filtering | Trilinear | 4x | 8x | 16x |
| Ground depth | Off | Off | Off | On |
| Modern lighting | Off | Off | Off | On |
| HDR lighting | Off | Off | Off | Film |
| Automatic exposure | Off | Off | Off | On |
| Ambient Occlusion | Off | Off | Standard | High |
| Ray-traced ambient light | Off | Off | Off | On |
| Ray-traced bounce light | Off | Off | Off | On |
| Sun shafts and height fog | Off | Off | Off | On |
| HDR bloom | Off | Off | Off | On |
| Wide glow | Off | Off | Off | Normal |
| Colour grading | Off | Off | On | Film |
| Dynamic Lights | Off | Off | Off | High |
| Soft Particles | Off | Off | Low | High |
| Fewer piled-up scorch marks | Off | Off | Off | On |
| Glowing wrecks | Off | Off | Off | On |
| Craters and burnt ground | Off | Off | Off | On |
| Shield waves | Off | Off | Off | On |
| Units Behind Terrain | Off | Silhouette | Silhouette | Silhouette |
| Shadow Filtering | Off (original) | Low | Low | High (soft shadows) |
| Sharper near shadows | Off | Off | On | On |
| Water Quality | Off (shipped) | Low (half size) | Low (half size) | High (1.5x) |
| Water Reflections | Off | Off | On | On |
| Ray-traced water reflections | Off | Off | Off | On |
| Detailed water | Off | Off | On | On |
| Water Caustics | Off | Off | Medium | High |
| Water Simulation | Off | Off | On | On |
| Simulated foam | On | On | On | On |
| Ship wakes | On | On | On | On |
| Sky | Classic | Classic | Classic | With clouds |
| Grass | Off | Off | Off | On |
| Post-process anti-aliasing | Off | FXAA | FXAA | Off |
| Temporal anti-aliasing | Off | Off | Off | On |
| Sharpening | Off | Low | Medium | Medium |

High is each row's own default, so a row that starts lower on one renderer (its line says so) is lower there under High too. A row that is not in the table keeps its own setting when the preset changes. The preset also sets the game's own quality rows (fidelity, shadows, texture detail, level of detail).

## The game's own rows

These rows of Options > Video are the original game's or FAF's, listed in the same groups; this engine keeps them as they are: `antialiasing`, `bloom_intensity`, `bloom_render`, `fidelity`, `level_of_detail`, `render_skydome`, `shadow_quality`, `shadow_render_distance`, `shadow_resolution`, `texture_level`, `world_border`.

Data: [data/graphics.json](data/graphics.json). Tool: `python tools/docs/graphics.py render` after changing a row in the source.
