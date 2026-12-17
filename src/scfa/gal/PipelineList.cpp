// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: see PipelineList.h.

#include "PipelineList.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <utility>

namespace scfa::gal
{
  namespace
  {
    constexpr std::string_view kNoShader = "-";

    /** Cuts the text before the next `separator` off `text`. */
    std::string_view CutBefore(
      std::string_view& text,
      const char separator
    )
    {
      const std::size_t end = std::min(text.find(separator), text.size());
      const std::string_view part = text.substr(0U, end);
      text.remove_prefix(std::min(end + 1U, text.size()));
      return part;
    }
  } // namespace

  std::string WritePipelineLine(
    const ListedPipeline& pipeline
  )
  {
    std::string line = pipeline.effect;
    for (const std::string& shader : pipeline.shaders) {
      line += ' ';
      line += shader.empty() ? kNoShader : std::string_view(shader);
    }
    for (const std::uint32_t number : pipeline.state) {
      line += ' ';
      line += std::to_string(number);
    }
    return line;
  }

  std::optional<ListedPipeline> ReadPipelineLine(
    std::string_view line
  )
  {
    if (line.empty() || line.front() == '#') {
      return std::nullopt;
    }
    ListedPipeline pipeline;
    pipeline.effect = CutBefore(line, ' ');
    for (std::string& shader : pipeline.shaders) {
      const std::string_view name = CutBefore(line, ' ');
      if (name.empty()) {
        return std::nullopt;
      }
      shader = (name == kNoShader) ? std::string_view{} : name;
    }
    while (!line.empty()) {
      const std::string_view text = CutBefore(line, ' ');
      std::uint32_t number = 0U;
      const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
      if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
      }
      pipeline.state.push_back(number);
    }
    return pipeline;
  }

  void PipelineList::Read(
    std::string_view text
  )
  {
    // Only lines with their end: a process that stopped while it wrote can have left the last one short.
    for (std::size_t end = text.find('\n'); end != std::string_view::npos; end = text.find('\n')) {
      std::string_view line = CutBefore(text, '\n');
      if (line.ends_with('\r')) {
        line.remove_suffix(1U);
      }
      std::optional<ListedPipeline> pipeline = ReadPipelineLine(line);
      if (pipeline.has_value() && mKnown.insert(WritePipelineLine(*pipeline)).second) {
        mWaiting.push_back(std::move(*pipeline));
      }
    }
  }

  void PipelineList::Open(
    const std::string_view game,
    std::string ownPath
  )
  {
    mWaiting.clear();
    mAside.clear();
    mKnown.clear();
    mOwnPath = std::move(ownPath);
    Read(game);
    if (mOwnPath.empty()) {
      return;
    }
    std::string own;
    if (std::ifstream file(mOwnPath, std::ios::binary); file) {
      own.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    if (static_cast<std::size_t>(std::count(own.begin(), own.end(), '\n')) > kMaxOwnPipelines) {
      own.erase(0U, own.find('\n', own.size() / 2U) + 1U);
      std::ofstream(mOwnPath, std::ios::binary | std::ios::trunc) << own;
    }
    Read(own);
  }

  void PipelineList::Add(
    const ListedPipeline& pipeline
  )
  {
    std::string line = WritePipelineLine(pipeline);
    if (mOwnPath.empty() || mKnown.contains(line)) {
      return;
    }
    std::ofstream(mOwnPath, std::ios::binary | std::ios::app) << line << '\n';
    mKnown.insert(std::move(line));
  }
} // namespace scfa::gal
