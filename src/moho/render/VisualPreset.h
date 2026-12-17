// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation (issue #553): the visual presets of Options > Video and the class of the graphics
// card.
//
// The engine decides what a new profile starts with: Balanced on every graphics card, as close to the shipped look as
// it can be, with only what makes that look cleaner without changing it. Enhanced, the defaults each feature
// registers, is the player's choice. Original turns every addition off. The class of the card (a weak one shares the
// system's memory or has less than 2.5 GiB of its own; a computer with a battery is a laptop) still decides the other
// starting options (DeviceClass.cpp).
//
// This file holds only the decisions, with no device and no Lua, so tests can check them on any platform. The render
// feature registry (RenderFeatures.cpp) applies them to its entries and hands the results to the options screen.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace moho::render
{
  enum class VisualPreset : int
  {
    Original = 0,
    Balanced,
    Enhanced,
    Custom,
  };

  // The state key of each preset in the profile ("original", "balanced", "enhanced", "custom").
  [[nodiscard]] const char* VisualPresetKey(VisualPreset preset) noexcept;

  // What the engine knows about the graphics card the device runs on.
  struct GpuFacts
  {
    bool known = false;                     // false until a device reported its runtime info
    bool integrated = false;                // shares the system's memory (DeviceRuntimeInfo::integratedGpu)
    std::uint64_t dedicatedVideoMemory = 0; // bytes; 0 when the API can't say
    bool battery = false;                   // the computer has a system battery: a laptop (platform/Power.h)
    bool tracesRays = false;                // it has the hardware, used or not
  };

  struct GpuVerdict
  {
    bool lowPower = false;
    std::string reason; // why: "integrated", "battery", "1024 MiB of video memory", "ren_LowPowerGpu", "" if strong
  };

  // A card with less of its own memory than this counts as weak: the 2 GB cards report a little under 2048 MiB, the
  // 3 GB ones stay above.
  inline constexpr std::uint64_t kLowPowerDedicatedMemory = 5ULL * 512ULL * 1024ULL * 1024ULL;

  // `forced` is ren_LowPowerGpu: -1 decides from `facts`, 0 never weak, 1 always weak. An unknown card is not weak.
  [[nodiscard]] GpuVerdict ClassifyGpu(const GpuFacts& facts, int forced);

  // The state key preset `preset` gives the feature `featureKey`, or nullptr when the preset leaves the feature at its
  // registered default (Enhanced always does, and so does every preset for a feature not in the presets' table).
  [[nodiscard]] const char* PresetStateKey(std::string_view featureKey, VisualPreset preset) noexcept;

  // Whether a preset sets the feature at all.
  [[nodiscard]] bool InVisualPresets(std::string_view featureKey) noexcept;

  // The features the presets set, by index (for the registry's consistency test).
  [[nodiscard]] std::size_t VisualPresetFeatureCount() noexcept;
  [[nodiscard]] std::string_view VisualPresetFeatureKey(std::size_t index) noexcept;

  // One feature as the preset match sees it: the key it holds now and the key each preset would give it.
  struct PresetMatchEntry
  {
    std::string held;     // the state key the profile holds, or the default it will get
    std::string original; // the state key of each preset, as the API offers it
    std::string balanced;
    std::string enhanced;
  };

  // The first preset, in the order Enhanced, Balanced, Original, whose keys all equal the held ones; Custom when none
  // does. No entries match Enhanced.
  [[nodiscard]] VisualPreset MatchVisualPreset(const PresetMatchEntry* entries, std::size_t count);
} // namespace moho::render
