// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation.
//
// What a driver did with the pipelines it was given, kept beside the pipeline cache. A driver's compiler can take
// gigabytes over one shader or end the process in it (a phone's did, within seconds of each start, as the same pipeline
// came up again). So a file names the pipelines being built. A run that finds one there knows that the last one ended
// in it, and builds it without the driver's optimizer, and from the second time on not at all: its draws are left out.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace scfa::gal
{
  /** How this device's driver is to build a pipeline. */
  enum class PipelineBuildWay
  {
    Normal,
    Unoptimized, // it failed once
    Never,       // and again
  };

  /**
   * The record of one device's builds (any thread). Pipelines are told by their lines: a word that stands for their
   * shaders' code, then what names them in the log. A failure counts for every pipeline with the same code, as that is
   * what the driver's compiler works on; code that changed starts anew.
   */
  class PipelineBuildWatch
  {
  public:
    /** The memory a single build may take the process; the game itself takes less in that time. */
    static constexpr std::size_t kTooMuchMemory = std::size_t{1536} << 20U;

    /**
     * Reads the record in `path` (empty: none is kept), which holds for `driver` only. Returns the pipelines the last
     * run ended in.
     */
    std::vector<std::string> Open(std::string path, std::string_view driver);

    [[nodiscard]] PipelineBuildWay WayFor(const std::string& line) const;

    /** Around the driver's build; `memory` is what the process has in use. One that ends is no more to blame for it. */
    void Begin(const std::string& line, std::size_t memory);
    void End(const std::string& line);

    /** The driver couldn't build it: counts as a run that ended in it. */
    void Blame(const std::string& line);

    /**
     * Where builds run one at a time: blames the one that runs when the process has grown by kTooMuchMemory since it
     * began, as the run may end in it without a word; End takes that back. Returns that pipeline the first time, else
     * an empty text.
     */
    std::string Look(std::size_t memory);

  private:
    struct Build
    {
      std::size_t memory = 0U;
      bool blamed = false;
      bool forMemory = false; // and for nothing else
    };

    void Write() const; // under mMutex

    mutable std::mutex mMutex;
    std::string mPath;
    std::string mDriver;
    std::map<std::string, Build> mBuilding;
    std::map<std::string, std::uint32_t, std::less<>> mFailed; // how often, by the shaders' code
  };
} // namespace scfa::gal
