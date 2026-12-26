// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <string>
#include <vector>

#include "scfa/gal/DeviceContext.hpp"
#include "moho/render/VisualPreset.h"

// Added in our engine implementation: the registry of renderer features (docs/graphics/RENDERER_BACKENDS.md, "Render
// features").
//
// Every visual feature the engine adds on top of the shipped renderer (dynamic lights, post-process anti-aliasing,
// ambient occlusion, large-particle quality, ...) is registered here once, with what each render API can do with it.
// The registry does three things:
//   - the Options > Video entry of the feature is built from it (data/scfa/lua/options/options.lua asks the engine
//   for the features of
//     the active API through the Lua function GetRenderFeatures), so a feature appears only on the APIs that support
//     it, with the levels and the default that API supports;
//   - the engine asks it for the level the player chose (FeatureLevel) instead of reading a command-line switch and a
//   console variable of its own;
//   - the support table is the one place that says why an API does not get a feature (shown as the tip's last line and
//   in the docs).
//
// The level of a feature is the index of the chosen state (0 = off). It is stored in the profile as the *key string* of
// the state, like the Graphics API option, so a profile survives a reordered list.
namespace moho::render
{
  enum class Api : int
  {
    D3D9 = 0,
    D3D10,
    D3D11,
    D3D12,
    Vulkan,
    Count
  };

  [[nodiscard]] Api ApiFromDevice(scfa::gal::DeviceApi api) noexcept;
  [[nodiscard]] const char* ApiName(Api api) noexcept; // "d3d11", "d3d12", ... (the values of the graphics_api option)

  struct FeatureState
  {
    std::string text;    // what the Options screen shows
    std::string key;     // stored in the profile
    std::string value{}; // what is sent to the console variable when the state is chosen; empty = the level index
                         /**
                          * @brief Text added to `text` each time the options ask for the states, for what depends on the window or display;
                          * null adds nothing.
                          */
    std::string (*detail)() = nullptr;
  };

  struct ApiSupport
  {
    bool supported = false;
    std::string reason;    // why not (or a remark when supported but limited), shown in the tip
    int maxLevel = -1;     // highest state index this API offers; -1 = all
    int defaultLevel = -1; // the default on this API; -1 = the feature's default
  };

  struct Feature
  {
    std::string key; // the Options entry key and profile option, e.g. "dynlights_quality"
    std::string title;
    std::string tip;
    std::string console;              // console variable that takes the level live ("ren_DynLights"); empty = none
    std::string after;                // key of the entry this one is listed after; empty or absent = after Graphics API
    bool numericKeys = false;         // the state keys are numbers in the profile (0, 1, 2), not strings
    std::vector<FeatureState> states; // index = level
    int defaultLevel = 0;
    // The profile option the feature was stored under before (empty: none). Read when `key` holds nothing, except for
    // the state key `formerKeyDropped`, which then counts as unset: the options screen saved the old default for every
    // player, so that one can't tell a choice from the old default.
    std::string formerKey;
    std::string formerKeyDropped;
    bool needsRestart = false;
    // The feature does something only on a device that traces rays (inline ray queries): the others do not list it
    // (it shows in `unsupported` with that reason), whatever the API.
    bool needsRayTracing = false;
    // The Visual preset entry of Options > Video (VisualPresetFeatures.cpp): no console variable; its default is the
    // preset the profile matches, and the options screen gives the other entries the preset's keys when it changes.
    bool visualPreset = false;
    ApiSupport apis[static_cast<int>(Api::Count)];
    // Called once after the device exists, with the level the player chose, when the feature is supported on the active
    // API.
    void (*apply)(int level) = nullptr;
  };

  void RegisterFeature(const Feature& feature);
  [[nodiscard]] const std::vector<Feature>& Features();
  [[nodiscard]] const Feature* FindFeature(const std::string& key);

  // The API the running device uses; set by the application when it creates the device.
  void SetActiveApi(scfa::gal::DeviceApi api) noexcept;
  [[nodiscard]] Api ActiveApi() noexcept;
  [[nodiscard]] bool
  ActiveApiKnown() noexcept; // false until the device exists (the options module may load before that)

  [[nodiscard]] bool Supported(const Feature& feature, Api api) noexcept;

  // The level the player chose for the feature (profile option, else the API's default), limited to what the API
  // offers; -1 when the feature does not exist or the API does not support it.
  [[nodiscard]] int FeatureLevel(const std::string& key, Api api, bool fromOption = true);

  // The level the Visual preset `preset` gives the feature on `api` (VisualPreset.h): its entry in the presets' table,
  // or the default the feature registers (Enhanced, and any feature the table doesn't list).
  [[nodiscard]] int FeaturePresetLevel(const Feature& feature, Api api, VisualPreset preset);

  // Before the device is created: ren_RayTracing -1 where SetsUpRayTracing says no (a phone, a tablet or
  // /deviceclass), unless it is 1 or -1 already; 0, the default, counts as unset.
  void DecideRayTracing();

  // Calls every supported feature's `apply` with its level. Called once after the device has been created.
  void ApplyStartupSettings();
} // namespace moho::render
