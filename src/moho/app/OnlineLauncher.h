// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation (in-game launcher plan, .plans/ingame-launcher, WP4-WP5): the in-game launcher's
// online service in the game client. FAF's sign-in and lobby (scfa_online) and a match the launcher starts inside the
// running game: its switches as runtime launch values (CFG_SetLaunchArgs), the launcher link side (GameLink), the
// replay relay, and the way back to the launcher when the match ends. Nothing here runs, and nothing goes to the
// network, until the launcher's Lua calls one of its functions (FafOnline_*), so a game another launcher started
// behaves as it always did.

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace moho
{
  /** The service's step on the main thread, each frame: the lobby's messages, a match's start and end. */
  void ONLINE_Frame();

  /**
   * Whether the service runs (the launcher's Lua started it): then a minimized window with no game still gets frames
   * (CScApp::Main), so a match found is answered and its alert plays.
   */
  [[nodiscard]] bool ONLINE_Running();

  /**
   * For ExitApplication. While a match the in-game launcher started runs, quitting ends that match and brings the
   * player back to the launcher instead: in launcher mode a finished game never quits.
   */
  [[nodiscard]] bool ONLINE_ReturnToLauncherInsteadOfQuitting();

  /** Ends the service (its threads, the lobby connection), before launcher link goes at the program's end. */
  void ONLINE_Shutdown();

  // For the launcher's replays and mods (LauncherLibrary.cpp).

  /** Where the launcher keeps its files: %LOCALAPPDATA%, $XDG_DATA_HOME or ~/.local/share, then scfa-re/online
   * (scfa-re/online before 2026-12-08, moved over). */
  [[nodiscard]] std::filesystem::path ONLINE_DataFolder();
  /** FAF's API (https://api.faforever.com, the test server's, or a test stack's). */
  [[nodiscard]] std::string ONLINE_ApiBase();
  /** The chosen FAF server's content server (mods, map pictures): https://content.faforever.com or the test one. */
  [[nodiscard]] std::string ONLINE_ContentBase();
  /** The chosen FAF server's replay host: https://replay.faforever.com or the test one. */
  [[nodiscard]] std::string ONLINE_ReplayBase();
  /** The chosen FAF server's website, whose news the launcher shows: https://direct.faforever.com or the test one. */
  [[nodiscard]] std::string ONLINE_WebsiteBase();
  /** The player's FAF access token, refreshed when near its end; for a worker thread. The error when not signed in. */
  [[nodiscard]] std::expected<std::string, std::string> ONLINE_AccessToken();
  /** The FAF init file the game runs on (its folder is FAF's bin folder); empty when it isn't on FAF's files. */
  [[nodiscard]] std::filesystem::path ONLINE_InitFile();
  /** That file, and while the game runs on a replay's own game files also the one it goes back to. */
  [[nodiscard]] std::vector<std::filesystem::path> ONLINE_InitFiles();

  /** Stops the library's downloads and searches (LauncherLibrary.cpp), before the service they sign in with goes. */
  void LIBRARY_Shutdown();

  /** A library job (LauncherLibrary.cpp) as LIBRARY_PollJob finds it. */
  struct LibraryJobState
  {
    bool done = false;   ///< finished: `failed` says how
    bool failed = false; ///< then `message` says why
    std::uint64_t received = 0;
    std::uint64_t total = 0; ///< 0: not known (yet)
    std::string message;     ///< done: a map's folder; failed: why
    std::string waiting;     ///< a download waiting for the network: why
  };

  /** Whether the game's file system has a map in the folder `folder`: a <name>_scenario.lua in /maps/<folder>. */
  [[nodiscard]] bool LIBRARY_HasMap(const std::string& folder);
  /**
   * Starts getting the map `folder` as FAF's client does before a game: a generated map (neroxis_map_generator_...) is
   * made by FAF's map generator.
   */
  [[nodiscard]] std::expected<int, std::string> LIBRARY_FetchMap(const std::string& folder);
  /**
   * The job `id` now; on the main thread. A finished map is mounted at /maps/<folder> here, and a finished or failed
   * job is forgotten after this answer.
   */
  [[nodiscard]] LibraryJobState LIBRARY_PollJob(int id);

  /** Ends the update and game files downloads (moho/app/LauncherUpdates.cpp). */
  void UPDATES_Shutdown();

  // What goes on once the player has left the app on a phone (moho/app/BackgroundRule.h), on the main thread.

  /**
   * Whether the launcher waits for an answer the player asked for: a sign-in in the browser, a match, a server's lobby.
   */
  [[nodiscard]] bool ONLINE_Asking();
  /** Whether a map, a mod or a replay is being downloaded or unpacked. */
  [[nodiscard]] bool LIBRARY_Downloading();
  /** Whether an update or FAF's game files are being downloaded. */
  [[nodiscard]] bool UPDATES_Downloading();
} // namespace moho
