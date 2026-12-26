// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The class of a device and what its new profiles start on (src/moho/render/DeviceClass.cpp, issue #666). No device and
// no Lua.

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>
#include <gtest/gtest.h>

#include "moho/render/DeviceClass.h"

using moho::render::ClassifyDevice;
using moho::render::ClassifyGpu;
using moho::render::ClassOfOlderProfile;
using moho::render::DeviceClass;
using moho::render::DeviceClassFromKey;
using moho::render::DeviceClassKey;
using moho::render::DeviceFacts;
using moho::render::DeviceVerdict;
using moho::render::GpuFacts;
using moho::render::InVisualPresets;
using moho::render::SetsUpRayTracing;
using moho::render::StartingOptionCount;
using moho::render::FormerStartingStateKeys;
using moho::render::StartingOptionKey;
using moho::render::StartingPreset;
using moho::render::StartingStateKey;
using moho::render::VisualPreset;

namespace
{
  constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;

  struct Device
  {
    DeviceFacts facts;
    GpuFacts gpu;
  };

  Device Computer(
    const bool integrated,
    const std::uint64_t videoMiB,
    const int processors,
    const std::uint64_t memoryMiB
  )
  {
    Device device;
    device.gpu.known = true;
    device.gpu.integrated = integrated;
    device.gpu.dedicatedVideoMemory = videoMiB * kMiB;
    device.facts.processors = processors;
    device.facts.memory = memoryMiB * kMiB;
    return device;
  }

  Device Phone()
  {
    Device phone = Computer(true, 0, 8, 11 * 1024);
    phone.gpu.battery = true;
    phone.gpu.tracesRays = true;
    phone.facts.handheld = true;
    return phone;
  }

  DeviceVerdict Classify(
    const Device& device,
    const int forced = -1
  )
  {
    return ClassifyDevice(device.facts, device.gpu, ClassifyGpu(device.gpu, -1), forced);
  }

  TEST(
    DeviceClass,
    APhoneIsLowWhateverItHas
  )
  {
    EXPECT_EQ(Classify(Phone()).deviceClass, DeviceClass::Low);
    EXPECT_EQ(Classify(Phone()).reason, "phone or tablet");
    Device unknown; // before its graphics driver answers
    unknown.facts.handheld = true;
    EXPECT_EQ(Classify(unknown).deviceClass, DeviceClass::Low);
  }

  TEST(
    DeviceClass,
    OnlyTheLowClassGoesWithoutRayTracing
  )
  {
    // Asked before the graphics card is known: a phone is Low by then, a computer isn't.
    Device phone;
    phone.facts.handheld = true;
    EXPECT_FALSE(SetsUpRayTracing(Classify(phone).deviceClass));
    EXPECT_TRUE(SetsUpRayTracing(Classify(phone, static_cast<int>(DeviceClass::Medium)).deviceClass)); // /deviceclass
    EXPECT_TRUE(SetsUpRayTracing(Classify(Device{}).deviceClass));
    EXPECT_TRUE(SetsUpRayTracing(DeviceClass::High));
  }

  TEST(
    DeviceClass,
    IntegratedGraphicsAreLowBesideFewProcessorsOrLittleMemory
  )
  {
    EXPECT_EQ(Classify(Computer(true, 128, 4, 16384)).deviceClass, DeviceClass::Low);
    EXPECT_EQ(Classify(Computer(true, 128, 4, 16384)).reason, "integrated, 4 processors");
    EXPECT_EQ(Classify(Computer(true, 128, 8, 4096)).deviceClass, DeviceClass::Low);
    EXPECT_EQ(Classify(Computer(true, 128, 8, 4096)).reason, "integrated, 4096 MiB of memory");

    EXPECT_EQ(Classify(Computer(true, 128, 5, 16384)).deviceClass, DeviceClass::Medium);
    EXPECT_EQ(Classify(Computer(true, 2048, 8, 5980)).deviceClass, DeviceClass::Medium); // 8 GiB, 2 for the graphics
    EXPECT_EQ(Classify(Computer(true, 128, 8, 16384)).reason, "integrated");
    EXPECT_EQ(Classify(Computer(true, 128, 0, 0)).deviceClass, DeviceClass::Medium); // the system couldn't say
  }

  TEST(
    DeviceClass,
    OtherwiseTheGraphicsCardDecidesAsBefore
  )
  {
    EXPECT_EQ(Classify(Computer(false, 8192, 16, 32768)).deviceClass, DeviceClass::High);
    EXPECT_EQ(Classify(Computer(false, 8192, 16, 32768)).reason, "");
    EXPECT_EQ(Classify(Computer(false, 2048, 16, 32768)).deviceClass, DeviceClass::Medium);
    EXPECT_EQ(Classify(Computer(false, 2048, 16, 32768)).reason, "2048 MiB of video memory");
    EXPECT_EQ(Classify(Computer(false, 2048, 2, 2048)).deviceClass, DeviceClass::Medium); // a card of its own
    Device laptop = Computer(false, 8192, 16, 32768);
    laptop.gpu.battery = true;
    EXPECT_EQ(Classify(laptop).deviceClass, DeviceClass::Medium);
    EXPECT_EQ(Classify(laptop).reason, "battery");
    EXPECT_EQ(Classify(Device{}).deviceClass, DeviceClass::High); // no device answered yet
  }

  TEST(
    DeviceClass,
    TheSwitchForcesAnyClass
  )
  {
    EXPECT_EQ(Classify(Computer(false, 8192, 16, 32768), 0).deviceClass, DeviceClass::Lowest);
    EXPECT_EQ(Classify(Phone(), 2).deviceClass, DeviceClass::Medium);
    EXPECT_EQ(Classify(Phone(), 3).deviceClass, DeviceClass::High);
    EXPECT_EQ(Classify(Phone(), 3).reason, "ren_DeviceClass");
    EXPECT_EQ(Classify(Phone(), 4).deviceClass, DeviceClass::Low); // no such class: the device decides
  }

  TEST(
    DeviceClass,
    AnOlderProfileMovesOnAPhoneOnly
  )
  {
    const auto older = [](const Device& device) {
      return ClassOfOlderProfile(device.facts, device.gpu, ClassifyGpu(device.gpu, -1));
    };
    EXPECT_EQ(older(Phone()), DeviceClass::Medium);
    for (const Device& computer :
         {Computer(true, 128, 4, 4096), Computer(true, 128, 8, 16384), Computer(false, 8192, 16, 32768)}) {
      EXPECT_EQ(older(computer), Classify(computer).deviceClass);
    }
  }

  TEST(
    DeviceClass,
    AKeyIsWhatTheProfileAndTheSwitchHold
  )
  {
    for (const DeviceClass deviceClass :
         {DeviceClass::Lowest, DeviceClass::Low, DeviceClass::Medium, DeviceClass::High}) {
      DeviceClass read = DeviceClass::Medium;
      EXPECT_TRUE(DeviceClassFromKey(DeviceClassKey(deviceClass), read));
      EXPECT_EQ(read, deviceClass);
    }
    DeviceClass untouched = DeviceClass::Medium;
    EXPECT_FALSE(DeviceClassFromKey("", untouched));
    EXPECT_FALSE(DeviceClassFromKey("ultra", untouched));
    EXPECT_EQ(untouched, DeviceClass::Medium);
  }

  TEST(
    DeviceClass,
    EveryClassStartsOnBalanced
  )
  {
    EXPECT_EQ(StartingPreset(DeviceClass::Lowest), VisualPreset::Balanced);
    EXPECT_EQ(StartingPreset(DeviceClass::Low), VisualPreset::Balanced);
    EXPECT_EQ(StartingPreset(DeviceClass::Medium), VisualPreset::Balanced);
    EXPECT_EQ(StartingPreset(DeviceClass::High), VisualPreset::Balanced);
  }

  TEST(
    DeviceClass,
    APhoneWithoutRayTracingHardwareIsTheLowest
  )
  {
    Device weak = Phone();
    weak.gpu.tracesRays = false;
    EXPECT_EQ(Classify(weak).deviceClass, DeviceClass::Lowest);
    EXPECT_EQ(Classify(weak).reason, "phone or tablet, no ray tracing hardware");
    EXPECT_FALSE(SetsUpRayTracing(DeviceClass::Lowest));
    EXPECT_EQ(Classify(Computer(true, 128, 4, 4096)).deviceClass, DeviceClass::Low); // a computer never is

    // It draws as little as the Low class, on the game's own Low settings; the Low class keeps FAF's defaults.
    for (const char* const option : {"render_scale", "fps_limit", "scfa_menu_battle", "mainmenu_bgmovie"}) {
      EXPECT_STREQ(StartingStateKey(option, DeviceClass::Lowest), StartingStateKey(option, DeviceClass::Low)) << option;
    }
    for (const char* const option :
         {"fidelity_presets", "fidelity", "shadow_quality", "texture_level", "level_of_detail", "render_skydome"}) {
      EXPECT_STRNE(StartingStateKey(option, DeviceClass::Lowest), StartingStateKey(option, DeviceClass::Low)) << option;
      EXPECT_STREQ(StartingStateKey(option, DeviceClass::Low), StartingStateKey(option, DeviceClass::Medium)) << option;
    }
    EXPECT_STREQ(StartingStateKey("texture_level", DeviceClass::Lowest), "2"); // the mip levels left out
  }

  TEST(
    DeviceClass,
    ALowDeviceDrawsLessAndOthersStartAsBefore
  )
  {
    EXPECT_STREQ(StartingStateKey("render_scale", DeviceClass::Low), "0");
    EXPECT_STREQ(StartingStateKey("render_scale", DeviceClass::Medium), "-1"); // Default: at least Full HD
    EXPECT_STREQ(StartingStateKey("render_scale", DeviceClass::High), "-1");
    EXPECT_STREQ(StartingStateKey("fps_limit", DeviceClass::Low), "fps60");
    EXPECT_STREQ(StartingStateKey("scfa_menu_battle", DeviceClass::Low), "false");
    EXPECT_STREQ(StartingStateKey("mainmenu_bgmovie", DeviceClass::Low), "false");
    ASSERT_EQ(StartingOptionCount(), 10U);
    for (std::size_t i = 0; i < StartingOptionCount(); ++i) {
      const std::string_view option = StartingOptionKey(i);
      EXPECT_STREQ(StartingStateKey(option, DeviceClass::Medium), StartingStateKey(option, DeviceClass::High))
        << option;
      EXPECT_FALSE(InVisualPresets(option)) << option; // the preset decides those
    }
    EXPECT_EQ(StartingStateKey("frametime", DeviceClass::Low), nullptr);
    EXPECT_EQ(StartingOptionKey(StartingOptionCount()), "");
  }

  // What the releases started a new profile on. A profile holds it to this day, and it is no choice of the player's:
  // each value is still the class's start, or FormerStartingStateKeys knows it. A release that changes a start adds its
  // rows.
  TEST(
    DeviceClass,
    EveryStartOfAReleaseIsStillKnown
  )
  {
    struct Released
    {
      const char* option;
      const char* keys[3]; // Low, Medium, High: Lowest came later
    };
    constexpr Released k2026_12_004[] = {
      {"render_scale", {"0", "100", "100"}},
      {"fps_limit", {"fps60", "off", "off"}},
      {"scfa_menu_battle", {"false", "true", "true"}},
      {"mainmenu_bgmovie", {"false", "true", "true"}},
    };
    constexpr DeviceClass kClasses[] = {DeviceClass::Low, DeviceClass::Medium, DeviceClass::High};
    for (const Released& released : k2026_12_004) {
      for (std::size_t index = 0; index < std::size(kClasses); ++index) {
        std::vector<std::string_view> known = FormerStartingStateKeys(released.option, kClasses[index]);
        known.emplace_back(StartingStateKey(released.option, kClasses[index]));
        EXPECT_NE(std::ranges::find(known, std::string_view(released.keys[index])), known.end())
          << released.option << " started on " << released.keys[index] << " in class " << index;
      }
    }
  }
} // namespace
