// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
//
// What stands in cmake/settings/tools.cmake, for each rule that compares something with it.
#pragma once

#include "Rules.h"

namespace rules
{
  inline constexpr const char* kTools = "cmake/settings/tools.cmake";

  /**
   * The rows of tools.cmake with what stands behind each word of the row, by their names: "LINUX llvm" of a tool,
   * "LIBRARY SDL3" of a library, "IMAGE go" of a server's image.
   */
  using Tools = std::map<std::string, std::map<std::string, std::vector<std::string>>>;

  inline Tools ToolsOf(
    const Texts& texts
  )
  {
    static const std::regex keys(
      "RELEASE|NEWEST|HELD|PACKAGE|SHA256|SIGNED|UNCHECKED|LICENSE|FOR|PATCH|URL|MIRROR|FOLDER|FILE|"
      "SUBMODULE|COMMIT|TAG|FREE|PROOF|NOTES|JUDGED"
    );
    static const std::map<std::string, std::string> kinds{
      {"scfa_tool", ""}, {"scfa_library", "LIBRARY "}, {"scfa_image", "IMAGE "}
    };
    Tools tools;
    for (const Command& row : CommandsOf(texts, R"(cmake/settings/tools\.cmake)")) {
      const auto kind = kinds.find(row.name);
      if (kind == kinds.end()) {
        continue;
      }
      const std::size_t first = kind->second.empty() ? 2 : 1; // a tool has its system before its name
      auto& tool = tools[kind->second + row.At(0) + (first == 2 ? " " + row.At(1) : "")];
      std::string key;
      for (std::size_t i = first; i < row.words.size(); ++i) {
        const std::string& word = row.words[i].text;
        if (std::regex_match(word, keys)) {
          key = word;
          tool[key];
        } else {
          tool[key].push_back(word);
        }
      }
    }
    return tools;
  }

  inline std::string ValueOf(
    const Tools& tools,
    const std::string& name,
    const std::string& key = "RELEASE"
  )
  {
    const auto tool = tools.find(name);
    if (tool == tools.end() || !tool->second.contains(key) || tool->second.at(key).empty()) {
      return "";
    }
    return tool->second.at(key).front();
  }

  /** The version in a RELEASE: that of an image without its name, its other words and its digest. */
  inline std::string VersionIn(
    const std::string& release
  )
  {
    std::string version = release.substr(0, release.find('@'));
    if (version.size() != release.size()) {
      version.erase(0, version.rfind(':') + 1);
    }
    static const std::regex numbers(R"(\d+(\.\d+)+)");
    std::smatch found;
    return std::regex_search(version, found, numbers) ? found.str() : version;
  }

  /**
   * The values that the file is the only source of, each with the name of its row: versions, commits and digests. A
   * rule that looks for copies takes them from here.
   */
  inline std::map<std::string, std::string> ValuesOf(
    const Tools& tools
  )
  {
    static const std::regex digest("[0-9a-f]{40}|[0-9a-f]{64}");
    std::map<std::string, std::string> values;
    for (const auto& [name, tool] : tools) {
      for (const auto& [key, words] : tool) {
        for (const std::string& word : words) {
          if (key == "RELEASE") {
            values.emplace(VersionIn(word), name);
          }
          const std::string last = word.substr(word.rfind(':') + 1); // of an image
          if (std::regex_match(last, digest)) {
            values.emplace(last, name);
          }
        }
      }
    }
    return values;
  }

  /** Something in a line that can be a version. */
  struct VersionAt
  {
    std::string value;     ///< `1.2.3` for `1_2_3` too, or a commit, a digest or a month such as may2026
    std::size_t begin = 0; ///< in the line
    std::size_t end = 0;
  };

  /**
   * The versions in a line: numbers with dots between them, three numbers with `_`, eight or more digits of a commit or
   * a digest, and a month with its year. One loop over the characters, as a rule asks this for each line of the
   * project.
   */
  inline std::vector<VersionAt> VersionsIn(
    const std::string_view line
  )
  {
    const auto digit = [](const char c) {
      return c >= '0' && c <= '9';
    };
    const auto low = [](const char c) {
      return c >= 'a' && c <= 'z';
    };
    const auto word = [&](const char c) {
      return digit(c) || low(c) || (c >= 'A' && c <= 'Z');
    };
    std::vector<VersionAt> all;
    for (std::size_t at = 0; at < line.size();) {
      if (!word(line[at])) {
        ++at;
        continue;
      }
      std::size_t end = at;
      bool digits = false;
      bool letters = false;
      bool hex = true;
      while (end < line.size() && word(line[end])) {
        digits |= digit(line[end]);
        letters |= !digit(line[end]);
        hex &= digit(line[end]) || (line[end] >= 'a' && line[end] <= 'f');
        ++end;
      }
      const std::size_t size = end - at;
      if (!digits) {
        at = end;
        continue;
      }
      if (hex && (size == 40 || size == 64 || (letters && size >= 8 && size < 40))) {
        all.push_back({std::string(line.substr(at, size)), at, end});
        at = end;
        continue;
      }
      if (size == 7 && low(line[at]) && low(line[at + 1]) && low(line[at + 2]) && line.substr(at + 3, 2) == "20") {
        all.push_back({std::string(line.substr(at, size)), at, end});
        at = end;
        continue;
      }
      // `v1.2`, `go1.2` and `SDL3-3.4`: the numbers begin at the last letter of the word
      std::size_t begin = end;
      while (begin > at && digit(line[begin - 1])) {
        --begin;
      }
      if (begin == end) {
        at = end;
        continue;
      }
      for (const char between : {'.', '_'}) {
        std::string value(line.substr(begin, end - begin));
        std::size_t last = end;
        std::size_t groups = 1;
        while (last + 1 < line.size() && line[last] == between && digit(line[last + 1])) {
          value += '.';
          for (++last; last < line.size() && digit(line[last]); ++last) {
            value += line[last];
          }
          ++groups;
        }
        if (groups >= (between == '.' ? 2U : 3U)) {
          all.push_back({std::move(value), begin, last});
          end = last;
          break;
        }
      }
      at = end;
    }
    return all;
  }

  /** The versions of three numbers, commits and digests of a file, by their lines; not those of a source's address. */
  inline std::vector<std::pair<int, std::string>> LongVersionsOf(
    const std::string& file,
    const std::string& text
  )
  {
    std::vector<std::pair<int, std::string>> all;
    for (const auto& [number, line] : Lines(text)) {
      for (const VersionAt& version : VersionsIn(line)) {
        const bool three = std::ranges::count(version.value, '.') >= 2;
        // The address of a source at the release that somebody read is a fact about that release.
        if (
          (three || version.value.size() == 40 || version.value.size() == 64) &&
          !line.substr(0, version.begin).contains("/blob/")
        ) {
          all.emplace_back(number, version.value);
        }
      }
    }
    return all;
  }
} // namespace rules
