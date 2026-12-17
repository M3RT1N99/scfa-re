// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation (issue #666): the class of the device, and the options a new profile starts on
// in each.
//
// VisualPreset.h judges the graphics card and decides this engine's own graphics additions by it. The class judges the
// whole device and covers the other options too that make a game fast or slow:
//
//   High    every computer the rules below don't name: the Enhanced preset and the game's own defaults.
//   Medium  a weak graphics card or a laptop (GpuVerdict): the Balanced preset and the game's own defaults.
//   Low     a phone or tablet, or integrated graphics beside few processors or little memory: the Balanced preset, at
//           most about 1.5 million pixels of world and 60 frames a second, and nothing moving behind the launcher. A
//           phone gets hot within minutes, and its processor then slows the simulation down as well as the picture.
//
// As VisualPreset.h this file holds only the decisions, with no device and no Lua, so tests can check them on any
// platform. RenderFeatures.cpp reads the device and gives its own entries their defaults; the options screen's hook
// (data/scfa/lua/options/optionslogic.lua) does it for the game's options.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "moho/render/VisualPreset.h"

namespace moho::render
{
  enum class DeviceClass : int
  {
    Low = 0,
    Medium,
    High,
  };
  inline constexpr int kDeviceClassCount = 3;

  // "low", "medium", "high": what the profile remembers and /deviceclass takes.
  [[nodiscard]] const char* DeviceClassKey(DeviceClass deviceClass) noexcept;

  // The class with that key; false, and `deviceClass` untouched, for any other text.
  [[nodiscard]] bool DeviceClassFromKey(std::string_view key, DeviceClass& deviceClass) noexcept;

  // What the engine knows about the device beside its graphics card; 0 where it can't say.
  struct DeviceFacts
  {
    bool handheld = false;    // a phone or a tablet
    int processors = 0;       // logical ones
    std::uint64_t memory = 0; // bytes
  };

  struct DeviceVerdict
  {
    DeviceClass deviceClass = DeviceClass::High;
    // Why: "phone or tablet", "integrated, 4 processors", the GpuVerdict's, "ren_DeviceClass"; empty for High.
    std::string reason;
  };

  // Integrated graphics are in the Low class with this many processors or fewer, or with less memory than this: a
  // computer with 4 GiB. One with 8 has about 6 left when its graphics keep 2 for themselves.
  inline constexpr int kLowClassProcessors = 4;
  inline constexpr std::uint64_t kLowClassMemory = 5ULL * 1024ULL * 1024ULL * 1024ULL;

  // `forced` is ren_DeviceClass: -1 decides from the device, else the class itself (0 to 2).
  [[nodiscard]] DeviceVerdict
  ClassifyDevice(const DeviceFacts& device, const GpuFacts& gpu, const GpuVerdict& gpuVerdict, int forced);

  // The class whose options a profile from before the classes holds. A phone's was filled with what Medium has today,
  // so it moves on to Low. A computer's counts as filled for the computer's own class, so an update changes no
  // computer's settings.
  [[nodiscard]] DeviceClass
  ClassOfOlderProfile(const DeviceFacts& device, const GpuFacts& gpu, const GpuVerdict& gpuVerdict);

  // Whether a device of the class sets ray tracing up where its graphics card can trace (RayTracedShadows.h). The ray
  // code then is in every shadow lookup, with the ray-traced options off as well. The Low class goes without: Samsung's
  // Xclipse 920 can trace, but its driver took 12 to 84 s for each mesh shader with that code, and the shadows cost
  // even a Radeon RX 7900 XTX 1 to 5 ms a frame (docs/RAY_TRACING.md).
  [[nodiscard]] bool SetsUpRayTracing(DeviceClass deviceClass) noexcept;

  // The Visual preset a new profile starts on.
  [[nodiscard]] VisualPreset StartingPreset(DeviceClass deviceClass) noexcept;

  // The state key option `option` starts on in the class, as text ("fps60", "0", "false"), or nullptr for an option
  // whose default is the same on every device. What the Visual presets set isn't here: StartingPreset decides that.
  [[nodiscard]] const char* StartingStateKey(std::string_view option, DeviceClass deviceClass) noexcept;

  // The options StartingStateKey knows, by index.
  [[nodiscard]] std::size_t StartingOptionCount() noexcept;
  [[nodiscard]] std::string_view StartingOptionKey(std::size_t index) noexcept;
} // namespace moho::render
