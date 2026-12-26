// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issue #666): see DeviceClass.h.

#include "moho/render/DeviceClass.h"

#include <cstdio>
#include <iterator>

namespace moho::render
{
  namespace
  {
    constexpr const char* kClassKeys[kDeviceClassCount] = {"lowest", "low", "medium", "high"};

    struct StartingOption
    {
      std::string_view option;
      const char* keys[kDeviceClassCount]; // Lowest, Low, Medium, High
    };

    constexpr StartingOption kStartingOptions[] = {
      // A phone's screen has 2.5 to 4.5 million pixels, more than its graphics chip can draw for long: the world is
      // drawn smaller, the interface stays sharp. 0 is Automatic. The other classes start on -1, Default
      // (scfa::gal::DefaultRenderShare): above Full HD the full size costs more than it shows, 8.3 million pixels at
      // 3840x2160 where Default draws 4.7.
      {"render_scale", {"0", "0", "-1", "-1"}},
      // Phones show 90 or 120 pictures a second, which doubles the work, and with it the heat, for nothing in a game
      // of ten steps a second.
      {"fps_limit", {"fps60", "fps60", "off", "off"}},
      // Behind the launcher: a battle is a whole game of its own, and the film is decoded by the processor.
      {"scfa_menu_battle", {"false", "false", "true", "true"}},
      {"mainmenu_bgmovie", {"false", "false", "true", "true"}},
      // What the game's own Low of Fidelity Presets sets; the other classes start on FAF's defaults, its Medium.
      {"fidelity_presets", {"0", "4", "4", "4"}},
      {"fidelity", {"0", "1", "1", "1"}},
      {"shadow_quality", {"0", "1", "1", "1"}},
      {"texture_level", {"2", "1", "1", "1"}},
      {"level_of_detail", {"0", "1", "1", "1"}},
      {"render_skydome", {"0", "1", "1", "1"}},
    };

    struct FormerStart
    {
      std::string_view option;
      DeviceClass deviceClass;
      const char* key;
    };

    // What new profiles started on in an earlier version, where kStartingOptions has another value now. The game writes
    // every option of a new profile down, so such a value is no choice of the player's. Whoever changes a start above
    // adds the old one here: DeviceClassTests.cpp holds what the releases had and fails without it.
    constexpr FormerStart kFormerStarts[] = {
      {"render_scale", DeviceClass::Medium, "100"}, // up to 2026.12.004
      {"render_scale", DeviceClass::High, "100"},
    };

    const StartingOption* FindOption(
      const std::string_view key
    ) noexcept
    {
      for (const StartingOption& option : kStartingOptions) {
        if (option.option == key) {
          return &option;
        }
      }
      return nullptr;
    }
  } // namespace

  const char* DeviceClassKey(
    const DeviceClass deviceClass
  ) noexcept
  {
    return kClassKeys[static_cast<int>(deviceClass)];
  }

  bool DeviceClassFromKey(
    const std::string_view key,
    DeviceClass& deviceClass
  ) noexcept
  {
    for (int index = 0; index < kDeviceClassCount; ++index) {
      if (key == kClassKeys[index]) {
        deviceClass = static_cast<DeviceClass>(index);
        return true;
      }
    }
    return false;
  }

  DeviceVerdict ClassifyDevice(
    const DeviceFacts& device,
    const GpuFacts& gpu,
    const GpuVerdict& gpuVerdict,
    const int forced
  )
  {
    DeviceVerdict verdict;
    if (forced >= 0 && forced < kDeviceClassCount) {
      verdict.deviceClass = static_cast<DeviceClass>(forced);
      verdict.reason = "ren_DeviceClass";
      return verdict;
    }
    if (device.handheld) {
      const bool weak = gpu.known && !gpu.tracesRays;
      verdict.deviceClass = weak ? DeviceClass::Lowest : DeviceClass::Low;
      verdict.reason = weak ? "phone or tablet, no ray tracing hardware" : "phone or tablet";
      return verdict;
    }
    if (!gpuVerdict.lowPower) {
      return verdict;
    }
    verdict.deviceClass = DeviceClass::Medium;
    verdict.reason = gpuVerdict.reason;
    if (gpu.known && gpu.integrated) {
      char text[64]{};
      if (device.processors > 0 && device.processors <= kLowClassProcessors) {
        std::snprintf(text, sizeof(text), "integrated, %d processors", device.processors);
      } else if (device.memory != 0U && device.memory < kLowClassMemory) {
        std::snprintf(
          text, sizeof(text), "integrated, %llu MiB of memory", static_cast<unsigned long long>(device.memory >> 20U)
        );
      }
      if (text[0] != '\0') {
        verdict.deviceClass = DeviceClass::Low;
        verdict.reason = text;
      }
    }
    return verdict;
  }

  DeviceClass ClassOfOlderProfile(
    const DeviceFacts& device,
    const GpuFacts& gpu,
    const GpuVerdict& gpuVerdict
  )
  {
    return device.handheld ? DeviceClass::Medium : ClassifyDevice(device, gpu, gpuVerdict, -1).deviceClass;
  }

  bool SetsUpRayTracing(
    const DeviceClass deviceClass
  ) noexcept
  {
    return deviceClass > DeviceClass::Low;
  }

  VisualPreset StartingPreset(
    const DeviceClass /*deviceClass*/
  ) noexcept
  {
    // Every class starts close to the shipped look; Enhanced is the player's choice (issue #702).
    return VisualPreset::Balanced;
  }

  const char* StartingStateKey(
    const std::string_view option,
    const DeviceClass deviceClass
  ) noexcept
  {
    const StartingOption* const found = FindOption(option);
    return found != nullptr ? found->keys[static_cast<int>(deviceClass)] : nullptr;
  }

  std::size_t StartingOptionCount() noexcept
  {
    return std::size(kStartingOptions);
  }

  std::vector<std::string_view> FormerStartingStateKeys(
    const std::string_view option,
    const DeviceClass deviceClass
  )
  {
    std::vector<std::string_view> keys;
    for (const FormerStart& former : kFormerStarts) {
      if (former.option == option && former.deviceClass == deviceClass) {
        keys.push_back(former.key);
      }
    }
    return keys;
  }

  std::string_view StartingOptionKey(
    const std::size_t index
  ) noexcept
  {
    return index < std::size(kStartingOptions) ? kStartingOptions[index].option : std::string_view();
  }
} // namespace moho::render
