// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/render/Backdrop.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "scfa/core/utils/Logging.h"
#include "scfa/gal/backends/common/RenderScale.h"
#include "moho/console/CConCommand.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/render/TemporalAA.h"
#include "moho/sim/CWldSession.h"

namespace moho
{
  int ren_Backdrop = 0;
  int ren_BackdropMotion = 0;
  float ren_BackdropFps = 30.0f;
  float ren_BackdropScale = 0.5f;

  namespace
  {
    TConVar<int> gTConVar_ren_Backdrop(
      "ren_Backdrop",
      "1 while the in-game launcher covers the battle behind it: the world is drawn at ren_BackdropFps and "
      "ren_BackdropScale. Set by the launcher; only while a game session runs, and off at every session's start.",
      &ren_Backdrop
    );

    TConVar<int> gTConVar_ren_BackdropMotion(
      "ren_BackdropMotion",
      "1 while launcher UI motion or smooth scrolling is active: lifts ren_BackdropFps while keeping "
      "ren_BackdropScale.",
      &ren_BackdropMotion
    );

    TConVar<float> gTConVar_ren_BackdropFps(
      "ren_BackdropFps",
      "Frame rate limit while the launcher covers the battle behind it (ren_Backdrop), frames per second; 0 = none. "
      "Default 30. Also /backdropfps N on the command line.",
      &ren_BackdropFps
    );

    TConVar<float> gTConVar_ren_BackdropScale(
      "ren_BackdropScale",
      "Render scale while the launcher covers the battle behind it (ren_Backdrop), 0.5 to 1; 1 = the player's own "
      "Render resolution. Default 0.5. Also /backdropscale N (percent) on the command line.",
      &ren_BackdropScale
    );

    /** `/<name> N`: N into `value`, scaled by `unit`; a value that isn't a number >= 0 is said and left out. */
    void ReadFlag(
      const char* const name,
      const double unit,
      float& value
    )
    {
      fa::vector<fa::string> args;
      if (!CFG_GetArgOption(name, 1U, &args) || args.empty()) {
        return;
      }
      char* end = nullptr;
      const double number = std::strtod(args[0].c_str(), &end);
      if (end == args[0].c_str() || !std::isfinite(number) || number < 0.0) {
        scfa::Warnf("%s %s is not a number; it stays at %g", name, args[0].c_str(), static_cast<double>(value));
        return;
      }
      value = static_cast<float>(number * unit);
    }

    void ApplyCommandLine()
    {
      static bool applied = false;
      if (applied) {
        return;
      }
      applied = true;
      ReadFlag("/backdropfps", 1.0, ren_BackdropFps);
      ReadFlag("/backdropscale", 0.01, ren_BackdropScale);
    }
  } // namespace

  bool REN_BackdropActive()
  {
    ApplyCommandLine();
    return ren_Backdrop != 0 && WLD_GetActiveSession() != nullptr;
  }

  float REN_BackdropFrameLimit(
    const float limit
  )
  {
    return REN_BackdropFrameLimitFor(REN_BackdropActive(), limit, ren_BackdropFps, ren_BackdropMotion != 0);
  }

  namespace
  {
    int gPictureWidth = 0;
    int gPictureHeight = 0;
  } // namespace

  void REN_SetPictureSize(
    const int width,
    const int height
  )
  {
    const bool known = width > 0 && height > 0; // half a size is none
    const int newWidth = known ? width : 0;
    const int newHeight = known ? height : 0;
    if (newWidth == gPictureWidth && newHeight == gPictureHeight) {
      return;
    }
    gPictureWidth = newWidth;
    gPictureHeight = newHeight;
    if (known) {
      scfa::Logf("display: the 3D picture has about the pixels of %dx%d; the display keeps its mode", width, height);
    }
  }

  void REN_GetPictureSize(
    int* const width,
    int* const height
  )
  {
    *width = gPictureWidth;
    *height = gPictureHeight;
  }

  scfa::gal::PictureSizeShare REN_PictureShare(
    const int windowWidth,
    const int windowHeight
  )
  {
    return scfa::gal::PictureShare(gPictureWidth, gPictureHeight, windowWidth, windowHeight);
  }

  float REN_RequestedRenderScale(
    const float viewWidth,
    const float viewHeight,
    const int windowWidth,
    const int windowHeight
  )
  {
    const float own = scfa::gal::RequestedRenderScale(
      ren_RenderScale, REN_PictureShare(windowWidth, windowHeight), windowWidth, windowHeight, viewWidth, viewHeight
    );
    return REN_BackdropScaleFor(REN_BackdropActive(), own, ren_BackdropScale);
  }

  void REN_ResetBackdrop()
  {
    ren_Backdrop = 0;
    ren_BackdropMotion = 0;
  }
} // namespace moho
