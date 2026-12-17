// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (issue #553): the Visual preset entry of Options > Video, and the water and
// shadow entries that were Lua blocks of data/scfa/lua/options/options.lua, in the render feature registry
// (RenderFeatures.h). As registry entries their defaults are the engine's: the starting preset for the graphics
// card (VisualPreset.h).
//
// The moved entries keep their option keys and number keys, so saved profiles still select the same state; the
// state's `value` is what the console variable takes (ren_WaterCaustics is a strength, not the index of the state).

#include "moho/render/RenderFeatures.h"

namespace moho::render
{
  namespace
  {
    void SupportOn(
      Feature& feature,
      const bool d3d9,
      const bool d3d11,
      const bool d3d12,
      const bool vulkan,
      const char* const reasonWhenNot
    )
    {
      const auto set = [&](const Api api, const bool supported) {
        ApiSupport& support = feature.apis[static_cast<int>(api)];
        support.supported = supported;
        if (!supported) {
          support.reason = reasonWhenNot;
        }
      };
      feature.apis[static_cast<int>(Api::D3D10)].reason = "the Direct3D 10 renderer does not start";
      set(Api::D3D9, d3d9);
      set(Api::D3D11, d3d11);
      set(Api::D3D12, d3d12);
      set(Api::Vulkan, vulkan);
    }

    const bool gRegistered = [] {
      {
        Feature feature;
        feature.key = "scfa_visual_preset";
        feature.title = "Visual preset";
        feature.tip = "Sets this engine's graphics additions together. Original: the shipped look, every addition "
                      "off. Balanced: the shipped look made cleaner (anti-aliasing, sharpening, texture filtering, "
                      "filtered shadows, light water reflections); the game starts on it. Enhanced: all of them at "
                      "their defaults. Custom: changed one by one.";
        feature.after = "graphics_api";
        feature.visualPreset = true;
        feature.states = {
          {"Original (shipped look)", "original"},
          {"Balanced", "balanced"},
          {"Enhanced", "enhanced"},
          {"Custom", "custom"}
        };
        feature.defaultLevel = 2;
        SupportOn(feature, true, true, true, true, "");
        RegisterFeature(feature);
      }
      {
        Feature feature;
        feature.key = "water_quality";
        feature.title = "Water Quality";
        feature.tip = "Reflection and refraction of the water. Low draws the mirrored units at half the screen size "
                      "and filters their lookup, Medium also filters the refraction and softens the shoreline, High "
                      "draws the reflection at 1.5 times the screen size. Changes apply at once. Off is the shipped "
                      "look.";
        feature.console = "ren_WaterQuality";
        feature.after = "texture_anisotropy";
        feature.numericKeys = true;
        feature.states = {
          {"Off (shipped)", "0", "0"}, {"Low (half size)", "1", "1"}, {"Medium", "2", "2"}, {"High (1.5x)", "3", "3"}
        };
        feature.defaultLevel = 1;
        SupportOn(feature, false, true, true, true, "Direct3D 9 draws the shipped water");
        RegisterFeature(feature);
      }
      {
        Feature feature;
        feature.key = "water_reflections";
        feature.title = "Water Reflections";
        feature.tip = "Seen from a low camera, the water reflects the terrain, buildings and units around it "
                      "(screen-space reflections), not only the sky and the mirrored units. Changes apply at once.";
        feature.console = "ren_WaterSSR";
        feature.after = "water_quality";
        feature.numericKeys = true;
        feature.states = {{"<LOC _Off>", "0", "0"}, {"<LOC _On>", "1", "1"}};
        feature.defaultLevel = 1;
        SupportOn(feature, false, true, true, true, "Direct3D 9 draws the shipped water");
        RegisterFeature(feature);
      }
      {
        Feature feature;
        feature.key = "water_caustics";
        feature.title = "Water Caustics";
        feature.tip = "Moving light patterns on the sea bed seen through shallow water. They follow the wave "
                      "simulation. Changes apply at once.";
        feature.console = "ren_WaterCaustics";
        feature.after = "water_reflections";
        feature.numericKeys = true;
        feature.states = {
          {"<LOC _Off>", "0", "0"}, {"<LOC _Low>", "1", "25"}, {"<LOC _Medium>", "2", "50"}, {"<LOC _High>", "3", "100"}
        };
        feature.defaultLevel = 2;
        SupportOn(feature, false, true, true, true, "Direct3D 9 draws the shipped water");
        RegisterFeature(feature);
      }
      {
        Feature feature;
        feature.key = "water_sim";
        feature.title = "Water Simulation";
        feature.tip = "Water that moves: ships leave wakes, shells and wrecks splash, wind and shore waves, foam. A "
                      "wave simulation on the graphics card, run every frame. Off is the shipped water and is lighter "
                      "on laptops and integrated graphics. Fully applies at the next map load.";
        feature.console = "ren_WaterSim";
        feature.after = "water_caustics";
        feature.numericKeys = true;
        feature.states = {{"<LOC _On>", "1", "1"}, {"<LOC _Off>", "0", "0"}};
        feature.defaultLevel = 0;
        SupportOn(feature, false, true, true, true, "Direct3D 9 draws the shipped water");
        RegisterFeature(feature);
      }
      {
        Feature feature;
        feature.key = "water_detail";
        feature.title = "Detailed water";
        feature.tip = "Direct3D 9, 12 and Vulkan, high fidelity: rolling waves, a sun path and sparkles on the water, "
                      "clear shallows and foam at the shore.";
        feature.console = "ren_WaterDetail";
        feature.after = "atmosphere";
        feature.numericKeys = true;
        feature.states = {{"<LOC _On>", "1", "1"}, {"<LOC _Off>", "0", "0"}};
        feature.defaultLevel = 0;
        SupportOn(feature, true, false, true, true, "needs Direct3D 9, 12 or Vulkan");
        RegisterFeature(feature);
      }
      {
        Feature feature;
        feature.key = "shadow_cascades";
        feature.title = "Sharper near shadows";
        feature.tip = "Extra shadow detail close to the camera when it is tilted.";
        feature.console = "ren_ShadowCascades";
        feature.after = "shadow_resolution";
        feature.numericKeys = true;
        feature.states = {{"<LOC _On>", "3", "3"}, {"<LOC _Off>", "0", "0"}};
        feature.defaultLevel = 0;
        SupportOn(feature, false, false, true, true, "needs Direct3D 12 or Vulkan");
        RegisterFeature(feature);
      }
      return true;
    }();
  } // namespace
} // namespace moho::render
