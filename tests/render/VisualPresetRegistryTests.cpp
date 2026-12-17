// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// The Visual preset against the render feature registry the engine builds (issue #553): every feature the presets'
// table names is registered, each preset gives it a state it has, and Balanced and Original really move the costly
// features off their Enhanced default. The same for what each class of device starts on (issue #666). Linked with the
// engine, so the registrations are the shipped ones.

#include <string>
#include <gtest/gtest.h>

#include "moho/render/DeviceClass.h"
#include "moho/render/RenderFeatures.h"

using moho::render::Api;
using moho::render::DeviceClass;
using moho::render::FeaturePresetLevel;
using moho::render::FindFeature;
using moho::render::PresetStateKey;
using moho::render::StartingStateKey;
using moho::render::Supported;
using moho::render::VisualPreset;
using moho::render::VisualPresetFeatureCount;
using moho::render::VisualPresetFeatureKey;

namespace
{
  TEST(
    VisualPresetRegistry,
    EveryTableEntryIsARegisteredFeatureWithThatState
  )
  {
    ASSERT_GT(VisualPresetFeatureCount(), 0U);
    for (std::size_t i = 0; i < VisualPresetFeatureCount(); ++i) {
      const std::string key(VisualPresetFeatureKey(i));
      const moho::render::Feature* const feature = FindFeature(key);
      ASSERT_NE(feature, nullptr) << key;
      for (const VisualPreset preset : {VisualPreset::Original, VisualPreset::Balanced}) {
        const char* const want = PresetStateKey(key, preset);
        ASSERT_NE(want, nullptr) << key;
        bool found = false;
        for (const moho::render::FeatureState& state : feature->states) {
          found = found || state.key == want;
        }
        EXPECT_TRUE(found) << key << " has no state " << want;
      }
    }
  }

  TEST(
    VisualPresetRegistry,
    BalancedMovesTheCostlyFeaturesOffTheirDefaultOnDirect3D12
  )
  {
    for (const char* const key :
         {"ambient_occlusion",
          "grade_on",
          "water_caustics",
          "water_sim",
          "water_reflections",
          "water_detail",
          "shadow_cascades",
          "soft_particles"}) {
      const moho::render::Feature* const feature = FindFeature(key);
      ASSERT_NE(feature, nullptr) << key;
      ASSERT_TRUE(Supported(*feature, Api::D3D12)) << key;
      const int enhanced = FeaturePresetLevel(*feature, Api::D3D12, VisualPreset::Enhanced);
      const int balanced = FeaturePresetLevel(*feature, Api::D3D12, VisualPreset::Balanced);
      EXPECT_NE(enhanced, balanced) << key;
      EXPECT_EQ(feature->states[static_cast<std::size_t>(balanced)].key, PresetStateKey(key, VisualPreset::Balanced))
        << key;
    }
  }

  TEST(
    VisualPresetRegistry,
    Direct3D9WaterDetailFollowsTheVisualPreset
  )
  {
    const auto* const detail = FindFeature("water_detail");
    ASSERT_NE(detail, nullptr);
    ASSERT_TRUE(Supported(*detail, Api::D3D9));
    EXPECT_FALSE(Supported(*detail, Api::D3D11));
    for (const auto preset : {VisualPreset::Original, VisualPreset::Balanced, VisualPreset::Enhanced}) {
      const auto level = FeaturePresetLevel(*detail, Api::D3D9, preset);
      ASSERT_LT(static_cast<std::size_t>(level), detail->states.size());
      EXPECT_EQ(detail->states[static_cast<std::size_t>(level)].key, preset == VisualPreset::Enhanced ? "1" : "0");
    }
  }

  // A key no state has would quietly leave the registered default, on a Low device the unlimited one.
  TEST(
    VisualPresetRegistry,
    EveryClassStartsOnAStateTheFeatureHas
  )
  {
    for (const char* const key : {"render_scale", "fps_limit"}) {
      const moho::render::Feature* const feature = FindFeature(key);
      ASSERT_NE(feature, nullptr) << key;
      const std::string& registered = feature->states[static_cast<std::size_t>(feature->defaultLevel)].key;
      EXPECT_EQ(registered, StartingStateKey(key, DeviceClass::High)) << key;
      EXPECT_EQ(registered, StartingStateKey(key, DeviceClass::Medium)) << key;
      const char* const low = StartingStateKey(key, DeviceClass::Low);
      bool found = false;
      for (const moho::render::FeatureState& state : feature->states) {
        found = found || state.key == low;
      }
      EXPECT_TRUE(found) << key << " has no state " << low;
    }
  }

  TEST(
    VisualPresetRegistry,
    ThePresetEntryAndTheWaterSimulationAreListed
  )
  {
    const moho::render::Feature* const preset = FindFeature("scfa_visual_preset");
    ASSERT_NE(preset, nullptr);
    EXPECT_TRUE(preset->visualPreset);
    EXPECT_TRUE(preset->console.empty());
    const moho::render::Feature* const waterSim = FindFeature("water_sim");
    ASSERT_NE(waterSim, nullptr);
    EXPECT_EQ(waterSim->console, "ren_WaterSim");
    EXPECT_FALSE(Supported(*waterSim, Api::D3D9));
    EXPECT_TRUE(Supported(*waterSim, Api::Vulkan));
  }
} // namespace
