// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "update/UpdateRules.h"

#include <algorithm>
#include <cctype>

namespace moho
{
  namespace
  {
    constexpr std::string_view kNightly = "-nightly";
    constexpr std::size_t kNumberStart = 8; ///< after "2026.11."

    bool IsDigits(
      const std::string_view text
    )
    {
      return !text.empty() && std::ranges::all_of(text, [](const unsigned char c) {
        return std::isdigit(c) != 0;
      });
    }

    std::string_view WithoutNightly(
      const std::string_view version
    )
    {
      return version.ends_with(kNightly) ? version.substr(0, version.size() - kNightly.size()) : version;
    }
  } // namespace

  bool IsReleaseVersion(
    const std::string_view version
  )
  {
    const std::string_view number = WithoutNightly(version);
    return number.size() >= kNumberStart + 3 && IsDigits(number.substr(0, 4)) && number[4] == '.' &&
      IsDigits(number.substr(5, 2)) && number[7] == '.' && IsDigits(number.substr(kNumberStart));
  }

  bool IsOlderRelease(
    const std::string_view a,
    const std::string_view b
  )
  {
    const std::string_view numberA = WithoutNightly(a);
    const std::string_view numberB = WithoutNightly(b);
    if (const int month = numberA.substr(0, kNumberStart).compare(numberB.substr(0, kNumberStart)); month != 0) {
      return month < 0;
    }
    // At least three digits with leading zeros, so the longer number is the larger one.
    if (numberA.size() != numberB.size()) {
      return numberA.size() < numberB.size();
    }
    if (const int number = numberA.compare(numberB); number != 0) {
      return number < 0;
    }
    return a.ends_with(kNightly) && !b.ends_with(kNightly);
  }

  bool IsStaleStage(
    const std::string_view tag,
    const std::string_view running
  )
  {
    return IsReleaseVersion(tag) && IsReleaseVersion(running) && !IsOlderRelease(running, tag);
  }

  bool AllowedReleaseUrl(
    const std::string_view url
  )
  {
    // No "..": it could lead out of the folder the address starts with.
    return url.starts_with("https://github.com/Draiget/scfa-re/releases/download/") && !url.contains("..");
  }

  std::expected<std::pair<std::string, std::string>, std::string> ManifestFile(
    const scfa::online::JsonNode& manifest,
    const std::string& field,
    const std::string& value
  )
  {
    const scfa::online::JsonNode* const files = manifest.Get("files");
    if (files != nullptr && files->kind == scfa::online::JsonNode::Kind::Object) {
      for (const auto& [name, entry] : files->members) {
        std::string sha = entry.String("sha256");
        if (entry.String(field) == value && sha.size() == 64) {
          std::ranges::transform(sha, sha.begin(), [](const unsigned char c) {
            return static_cast<char>(std::tolower(c));
          });
          return std::make_pair(name, sha);
        }
      }
    }
    return std::unexpected("the release has no " + field + " for " + value);
  }

  namespace
  {
    std::string Lower(
      const std::string_view text
    )
    {
      std::string out(text);
      std::ranges::transform(out, out.begin(), [](const unsigned char c) {
        return static_cast<char>(std::tolower(c));
      });
      return out;
    }
  } // namespace

  bool IsRefusedLauncher(
    const std::string_view program,
    const std::string_view product
  )
  {
    std::string name = Lower(program.substr(program.find_last_of("/\\") + 1));
    if (name.ends_with(".exe")) {
      name.resize(name.size() - 4);
    }
    return name == "faforever-rust-client" || Lower(product) == "faforever client";
  }

  std::expected<std::string, std::string> ReleaseListsFile(
    const std::string& manifestText,
    const std::string_view sha256
  )
  {
    const auto manifest = scfa::online::ParseJson(manifestText);
    if (!manifest || manifest->Number("schema") != 1.0 || manifest->String("tag").empty()) {
      return std::unexpected(std::string("its release.json can't be read"));
    }
    const scfa::online::JsonNode* const files = manifest->Get("files");
    if (sha256.size() == 64 && files != nullptr && files->kind == scfa::online::JsonNode::Kind::Object) {
      for (const auto& [name, entry] : files->members) {
        const std::string sha = entry.String("sha256");
        if (entry.String("package").empty() && entry.String("setup").empty() && Lower(sha) == Lower(sha256)) {
          return manifest->String("tag");
        }
      }
    }
    return std::unexpected("the exe isn't a file of release " + manifest->String("tag") + " beside it");
  }

  std::optional<std::string> OutsideLaunchRefusal(
    const OutsideLaunchFacts& facts
  )
  {
    if (!facts.refusedLauncher.empty()) {
      return "The game can't be started from this launcher (" + facts.refusedLauncher +
        ").\n\nStart it from the official FAF client, or from the game's own shortcut.";
    }
    if (facts.gpgnet) {
      if (facts.handoff) {
        return std::string(
          "A launcher started the game both over GPGNet (/gpgnet) and with a handoff (/scfahandoff); it can take only "
          "one.\n\nStart the game from the FAF client again."
        );
      }
      if (facts.nativeNet) {
        return std::string(
          "The game was started over GPGNet (/gpgnet) with its own network (/nativenet). A game started over GPGNet "
          "plays through the FAF client's ICE adapter.\n\nStart the game from the FAF client again."
        );
      }
      if (facts.rejoin) {
        return std::string(
          "A launcher started the game over GPGNet (/gpgnet) to return to a match (/rejoin), which a game started "
          "that way can't do.\n\nStart a new game from the FAF client."
        );
      }
      if (facts.serverSession) {
        return std::string(
          "A launcher started the game over GPGNet (/gpgnet) and to join a game server (/connectserver); a game "
          "started over GPGNet plays through the FAF client's ICE adapter only.\n\nStart the game from the FAF "
          "client again."
        );
      }
      return std::nullopt;
    }
    if (facts.handoff && facts.rejoin) {
      return std::string(
        "A launcher handed the game over to return to a match (/rejoin), which a handed-over game can't do yet: the "
        "game "
        "that crashed held the player's connection to FAF.\n\nStart a new game from the FAF client."
      );
    }
    if (!facts.handoff || facts.testBuild) {
      return std::nullopt;
    }
    if (!facts.release) {
      return "Another program may start only an official release of this engine, and this copy isn't one: " +
        facts.release.error() + ".\n\nInstall the release with scfa-re-setup, or start the game from its own shortcut.";
    }
    return std::nullopt;
  }
} // namespace moho
