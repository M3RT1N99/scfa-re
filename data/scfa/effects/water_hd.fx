// Detailed water (engine addition, ren_WaterDetail; Direct3D 9, Direct3D 12 and Vulkan).
//
// The engine appends this file to FAF's effects/water2.fx. Direct3D 9 selects TWaterDetail on high
// fidelity with detail enabled. On Direct3D 12 and Vulkan, FAF's high-fidelity water pass is pointed at
// WaterHdSelectPS below, which draws FAF's HighFidelityPS or this file's WaterHdPS by WaterHdEnabled (the
// engine sets it from ren_WaterDetail on each draw). If this file fails to compile against water2.fx, the
// game logs it and draws the water as before.
//
// It keeps each map's water settings (colour, depth tint range, normal maps and their movement, sun
// colour, shininess and direction, reflection amounts) and adds on top of them:
//   - swell: four travelling waves along the map's wind (the first normal layer's movement), with gently
//     curving crests, calmer in shallow water and fading into roughness at strategic zoom;
//   - distance roughness: waves and normal-map detail smaller than a pixel turn into roughness of the
//     sun's highlight instead of flickering, so the sun's path on the water widens towards the horizon;
//   - sparkles: small glints of the sun that come and go on the water near the camera;
//   - colour by depth: FAF's original blend between the bottom and the map's water colour;
//   - caustics: light lines on the bottom of shallow, sunlit water, focused by the moving surface;
//   - relief: wave slopes facing the sun a little lighter, the others a little darker. This extra contrast
//     fades with the swell, leaving a little of the map's ripple detail at strategic zoom;
//   - shore: the reflection and the sun fade out at the waterline (no hard edge), and a thin foam line
//     runs in and out along it.
//
// The random values behind the swell, caustics, sparkles and foam come from a small noise texture the engine builds
// once (WaterHdNoise), which costs far less than hashing per pixel.
//
// The engine reads this file at startup from the game folder (scfa/effects), so it can be changed
// without rebuilding the engine.

#if defined(DIRECT3D12) || defined(VULKAN) || defined(SCFA_D3D9_WATER)

// The D3DX9_31 effect compiler has no branch attributes or early returns inside a conditional.
#ifdef SCFA_D3D9_WATER
#define WATER_HD_BRANCH
#else
#define WATER_HD_BRANCH [branch]
#endif

// ---- settings ---------------------------------------------------------------------------

// Swell: slopes of the four waves, longest first (WaterHdPS lists their wavelengths and directions).
static const float4 WaterHdSwellSlopes = float4(0.05, 0.048, 0.045, 0.038);
// Bend the whole swell together. Both the noise cell size and its displacement are in world units.
static const float WaterHdSwellCell = 64.0;
static const float WaterHdSwellWarp = 9.0;
// Wave speed in world units per second for a wavelength L: WaterHdSwellSpeed * sqrt(L).
static const float WaterHdSwellSpeed = 0.40;
// Depth (the water map's 0..1) over which the surface gains its open-water wave strength.
static const float WaterHdSwellShallow = 0.36;
// Fade wave detail as the short side of the view spans this many world units.
static const float WaterHdDetailFull = 160.0;
static const float WaterHdDetailEnd = 960.0;
// The map's normal layers: slope scale and the fraction left at strategic zoom.
static const float WaterHdMapNormalScale = 1.0;
static const float WaterHdFarRipple = 0.2;
// Mean slope variance of the four stock wave layers at distant mips (Shards and Frostmill Ruins).
static const float WaterHdFarVariance = 0.009;
// A wave is drawn while its wavelength is at least this many pixels; below, it becomes roughness.
static const float WaterHdPixelsPerWave = 4.0;

// Sun highlight. Convert legacy Phong shininess to roughness, then keep the highlight near its authored peak.
static const float WaterHdLegacyRoughnessScale = 0.35;
static const float WaterHdLegacySunGain = 0.6;
static const float WaterHdSunGain = 1.0;

// Sparkles: cell size in world units, slope range of the facets, angular tolerance (radians), brightness.
static const float WaterHdSparkleCell = 0.55;
static const float WaterHdSparkleSlope = 0.16;
static const float WaterHdSparkleTolerance = 0.035;
static const float WaterHdSparkleGain = 3.0;
static const float WaterHdSparkleSpin = 0.8;

// Make the bottom easier to see up close by easing in reflections between these camera distances.
static const float WaterHdClearNear = 25.0;
static const float WaterHdClearFar = 140.0;
static const float WaterHdClearReflection = 0.5;

// Shore: depth over which the surface fades in from the waterline. The foam is a thin line along the waterline
// that runs up and back (swash): its mean depth, how far it moves, its width, speed (cycles per second), brightness.
static const float WaterHdShoreFade = 0.015;
// Give sky reflections and sun glints room to fade before the surface meets land.
static const float WaterHdShoreReflectionFade = 0.26;
// Sun glints regain their full strength as the water gains open-water wave strength.
static const float WaterHdShoreSun = 0.35;
static const float WaterHdFoamDepth = 0.010;
static const float WaterHdFoamSwash = 0.006;
static const float WaterHdFoamWidth = 0.009;
static const float WaterHdFoamSpeed = 0.12;
static const float WaterHdFoamGain = 0.22;

// Caustics: the sun focused by waves on a shallow bottom. Pattern scale (cycles per world unit), sharpness,
// brightness, and the depths where the lines are strongest and where they fade away.
static const float WaterHdCausticScale = 0.45;
static const float WaterHdCausticSharp = 7.0;
static const float WaterHdCausticGain = 0.30;
static const float WaterHdCausticFull = 0.04;
static const float WaterHdCausticEnd = 0.30;
// A layer's lines are about 1 / (scale * sharpness) world units wide (0.32 for the first layer, 0.15 for the
// second). Once a pixel is wider than a line, the lines break into noise that flickers as the camera moves, so each
// layer fades to its mean (0.087, measured over the noise texture) between a line two pixels wide and one pixel wide.
static const float WaterHdCausticMean = 0.087;

// Wave relief: slopes facing the sun lighter, the others darker, so the swell reads from above.
static const float WaterHdRelief = 1.2;

// ---- helpers ----------------------------------------------------------------------------

static const float WaterHdTau = 2.0 * PI;

// Engine addition: a 256x256 tiling texture of random bytes, four independent values per texel, that the engine
// builds once and binds as WaterHdNoise. Without it (an engine that doesn't bind it) every read is 0: no swell
// bends, caustics, sparkles or foam wobble.
texture WaterHdNoise;
sampler WaterHdNoiseSampler = sampler_state
{
    Texture   = <WaterHdNoise>;
    MipFilter = POINT;
    MinFilter = LINEAR;
    MagFilter = LINEAR;
    AddressU  = WRAP;
    AddressV  = WRAP;
};
static const float WaterHdNoiseSize = 256.0;

// Integer positions read texel centres. Fractional positions interpolate the four nearby texels.
float4 WaterHdCellRandom(float2 cell)
{
    return tex2Dlod(WaterHdNoiseSampler, float4((cell + 0.5) * (1.0 / WaterHdNoiseSize), 0.0, 0.0));
}

// Four independent channels of smooth value noise in 0..1 from one filtered read.
float4 WaterHdSmoothNoise(float2 p)
{
    const float2 i = floor(p);
    const float2 f = p - i;
    const float2 u = f * f * (3.0 - 2.0 * f);
    return WaterHdCellRandom(i + u);
}

// A thin caustic line forms where the two noise fields match. Fade it to its mean as it becomes subpixel.
float WaterHdCausticLayer(float2 p, float lineWidth, float footprint)
{
    const float drawn = saturate(lineWidth / footprint - 1.0);
    float layer = WaterHdCausticMean;
    WATER_HD_BRANCH if (drawn > 0.0) {
        const float a = WaterHdSmoothNoise(p).x;
        const float b = WaterHdSmoothNoise(p * 1.37 + float2(5.2, 1.3)).y;
        const float ridge = saturate(1.0 - abs(a - b) * WaterHdCausticSharp);
        layer = lerp(WaterHdCausticMean, ridge * ridge * ridge, drawn);
    }
    return layer;
}

// footprint: world units one pixel covers.
float WaterHdCaustics(float2 position, float footprint)
{
    const float2 p = position * WaterHdCausticScale;
    const float lineWidth = 1.0 / (WaterHdCausticScale * WaterHdCausticSharp);
    const float fineScale = 2.1;
    const float coarse = WaterHdCausticLayer(p, lineWidth, footprint);
    const float fine = WaterHdCausticLayer(p * fineScale + 3.7, lineWidth, fineScale * footprint);
    return coarse * 0.7 + fine * 0.3;
}

// Schlick's Fresnel with plain multiplies (FAF's pow goes through the translator's sign-safe wrapper).
float WaterHdFresnel(float cosine, float f0)
{
    const float m = 1.0 - cosine;
    const float m2 = m * m;
    return f0 + (1.0 - f0) * m2 * m2 * m;
}

// A normal-map texel (FAF's encoding, z up) as a normal, and the slope variance its mip lost (Toksvig:
// 1 / |n| - 1, here as its series in e = 1 - |n|^2, which needs no square root).
float4 WaterHdLayer(float4 texel)
{
    const float3 n = texel.xyz * 2.0 - 1.0;
    const float e = saturate(1.0 - dot(n, n));
    return float4(n, e * (0.5 + 0.375 * e));
}

// One swell wave, in the wind's frame: position is (along the wind, across it), turnCos and turnSin turn the wave
// off the wind. Adds its slope (in that frame, before the shallows calm it) where a pixel can show it, else its
// squared slope to lost. perWave is 1 / (footprint * WaterHdPixelsPerWave).
void WaterHdSwell(inout float2 slopeSum, inout float lost, float2 position, float seconds, float perWave,
                  float wavelength, float slope, float turnCos, float turnSin, float offset, bool small)
{
    const float k = WaterHdTau / wavelength;
    const float drawn = saturate(wavelength * perWave - 1.0);
    lost += slope * slope * (1.0 - drawn);
    // The small waves go below a pixel in far views: skip them there (small is a constant per call).
#ifndef SCFA_D3D9_WATER
    [branch] if (small && drawn <= 0.0) {
        return;
    }
#endif
    const float phase = (k * turnCos) * position.x + (k * turnSin) * position.y
        + (offset - k * WaterHdSwellSpeed * sqrt(wavelength) * seconds);
    float s, c;
    sincos(phase, s, c);
    // A sharpened sine: narrow crests, wide troughs.
    slopeSum += float2(turnCos, turnSin) * (slope * drawn * c * (1.0 + 0.6 * s));
}

// ---- pixel shader -----------------------------------------------------------------------

float4 WaterHdPS( VS_OUTPUT inV,
                  uniform bool alphaTestEnable,
                  uniform int alphaFunc,
                  uniform int alphaRef ) : COLOR
{
    float4 waterTexture = tex2D(UtilitySamplerC, inV.mTexUV);
    const float waterDepth = waterTexture.g;
    const float3 worldPos = ViewPosition - inV.mViewVec;
    const float seconds = Time * 0.1;

    const float viewDistance = length(inV.mViewVec);
    float3 viewVector = inV.mViewVec / max(viewDistance, 1e-6);

    float OneOverW = 1.0 / inV.mScreenPos.w;
    inV.mScreenPos.xyz *= OneOverW;
    float2 screenPos = inV.mScreenPos.xy * ViewportScaleOffset.xy + ViewportScaleOffset.zw;

    float4 backGroundPixels = tex2D(RefractionSampler, screenPos);
    float mask = saturate(backGroundPixels.a * 255);
    // One pixel in view coordinates (-1..1) before the refraction texture's scale and offset.
    const float2 ndcStep = float2(abs(ddx(inV.mScreenPos.x)), abs(ddy(inV.mScreenPos.y)));
    // One pixel of the screen in its 0..1 coordinates.
    const float screenPixel = max(ndcStep.x * abs(ViewportScaleOffset.x), ndcStep.y * abs(ViewportScaleOffset.y));

    // World units one pixel covers here.
    const float2 worldDx = ddx(worldPos.xz);
    const float2 worldDy = ddy(worldPos.xz);
    const float footprint = max(sqrt(max(dot(worldDx, worldDx), dot(worldDy, worldDy))), 1e-4);

    // Both the map's tiled ripples and the crossing swell can repeat across the view while still resolved.
    // Keep the fade tied to the view even when a split view or render scaling uses only part of the refraction texture.
    const float viewPixel = 0.5 * max(ndcStep.x, ndcStep.y);
    const float span = footprint / max(viewPixel, 1e-6);
    const float waveDetail = 1.0 - smoothstep(WaterHdDetailFull, WaterHdDetailEnd, span);
    const float swellDetail = waveDetail * lerp(0.65, 1.0, waveDetail);
    const float openWater = smoothstep(0.0, WaterHdSwellShallow, waterDepth);

    // The map's four normal layers as gradients, as FAF sums them, plus what their mips averaged away.
    const float4 W0 = tex2D(NormalSampler0, inV.mLayer0);
    const float4 W1 = tex2D(NormalSampler1, inV.mLayer1);
    const float4 W2 = tex2D(NormalSampler2, inV.mLayer2);
    const float4 W3 = tex2D(NormalSampler3, inV.mLayer3);
    const float4 l0 = WaterHdLayer(W0);
    const float4 l1 = WaterHdLayer(W1);
    const float4 l2 = WaterHdLayer(W2);
    const float4 l3 = WaterHdLayer(W3);
    // The layers' mean slope: their summed normal over its summed height, as FAF sums them.
    const float3 layerSum = l0.xyz + l1.xyz + l2.xyz + l3.xyz;
    // Fade the repeating map ripples sooner than the swell, keeping some movement in distant reflections.
    const float ripple = lerp(WaterHdFarRipple, 1.0, waveDetail * waveDetail);
    // Keep some of the map's fine ripples over the shallow shelf.
    const float shoreRipple = lerp(0.50, 1.0, openWater);
    float2 gradient = -layerSum.xy * (WaterHdMapNormalScale * ripple * shoreRipple / max(layerSum.z, 1.0));
    // The highlight can show the same tiles through changes in roughness even on nearly flat water.
    const float mapVariance = (l0.w + l1.w + l2.w + l3.w) * 0.0625;
    float variance = lerp(WaterHdFarVariance, mapVariance, ripple) * WaterHdMapNormalScale;

    // Crest foam as FAF draws it (alpha of the normal layers).
    const float waveCrest = saturate(W0.a + W1.a + W2.a + W3.a - waveCrestThreshold);

    // Swell along the wind.
    const float calm = saturate(waterDepth / WaterHdSwellShallow);
    const float swellAmount = calm * openWater;
    const float4 slopes = WaterHdSwellSlopes;
    float lost = 0.0;
    WATER_HD_BRANCH if (waveDetail > 0.0) {
        // FAF adds normal1Movement to the texture coordinates, so the ripples travel in the opposite direction.
        float2 wind = -normal1Movement;
        wind = (dot(wind, wind) > 1e-8) ? normalize(wind) : float2(0.6, 0.8);
        const float2 across = float2(-wind.y, wind.x);
        const float2 inWind = float2(dot(worldPos.xz, wind), dot(worldPos.xz, across));
        // A shared displacement gently bends the crests. Vary their strength to break up long bands.
        const float4 variation = WaterHdSmoothNoise(inWind / WaterHdSwellCell);
        const float2 wavePos = inWind + (variation.xy - 0.5) * WaterHdSwellWarp;
        const float crestStrength = lerp(0.60, 1.12, variation.z);
        const float perWave = 1.0 / (footprint * WaterHdPixelsPerWave);
        float2 slopeSum = float2(0.0, 0.0);
        // Wavelength, slope, cosine and sine of the turn off the wind (0, 0.20, -0.28, 0.34 rad), phase.
        WaterHdSwell(slopeSum, lost, wavePos, seconds, perWave, 41.0, slopes.x, 1.0, 0.0, 0.0, false);
        WaterHdSwell(slopeSum, lost, wavePos, seconds, perWave, 26.0, slopes.y, 0.980067, 0.198669, 1.7, false);
        WaterHdSwell(slopeSum, lost, wavePos, seconds, perWave, 16.5, slopes.z, 0.961055, -0.276356, 3.4, false);
        WaterHdSwell(slopeSum, lost, wavePos, seconds, perWave, 6.6, slopes.w, 0.942755, 0.333487, 6.8, true);
        gradient += (wind * slopeSum.x + across * slopeSum.y) * (swellAmount * swellDetail * crestStrength);
        lost *= crestStrength * crestStrength;
    }
    // As the swell fades, carry its remaining slope variance into the sun highlight.
    variance += 0.5 * swellAmount * swellAmount * lerp(dot(slopes, slopes), lost, swellDetail);

    float3 N = normalize(float3(-gradient.x, 1.0, -gradient.y));

    float3 R = reflect(-viewVector, N);

    float2 refractionPos = screenPos;
    const float2 bend = sqrt(waterDepth) * refractionScale * N.xz * OneOverW;
    refractionPos -= bend;
    // Where the bend is under a quarter of a pixel (most far water) the bent read would return the straight one.
    float4 refractedPixels = backGroundPixels;
#ifndef SCFA_D3D9_WATER
    [branch] if (dot(bend, bend) > 0.0625 * screenPixel * screenPixel) {
#endif
        refractedPixels = tex2Dlod(RefractionSampler, float4(refractionPos, 0.0, 0.0));
        refractedPixels.rgb = lerp(refractedPixels, backGroundPixels, saturate(refractedPixels.a * 255)).rgb;
#ifndef SCFA_D3D9_WATER
    }
#endif

    // Direction towards the sun (legacy maps point SunDirection down).
    const bool legacySun = SunDirection.y < 0.0;
    const float3 L = legacySun ? -SunDirection : SunDirection;

    // Project both caustic scales onto the same bottom point so their motion follows the surface normal.
    {
        const float shallow = saturate(waterDepth / WaterHdCausticFull)
            * saturate((WaterHdCausticEnd - waterDepth) / (WaterHdCausticEnd - WaterHdCausticFull));
        const float strength = WaterHdCausticGain * shallow * waterTexture.r * saturate(L.y * 3.0);
        // Deep water, shadow and a low sun have none: most of a map's water skips them.
        WATER_HD_BRANCH if (strength > 0.0) {
            const float2 bottom = worldPos.xz + N.xz * (2.0 + 20.0 * waterDepth);
            refractedPixels.rgb *= 1.0 + strength * WaterHdCaustics(bottom, footprint);
        }
    }

    // Preserve FAF's map-authored colour and depth tint.
    const float tint = clamp(waterDepth, waterLerp.x, waterLerp.y);
    refractedPixels.rgb = lerp(refractedPixels.rgb, waterColor, tint);

    float4 unitReflections = tex2D(ReflectionSampler, refractionPos);

    float4 skyReflection = texCUBE(SkySampler, R);
    float3 reflections = lerp(skyReflection.rgb, unitReflections.rgb, saturate(unitReflections.a));

    const float normalViewDot = dot(viewVector, N);
    const float NDotV = saturate(normalViewDot);
    float fresnel = WaterHdFresnel(NDotV, 0.08);
    float skyAmount = (skyreflectionAmount == 1.5) ? 1.0 : skyreflectionAmount;
    const float distant = saturate((viewDistance - WaterHdClearNear) / (WaterHdClearFar - WaterHdClearNear));
    const float shoreReflection = smoothstep(0.0, WaterHdShoreReflectionFade, waterDepth);
    float3 water = lerp(refractedPixels.rgb, reflections,
        saturate(fresnel * skyAmount) * lerp(WaterHdClearReflection, 1.0, distant) * shoreReflection);

    // Fade the extra light and shade in the shallows and as the view pulls back.
    const float2 sunFlat = normalize(L.xz + float2(1e-4, 0.0));
    water *= 1.0 + WaterHdRelief * dot(N.xz, sunFlat) * saturate(waterDepth / 0.1) * waveDetail;

    // The sun: GGX whose roughness carries the slope variance the pixel can't show.
    const float baseRoughness = legacySun ? sqrt(2.0 / (SunShininess + 2.0)) * WaterHdLegacyRoughnessScale
                                          : 1.0 / max(SunShininess, 1.0);
    const float roughness = sqrt(baseRoughness * baseRoughness + 2.0 * variance);
    const float3 H = normalize(viewVector + L);
    const float NDotL = saturate(dot(N, L));
    const float sunFresnel = WaterHdFresnel(saturate(dot(H, viewVector)), 0.02);
    const float sunVisible = waterTexture.r * (1.0 - saturate(unitReflections.a * 4.0)) * step(0.0, L.y);
    float sunIntensity = 0.0;
    WATER_HD_BRANCH if (NDotL > 0.0 && sunVisible > 0.0) {
        const float nDotV = abs(normalViewDot) + 0.001;
        const float D = NormalDistribution(N, H, roughness);
        const float G = GeometrySmith(N, nDotV, L, roughness);
        sunIntensity = (PI * D * G * sunFresnel / (4.0 * nDotV * NDotL + 0.0001)) * NDotL;
        sunIntensity *= legacySun ? WaterHdLegacySunGain : WaterHdSunGain;
    }

    // Sparkles: in each cell a small facet whose tilt turns over time flashes when it mirrors the sun. Worked in
    // slopes: a facet mirrors the sun when its slope is -H.xz / H.y, and near that a slope miss d turns the facet by
    // about |d| * H.y^2 radians. Facets lean at most WaterHdSparkleSlope off the wave, so a pixel whose wave slope
    // misses by more than that plus the tolerance can't flash and skips the cell hash.
    // A glint is a spot 0.4 cells across (`spot` below), far smaller than its cell: drawn in full while it is at least
    // four pixels wide and gone at two, as a smaller one is a single bright pixel that flickers as the camera moves.
    const float sparkleDrawn = saturate(WaterHdSparkleCell * 0.4 / (footprint * 2.0) - 1.0);
    const float hy = max(H.y, 0.05);
    const float2 mirrorSlope = -H.xz / hy;
    const float2 miss = gradient - mirrorSlope;
    const float reach = WaterHdSparkleSlope + WaterHdSparkleTolerance / (hy * hy);
    WATER_HD_BRANCH if (sparkleDrawn > 0.0 && L.y > 0.0 && sunVisible > 0.0 && dot(miss, miss) < reach * reach) {
        const float2 q = worldPos.xz / WaterHdSparkleCell;
        const float2 cell = floor(q);
        const float2 inCell = q - cell;
        const float4 random = WaterHdCellRandom(cell);
        const float2 r0 = random.xy;
        const float2 r1 = random.zw;
        const float2 fromCentre = inCell - (0.2 + 0.6 * r0);
        const float spot = saturate(1.0 - length(fromCentre) * 5.0);
        const float turn = r1.x * WaterHdTau + seconds * WaterHdSparkleSpin * (0.5 + r1.y);
        float ts, tc;
        sincos(turn, ts, tc);
        const float2 facetMiss = miss + WaterHdSparkleSlope * sqrt(r1.y) * float2(tc, ts);
        const float angle2 = dot(facetMiss, facetMiss) * (hy * hy * hy * hy);
        const float aligned = saturate(1.0 - angle2 / (WaterHdSparkleTolerance * WaterHdSparkleTolerance));
        sunIntensity += WaterHdSparkleGain * sunFresnel * 50.0 * aligned * aligned * spot * spot * sparkleDrawn;
    }
    if (legacySun) {
        // Roll off both the broad reflection and individual glints toward the stock Phong peak.
        const float knee = 0.5 * WaterHdFresnel(NDotV, 0.06);
        const float excess = max(sunIntensity - knee, 0.0);
        sunIntensity -= excess * excess / (knee + excess);
    }
    water += SunColor * (sunIntensity * sunVisible * shoreReflection * lerp(WaterHdShoreSun, 1.0, openWater));

    // FAF's crest foam.
    water = lerp(water, waveCrestColor, (1 - waterTexture.a) * (1 - waterTexture.b) * waveCrest);

    // Foam: a thin line along the waterline that runs up and back, a little irregular along the shore. Only the
    // shallowest water can have it.
    WATER_HD_BRANCH if (waterDepth < WaterHdFoamDepth + WaterHdFoamSwash + WaterHdFoamWidth && waterTexture.a < 1.0) {
        const float wobble = WaterHdSmoothNoise(worldPos.xz * 0.25).z;
        const float edge = WaterHdFoamDepth + WaterHdFoamSwash * sin(WaterHdTau * (seconds * WaterHdFoamSpeed + wobble));
        const float foam = saturate(1.0 - abs(waterDepth - edge) / WaterHdFoamWidth)
            * (0.6 + 0.4 * WaterHdSmoothNoise(worldPos.xz * 1.1 + seconds * 0.15).w) * (1 - waterTexture.a);
        const float lit = 0.55 + 0.45 * waterTexture.r;
        water = lerp(water, waveCrestColor * lit, foam * foam * WaterHdFoamGain);
    }

    // Soft waterline: the surface fades in over the first bit of depth, showing the ground under it.
    const float surface = saturate(waterDepth / WaterHdShoreFade);
    water = lerp(backGroundPixels.rgb, water, surface);

    float4 returnPixels;
    returnPixels.rgb = water;
    returnPixels.a = 1 - mask;
    return returnPixels;
}

#ifdef SCFA_D3D9_WATER
// Keep all three shipped techniques intact, including the original vs_1_1 / ps_2_a pair.
// Both shaders of the detail pass must use model 3 on Direct3D 9.
technique TWaterDetail
{
    pass P0
    {
        AlphaState( AlphaBlend_Disable_Write_RGB )
        DepthState( Depth_Enable_LessEqual_Write_None )
        RasterizerState( Rasterizer_Cull_CW )
        AlphaTestEnable = true;
        AlphaRef = 0x00;
        AlphaFunc = NotEqual;
        VertexShader = compile vs_3_0 WaterVS();
        PixelShader = compile ps_3_0 WaterHdPS(true, d3d_NotEqual, 0);
    }
}
#else
// FAF's high-fidelity water pass draws through this (the engine points it here when it appends the file).
float WaterHdEnabled = 0;

float4 WaterHdSelectPS( VS_OUTPUT inV,
                        uniform bool alphaTestEnable,
                        uniform int alphaFunc,
                        uniform int alphaRef ) : COLOR
{
    if (WaterHdEnabled > 0.5) {
        return WaterHdPS(inV, alphaTestEnable, alphaFunc, alphaRef);
    }
    return HighFidelityPS(inV, alphaTestEnable, alphaFunc, alphaRef);
}
#endif

#undef WATER_HD_BRANCH

#endif
