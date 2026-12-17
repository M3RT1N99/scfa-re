// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: see PipelineBuildWatch.h.

#include "PipelineBuildWatch.h"

#include <charconv>
#include <fstream>
#include <utility>

namespace scfa::gal
{
  namespace
  {
    // The file's lines: the driver first, then the pipelines, each behind its mark. A file that begins with "driver "
    // told the shaders by their names and is not read.
    constexpr std::string_view kDriver = "shaders by code, driver ";
    constexpr std::string_view kBuilding = "building ";
    constexpr std::string_view kFailed = "failed ";

    /** What follows `mark` in `line`; empty when it begins otherwise. */
    std::string_view After(
      const std::string_view line,
      const std::string_view mark
    )
    {
      return line.starts_with(mark) ? line.substr(mark.size()) : std::string_view{};
    }

    /** The line's first word: its shaders' code. */
    std::string_view ShadersOf(
      const std::string_view line
    )
    {
      return line.substr(0U, line.find(' '));
    }
  } // namespace

  std::vector<std::string> PipelineBuildWatch::Open(
    std::string path,
    const std::string_view driver
  )
  {
    const std::lock_guard<std::mutex> lock(mMutex);
    mPath = std::move(path);
    mDriver = driver;
    mBuilding.clear();
    mFailed.clear();
    std::vector<std::string> endedIn;
    std::ifstream file(mPath, std::ios::binary);
    std::string line;
    if (mPath.empty() || !std::getline(file, line) || After(line, kDriver) != driver) {
      return endedIn; // another driver may build them all
    }
    while (std::getline(file, line)) {
      if (const std::string_view pipeline = After(line, kBuilding); !pipeline.empty()) {
        ++mFailed[std::string(ShadersOf(pipeline))];
        endedIn.emplace_back(pipeline);
      } else if (std::string_view failed = After(line, kFailed); !failed.empty()) {
        std::uint32_t times = 0U;
        const auto [end, error] = std::from_chars(failed.data(), failed.data() + failed.size(), times);
        failed.remove_prefix(static_cast<std::size_t>(end - failed.data()));
        if (error == std::errc{} && failed.size() > 1U) {
          mFailed[std::string(failed.substr(1U))] += times;
        }
      }
    }
    file.close();
    if (!endedIn.empty()) {
      Write();
    }
    return endedIn;
  }

  PipelineBuildWay PipelineBuildWatch::WayFor(
    const std::string& line
  ) const
  {
    const std::lock_guard<std::mutex> lock(mMutex);
    const auto found = mFailed.find(ShadersOf(line));
    if (found == mFailed.end()) {
      return PipelineBuildWay::Normal;
    }
    return (found->second == 1U) ? PipelineBuildWay::Unoptimized : PipelineBuildWay::Never;
  }

  void PipelineBuildWatch::Begin(
    const std::string& line,
    const std::size_t memory
  )
  {
    const std::lock_guard<std::mutex> lock(mMutex);
    mBuilding[line] = Build{memory};
    Write();
  }

  void PipelineBuildWatch::End(
    const std::string& line
  )
  {
    const std::lock_guard<std::mutex> lock(mMutex);
    const auto building = mBuilding.find(line);
    if (building == mBuilding.end()) {
      return;
    }
    if (building->second.forMemory) {
      const auto failed = mFailed.find(ShadersOf(line));
      if (--failed->second == 0U) {
        mFailed.erase(failed);
      }
    }
    mBuilding.erase(building);
    Write();
  }

  void PipelineBuildWatch::Blame(
    const std::string& line
  )
  {
    const std::lock_guard<std::mutex> lock(mMutex);
    const auto building = mBuilding.find(line);
    if (building != mBuilding.end()) {
      if (building->second.blamed) {
        building->second.forMemory = false; // counted for that already
        return;
      }
      building->second.blamed = true;
    }
    ++mFailed[std::string(ShadersOf(line))];
    Write();
  }

  std::string PipelineBuildWatch::Look(
    const std::size_t memory
  )
  {
    const std::lock_guard<std::mutex> lock(mMutex);
    if (mBuilding.size() != 1U) {
      return {};
    }
    auto& [line, build] = *mBuilding.begin();
    if (build.blamed || memory < build.memory + kTooMuchMemory) {
      return {};
    }
    build.blamed = true;
    build.forMemory = true;
    ++mFailed[std::string(ShadersOf(line))];
    Write();
    return line;
  }

  void PipelineBuildWatch::Write() const
  {
    if (mPath.empty()) {
      return;
    }
    std::ofstream file(mPath, std::ios::binary | std::ios::trunc);
    file << kDriver << mDriver << '\n';
    for (const auto& [line, build] : mBuilding) {
      if (!build.blamed) { // else it is among the failed, and a run that ends in it counts once
        file << kBuilding << line << '\n';
      }
    }
    for (const auto& [line, times] : mFailed) {
      file << kFailed << times << ' ' << line << '\n';
    }
  }
} // namespace scfa::gal
