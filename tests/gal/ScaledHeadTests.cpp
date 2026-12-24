// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Full screen below the display's resolution on Direct3D 11 and 12 (issue #879): what the head draws and what its
// window gets, on real devices with a window that is never shown. A renderer without a device here is skipped.

#include <gtest/gtest.h>

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>

#include "platform/EnvNames.h"
#include "scfa/gal/Device.hpp"
#include "scfa/gal/DeviceContext.hpp"
#include "scfa/gal/Head.hpp"
#include "scfa/gal/backends/common/ImageCodec.h"
#include "scfa/gal/backends/d3d11/DeviceD3D11.h"
#include "scfa/gal/backends/d3d11/RenderTargetD3D11.h"
#include "scfa/gal/backends/d3d12/DeviceD3D12.h"

namespace
{
  using scfa::gal::Device;
  using scfa::gal::DeviceApi;
  using scfa::gal::DeviceContext;
  using scfa::gal::DeviceD3D11;
  using scfa::gal::DeviceD3D12;
  using scfa::gal::Head;
  using scfa::gal::imaging::Image;

  struct Size
  {
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    [[nodiscard]] bool operator==(const Size&) const = default;
  };

  [[nodiscard]] const std::uint8_t* PixelAt(
    const Image& image,
    const std::uint32_t x,
    const std::uint32_t y
  )
  {
    return image.bytes.data() + static_cast<std::size_t>(y) * image.subresources.front().rowPitch + x * 4U;
  }

  /** The largest difference of a colour value in `image` to `picture` stretched over it with linear filtering. */
  [[nodiscard]] double WorstDifferenceToStretched(
    const Image& picture,
    const Image& image
  )
  {
    const auto along = [](const std::uint32_t at, const std::uint32_t size, const std::uint32_t of) {
      const double place = (at + 0.5) * of / size - 0.5;
      return std::clamp(place, 0.0, of - 1.0);
    };
    double worst = 0.0;
    for (std::uint32_t y = 0; y < image.height; ++y) {
      const double fromY = along(y, image.height, picture.height);
      const auto top = static_cast<std::uint32_t>(fromY);
      const std::uint32_t bottom = std::min(top + 1U, picture.height - 1U);
      for (std::uint32_t x = 0; x < image.width; ++x) {
        const double fromX = along(x, image.width, picture.width);
        const auto left = static_cast<std::uint32_t>(fromX);
        const std::uint32_t right = std::min(left + 1U, picture.width - 1U);
        for (std::size_t channel = 0; channel < 4U; ++channel) {
          const double above =
            std::lerp(PixelAt(picture, left, top)[channel], PixelAt(picture, right, top)[channel], fromX - left);
          const double below =
            std::lerp(PixelAt(picture, left, bottom)[channel], PixelAt(picture, right, bottom)[channel], fromX - left);
          worst = std::max(worst, std::abs(std::lerp(above, below, fromY - top) - PixelAt(image, x, y)[channel]));
        }
      }
    }
    return worst;
  }

  [[nodiscard]] Image ReadTexture(
    DeviceD3D11& device,
    ID3D11Texture2D* const texture
  )
  {
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    Image image;
    image.width = desc.Width;
    image.height = desc.Height;
    image.format = desc.Format;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0U;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0U;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    EXPECT_EQ(device.NativeDevice()->CreateTexture2D(&desc, nullptr, &staging), S_OK);
    device.Immediate()->CopyResource(staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    EXPECT_EQ(device.Immediate()->Map(staging.Get(), 0U, D3D11_MAP_READ, 0U, &mapped), S_OK);
    const std::size_t rowPitch = static_cast<std::size_t>(image.width) * 4U;
    image.bytes.resize(rowPitch * image.height);
    image.subresources.resize(1U);
    image.subresources.front().rowPitch = static_cast<std::uint32_t>(rowPitch);
    for (std::uint32_t y = 0; y < image.height; ++y) {
      std::memcpy(
        image.bytes.data() + y * rowPitch,
        static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch,
        rowPitch
      );
    }
    device.Immediate()->Unmap(staging.Get(), 0U);
    return image;
  }

  class ScaledHead : public ::testing::TestWithParam<DeviceApi>
  {
  protected:
    static void SetUpTestSuite()
    {
      // The shaders of this test stay out of the player's cache.
      const std::filesystem::path cache = std::filesystem::temp_directory_path() / "scfa_scaled_head_tests";
      std::filesystem::create_directories(cache);
      (void)_putenv_s(SCFA_ENV("SHADER_CACHE_DIR"), cache.string().c_str());
    }

    void SetUp() override
    {
      mWindow = ::CreateWindowExW(
        WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr
      );
      ASSERT_NE(mWindow, nullptr);
    }

    void TearDown() override
    {
      Device::DestroyInstance();
      if (mWindow != nullptr) {
        (void)::DestroyWindow(mWindow);
      }
    }

    /** Full screen with a picture of `picture` in a window of `output`; the same size: nothing to scale. */
    [[nodiscard]] DeviceContext Context(
      const Size picture,
      const Size output
    ) const
    {
      (void)::SetWindowPos(
        mWindow,
        nullptr,
        0,
        0,
        static_cast<int>(output.width),
        static_cast<int>(output.height),
        SWP_NOZORDER | SWP_NOACTIVATE
      );
      DeviceContext context(GetParam());
      Head head(mWindow, mWindow, true, picture.width, picture.height, 60U);
      head.mScaled = true;
      context.AddHead(head);
      return context;
    }

    /** False, with the reason, where there is no device to test on. */
    [[nodiscard]] bool Start(
      const Size picture,
      const Size output,
      std::string& why
    )
    {
      DeviceContext context = Context(picture, output);
      try {
        Device::Create(&context);
      } catch (const std::exception& error) {
        why = error.what();
        return false;
      }
      mDevice = Device::GetInstance();
      return true;
    }

    void Fill(
      const RECT& area,
      const std::uint32_t color
    ) const
    {
      D3DVIEWPORT9 viewport{};
      viewport.X = static_cast<DWORD>(area.left);
      viewport.Y = static_cast<DWORD>(area.top);
      viewport.Width = static_cast<DWORD>(area.right - area.left);
      viewport.Height = static_cast<DWORD>(area.bottom - area.top);
      viewport.MaxZ = 1.0f;
      mDevice->SetViewport(&viewport);
      mDevice->Clear(true, false, false, color, 1.0f, 0);
    }

    [[nodiscard]] Size HeadSize() const
    {
      const scfa::gal::OutputContext* const output = mDevice->GetHeadOutputContext(0U);
      const auto* const surface = output->surface->GetContext();
      const auto* const depth = output->depthStencil->GetContext();
      EXPECT_EQ(depth->width_, surface->width_);
      EXPECT_EQ(depth->height_, surface->height_);
      return {surface->width_, surface->height_};
    }

    [[nodiscard]] Image Drawn() const
    {
      scfa::gal::RenderTarget& surface = *mDevice->GetHeadOutputContext(0U)->surface;
      if (GetParam() == DeviceApi::Direct3D11) {
        return ReadTexture(
          static_cast<DeviceD3D11&>(*mDevice), static_cast<scfa::gal::RenderTargetD3D11&>(surface).GetTexture()
        );
      }
      Image image;
      static_cast<DeviceD3D12&>(*mDevice).ReadTexture(
        static_cast<scfa::gal::RenderTargetD3D12&>(surface).Current().resource, image
      );
      return image;
    }

    [[nodiscard]] Image Shown() const
    {
      if (GetParam() == DeviceApi::Direct3D11) {
        auto& device = static_cast<DeviceD3D11&>(*mDevice);
        return ReadTexture(device, device.CompleteSwapChainImage(0U).GetTexture());
      }
      Image image;
      static_cast<DeviceD3D12&>(*mDevice).ReadSwapChainImage(0U, image);
      return image;
    }

    /** Draws one colour, checks that the window's image has `output` and that colour everywhere, and ends the frame. */
    void ExpectFrame(
      const Size picture,
      const Size output,
      const std::uint32_t color
    ) const
    {
      SCOPED_TRACE(std::to_string(picture.width) + "x" + std::to_string(picture.height));
      EXPECT_EQ(HeadSize(), picture);
      Fill(RECT{0, 0, static_cast<LONG>(picture.width), static_cast<LONG>(picture.height)}, color);
      const Image shown = Shown();
      EXPECT_EQ((Size{shown.width, shown.height}), output);
      std::size_t other = 0U;
      for (std::uint32_t y = 0; y < shown.height; ++y) {
        const auto* const row = reinterpret_cast<const std::uint32_t*>(PixelAt(shown, 0U, y));
        other += shown.width - static_cast<std::size_t>(std::count(row, row + shown.width, color));
      }
      EXPECT_EQ(other, 0U) << "pixels of another colour";
      mDevice->Present();
      EXPECT_EQ(mDevice->TestCooperativeLevel(), 0);
    }

    HWND mWindow = nullptr;
    Device* mDevice = nullptr;
  };

  INSTANTIATE_TEST_SUITE_P(
    Renderers,
    ScaledHead,
    ::testing::Values(DeviceApi::Direct3D11, DeviceApi::Direct3D12),
    [](const ::testing::TestParamInfo<DeviceApi>& api) {
      return api.param == DeviceApi::Direct3D11 ? "Direct3D11" : "Direct3D12";
    }
  );
} // namespace

TEST_P(
  ScaledHead,
  TheWindowGetsTheWholePictureStretched
)
{
  // Not the same scale both ways, so that a mix-up of the two shows: 1.6 times as wide, 1.5 times as high.
  constexpr Size kPicture{320, 180};
  constexpr Size kOutput{512, 270};
  std::string why;
  if (!Start(kPicture, kOutput, why)) {
    GTEST_SKIP() << "no device: " << why;
  }
  // Dark, bright and coloured areas, thin lines and marks in the corners, where a stretch that is off would show.
  Fill(RECT{0, 0, 320, 180}, 0xFF102030U);
  Fill(RECT{40, 30, 200, 120}, 0xFFFFFFFFU);
  Fill(RECT{100, 60, 260, 170}, 0xFF8040C0U);
  Fill(RECT{160, 0, 161, 180}, 0xFFFF0000U);
  Fill(RECT{0, 90, 320, 91}, 0xFF00FF00U);
  Fill(RECT{0, 0, 2, 2}, 0xFFFFFF00U);
  Fill(RECT{318, 178, 320, 180}, 0xFF00FFFFU);
  const Image drawn = Drawn();
  ASSERT_EQ((Size{drawn.width, drawn.height}), kPicture);
  const auto drawnColor = [&drawn](const std::uint32_t x, const std::uint32_t y) {
    return *reinterpret_cast<const std::uint32_t*>(PixelAt(drawn, x, y));
  };
  ASSERT_EQ(drawnColor(0, 0), 0xFFFFFF00U);
  ASSERT_EQ(drawnColor(60, 50), 0xFFFFFFFFU);
  ASSERT_EQ(drawnColor(319, 179), 0xFF00FFFFU);
  const Image shown = Shown();
  ASSERT_EQ((Size{shown.width, shown.height}), kOutput);
  EXPECT_EQ(shown.format, drawn.format);
  // The rounding, and the 1/256 of a pixel a card places its samples with.
  EXPECT_LE(WorstDifferenceToStretched(drawn, shown), 2.0);

  // What the engine draws into stays its picture, so that a screenshot has the picture's size and pixels.
  mDevice->Present();
  EXPECT_EQ(Drawn().bytes, drawn.bytes);
}

TEST_P(
  ScaledHead,
  EveryResetLeavesThePictureInItsOwnSizeAndTheWindowsImageInTheWindows
)
{
  constexpr Size kWide{4096, 2160};
  std::string why;
  if (!Start({2560, 1440}, kWide, why)) {
    GTEST_SKIP() << "no device: " << why;
  }
  ExpectFrame({2560, 1440}, kWide, 0xFF204060U);
  const auto reset = [this](const Size picture, const Size output, const std::uint32_t color) {
    DeviceContext context = Context(picture, output);
    mDevice->Reset(&context);
    ExpectFrame(picture, output, color);
    ExpectFrame(picture, output, ~color | 0xFF000000U); // the next of the chain's images too
  };
  reset({1024, 768}, {3072, 2160}, 0xFF804020U);
  reset({3840, 2160}, {3840, 2160}, 0xFF208040U); // the display's own: the chain's images are the head's
  reset({2560, 1440}, kWide, 0xFF402080U);
  // The swap chain stays, the picture doesn't.
  reset({1920, 1080}, kWide, 0xFF8080FFU);
  // The picture stays, the window doesn't: a display that another program switched to a small mode, and back.
  reset({1920, 1080}, {1280, 720}, 0xFFFF8000U);
  reset({1920, 1080}, kWide, 0xFF0080FFU);
  // Nothing new asked for (vsync, anti-aliasing): the head keeps its images.
  reset({2560, 1440}, kWide, 0xFF00FF80U);
  const auto* const surface = mDevice->GetHeadOutputContext(0U)->surface.get();
  mDevice->Reset();
  EXPECT_EQ(mDevice->GetHeadOutputContext(0U)->surface.get(), surface);
  ExpectFrame({2560, 1440}, kWide, 0xFF123456U);
}
