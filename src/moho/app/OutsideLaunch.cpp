// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: the startup check of how the game was started
// (moho/app/OutsideLaunch.h).

#include "moho/app/OutsideLaunch.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "scfa/core/algorithms/SHA256.h"
#include "scfa/core/containers/String.h"
#include "scfa/core/utils/Logging.h"
#include "moho/app/LauncherPaths.h"
#include "update/ReleaseSigning.h"
#include "update/UpdateRules.h"
#include "update/Utf8Path.h"
#include "moho/misc/StartupHelpers.h"
#include "platform/Process.h"

namespace
{
  /// How far up the launcher can be: a wrapper (a shell, Wine and its loader, a container) sits in between.
  constexpr int kAncestorDepth = 8;

  /** Whether `option` is one of the real command line's arguments (any case). */
  bool HasArg(
    const std::vector<std::string>& args,
    const char* const option
  )
  {
    for (const std::string& arg : args) {
      if (scfa::STR_CompareNoCase(arg.c_str(), option) == 0) {
        return true;
      }
    }
    return false;
  }

  /** A whole file, or nothing when it can't be read. */
  std::optional<std::string> ReadWhole(
    const std::filesystem::path& path
  )
  {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      return std::nullopt;
    }
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  }

  /** A file's SHA-256 as lowercase hex, or empty when it can't be read. */
  std::string FileSha256(
    const std::filesystem::path& path
  )
  {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      return {};
    }
    scfa::SHA256 sha;
    std::vector<char> buffer(1 << 20);
    while (in) {
      in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      sha.Update(buffer.data(), static_cast<std::size_t>(in.gcount()));
    }
    constexpr char kDigits[] = "0123456789abcdef";
    std::string hex;
    for (const std::uint8_t byte : sha.Snapshot()) {
      hex += kDigits[byte >> 4];
      hex += kDigits[byte & 0x0F];
    }
    return hex;
  }

  /** The official release this exe is (its tag), or why it isn't one. */
  std::expected<std::string, std::string> OwnRelease()
  {
    const auto program = platform::process::CurrentProgram();
    if (!program) {
      return std::unexpected(program.error());
    }
    const std::filesystem::path exe = moho::PathFromUtf8(*program);
    const std::filesystem::path folder = exe.parent_path();
    const auto manifest = ReadWhole(folder / "release.json");
    const auto signature = ReadWhole(folder / "release.json.sig");
    if (!manifest || !signature) {
      return std::unexpected(std::string("there is no signed release.json next to it"));
    }
    if (!moho::VerifyReleaseSignature(*manifest, *signature)) {
      return std::unexpected(std::string("the release.json next to it isn't signed by this project's release key"));
    }
    return moho::ReleaseListsFile(*manifest, FileSha256(exe));
  }

  /** The base name of a launcher's file, for the message. */
  std::string BaseName(
    const std::string& program
  )
  {
    const std::size_t slash = program.find_last_of("/\\");
    return slash == std::string::npos ? program : program.substr(slash + 1);
  }
} // namespace

std::optional<std::string> moho::APP_CheckOutsideLaunch()
{
  const std::vector<std::string> args = platform::process::CurrentArgs();
  OutsideLaunchFacts facts;
  facts.handoff = HasArg(args, "/scfahandoff");
  facts.gpgnet = HasArg(args, "/gpgnet");
  facts.nativeNet = HasArg(args, "/nativenet");
  facts.serverSession = HasArg(args, "/connectserver");
  facts.rejoin = HasArg(args, "/rejoin");
  facts.testBuild = CFG_AcceptsExternalLaunchLink();
  for (const platform::process::Ancestor& ancestor : platform::process::Ancestors(kAncestorDepth)) {
    if (IsRefusedLauncher(ancestor.program, ancestor.product)) {
      facts.refusedLauncher = BaseName(ancestor.program);
      break;
    }
  }
  // Only the handoff asks for an official release; a GPGNet start is taken from any build.
  if (facts.handoff && !facts.gpgnet && !facts.testBuild && facts.refusedLauncher.empty()) {
    facts.release = OwnRelease();
  }

  const std::optional<std::string> refusal = OutsideLaunchRefusal(facts);
  CFG_SetExternalLaunchLinkAllowed(facts.handoff && !refusal.has_value());
  CFG_SetLegacyGpgNetAllowed(facts.gpgnet && !refusal.has_value());
  if (refusal) {
    scfa::Warnf("Startup: refused: %s", refusal->c_str());
  } else if (facts.gpgnet) {
    scfa::Logf(
      "Startup: legacy launch, the FAF client's ICE adapter runs the lobby over GPGNet (%s)",
      facts.testBuild ? "test build" : "any featured mod"
    );
  } else if (facts.handoff) {
    const std::string how = facts.testBuild ? std::string("test build") : "release " + *facts.release;
    scfa::Logf("Startup: a launcher hands the game its sign-in and game (%s)", how.c_str());
  }
  return refusal;
}
