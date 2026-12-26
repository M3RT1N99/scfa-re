// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The Visual preset against the render feature registry the engine builds (issue #553): every feature the presets'
// table names is registered, each preset gives it a state it has, and Balanced and Original really move the costly
// features off their Enhanced default. The same for what each class of device starts on (issue #666). Linked with the
// engine, so the registrations are the shipped ones.

#include <algorithm>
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
      for (const VisualPreset preset : {VisualPreset::Original, VisualPreset::Balanced, VisualPreset::High}) {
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

  // Render resolution's Default is stored and set as -1, which RenderScale.h draws at DefaultRenderShare.
  TEST(
    VisualPresetRegistry,
    ANewProfileOnAComputerSetsTheDefaultRenderResolution
  )
  {
    const moho::render::Feature* const feature = FindFeature("render_scale");
    ASSERT_NE(feature, nullptr);
    const auto state = std::ranges::find(feature->states, std::string("-1"), &moho::render::FeatureState::key);
    ASSERT_NE(state, feature->states.end());
    EXPECT_EQ(state->value, "-1");
    EXPECT_NE(state->detail, nullptr) << "the option does not say which size Default draws";
#if !SCFA_PLATFORM_ANDROID // a phone's screen is its own size, 100 %
    EXPECT_STREQ(StartingStateKey("render_scale", DeviceClass::High), "-1");
#endif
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
      for (const DeviceClass deviceClass : {DeviceClass::Lowest, DeviceClass::Low}) {
        const char* const low = StartingStateKey(key, deviceClass);
        bool found = false;
        for (const moho::render::FeatureState& state : feature->states) {
          found = found || state.key == low;
        }
        EXPECT_TRUE(found) << key << " has no state " << low;
      }
    }
  }

  TEST(
    VisualPresetRegistry,
    FoamAndWakesFollowWaterSimulationAndKeepTheOldLook
  )
  {
    const auto* const sim = FindFeature("water_sim");
    ASSERT_NE(sim, nullptr);
    const auto* const foam = FindFeature("water_sim_foam");
    const auto* const wakes = FindFeature("water_sim_wakes");
    ASSERT_NE(foam, nullptr);
    ASSERT_NE(wakes, nullptr);
    EXPECT_EQ(foam->after, sim->key);
    EXPECT_EQ(wakes->after, foam->key);
    EXPECT_EQ(foam->console, "ren_WaterSimShowFoam");
    EXPECT_EQ(wakes->console, "ren_WaterSimHullWaves");
    for (const auto* feature : {foam, wakes}) {
      ASSERT_TRUE(feature->numericKeys);
      ASSERT_EQ(feature->states.size(), 2U);
      EXPECT_EQ(feature->states[0].key, "1");
      EXPECT_EQ(feature->states[0].value, "1");
      EXPECT_EQ(feature->states[1].key, "0");
      EXPECT_EQ(feature->states[1].value, "0");
      for (const auto api : {Api::D3D9, Api::D3D10, Api::D3D11, Api::D3D12, Api::Vulkan}) {
        EXPECT_EQ(Supported(*feature, api), Supported(*sim, api));
        if (Supported(*sim, api)) {
          for (const auto preset : {VisualPreset::Original, VisualPreset::Balanced, VisualPreset::Enhanced}) {
            EXPECT_EQ(FeaturePresetLevel(*feature, api, preset), 0) << feature->key;
          }
        }
      }
    }
  }

  TEST(
    VisualPresetRegistry,
    HillShadowsAreASwitchOfTheirOwnBesideShadowFiltering
  )
  {
    const auto* const filter = FindFeature("shadow_filtering");
    const auto* const hills = FindFeature("hill_shadows");
    ASSERT_NE(filter, nullptr);
    ASSERT_NE(hills, nullptr);
    EXPECT_EQ(hills->after, filter->key);
    EXPECT_EQ(hills->console, "ren_ShadowHills");
    ASSERT_TRUE(hills->numericKeys);
    ASSERT_EQ(hills->states.size(), 2U);
    EXPECT_EQ(hills->states[0].value, "0");
    EXPECT_EQ(hills->states[1].value, "1");
    // On, as the hills have cast since Shadow Filtering starts at Low; no preset takes the player's choice back.
    EXPECT_EQ(hills->defaultLevel, 1);
    EXPECT_EQ(PresetStateKey("hill_shadows", VisualPreset::Balanced), nullptr);
    for (const auto api : {Api::D3D9, Api::D3D10, Api::D3D11, Api::D3D12, Api::Vulkan}) {
      EXPECT_EQ(Supported(*hills, api), Supported(*filter, api));
    }
    const auto* const occlusion = FindFeature("ambient_occlusion");
    ASSERT_NE(occlusion, nullptr);
    EXPECT_EQ(occlusion->after, hills->key);
  }

  // The exposure row is the player's own: it starts at the map's brightness, and no preset moves it.
  TEST(
    VisualPresetRegistry,
    TheExposureRowStartsAtNormalAndNoPresetSetsIt
  )
  {
    const moho::render::Feature* const exposure = FindFeature("hdr_exposure_level");
    ASSERT_NE(exposure, nullptr);
    EXPECT_EQ(exposure->console, "ren_HdrExposure");
    ASSERT_LT(static_cast<std::size_t>(exposure->defaultLevel), exposure->states.size());
    EXPECT_EQ(exposure->states[static_cast<std::size_t>(exposure->defaultLevel)].value, "1");
    for (std::size_t level = 1; level < exposure->states.size(); ++level) {
      EXPECT_LT(std::stof(exposure->states[level].value), std::stof(exposure->states[level - 1].value));
    }
    for (const auto preset :
         {VisualPreset::Original, VisualPreset::Balanced, VisualPreset::Enhanced, VisualPreset::High}) {
      EXPECT_EQ(PresetStateKey("hdr_exposure_level", preset), nullptr);
    }
    EXPECT_FALSE(Supported(*exposure, Api::D3D9));
    EXPECT_TRUE(Supported(*exposure, Api::D3D12));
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
