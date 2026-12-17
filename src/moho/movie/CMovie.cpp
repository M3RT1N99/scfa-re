// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/movie/CMovie.h"

#include <cstdlib>
#include <cstring>
#include <new>

#include "scfa/core/streams/Stream.h"
#include "scfa/core/utils/Logging.h"
#include "moho/console/CConCommand.h"
#include "moho/misc/CVirtualFileSystem.h"
#include "moho/misc/FileWaitHandleSet.h"
#include "moho/misc/ID3DDeviceResources.h"
#include "moho/audio/SofdecRuntime.h"
#include "moho/render/ID3DTextureSheet.h"
#include "moho/render/d3d/CD3DDevice.h"
#include "moho/render/textures/DeviceExitListener.h"
#include "moho/render/textures/CD3DDynamicTextureSheet.h"

namespace moho
{
  extern bool debug_movie;
  extern int snd_index;

  bool ren_MovieUploadOnce = true;

  namespace
  {
    TConVar<bool> gTConVar_ren_MovieUploadOnce(
      "ren_MovieUploadOnce",
      "A movie's picture is copied into its texture once, when it changes or the texture is made again (1, the "
      "default), or on every frame drawn, as before (0). Read each frame.",
      &ren_MovieUploadOnce
    );

    constexpr std::int32_t kSofdecInterlacedCompoMode = 33;

    struct MoviePlaybackInfoDebug
    {
      std::int32_t mReserved00 = 0;
      std::int32_t skipDec = 0;
      std::int32_t skipDisp = 0;
      std::int32_t mReserved0C = 0;
      std::int32_t noSupply = 0;
    };

    // Legacy compatibility parameters. The independent backend ignores the
    // caller arena; CMovie retains its work-buffer field to preserve layout.
    using SofdecCreateParams = ::moho::MwsfcreCreateParams;

    constexpr std::int32_t kSofdecStatFailed = 4;
    constexpr std::int32_t kSofdecStatPreparing = 1;
    /** Sofdec player has run the movie to its end; the UI polls for this. */
    constexpr std::int32_t kSofdecStatPlayEnd = 3;
    constexpr std::int32_t kMovieMaxBitsPerSecond = 6000000;
    constexpr std::int32_t kSofdecHeaderProbeBytes = 5000;
  } // namespace

  /**
   * Destroys one previous Sofdec playback handle when present and stores the
   * replacement handle into the same slot.
   */
  void ReplaceSofdecPlaybackHandle(
    MwsfdPlaybackStateSubobj* const replacement,
    MwsfdPlaybackStateSubobj** const slot
  )
  {
    if (slot == nullptr) {
      return;
    }

    if (*slot != nullptr) {
      ::mwPlyDestroy(*slot);
    }
    *slot = replacement;
  }

  /**
   * Initializes one movie-playback base interface object.
   */
  IMovie::IMovie() = default;

  /**
   * Initializes movie state and links this object into the D3D device-event
   * listener ring when a device is already active.
   */
  CMovie::CMovie()
  {
    if (CD3DDevice* const device = D3D_GetDevice(); device != nullptr) {
      device->AddListener(this);
    }
  }

  /**
   * Unlinks this movie from the active D3D device-event listener ring, tears down live playback and owned
   * buffers/strings, then runs base listener and IMovie subobject teardown.
   */
  CMovie::~CMovie()
  {
    if (D3D_GetDevice() != nullptr) {
      (void)D3D_GetDevice();
      ListUnlink();
    }

    // Tear down active Sofdec playback + texture-sheet owner lane.
    Dispose();

    if (mPly != nullptr) {
      ::mwPlyDestroy(mPly);
    }
    mPly = nullptr;

    // Member subobject teardown, in binary (reverse-declaration) order: free
    // subtitle-text heap buffer.
    mSubtitleText.tidy(true, 0U);
    // free movie-name heap buffer.
    mMovieName.tidy(true, 0U);
    // release Sofdec work-buffer shared owner.
    mWorkbuffer.reset();
    // release subtitle mem-buffer shared owner.
    mSubtitleBuffer.Reset();
    // release movie texture-sheet shared owner. Already null after
    // Dispose(), so this matches the skipped binary block.
    mTextureSheet.reset();

  }

  /**
   * Allocates one `CMovie`, constructs it with constructor-failure cleanup,
   * writes the result into caller output storage, and returns that storage.
   */
  CMovie** CMovie::AllocateAndConstruct(
    CMovie** const outMovie
  )
  {
    CMovie* allocatedStorage = static_cast<CMovie*>(::operator new(sizeof(CMovie), std::nothrow));
    CMovie* constructedMovie = nullptr;
    if (allocatedStorage != nullptr) {
      try {
        constructedMovie = ::new (allocatedStorage) CMovie();
      } catch (...) {
        ::operator delete(allocatedStorage);
        throw;
      }
    }

    *outMovie = constructedMovie;
    return outMovie;
  }

  /**
   * Creates one dynamic texture sheet for movie playback and validates that a
   * backing texture handle exists.
   */
  bool CMovie::CreateTexture()
  {
    ID3DDeviceResources::DynamicTextureSheetHandle dynamicSheet{};
    ID3DDeviceResources* const resources = D3D_GetDevice()->GetResources();
    (void)resources->CreateDynamicTextureSheet2(dynamicSheet, mWidth, mHeight, 2);

    mTextureSheet = std::static_pointer_cast<ID3DTextureSheet>(dynamicSheet);

    bool textureReady = false;
    if (mTextureSheet.get() != nullptr) {
      ID3DTextureSheet::TextureHandle textureHandle{};
      (void)mTextureSheet->GetTexture(textureHandle);
      textureReady = (textureHandle.get() != nullptr);
    }

    if (textureReady) {
      // Added in our engine implementation: a new texture holds no frame, after a device reset
      // or a resize too, and mwPlyGetCurFrm hands out only a frame the texture lacks.
      ForgetUploadedMovieFrame(mPly);
      return true;
    }

    Dispose();
    return false;
  }

  /**
   * Resolves and opens a Sofdec .sfd movie: reads a 5000-byte header, parses and validates the SFD header, records
   * frame count/rate, allocates the Sofdec work buffer, creates the player, waits out the prepare status loop.
   */
  bool CMovie::OpenMovie(
    const char* const path
  )
  {
    scfa::Debugf("OpenMovie %s: %i", path, snd_index);
    if (path == nullptr || *path == '\0') {
      return false;
    }

    // Resolve the movie path through the process file wait-handle set.
    FWaitHandleSet* const waitSet = FILE_GetWaitHandleSet();
    fa::string resolvedPath{};
    waitSet->mHandle->FindFile(&resolvedPath, path, nullptr);
    if (resolvedPath.empty()) {
      scfa::Warnf("Movie \"%s\" is missing.", path);
      return false;
    }

    mMovieName = resolvedPath;

    // Open the resolved file and read up to the 5000-byte Sofdec header. The
    // stream is closed as soon as the header is parsed (before the create work).
    fa::auto_ptr<scfa::Stream> movieStream = DISK_OpenFileRead(mMovieName.c_str());
    scfa::Stream* const stream = movieStream.get();

    char headerBuffer[5004] = {};
    const std::size_t buffered = static_cast<std::size_t>(stream->mReadEnd - stream->mReadHead);
    if (buffered < static_cast<std::size_t>(kSofdecHeaderProbeBytes)) {
      (void)stream->VirtRead(headerBuffer, static_cast<std::size_t>(kSofdecHeaderProbeBytes));
    } else {
      // Raw byte-stream read of the SOFDEC header probe from the buffer head.
      std::memcpy(headerBuffer, stream->mReadHead, static_cast<std::size_t>(kSofdecHeaderProbeBytes));
      stream->mReadHead += kSofdecHeaderProbeBytes;
    }

    MwsfdHdrInf header{};
    ::mwPlyGetHdrInf(headerBuffer, kSofdecHeaderProbeBytes, &header);

    if ((header.ftype != kMwsfcreStreamVideoOnly && header.ftype != kMwsfcreStreamMps) || header.playable == 0) {
      scfa::Warnf("%s is not a legal SFD file.", path);
      Dispose();
      return false;
    }
    movieStream.reset(nullptr);

    mFrameRate = static_cast<float>(header.fps) * 0.001f;
    mFrameCount = header.frameCount;

    SofdecCreateParams createParams{};
    std::memset(&createParams, 0, sizeof(createParams));
    createParams.ftype = header.ftype;
    createParams.bufferFormat = header.compoMode;
    createParams.maxBitsPerSecond = kMovieMaxBitsPerSecond;
    createParams.maxWidth = header.width;
    createParams.maxHeight = header.height;
    createParams.framePoolWork = 2;
    createParams.maxStreams = 1;
    createParams.outerFramePoolNum = 0;

    const std::int32_t workSize = ::mwPlyCalcWorkCprmSfd(&createParams);
    createParams.workSize = workSize;
    if (workSize <= 0) {
      scfa::Warnf("Could not get a usable worksize for %s", path);
      return false;
    }

    void* const workBuffer = std::malloc(static_cast<std::size_t>(workSize));
    mWorkbuffer.reset(workBuffer, &std::free);
    createParams.work = mWorkbuffer.get();
    if (mWorkbuffer.get() == nullptr) {
      scfa::Warnf("Could not get a usable workbuffer for %s", path);
      return false;
    }
    std::memset(mWorkbuffer.get(), 0, static_cast<std::size_t>(createParams.workSize));

    // Create the independent player through its legacy compatibility name.
    MwsfdPlaybackStateSubobj* const created = ::mwPlyCreateSofdec(&createParams);
    ReplaceSofdecPlaybackHandle(created, &mPly);
    if (created == nullptr || ::mwPlyGetStat(created) == kSofdecStatFailed) {
      scfa::Warnf("mwPlyCreateSofdec errors for movie %s", path);
      Dispose();
      return false;
    }

    ::mwPlySetFrmSync(mPly, 0);
    (void)::mwPlyPause(mPly, 1);

    ::mwPlyStartFname(mPly, mMovieName.c_str());
    if (::mwPlyGetStat(mPly) == kSofdecStatFailed) {
      scfa::Warnf("first mwPlyGetStat errors for movie %s", path);
      Dispose();
      return false;
    }

    // Cache decoded dimensions (height halved for interlaced composition mode).
    mWidth = createParams.maxWidth;
    mHeight = (::mwPlyFxGetCompoMode(mPly) == kSofdecInterlacedCompoMode) ? (createParams.maxHeight / 2)
                                                                          : createParams.maxHeight;

    if (!CreateTexture()) {
      scfa::Warnf("CreateTexture errors for movie %s", path);
      Dispose();
      return false;
    }

    // Prepare loop: pump vsync/exec until the player leaves the preparing state.
    scfa::Debugf("Readying movie %s: %i", path, snd_index);
    std::int32_t stat = ::mwPlyGetStat(mPly);
    if (stat == kSofdecStatFailed) {
      scfa::Warnf("mwPlyGetStat errors for movie %s", path);
      Dispose();
      return false;
    }
    while (stat == kSofdecStatPreparing) {
      (void)::ADXM_WaitVsync();
      (void)::ADXM_ExecMain();
      scfa::Debugf("Readying movie %s: %i", path, snd_index);
      stat = ::mwPlyGetStat(mPly);
      if (stat == kSofdecStatFailed) {
        scfa::Warnf("mwPlyGetStat errors for movie %s", path);
        Dispose();
        return false;
      }
    }

    mSubtitleBuffer = scfa::AllocMemBuffer(256);
    UploadCurrentFrameToTexture();
    mPlaybackEnabled = 1;
    return true;
  }

  /**
   * Tears down one active Sofdec playback handle, clears the movie texture
   * sheet shared-owner lane, and marks playback inactive.
   */
  void CMovie::Dispose()
  {
    if (mPly != nullptr) {
      ::mwPlyDestroy(mPly);
    }

    mPly = nullptr;
    mTextureSheet.reset();
    mPlaybackEnabled = 0;
  }

  /**
   * Logs one movie-start debug line and unpauses playback for active handles.
   */
  bool CMovie::PlayMovie()
  {
    scfa::Debugf("Running movie %s: %i", mMovieName.c_str(), snd_index);
    if (mPly == nullptr) {
      return false;
    }
    return (::mwPlyPause(mPly, 0) != 0);
  }

  /**
   * Pauses one active Sofdec playback handle.
   */
  bool CMovie::Stop()
  {
    if (mPly == nullptr) {
      return false;
    }
    return (::mwPlyPause(mPly, 1) != 0);
  }

  /**
   * Restarts playback from the retained movie-name lane and unpauses output.
   */
  void CMovie::StartMoviePlaybackFromName()
  {
    // Added in our engine implementation: a looped film whose decoding failed stays still, or it could fail again on
    // every frame.
    if (mPly == nullptr || ::mwPlyGetStat(mPly) == kSofdecStatFailed) {
      return;
    }

    ::mwPlyStartFname(mPly, mMovieName.c_str());
    (void)::mwPlyPause(mPly, 0);
  }

  /**
   * Runs one per-frame movie playback tick, including frame upload and
   * subtitle refresh lanes.
   */
  void CMovie::UpdatePlaybackFrame()
  {
    if ((mPly == nullptr) || (::mwPlyIsPause(mPly) != 0) || (mFrameAdvanceBlocked != 0)) {
      return;
    }

    (void)::ADXM_WaitVsync();
    UploadCurrentFrameToTexture();

    std::int32_t subtitleStats[5]{};
    const std::int32_t subtitleBufferBytes = static_cast<std::int32_t>(mSubtitleBuffer.mEnd - mSubtitleBuffer.mBegin);
    char* const subtitleBuffer = mSubtitleBuffer.GetPtr(0, 0);
    if (::mwPlyGetSubtitle(mPly, subtitleBuffer, subtitleBufferBytes, subtitleStats) != 0) {
      mSubtitleText = mSubtitleBuffer.GetPtr(0, 0);
    } else {
      mSubtitleText.clear();
    }

    if (debug_movie) {
      MoviePlaybackInfoDebug playbackInfo{};
      (void)::mwPlyGetPlyInf(mPly, reinterpret_cast<std::int32_t*>(&playbackInfo));
      scfa::Debugf(
        "Movie stat: skip_disp %i, no_supply %i, skip_dec %i",
        playbackInfo.skipDisp,
        playbackInfo.noSupply,
        playbackInfo.skipDec
      );
    }
  }

  /**
   * Copies the movie texture shared-handle pair into caller output storage and
   * increments the shared owner refcount.
   */
  std::shared_ptr<ID3DTextureSheet>* CMovie::GetTextureSheetHandle(
    std::shared_ptr<ID3DTextureSheet>* const outHandle
  )
  {
    *outHandle = mTextureSheet;
    return outHandle;
  }

  /**
   * Returns one cached movie frame width lane.
   */
  std::int32_t CMovie::GetWidth() const
  {
    return mWidth;
  }

  /**
   * Returns one cached movie frame height lane.
   */
  std::int32_t CMovie::GetHeight() const
  {
    return mHeight;
  }

  /**
   * Reports whether a movie is loaded and playable. That is exactly the playback-enabled lane, which OpenMovie raises
   * only once the player, the texture sheet and the subtitle buffer are all in place.
   */
  bool CMovie::IsLoaded()
  {
    return mPlaybackEnabled != 0;
  }

  /**
   * Reports whether the Sofdec player has reached playback-end status.
   */
  bool CMovie::HasPlaybackFinished()
  {
    // Added in our engine implementation: a film whose decoding failed has ended too. The original waits for an end
    // that never comes then, and a mission's speaker window stays open with the last picture.
    const std::int32_t stat = ::mwPlyGetStat(mPly);
    return stat == kSofdecStatPlayEnd || stat == kSofdecStatFailed;
  }

  /**
   * Returns the frame count read out of the SFD header.
   */
  std::int32_t CMovie::GetFrameCount()
  {
    return mFrameCount;
  }

  /**
   * Returns the frame rate read out of the SFD header.
   */
  float CMovie::GetFrameRate()
  {
    return mFrameRate;
  }

  /**
   * Hands out the subtitle string lane itself, not a copy - which
   * UpdatePlaybackFrame refreshes on every tick.
   */
  const fa::string* CMovie::GetSubtitleText()
  {
    return &mSubtitleText;
  }

  /**
   * Transfers one decoded Sofdec frame into the movie output texture and
   * releases the current frame slot.
   */
  void CMovie::UploadCurrentFrameToTexture()
  {
    // Added in our engine implementation (ren_MovieUploadOnce): with the switch off, the layer
    // forgets the copied frame and hands out the current one on every frame drawn, the path before
    // the switch.
    if (!ren_MovieUploadOnce) {
      ForgetUploadedMovieFrame(mPly);
    }

    MwsfdFrameInfo frameInfo{};
    ::mwPlyGetCurFrm(mPly, &frameInfo);
    if (frameInfo.bufferAddress == 0) {
      return;
    }

    ID3DTextureSheet* const textureSheet = mTextureSheet.get();
    std::uint32_t outputPitch = 0;
    void* outputBits = nullptr;
    if (textureSheet->Lock(&outputPitch, &outputBits)) {
      moho::math::Vector3f textureDimensions{};
      (void)textureSheet->GetDimensions(&textureDimensions);
      const std::int32_t textureHeight = static_cast<std::int32_t>(textureDimensions.y);
      const std::int32_t outputHeight =
        (::mwPlyFxGetCompoMode(mPly) == kSofdecInterlacedCompoMode) ? (textureHeight / 2) : textureHeight;

      ::mwPlyFxSetOutBufSize(mPly, static_cast<std::int32_t>(outputPitch), outputHeight);
      ::mwPlyFxCnvFrmARGB8888(mPly, &frameInfo, outputBits);
      (void)textureSheet->Unlock();
    }

    ::mwPlyRelCurFrm(mPly);
  }

  /**
   * Handles one movie texture lifecycle event lane from the D3D listener path:
   * release-on-exit and rebuild-and-clear-on-init.
   */
  void CMovie::OnEvent(
    const SD3DDeviceEvent& event
  )
  {
    if (event.mEventType == 1u) {
      mTextureSheet.reset();
      mFrameAdvanceBlocked = 1;
      return;
    }

    if (event.mEventType != 0u) {
      return;
    }

    mFrameAdvanceBlocked = 0;
    if (!CreateTexture() || mTextureSheet.get() == nullptr) {
      return;
    }

    moho::math::Vector3f textureDimensions{};
    (void)mTextureSheet->GetDimensions(&textureDimensions);

    std::uint32_t rowPitchBytes = 0;
    void* rowBits = nullptr;
    if (!mTextureSheet->Lock(&rowPitchBytes, &rowBits)) {
      return;
    }

    std::int32_t remainingRows = static_cast<std::int32_t>(textureDimensions.y);
    auto* rowCursor = static_cast<std::uint8_t*>(rowBits);
    while (remainingRows != 0) {
      std::memset(rowCursor, 0, rowPitchBytes);
      rowCursor += rowPitchBytes;
      --remainingRows;
    }

    (void)mTextureSheet->Unlock();
  }
} // namespace moho
