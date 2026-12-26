// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Added in our engine implementation (standalone install): FAF's game files kept at FAF's latest version without
// FAF's client. The launcher downloads the files that changed into a staging folder in FAF's data folder while the
// game runs (FafGameFiles_Update, moho/app/LauncherUpdates.cpp); the next start moves them into place before
// anything is mounted, since the running game holds its .nx2 files open. A staging folder is used only once its list
// is written, so a download cut short is never applied, and an apply changes every file or none.
//
// Startup code (DISK_SetupDataAndSearchPaths) calls it, so it lives with it in every build, the server's too.

#include <filesystem>
#include <string>
#include <vector>

namespace moho
{
  /** FAF's data folder an init file belongs to: the folder above its bin/, or. */
  [[nodiscard]] std::filesystem::path GAMEFILES_DataFolder(const std::filesystem::path& initScript);

  /** The staging folder in FAF's data folder `fafData` (the folder bin/ and gamedata/ are in). */
  [[nodiscard]] std::filesystem::path GAMEFILES_StagingFolder(const std::filesystem::path& fafData);

  /** A staged update: the featured mod and game version it brings, and its files as "<group>/<name>". */
  struct GameFilesStage
  {
    std::string mod;
    int version = 0;
    std::vector<std::string> files;
  };

  /** Writes the list that makes a staging folder complete (its files must be in it already). */
  [[nodiscard]] bool GAMEFILES_WriteStage(const std::filesystem::path& fafData, const GameFilesStage& stage);

  /** The staged update in `fafData`, if a complete one is there. */
  [[nodiscard]] bool GAMEFILES_ReadStage(const std::filesystem::path& fafData, GameFilesStage& stage);

  /** What this start's apply came to: none tried, done, or refused (a file in use), with the log line. */
  struct GameFilesApply
  {
    bool tried = false;
    bool ok = false;
    std::string message;
  };

  /** How long GAMEFILES_ApplyStaged waits for a file another program holds before it refuses the update. */
  enum class GameFilesApplyWait
  {
    GameBefore, // at start-up: the game this start replaces gets up to 10 seconds to close its files
    None        // while the game runs (DISK_RemountGameData): one try, the frame doesn't stall
  };

  /**
   * With the init file the game runs on (FAF's bin/init_<mod>.lua): moves a complete staged update of that featured mod
   * into FAF's data folder and sets fa_path.lua's GameType and GameVersion.
   */
  std::string GAMEFILES_ApplyStaged(
    const std::filesystem::path& initScript,
    GameFilesApplyWait wait = GameFilesApplyWait::GameBefore
  );

  /**
   * Copies a `bin/` file already installed in FAF's data folder (`installedBinFile`) into `initScript`'s bin folder
   * when the start folder differs (as with scfa-launch). Returns empty string on success or why copying failed.
   */
  [[nodiscard]] std::string
  GAMEFILES_CopyBinFileToStart(const std::filesystem::path& initScript, const std::filesystem::path& installedBinFile);

  /**
   * Moves a featured mod's newly downloaded files from `staging` into FAF's data folder (without touching
   * `fa_path.lua` or the running mod's `.scfa-game-update` staging folder). Moves `bin/` entries last and rolls back
   * every file in `fafData` on failure while installing into `fafData`; once `fafData` is updated, removes backups and
   * `staging` and then syncs `bin/` files into `initScript`'s bin folder when the start folder differs. Returns an
   * empty string on success, or why it failed.
   */
  [[nodiscard]] std::string GAMEFILES_InstallStaged(
    const std::filesystem::path& initScript,
    const std::filesystem::path& staging,
    const std::vector<std::string>& entries
  );

  /** This start's apply (GAMEFILES_ApplyStaged), for the launcher: a refused one isn't retried by a restart. */
  [[nodiscard]] const GameFilesApply& GAMEFILES_LastApply();
} // namespace moho
