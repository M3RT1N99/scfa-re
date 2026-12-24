// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Added in our engine implementation: the Windows cursor the D3D10 backend uses
// in place of a hardware cursor (CursorD3D10), shared by the Direct3D 12 and
// Vulkan backends. The engine takes it for every API but Direct3D 9
// (moho::d3d_WindowsCursor).

#include <Windows.h>

#include <memory>
#include <vector>

namespace scfa::gal
{
  class CursorContext;
  class Texture;

  /**
   * Added in our engine implementation: `ren_CursorIconCache` (moho/render/GpuPathSettings.cpp). On, each cursor
   * texture's icon is built once and kept: building one reads the texture back from the GPU, which waits for the GPU
   * to finish every frame in flight, so a cursor that changes as it moves over units (any builder selected: build,
   * reclaim, repair, assist, capture) stalled the frame each time. Off, the icon is built at every change, as the
   * D3D10 backend does.
   */
  extern bool gCursorIconCache;

  /**
   * Added in our engine implementation (issue #879): how wide one of the picture's pixels is in the window system's
   * units (platform::window::PictureScale), which the cursors set from now on are drawn at: 1, except in full screen
   * below the display's size (MAUI_UpdateCursor).
   */
  extern float gCursorScale;

  /** Added in our engine implementation: the signature of `::ShowCursor`, so tests can stand in for it. */
  using ShowCursorFunction = int(WINAPI*)(BOOL show);

  /** Added in our engine implementation: shows or hides the cursor in at most 16 calls, as a hook (Steam's overlay) may
   * never let its count cross zero; a cursor already so leaves the count as it was. Returns the last count. */
  int ShowWindowsCursor(bool show, ShowCursorFunction showCursor = &::ShowCursor);

  class WindowsCursor
  {
  public:
    /** True when the texture's locked bytes are R,G,B,A (else B,G,R,A, D3D9's order). */
    using RgbaQuery = bool (*)(Texture& texture);

    explicit WindowsCursor(
      RgbaQuery isRgba
    ) noexcept
      : mIsRgba(isRgba)
    {}
    WindowsCursor(const WindowsCursor&) = delete;
    WindowsCursor& operator=(const WindowsCursor&) = delete;
    ~WindowsCursor();

    void Destroy() noexcept;
    HCURSOR SetCursor(const CursorContext& context);
    HCURSOR InitCursor();
    int ShowCursor(bool show);

  private:
    /** One built icon of gCursorIconCache; `texture` expired = the texture is gone and `key` may name another. */
    struct CachedIcon
    {
      const Texture* key = nullptr;
      std::weak_ptr<Texture> texture;
      int hotspotX = 0;
      int hotspotY = 0;
      int side = 0;
      HICON icon = nullptr;
    };

    [[nodiscard]] HICON CachedIconFor(const CursorContext& context);
    void DropCachedIcons() noexcept;

    RgbaQuery mIsRgba = nullptr;
    HCURSOR mPreviousCursor = nullptr;
    HICON mCursorIcon = nullptr;
    bool mCursorIconOwned = false; // mCursorIcon isn't one of mIcons: SetCursor and Destroy free it
    std::vector<CachedIcon> mIcons;
  };
} // namespace scfa::gal
