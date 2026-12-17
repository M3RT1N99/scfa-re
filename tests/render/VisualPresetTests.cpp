// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// The engine's decisions behind Options > Video's Visual preset (src/moho/render/VisualPreset.cpp, issue #553): which
// graphics cards count as weak, which state each preset gives a feature, and which preset a profile's values match.
// No device and no Lua.

#include <string>
#include <gtest/gtest.h>

#include "moho/render/VisualPreset.h"

using moho::render::ClassifyGpu;
using moho::render::GpuFacts;
using moho::render::InVisualPresets;
using moho::render::kLowPowerDedicatedMemory;
using moho::render::MatchVisualPreset;
using moho::render::PresetMatchEntry;
using moho::render::PresetStateKey;
using moho::render::VisualPreset;
using moho::render::VisualPresetKey;

namespace
{
  constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;

  GpuFacts Card(
    const bool integrated,
    const std::uint64_t memoryMiB
  )
  {
    GpuFacts facts;
    facts.known = true;
    facts.integrated = integrated;
    facts.dedicatedVideoMemory = memoryMiB * kMiB;
    return facts;
  }

  TEST(
    VisualPreset,
    AnIntegratedGpuIsWeakWhateverItsMemory
  )
  {
    // Intel reports 128 MiB of its own; an AMD APU can carve out several GiB.
    EXPECT_TRUE(ClassifyGpu(Card(true, 128), -1).lowPower);
    EXPECT_TRUE(ClassifyGpu(Card(true, 4096), -1).lowPower);
    EXPECT_EQ(ClassifyGpu(Card(true, 4096), -1).reason, "integrated");
  }

  TEST(
    VisualPreset,
    ADiscreteCardIsWeakBelowTwoAndAHalfGiB
  )
  {
    EXPECT_TRUE(ClassifyGpu(Card(false, 2010), -1).lowPower); // a 2 GB card
    EXPECT_EQ(ClassifyGpu(Card(false, 2010), -1).reason, "2010 MiB of video memory");
    EXPECT_TRUE(ClassifyGpu(Card(false, 2559), -1).lowPower);
    EXPECT_FALSE(ClassifyGpu(Card(false, 2560), -1).lowPower); // the line itself
    EXPECT_FALSE(ClassifyGpu(Card(false, 3072), -1).lowPower); // a 3 GB card
    EXPECT_FALSE(ClassifyGpu(Card(false, 8192), -1).lowPower);
    EXPECT_EQ(ClassifyGpu(Card(false, 8192), -1).reason, "");
    EXPECT_EQ(kLowPowerDedicatedMemory, 2560ULL * kMiB);
  }

  TEST(
    VisualPreset,
    AnUnknownCardOrUnknownMemoryIsNotWeak
  )
  {
    EXPECT_FALSE(ClassifyGpu(GpuFacts{}, -1).lowPower);     // no device answered yet
    EXPECT_FALSE(ClassifyGpu(Card(false, 0), -1).lowPower); // the API couldn't say (Direct3D 9 without DXGI)
  }

  TEST(
    VisualPreset,
    ALaptopIsWeakWhateverItsCard
  )
  {
    GpuFacts laptop = Card(false, 8192); // a laptop's discrete card with 8 GiB of its own memory
    laptop.battery = true;
    EXPECT_TRUE(ClassifyGpu(laptop, -1).lowPower);
    EXPECT_EQ(ClassifyGpu(laptop, -1).reason, "battery");
    EXPECT_FALSE(ClassifyGpu(laptop, 0).lowPower); // ren_LowPowerGpu 0: a strong laptop starts on Enhanced
    GpuFacts unknown;                              // no device answered yet: the battery alone doesn't decide
    unknown.battery = true;
    EXPECT_FALSE(ClassifyGpu(unknown, -1).lowPower);
  }

  TEST(
    VisualPreset,
    TheSwitchForcesEitherAnswer
  )
  {
    EXPECT_TRUE(ClassifyGpu(Card(false, 16384), 1).lowPower);
    EXPECT_FALSE(ClassifyGpu(Card(true, 128), 0).lowPower);
    EXPECT_TRUE(ClassifyGpu(GpuFacts{}, 1).lowPower);
    EXPECT_EQ(ClassifyGpu(Card(true, 128), 0).reason, "ren_LowPowerGpu");
  }

  TEST(
    VisualPreset,
    BalancedTurnsOffTheCostlyAdditionsAndKeepsTheCheapOnes
  )
  {
    for (const char* const costly :
         {"ambient_occlusion",
          "grade_on",
          "water_caustics",
          "water_sim",
          "water_reflections",
          "water_detail",
          "shadow_cascades",
          "taa",
          "atmosphere",
          "bloom_wide_level"}) {
      ASSERT_NE(PresetStateKey(costly, VisualPreset::Balanced), nullptr) << costly;
      EXPECT_STREQ(PresetStateKey(costly, VisualPreset::Balanced), "0") << costly;
    }
    EXPECT_STREQ(PresetStateKey("soft_particles", VisualPreset::Balanced), "off");
    EXPECT_STREQ(PresetStateKey("dynlights_quality", VisualPreset::Balanced), "off");
    EXPECT_STREQ(PresetStateKey("fxaa_on", VisualPreset::Balanced), "1");
    EXPECT_STREQ(PresetStateKey("texture_anisotropy", VisualPreset::Balanced), "1");
    EXPECT_STREQ(PresetStateKey("water_quality", VisualPreset::Balanced), "1");
    EXPECT_STREQ(PresetStateKey("shadow_filtering", VisualPreset::Balanced), "low");
  }

  TEST(
    VisualPreset,
    OriginalTurnsEveryAdditionOff
  )
  {
    EXPECT_STREQ(PresetStateKey("water_quality", VisualPreset::Original), "0");
    EXPECT_STREQ(PresetStateKey("shadow_filtering", VisualPreset::Original), "off");
    EXPECT_STREQ(PresetStateKey("fxaa_on", VisualPreset::Original), "0");
    EXPECT_STREQ(PresetStateKey("grade_on", VisualPreset::Original), "0");
    EXPECT_STREQ(PresetStateKey("texture_anisotropy", VisualPreset::Original), "0");
  }

  TEST(
    VisualPreset,
    EnhancedAndUnlistedFeaturesKeepTheirRegisteredDefault
  )
  {
    EXPECT_EQ(PresetStateKey("water_sim", VisualPreset::Enhanced), nullptr);
    EXPECT_EQ(PresetStateKey("render_scale", VisualPreset::Balanced), nullptr); // not a look, a speed trade
    EXPECT_FALSE(InVisualPresets("render_scale"));
    EXPECT_FALSE(InVisualPresets("fps_limit"));
    EXPECT_TRUE(InVisualPresets("water_sim"));
  }

  TEST(
    VisualPreset,
    APresetKeyIsWhatTheProfileStores
  )
  {
    EXPECT_STREQ(VisualPresetKey(VisualPreset::Original), "original");
    EXPECT_STREQ(VisualPresetKey(VisualPreset::Balanced), "balanced");
    EXPECT_STREQ(VisualPresetKey(VisualPreset::Enhanced), "enhanced");
    EXPECT_STREQ(VisualPresetKey(VisualPreset::Custom), "custom");
  }

  PresetMatchEntry Entry(
    const char* held,
    const char* original,
    const char* balanced,
    const char* enhanced
  )
  {
    return PresetMatchEntry{held, original, balanced, enhanced};
  }

  TEST(
    VisualPreset,
    AProfileMatchesThePresetAllItsValuesEqual
  )
  {
    const PresetMatchEntry enhanced[] = {Entry("1", "0", "0", "1"), Entry("2", "0", "1", "2")};
    EXPECT_EQ(MatchVisualPreset(enhanced, 2), VisualPreset::Enhanced);
    const PresetMatchEntry balanced[] = {Entry("0", "0", "0", "1"), Entry("1", "0", "1", "2")};
    EXPECT_EQ(MatchVisualPreset(balanced, 2), VisualPreset::Balanced);
    const PresetMatchEntry original[] = {Entry("0", "0", "0", "1"), Entry("0", "0", "1", "2")};
    EXPECT_EQ(MatchVisualPreset(original, 2), VisualPreset::Original);
  }

  TEST(
    VisualPreset,
    AProfileChangedByHandIsCustom
  )
  {
    // water simulation on as in Enhanced, texture filtering at Balanced's level
    const PresetMatchEntry mixed[] = {Entry("1", "0", "0", "1"), Entry("1", "0", "1", "2")};
    EXPECT_EQ(MatchVisualPreset(mixed, 2), VisualPreset::Custom);
    // a level no preset gives
    const PresetMatchEntry other[] = {Entry("3", "0", "1", "2")};
    EXPECT_EQ(MatchVisualPreset(other, 1), VisualPreset::Custom);
  }

  TEST(
    VisualPreset,
    WherePresetsAgreeEnhancedWinsThenBalanced
  )
  {
    // On an API whose only listed feature has the same key in every preset, the profile is Enhanced.
    const PresetMatchEntry same[] = {Entry("low", "off", "low", "low")};
    EXPECT_EQ(MatchVisualPreset(same, 1), VisualPreset::Enhanced);
    const PresetMatchEntry offBoth[] = {Entry("off", "off", "off", "low")};
    EXPECT_EQ(MatchVisualPreset(offBoth, 1), VisualPreset::Balanced);
    EXPECT_EQ(MatchVisualPreset(nullptr, 0), VisualPreset::Enhanced);
  }
} // namespace
