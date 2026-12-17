// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (issue #553): see VisualPreset.h.

#include "moho/render/VisualPreset.h"

#include <cstdio>
#include <iterator>

namespace moho::render
{
  namespace
  {
    // The features the presets set, with the state key of Original and of Balanced. Enhanced leaves each at the
    // default it registers for the running API. Balanced stays as close to the shipped look as it can and keeps only
    // what makes that look cleaner without changing it (anti-aliasing, sharpening, 4x texture filtering, the half-size
    // water reflection, shadows that stop at hills); it turns off what changes the look or costs the most: the colour
    // grade, ambient occlusion, the wave simulation, the water's screen-space reflections, caustics and detail, the
    // near shadow cascades, soft particles and the opt-in effects.
    struct PresetChoice
    {
      std::string_view key;
      const char* original;
      const char* balanced;
    };

    constexpr PresetChoice kChoices[] = {
      {"ambient_occlusion", "0", "0"},
      {"water_sim", "0", "0"},
      {"water_quality", "0", "1"},
      {"water_reflections", "0", "0"},
      {"water_caustics", "0", "0"},
      {"water_detail", "0", "0"},
      {"shadow_cascades", "0", "0"},
      {"shadow_filtering", "off", "low"},
      {"fxaa_on", "0", "1"},
      {"sharpen_level", "0", "1"},
      {"grade_on", "0", "0"},
      {"texture_anisotropy", "0", "1"},
      {"soft_particles", "off", "off"},
      {"taa", "0", "0"},
      {"atmosphere", "0", "0"},
      {"bloom_wide_level", "0", "0"},
      {"dynlights_quality", "off", "off"},
      {"ray_water_optin", "0", "0"},
      {"ray_bounce_optin", "0", "0"},
    };

    const PresetChoice* FindChoice(
      const std::string_view key
    ) noexcept
    {
      for (const PresetChoice& choice : kChoices) {
        if (choice.key == key) {
          return &choice;
        }
      }
      return nullptr;
    }
  } // namespace

  const char* VisualPresetKey(
    const VisualPreset preset
  ) noexcept
  {
    switch (preset) {
    case VisualPreset::Original:
      return "original";
    case VisualPreset::Balanced:
      return "balanced";
    case VisualPreset::Enhanced:
      return "enhanced";
    default:
      return "custom";
    }
  }

  GpuVerdict ClassifyGpu(
    const GpuFacts& facts,
    const int forced
  )
  {
    GpuVerdict verdict;
    if (forced >= 0) {
      verdict.lowPower = forced != 0;
      verdict.reason = "ren_LowPowerGpu";
      return verdict;
    }
    if (!facts.known) {
      return verdict;
    }
    if (facts.integrated) {
      verdict.lowPower = true;
      verdict.reason = "integrated";
      return verdict;
    }
    if (facts.battery) {
      verdict.lowPower = true;
      verdict.reason = "battery";
      return verdict;
    }
    if (facts.dedicatedVideoMemory != 0U && facts.dedicatedVideoMemory < kLowPowerDedicatedMemory) {
      char text[64]{};
      std::snprintf(
        text,
        sizeof(text),
        "%llu MiB of video memory",
        static_cast<unsigned long long>(facts.dedicatedVideoMemory >> 20U)
      );
      verdict.lowPower = true;
      verdict.reason = text;
    }
    return verdict;
  }

  const char* PresetStateKey(
    const std::string_view featureKey,
    const VisualPreset preset
  ) noexcept
  {
    const PresetChoice* const choice = FindChoice(featureKey);
    if (choice == nullptr) {
      return nullptr;
    }
    switch (preset) {
    case VisualPreset::Original:
      return choice->original;
    case VisualPreset::Balanced:
      return choice->balanced;
    default:
      return nullptr;
    }
  }

  bool InVisualPresets(
    const std::string_view featureKey
  ) noexcept
  {
    return FindChoice(featureKey) != nullptr;
  }

  std::size_t VisualPresetFeatureCount() noexcept
  {
    return std::size(kChoices);
  }

  std::string_view VisualPresetFeatureKey(
    const std::size_t index
  ) noexcept
  {
    return index < std::size(kChoices) ? kChoices[index].key : std::string_view();
  }

  VisualPreset MatchVisualPreset(
    const PresetMatchEntry* const entries,
    const std::size_t count
  )
  {
    constexpr VisualPreset kOrder[] = {VisualPreset::Enhanced, VisualPreset::Balanced, VisualPreset::Original};
    for (const VisualPreset preset : kOrder) {
      bool all = true;
      for (std::size_t i = 0; i < count && all; ++i) {
        const PresetMatchEntry& entry = entries[i];
        const std::string& want = preset == VisualPreset::Original ? entry.original
          : preset == VisualPreset::Balanced                       ? entry.balanced
                                                                   : entry.enhanced;
        all = entry.held == want;
      }
      if (all) {
        return preset;
      }
    }
    return VisualPreset::Custom;
  }
} // namespace moho::render
