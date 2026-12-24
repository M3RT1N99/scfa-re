// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "scfa/gal/GalInterfacesPrivate.h"

namespace scfa::gal
{
  /**
   * Installs the base vtable and empties the stride vector (its three
   * pointers). The format code is left for the backend.
   */
  VertexFormat::VertexFormat() = default;

  /**
   * Reinstalls the base vtable and frees the stride vector. Both backend
   * destructors inline it.
   */
  VertexFormat::~VertexFormat() = default;

  /**
   * Installs the abstract texture vtable.
   */
  Texture::Texture() = default;

  /**
   * Reinstalls the abstract texture vtable. The derived destructors inline it;
   * this out-of-line body is for their unwind paths.
   */
  Texture::~Texture() = default;
  namespace
  {
    /**
     * Applies legacy MSVC8 `_Tidy` semantics to both `EffectMacro` string lanes.
     */
    void DestroyEffectMacroBody(
      EffectMacro* const effectMacro
    ) noexcept
    {
      effectMacro->valueText_.tidy(true, 0U);
      effectMacro->keyText_.tidy(true, 0U);
    }

    /**
     * Applies legacy MSVC8 `_Tidy` semantics to both `Error` string lanes.
     */
    void DestroyErrorBody(
      Error* const error
    ) noexcept
    {
      error->message_.tidy(true, 0U);
      error->file_.tidy(true, 0U);
    }
  } // namespace

  /**
   * Initializes a zero hotspot and an empty texture handle.
   */
  CursorContext::CursorContext()
    : hotspotX_(0)
    , hotspotY_(0)
    , texture_()
  {}

  /**
   * Copies the hotspot and retains the texture handle; the add-ref/release pair the body shows is the by-value
   * parameter being copied into the member and then destroyed.
   */
  CursorContext::CursorContext(
    const POINT& hotspot,
    const std::shared_ptr<Texture> texture
  )
    : hotspotX_(hotspot.x)
    , hotspotY_(hotspot.y)
    , texture_(texture)
  {}

  /**
   * Releases the texture handle.
   */
  CursorContext::~CursorContext() = default;

  /**
   * Initializes one abstract `gal::Class` base lane by installing the class
   * vtable.
   */
  Class::Class() = default;

  /**
   * Scalar-deleting destructor thunk owner for gal::Class instances.
   */
  Class::~Class() = default;

  /**
   * Copy-constructs effect-macro text lanes through legacy string assign
   * semantics for key/value payloads.
   */
  EffectMacro::EffectMacro(
    const EffectMacro& other
  )
    : keyText_()
    , valueText_()
  {
    keyText_.assign(other.keyText_, 0U, fa::string::npos);
    valueText_.assign(other.valueText_, 0U, fa::string::npos);
  }

  /**
   * Constructs one effect-macro entry from raw C-string key/value payloads.
   */
  EffectMacro::EffectMacro(
    const char* const keyText,
    const char* const valueText
  )
    : keyText_()
    , valueText_()
  {
    keyText_.assign(keyText, std::strlen(keyText));
    valueText_.assign(valueText, std::strlen(valueText));
  }

  EffectMacro::~EffectMacro()
  {
    DestroyEffectMacroBody(this);
  }

  /**
   * Initializes one `scfa::gal::Error` payload with canonical "<unknown>" source/file lane and "<undefined>" message
   * lane, used as the default allocation-failure exception body in GAL backend paths.
   */
  Error::Error()
    : std::exception()
    , file_("<unknown>")
    , line_(0)
    , message_("<undefined>")
  {}

  /**
   * Initializes file/line/message payload lanes for gal error exceptions.
   */
  Error::Error(
    const fa::string& file,
    const int line,
    const fa::string& message
  )
    : std::exception()
  {
    file_.assign(file, 0U, fa::string::npos);
    line_ = line;
    message_.assign(message, 0U, fa::string::npos);
  }

  Error::~Error()
  {
    DestroyErrorBody(this);
  }

  /**
   * Returns the raw message data pointer (SSO buffer or heap pointer).
   */
  const char* Error::what() const noexcept
  {
    return message_.raw_data_unsafe();
  }

  /**
   * Returns the stored source line captured by the constructor payload.
   */
  int Error::GetLine() const noexcept
  {
    return line_;
  }

  /**
   * Returns the raw source-file string pointer stored in `file_`.
   */
  const char* Error::GetFile() const noexcept
  {
    return file_.raw_data_unsafe();
  }

  /**
   * Initializes one GAL head descriptor and zeroes scalar/runtime vector
   * lanes.
   */
  Head::Head() = default;

  /**
   * Initializes one GAL head descriptor with caller-provided adapter handle, window handle, windowed flag, pixel
   * dimensions, and frames-per-second.
   */
  Head::Head(
    void* const handle,
    void* const window,
    const bool windowed,
    const std::uint32_t width,
    const std::uint32_t height,
    const std::uint32_t framesPerSecondValue
  )
  {
    mHandle = handle;
    mWindow = window;
    mWindowed = windowed;
    mWidth = width;
    mHeight = height;
    framesPerSecond = framesPerSecondValue;
    antialiasingHigh = 0U;
    antialiasingLow = 0U;
  }

  /**
   * Copy-constructs one GAL head descriptor by default-initializing this lane
   * and applying `operator=` to copy owned payloads.
   */
  Head::Head(
    const Head& other
  )
    : Head()
  {
    *this = other;
  }

  /**
   * Copies one GAL head descriptor lane in-place, including owned text and
   * nested vector payloads.
   */
  Head& Head::operator=(
    const Head& other
  )
  {
    mHandle = other.mHandle;
    mWindow = other.mWindow;
    mWindowed = other.mWindowed;
    mScaled = other.mScaled;
    mWidth = other.mWidth;
    mHeight = other.mHeight;
    framesPerSecond = other.framesPerSecond;
    antialiasingHigh = other.antialiasingHigh;
    antialiasingLow = other.antialiasingLow;
    name.assign(other.name, 0U, fa::string::npos);
    mStrs = other.mStrs;
    adapterModes = other.adapterModes;
    validFormats2 = other.validFormats2;
    validFormats1 = other.validFormats1;
    return *this;
  }

  /**
   * Linear scan of the first valid-format list for `format`.
   */
  bool Head::HasCapability1(
    const std::int32_t format
  ) const
  {
    return std::ranges::find(validFormats1, format) != validFormats1.end();
  }

  /**
   * Linear scan of the second valid-format list for `format`.
   */
  bool Head::HasCapability2(
    const std::int32_t format
  ) const
  {
    return std::ranges::find(validFormats2, format) != validFormats2.end();
  }

  /**
   * Nothing of its own.
   */
  Head::~Head() = default;
} // namespace scfa::gal
