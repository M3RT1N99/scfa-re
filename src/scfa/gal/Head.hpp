// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

#include "legacy/containers/String.h"
#include "legacy/containers/Vector.h"

namespace scfa::gal
{
  struct HeadAdapterMode
  {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t refreshRate = 0;
  };

  struct HeadSampleOption
  {
    HeadSampleOption() = default;

    /**
     * Copies one sample-option lane, including scalar sample settings and
     * owned label text.
     */
    HeadSampleOption(const HeadSampleOption& other);
    HeadSampleOption& operator=(const HeadSampleOption&) = default;

    std::uint32_t sampleType = 0;
    std::uint32_t sampleQuality = 0;
    fa::string label{};
  };

  class Head
  {
  public:
    /**
     * Initializes one GAL head descriptor and zeroes scalar/runtime
     * vector lanes.
     */
    Head();

    /**
     * Initializes one GAL head descriptor from explicit adapter handle, window handle, windowed flag, pixel dimensions,
     * and frames-per-second payload. Name/vector lanes are left empty and match the default-ctor state.
     */
    Head(
      void* handle,
      void* window,
      bool windowed,
      std::uint32_t width,
      std::uint32_t height,
      std::uint32_t framesPerSecond
    );

    /**
     * Copies one head descriptor lane, including nested sample/mode/format
     * vector payloads and owned display text.
     */
    Head(const Head& other);

    /**
     * Copies one head descriptor lane in-place, including owned text and nested
     * vector payloads.
     */
    Head& operator=(const Head& other);

    /**
     * Tears down `Head` vector/string payload lanes.
     */
    virtual ~Head();

    /**
     * Reports whether `format` appears in this head's first valid-format
     * list.
     */
    [[nodiscard]] bool HasCapability1(std::int32_t format) const;

    /**
     * Reports whether `format` appears in this head's second valid-format
     * list.
     */
    [[nodiscard]] bool HasCapability2(std::int32_t format) const;

  public:
    void* mHandle = nullptr;
    void* mWindow = nullptr;
    bool mWindowed = false;
    // Added in our engine implementation (issue #879): full screen without a change of the display's mode. The window
    // covers the display, and the device (Direct3D 11, 12 and Vulkan) scales what the head draws to it, its shape kept,
    // with black bars beside it.
    bool mScaled = false;
    std::uint32_t mWidth = 0;
    std::uint32_t mHeight = 0;
    std::uint32_t framesPerSecond = 0;
    std::uint32_t antialiasingHigh = 0;
    std::uint32_t antialiasingLow = 0;
    fa::string name{};
    fa::vector<HeadSampleOption> mStrs{};
    fa::vector<HeadAdapterMode> adapterModes{};
    fa::vector<std::int32_t> validFormats2{};
    fa::vector<std::int32_t> validFormats1{};
  };
} // namespace scfa::gal
