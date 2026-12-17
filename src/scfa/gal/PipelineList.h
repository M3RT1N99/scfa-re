// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation.
//
// `ren_PipelineList`: the pipelines a game draws with, so that the device can build them while the player is still in
// the menus. Otherwise a pipeline is built when a draw first needs it, and the world's draws are left out until theirs
// is there (PipelineDefer.h): a frame or two on a computer, but a phone's driver takes longer over each, and the
// ground, trees and units of the first match come one after the other.
//
// A line names an effect's file and its shaders and gives the backend's numbers for the rest: vertex format, states and
// target formats, the device's own ones as such. So a list suits every device and outlives an update of the driver or
// the shaders, which the pipeline cache's file doesn't. The game brings one, and what a draw needed and the game's
// lacks goes into one of the player's, beside the pipeline cache.

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace scfa::gal
{
  /** `ren_PipelineList`: 1 (the default) builds the listed pipelines ahead of their use, 0 when a draw needs them. */
  inline bool gPipelineList = true;

  /** The game's list, as its file has it. The engine reads it before it creates the effects. */
  inline std::string gGamePipelineList;

  /** The engine's graphics_Fidelity, 0 to 2: what the techniques of another fidelity draw with waits. Null: none does.
   */
  inline const std::int32_t* gPipelineListFidelity = nullptr;

  /** A pipeline by names and numbers. */
  struct ListedPipeline
  {
    std::string effect;                 // the effect's file, "mesh.fx"
    std::array<std::string, 4> shaders; // the effect's calls of its vertex, pixel, hull and domain shader; empty: none
    std::vector<std::uint32_t> state;   // the backend's numbers, in its order

    friend bool operator==(const ListedPipeline&, const ListedPipeline&) = default;
  };

  /** The pipeline's line, without its end. */
  [[nodiscard]] std::string WritePipelineLine(const ListedPipeline& pipeline);

  /** The pipeline a line describes; nothing for a comment or a line that isn't whole. */
  [[nodiscard]] std::optional<ListedPipeline> ReadPipelineLine(std::string_view line);

  /** The listed pipelines a device still has to build, and the player's file (render thread). */
  class PipelineList
  {
  public:
    /** The player's file holds this many pipelines at most; past it, its older half goes. */
    static constexpr std::size_t kMaxOwnPipelines = 512U;

    /** Takes the game's list, then the player's in `ownPath` (empty: none is kept). */
    void Open(std::string_view game, std::string ownPath);

    /** The next one to build, or null. */
    [[nodiscard]] const ListedPipeline* Next() const noexcept
    {
      return mWaiting.empty() ? nullptr : &mWaiting.front();
    }
    /** The next one is being built, or can't be here. */
    void Drop()
    {
      mWaiting.pop_front();
    }
    /** The next one's shaders aren't there yet: the others first. */
    void Postpone()
    {
      mWaiting.push_back(std::move(mWaiting.front()));
      mWaiting.pop_front();
    }
    /** The next one isn't drawn with now: not before TakeBack. */
    void SetAside()
    {
      mAside.push_back(std::move(mWaiting.front()));
      mWaiting.pop_front();
    }
    void TakeBack()
    {
      mWaiting.insert(mWaiting.end(), std::make_move_iterator(mAside.begin()), std::make_move_iterator(mAside.end()));
      mAside.clear();
    }

    /** A pipeline a draw needed: goes into the player's file when no list has it. */
    void Add(const ListedPipeline& pipeline);

  private:
    void Read(std::string_view text);

    std::deque<ListedPipeline> mWaiting;
    std::vector<ListedPipeline> mAside;
    std::unordered_set<std::string> mKnown; // their lines
    std::string mOwnPath;
  };
} // namespace scfa::gal
