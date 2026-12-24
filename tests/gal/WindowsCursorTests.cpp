// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The Windows cursor of the Direct3D 12 and Vulkan backends (backends/common/WindowsCursor.h): with
// ren_CursorIconCache on, a cursor texture is locked (on D3D12 a read-back that waits for the GPU) once per texture
// and hotspot, not at every cursor change; off, at every change as before. ShowWindowsCursor ends in a bounded
// number of calls whatever a hooked ShowCursor answers, and repeated requests don't pile up the display count (#757).

#include <gtest/gtest.h>

#include <windows.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "scfa/gal/CursorContext.hpp"
#include "scfa/gal/Texture.hpp"
#include "scfa/gal/backends/common/CursorScale.h"
#include "scfa/gal/backends/common/WindowsCursor.h"

namespace
{
  /** A 32x32 cursor texture in memory that counts its locks. */
  class FakeCursorTexture final : public scfa::gal::Texture
  {
  public:
    explicit FakeCursorTexture(
      const std::uint32_t colour
    )
      : mPixels(32U * 32U, colour)
    {}
    ~FakeCursorTexture() override = default;

    scfa::gal::TextureContext* GetContext() override
    {
      return nullptr;
    }

    scfa::gal::TextureLockRect Lock(
      const int level,
      const RECT&,
      const int flags
    ) override
    {
      ++locks;
      scfa::gal::TextureLockRect lock;
      lock.flags = flags;
      lock.level = level;
      lock.pitch = 32 * 4;
      lock.bits = mPixels.data();
      return lock;
    }

    int Unlock(
      scfa::gal::TextureLockRect
    ) override
    {
      return 0;
    }

    int Unlock(
      int
    ) override
    {
      return 0;
    }

    void SaveToBuffer(
      scfa::MemBuffer<char>*
    ) override
    {}

    int locks = 0;

  private:
    std::vector<std::uint32_t> mPixels;
  };

  bool IsRgba(
    scfa::gal::Texture&
  )
  {
    return false;
  }

  /** Sets gCursorIconCache for one test and puts the old value back. */
  class CursorCacheSwitch
  {
  public:
    explicit CursorCacheSwitch(
      const bool on
    )
      : mOld(scfa::gal::gCursorIconCache)
    {
      scfa::gal::gCursorIconCache = on;
    }
    ~CursorCacheSwitch()
    {
      scfa::gal::gCursorIconCache = mOld;
    }

  private:
    bool mOld;
  };

  void Show(
    scfa::gal::WindowsCursor& cursor,
    const std::shared_ptr<scfa::gal::Texture>& texture,
    const int hotspotX = 0,
    const int hotspotY = 0
  )
  {
    scfa::gal::CursorContext context;
    context.hotspotX_ = hotspotX;
    context.hotspotY_ = hotspotY;
    context.texture_ = texture;
    (void)cursor.SetCursor(context);
  }

  /** A stand-in for ::ShowCursor: Windows' uncapped display count, or a hook that always answers `fixedAnswer`. */
  struct FakeShowCursor
  {
    int count = 0;
    int calls = 0;
    int visibilityChanges = 0; // the count crossing between shown (>= 0) and hidden (< 0)
    bool hooked = false;
    int fixedAnswer = 0;
  };
  FakeShowCursor gFake;

  int WINAPI FakeShowCursorCall(
    const BOOL show
  )
  {
    ++gFake.calls;
    const bool wasShown = gFake.count >= 0;
    gFake.count += show ? 1 : -1;
    if ((gFake.count >= 0) != wasShown) {
      ++gFake.visibilityChanges;
    }
    return gFake.hooked ? gFake.fixedAnswer : gFake.count;
  }

  int ShowWithFake(
    const bool show
  )
  {
    return scfa::gal::ShowWindowsCursor(show, &FakeShowCursorCall);
  }
} // namespace

TEST(
  GalWindowsCursor,
  HookThatNeverCrossesZeroStopsAfterSixteenCalls
)
{
  // Steam's overlay hooks ShowCursor; before, a count that never crossed zero kept the main thread in the loop.
  gFake = {};
  gFake.hooked = true;
  gFake.fixedAnswer = 5;
  EXPECT_EQ(ShowWithFake(false), 5);
  EXPECT_EQ(gFake.calls, 16);

  gFake = {};
  gFake.hooked = true;
  gFake.fixedAnswer = -3;
  EXPECT_EQ(ShowWithFake(true), -3);
  EXPECT_EQ(gFake.calls, 16);
}

TEST(
  GalWindowsCursor,
  RepeatedShowsKeepTheCountAtZero
)
{
  // A shown cursor is shown again at every cursor change and mouse move; before, each added one to the count.
  gFake = {};
  for (int i = 0; i < 1000; ++i) {
    EXPECT_EQ(ShowWithFake(true), 0);
  }
  EXPECT_EQ(gFake.visibilityChanges, 0);
  EXPECT_LE(gFake.calls, 2000);

  gFake.calls = 0;
  EXPECT_EQ(ShowWithFake(false), -1);
  EXPECT_EQ(gFake.calls, 1);
}

TEST(
  GalWindowsCursor,
  RepeatedHidesKeepTheCountAtMinusOne
)
{
  gFake = {};
  for (int i = 0; i < 1000; ++i) {
    EXPECT_EQ(ShowWithFake(false), -1);
  }
  EXPECT_EQ(gFake.visibilityChanges, 1);

  gFake.calls = 0;
  EXPECT_EQ(ShowWithFake(true), 0);
  EXPECT_EQ(gFake.calls, 1);
}

TEST(
  GalWindowsCursor,
  AShowHeldByOtherCodeIsLeftAlone
)
{
  // An overlay shows the cursor while its window is open and hides it again when it closes.
  gFake = {};
  (void)FakeShowCursorCall(TRUE);
  EXPECT_EQ(ShowWithFake(true), 1);
  EXPECT_EQ(ShowWithFake(true), 1);
  (void)FakeShowCursorCall(FALSE);
  EXPECT_EQ(gFake.count, 0);
  EXPECT_EQ(gFake.visibilityChanges, 0);
}

TEST(
  GalWindowsCursor,
  AHideHeldByOtherCodeIsLeftAlone
)
{
  gFake = {};
  EXPECT_EQ(ShowWithFake(false), -1);
  (void)FakeShowCursorCall(FALSE);
  EXPECT_EQ(ShowWithFake(false), -2);
  (void)FakeShowCursorCall(TRUE);
  EXPECT_EQ(gFake.count, -1);
  EXPECT_EQ(gFake.visibilityChanges, 1);
}

TEST(
  GalWindowsCursor,
  RealShowCursorEndsShownOrHidden
)
{
  // The test thread's own display count, which starts at 0 (a mouse is installed) or -1.
  for (int i = 0; i < 50; ++i) {
    EXPECT_EQ(scfa::gal::ShowWindowsCursor(true), 0);
  }
  EXPECT_EQ(scfa::gal::ShowWindowsCursor(false), -1);
  EXPECT_EQ(scfa::gal::ShowWindowsCursor(true), 0);
}

TEST(
  GalWindowsCursor,
  CacheOnReadsEachTextureOnce
)
{
  const CursorCacheSwitch on(true);
  scfa::gal::WindowsCursor cursor(&IsRgba);
  auto build = std::make_shared<FakeCursorTexture>(0xFF00FF00U);
  auto reclaim = std::make_shared<FakeCursorTexture>(0xFFFF0000U);

  // The cursor going back and forth between two images, as it does over units with an engineer selected.
  for (int i = 0; i < 5; ++i) {
    Show(cursor, build);
    Show(cursor, reclaim);
  }
  EXPECT_EQ(build->locks, 1);
  EXPECT_EQ(reclaim->locks, 1);
  cursor.Destroy();
}

TEST(
  GalWindowsCursor,
  CacheOffReadsAtEveryChange
)
{
  const CursorCacheSwitch off(false);
  scfa::gal::WindowsCursor cursor(&IsRgba);
  auto build = std::make_shared<FakeCursorTexture>(0xFF00FF00U);
  auto reclaim = std::make_shared<FakeCursorTexture>(0xFFFF0000U);

  for (int i = 0; i < 5; ++i) {
    Show(cursor, build);
    Show(cursor, reclaim);
  }
  EXPECT_EQ(build->locks, 5);
  EXPECT_EQ(reclaim->locks, 5);
  cursor.Destroy();
}

TEST(
  GalWindowsCursor,
  HotspotIsPartOfTheKey
)
{
  const CursorCacheSwitch on(true);
  scfa::gal::WindowsCursor cursor(&IsRgba);
  auto image = std::make_shared<FakeCursorTexture>(0xFF0000FFU);

  Show(cursor, image, 0, 0);
  Show(cursor, image, 16, 16);
  Show(cursor, image, 0, 0);
  Show(cursor, image, 16, 16);
  EXPECT_EQ(image->locks, 2);
  cursor.Destroy();
}

TEST(
  GalWindowsCursor,
  AnotherScaleMakesAnotherIcon
)
{
  // Full screen below the display's size (issue #879): the cursor grows with the picture.
  const CursorCacheSwitch on(true);
  scfa::gal::WindowsCursor cursor(&IsRgba);
  auto image = std::make_shared<FakeCursorTexture>(0xFF0000FFU);
  Show(cursor, image);
  scfa::gal::gCursorScale = 1.5f;
  Show(cursor, image);
  Show(cursor, image);
  scfa::gal::gCursorScale = 1.0f;
  Show(cursor, image);
  EXPECT_EQ(image->locks, 2);
  cursor.Destroy();
}

TEST(
  GalWindowsCursor,
  AScaledCursorKeepsItsColourAndShape
)
{
  using namespace scfa::gal;
  EXPECT_EQ(ScaledCursorSide(1.0f), 32);
  EXPECT_EQ(ScaledCursorSide(1.5f), 48);
  EXPECT_EQ(ScaledCursorSide(20.0f), 256);
  EXPECT_EQ(ScaledCursorHotspot(0, 32), 0);
  EXPECT_EQ(ScaledCursorHotspot(16, 32), 16);
  EXPECT_EQ(ScaledCursorHotspot(16, 48), 24);
  EXPECT_EQ(ScaledCursorHotspot(31, 48), 47);

  // The left half red, the right half transparent black, as cursor textures have it around the arrow.
  constexpr std::uint32_t red = 0xFFFF0000U;
  std::vector<std::uint32_t> pixels(32U * 32U, 0U);
  for (std::size_t y = 0U; y < 32U; ++y) {
    for (std::size_t x = 0U; x < 16U; ++x) {
      pixels[y * 32U + x] = red;
    }
  }
  EXPECT_EQ(ScaleCursorPixels(pixels, 32), pixels);
  const std::vector<std::uint32_t> scaled = ScaleCursorPixels(pixels, 48);
  ASSERT_EQ(scaled.size(), 48U * 48U);
  EXPECT_EQ(scaled[0], red);
  EXPECT_EQ(scaled[48U * 48U - 1U], 0U);
  for (const std::uint32_t pixel : scaled) {
    if ((pixel >> 24U) != 0U) {
      EXPECT_EQ(pixel & 0x00FFFFFFU, red & 0x00FFFFFFU) << "the edge fades, it does not darken";
    }
  }
}

TEST(
  GalWindowsCursor,
  TextureThatIsGoneIsNotReused
)
{
  const CursorCacheSwitch on(true);
  scfa::gal::WindowsCursor cursor(&IsRgba);
  auto first = std::make_shared<FakeCursorTexture>(0xFF00FF00U);
  auto other = std::make_shared<FakeCursorTexture>(0xFFFF0000U);
  Show(cursor, first);
  Show(cursor, other);
  first.reset(); // gone: its cached icon must not answer for a texture made later

  for (int i = 0; i < 4; ++i) {
    auto next = std::make_shared<FakeCursorTexture>(0xFF0000FFU);
    Show(cursor, next);
    Show(cursor, next);
    EXPECT_EQ(next->locks, 1) << "round " << i;
    Show(cursor, other);
  }
  EXPECT_EQ(other->locks, 1);
  cursor.Destroy();
}

TEST(
  GalWindowsCursor,
  DestroyDropsTheCache
)
{
  const CursorCacheSwitch on(true);
  scfa::gal::WindowsCursor cursor(&IsRgba);
  auto image = std::make_shared<FakeCursorTexture>(0xFF00FF00U);

  Show(cursor, image);
  cursor.Destroy(); // the device goes away
  Show(cursor, image);
  EXPECT_EQ(image->locks, 2);
  cursor.Destroy();
}

TEST(
  GalWindowsCursor,
  SwitchTurnedOnAndOffKeepsShowing
)
{
  scfa::gal::WindowsCursor cursor(&IsRgba);
  auto build = std::make_shared<FakeCursorTexture>(0xFF00FF00U);
  auto reclaim = std::make_shared<FakeCursorTexture>(0xFFFF0000U);
  {
    const CursorCacheSwitch on(true);
    Show(cursor, build);
  }
  {
    const CursorCacheSwitch off(false);
    Show(cursor, reclaim);
    Show(cursor, build);
  }
  {
    const CursorCacheSwitch on(true);
    Show(cursor, build); // cached from the first call
    Show(cursor, reclaim);
  }
  EXPECT_EQ(build->locks, 2);
  EXPECT_EQ(reclaim->locks, 2);
  cursor.Destroy();
}
