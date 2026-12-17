// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation: the startup check of how the game was started, run by WinMain and the Linux
// client's main before anything else reads the command line.
//
// The game normally starts from its own shortcut and runs its lobby itself (the in-game launcher). A FAF client may
// start it in two ways:
//
// - a handoff (`/scfahandoff`, docs/LAUNCHER_HANDOFF.md): the client hands the game its sign-in and the game to play,
//   and the game plays over its own network;
// - the legacy launch (`/gpgnet <host:port>`, docs/LEGACY_GPGNET.md): FAF's Java client and its ICE adapter run the
//   lobby over GPGNet, as for the original game. Taken for any featured mod and any build, but never with
//   `/scfahandoff`, `/nativenet`, `/rejoin` or `/connectserver`.
//
// The handoff needs:
//
// - an official release: release.json and release.json.sig lie next to the exe (scfa-re-setup and the updater put
//   them there), the signature checks against the release key compiled in (ReleaseSigning.h), and release.json lists
//   a game file with the SHA-256 this exe has (by content: a launcher may name it otherwise);
// - a launcher this engine doesn't refuse (UpdateRules.h, IsRefusedLauncher), which is refused whatever it asks, the
//   legacy launch too.
//
// Test builds for the multiplayer test rigs (build.ps1 -Name, SCFA_EXTERNAL_LAUNCH_LINK) skip the first.

#include <optional>
#include <string>

namespace moho
{
  /**
   * Checks how the game was started and tells CFG_GetArgOption whether the command line's `/scfahandoff` or `/gpgnet`
   * may be used.
   * Returns the message for the player when the game must not start, after writing it to the log.
   */
  [[nodiscard]] std::optional<std::string> APP_CheckOutsideLaunch();
} // namespace moho
