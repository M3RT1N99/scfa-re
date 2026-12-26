// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (standalone install): see
// GameFilesUpdate.h.

#include "moho/misc/GameFilesUpdate.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <thread>
#include <utility>

namespace
{
  constexpr const char* kStagingName = ".scfa-game-update";
  constexpr const char* kListName = "ready.txt";
  constexpr const char* kListHeader = "scfa-game-update 1";
  constexpr const char* kAsideSuffix = ".scfa-old";

  moho::GameFilesApply gLastApply;

  /** A path as UTF-8 text, for the log; never throws for a name the code page lacks. */
  std::string Utf8(
    const std::filesystem::path& path
  )
  {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
  }

  std::string Lower(
    std::string text
  )
  {
    std::ranges::transform(text, text.begin(), [](const unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });
    return text;
  }

  /** "<group>/<name>", each one plain name: nothing in the list leaves FAF's data folder. */
  bool PlainEntry(
    const std::string& entry
  )
  {
    const std::size_t slash = entry.find('/');
    if (slash == std::string::npos || entry.find('/', slash + 1) != std::string::npos) {
      return false;
    }
    for (const std::string& part : {entry.substr(0, slash), entry.substr(slash + 1)}) {
      if (part.empty() || part == "." || part == ".." || part.find_first_of("\\:") != std::string::npos) {
        return false;
      }
    }
    return true;
  }

  std::filesystem::path EntryPath(
    const std::filesystem::path& root,
    const std::string& entry
  )
  {
    const std::size_t slash = entry.find('/');
    return root / entry.substr(0, slash) / entry.substr(slash + 1);
  }

  std::filesystem::path Aside(
    const std::filesystem::path& file
  )
  {
    std::filesystem::path aside = file;
    aside += kAsideSuffix;
    return aside;
  }

  /**
   * A name to put `file` aside under that nothing holds. The plain one can stay taken for the rest of the session: an
   * earlier update's file put aside there is still open in the file system built before it (FILE_SHARE_DELETE).
   */
  std::filesystem::path FreeAside(
    const std::filesystem::path& file
  )
  {
    std::filesystem::path chosen;
    for (int n = 0; n < 10; ++n) {
      std::filesystem::path candidate = Aside(file);
      if (n > 0) {
        candidate += "." + std::to_string(n);
      }
      std::error_code error;
      std::filesystem::remove(candidate, error);
      if (chosen.empty() && !std::filesystem::exists(candidate, error) && !error) {
        chosen = candidate;
      }
    }
    return chosen.empty() ? Aside(file) : chosen;
  }

  /** The featured mod an init file runs: init_faf.lua -> faf; "" for any other name. */
  std::string InitMod(
    const std::filesystem::path& init
  )
  {
    const std::string name = Lower(Utf8(init.filename()));
    if (name.size() <= 9 || !name.starts_with("init_") || !name.ends_with(".lua")) {
      return {};
    }
    return name.substr(5, name.size() - 9);
  }

  /** fa_path.lua with GameType and GameVersion set; every other line (the install, the vault) kept. */
  void SetFaPathVersion(
    const std::filesystem::path& fafData,
    const std::string& mod,
    const int version
  )
  {
    const std::filesystem::path file = fafData / "fa_path.lua";
    std::ifstream in(file, std::ios::binary);
    if (!in) {
      return; // FAF's init file can't run without it anyway; setup or FAF's client writes it
    }
    std::string kept;
    std::string line;
    while (std::getline(in, line)) {
      if (!line.empty() && line.back() == '\r') {
        line.pop_back();
      }
      const std::string key = line.substr(0, line.find_first_of(" =\t"));
      if (key != "GameType" && key != "GameVersion") {
        kept += line + "\n";
      }
    }
    in.close();
    kept += "GameType = \"" + mod + "\"\nGameVersion = \"" + std::to_string(version) + "\"\n";
    std::ofstream(file, std::ios::binary | std::ios::trunc) << kept;
  }

  /** fa_path.lua's GameType and GameVersion (FAF's client writes them for the game files it put there last). */
  std::pair<std::string, int> FaPathVersion(
    const std::filesystem::path& fafData
  )
  {
    std::ifstream in(fafData / "fa_path.lua", std::ios::binary);
    std::pair<std::string, int> found{{}, 0};
    std::string line;
    while (std::getline(in, line)) {
      const std::size_t equals = line.find('=');
      const std::size_t open = line.find('"');
      const std::size_t close = open == std::string::npos ? open : line.find('"', open + 1);
      if (equals == std::string::npos || close == std::string::npos) {
        continue;
      }
      std::string key = line.substr(0, equals);
      key.erase(key.find_last_not_of(" \t") + 1);
      const std::string value = line.substr(open + 1, close - open - 1);
      if (key == "GameType") {
        found.first = value;
      } else if (key == "GameVersion") {
        found.second = std::atoi(value.c_str());
      }
    }
    return found;
  }

  /**
   * Moves `from` to `to`, trying again for a while: a start that follows a restart (the launcher's, to put these files
   * in place) can run before the game it replaces has closed the files.
   */
  void MovePatiently(
    const std::filesystem::path& from,
    const std::filesystem::path& to,
    const std::chrono::steady_clock::time_point until,
    std::error_code& error
  )
  {
    for (;;) {
      std::filesystem::rename(from, to, error);
      if (!error || std::chrono::steady_clock::now() >= until) {
        return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
  }

  std::string Refused(
    const moho::GameFilesStage& stage,
    const std::string& entry,
    const std::error_code& error
  )
  {
    return "FAF game files " + stage.mod + " " + std::to_string(stage.version) + " not applied: " + entry +
      " can't be replaced (" + error.message() +
      "; another game or FAF's client may have it open); nothing "
      "changed, the update stays staged";
  }
} // namespace

std::filesystem::path moho::GAMEFILES_DataFolder(
  const std::filesystem::path& initScript
)
{
  std::error_code error;
  const std::filesystem::path data = std::filesystem::absolute(initScript, error).parent_path().parent_path();
  // canonical follows symbolic links and, on Windows, junctions too.
  const std::filesystem::path real = std::filesystem::canonical(data / "gamedata", error);
  if (error) {
    return data;
  }
  const std::filesystem::path here = std::filesystem::canonical(data, error);
  if (error || real.parent_path() == here) {
    return data;
  }
  return real.parent_path();
}

std::filesystem::path moho::GAMEFILES_StagingFolder(
  const std::filesystem::path& fafData
)
{
  return fafData / kStagingName;
}

bool moho::GAMEFILES_WriteStage(
  const std::filesystem::path& fafData,
  const GameFilesStage& stage
)
{
  std::ostringstream text;
  text << kListHeader << "\nmod " << stage.mod << "\nversion " << stage.version << "\n";
  for (const std::string& entry : stage.files) {
    if (!PlainEntry(entry)) {
      return false;
    }
    text << "file " << entry << "\n";
  }
  const std::filesystem::path list = GAMEFILES_StagingFolder(fafData) / kListName;
  std::filesystem::path part = list;
  part += ".part";
  {
    std::ofstream out(part, std::ios::binary | std::ios::trunc);
    out << text.str();
    if (!out) {
      return false;
    }
  }
  std::error_code error;
  std::filesystem::rename(part, list, error);
  return !error;
}

bool moho::GAMEFILES_ReadStage(
  const std::filesystem::path& fafData,
  GameFilesStage& stage
)
{
  std::ifstream in(GAMEFILES_StagingFolder(fafData) / kListName, std::ios::binary);
  std::string line;
  if (!in || !std::getline(in, line) || line != kListHeader) {
    return false;
  }
  stage = {};
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.starts_with("mod ")) {
      stage.mod = line.substr(4);
    } else if (line.starts_with("version ")) {
      stage.version = std::atoi(line.c_str() + 8);
    } else if (line.starts_with("file ") && PlainEntry(line.substr(5))) {
      stage.files.push_back(line.substr(5));
    } else if (!line.empty()) {
      return false;
    }
  }
  return !stage.mod.empty() && stage.version > 0;
}

std::string moho::GAMEFILES_ApplyStaged(
  const std::filesystem::path& initScript,
  const GameFilesApplyWait wait
)
{
  gLastApply = {};
  const std::filesystem::path fafData = GAMEFILES_DataFolder(initScript);
  GameFilesStage stage;
  if (!GAMEFILES_ReadStage(fafData, stage)) {
    return {};
  }
  const std::string mod = InitMod(initScript);
  if (mod != stage.mod) {
    // Staged for another featured mod's start: kept until that one starts, or the launcher stages this one's.
    return "FAF game files " + stage.mod + " " + std::to_string(stage.version) + " stay staged: this start runs " +
      (mod.empty() ? Utf8(initScript.filename()) : mod);
  }
  const std::filesystem::path staging = GAMEFILES_StagingFolder(fafData);
  std::error_code error;
  // FAF's client (or setup) may have brought the folder to a newer version since: never go back. The same version
  // goes in: the launcher staged files of the folder's own version that differ from FAF's (one damaged, removed or
  // changed by hand), and dropping them would stage them again at every check, never to go in. FAF's client
  // putting this version's files there after the staging is caught below by their write times.
  if (const auto [type, version] = FaPathVersion(fafData); type == mod && version > stage.version) {
    std::filesystem::remove_all(staging, error);
    return "FAF game files " + mod + " " + std::to_string(stage.version) + " dropped: the folder has " +
      std::to_string(version) + " already";
  }
  // Nor over a folder that changed after the files were staged (FAF's client played another featured mod since,
  // and brought faf's files to a version this stage may be older than): the launcher checks again.
  {
    const auto staged = std::filesystem::last_write_time(staging / kListName, error);
    for (const std::string& entry : stage.files) {
      std::error_code missing;
      const std::filesystem::path to = EntryPath(fafData, entry);
      if (!error && std::filesystem::exists(to, missing) && std::filesystem::last_write_time(to, missing) > staged) {
        std::filesystem::remove_all(staging, error);
        return "FAF game files " + mod + " " + std::to_string(stage.version) + " dropped: " + entry +
          " changed after they were staged";
      }
    }
  }
  gLastApply.tried = true;
  struct Move
  {
    std::string entry;
    std::filesystem::path from;
    std::filesystem::path to;
    bool replaces = false;
    std::filesystem::path aside; // where the file it replaces waits until every file is in place
  };
  std::vector<Move> moves;
  for (const std::string& entry : stage.files) {
    Move move{entry, EntryPath(staging, entry), EntryPath(fafData, entry), false, {}};
    if (!std::filesystem::exists(move.from, error)) {
      // Not a file in use: the launcher stages the update again this session, and a restart applies it.
      gLastApply.tried = false;
      std::filesystem::remove(staging / kListName, error);
      return "FAF game files " + mod + " " + std::to_string(stage.version) + " not applied: " + entry +
        " is missing from the staging folder";
    }
    move.replaces = std::filesystem::exists(move.to, error);
    moves.push_back(std::move(move));
  }
  // First every file it replaces goes aside: Windows refuses that for a file another program has open, and then
  // nothing has changed yet. At start-up the game this start replaces gets up to 10 seconds to close them; while
  // the game runs there is one try (the game's own archives are open with FILE_SHARE_DELETE and move).
  const auto until =
    std::chrono::steady_clock::now() + std::chrono::seconds(wait == GameFilesApplyWait::GameBefore ? 10 : 0);
  std::size_t aside = 0;
  for (; aside < moves.size(); ++aside) {
    if (!moves[aside].replaces) {
      continue;
    }
    moves[aside].aside = FreeAside(moves[aside].to);
    MovePatiently(moves[aside].to, moves[aside].aside, until, error);
    if (error) {
      const std::string why = Refused(stage, moves[aside].entry, error);
      for (std::size_t i = 0; i < aside; ++i) {
        if (moves[i].replaces) {
          std::filesystem::rename(moves[i].aside, moves[i].to, error);
        }
      }
      gLastApply.message = why;
      return why;
    }
  }
  std::size_t moved = 0;
  for (; moved < moves.size(); ++moved) {
    std::filesystem::create_directories(moves[moved].to.parent_path(), error);
    std::filesystem::rename(moves[moved].from, moves[moved].to, error);
    if (error) {
      const std::string why = Refused(stage, moves[moved].entry, error);
      for (std::size_t i = 0; i < moves.size(); ++i) {
        if (i < moved) {
          std::filesystem::rename(moves[i].to, moves[i].from, error);
        }
        if (moves[i].replaces) {
          std::filesystem::rename(moves[i].aside, moves[i].to, error);
        }
      }
      gLastApply.message = why;
      return why;
    }
  }
  const std::filesystem::path startBin = std::filesystem::absolute(initScript, error).parent_path();
  for (const Move& move : moves) {
    if (move.replaces) {
      std::filesystem::remove(move.aside, error);
    }
    // A start from a folder of its own (scfa-launch) runs its copies of FAF's init files: this start takes the new.
    if (move.entry.starts_with("bin/") && !std::filesystem::equivalent(startBin, move.to.parent_path(), error)) {
      std::filesystem::copy_file(
        move.to, startBin / move.to.filename(), std::filesystem::copy_options::overwrite_existing, error
      );
    }
  }
  SetFaPathVersion(fafData, mod, stage.version);
  std::filesystem::remove_all(staging, error);
  gLastApply.ok = true;
  gLastApply.message = "FAF game files " + mod + " " + std::to_string(stage.version) + ": " +
    std::to_string(moves.size()) + " file(s) moved into " + Utf8(fafData);
  return gLastApply.message;
}

std::string moho::GAMEFILES_CopyBinFileToStart(
  const std::filesystem::path& initScript,
  const std::filesystem::path& installedBinFile
)
{
  std::error_code error;
  const std::filesystem::path startBin = std::filesystem::absolute(initScript, error).parent_path();
  std::error_code equivError;
  const bool sameBin = std::filesystem::equivalent(startBin, installedBinFile.parent_path(), equivError) && !equivError;
  if (sameBin) {
    return {};
  }
  std::error_code copyError;
  std::filesystem::create_directories(startBin, copyError);
  copyError.clear();
  std::filesystem::copy_file(
    installedBinFile,
    startBin / installedBinFile.filename(),
    std::filesystem::copy_options::overwrite_existing,
    copyError
  );
  if (copyError) {
    return "can't copy bin/" + Utf8(installedBinFile.filename()) + " to " + Utf8(startBin) + ": " + copyError.message();
  }
  return {};
}

std::string moho::GAMEFILES_InstallStaged(
  const std::filesystem::path& initScript,
  const std::filesystem::path& staging,
  const std::vector<std::string>& entries
)
{
  std::error_code error;
  const std::filesystem::path fafData = GAMEFILES_DataFolder(initScript);
  std::vector<std::string> ordered;
  ordered.reserve(entries.size());
  for (const std::string& entry : entries) {
    if (!PlainEntry(entry)) {
      return "refused invalid game file entry: " + entry;
    }
    ordered.push_back(entry);
  }
  // Move bin/ entries last so init_<mod>.lua only appears once its data files are in place.
  std::stable_partition(ordered.begin(), ordered.end(), [](const std::string& entry) {
    return !Lower(entry).starts_with("bin/");
  });

  struct Move
  {
    std::string entry;
    std::filesystem::path from;
    std::filesystem::path to;
    bool replaces = false;
    std::filesystem::path aside;
  };
  std::vector<Move> moves;
  moves.reserve(ordered.size());
  for (const std::string& entry : ordered) {
    Move move{entry, EntryPath(staging, entry), EntryPath(fafData, entry), false, {}};
    error.clear();
    if (!std::filesystem::exists(move.from, error) || error) {
      return "staged file is missing: " + entry;
    }
    error.clear();
    move.replaces = std::filesystem::exists(move.to, error) && !error;
    moves.push_back(std::move(move));
  }

  std::size_t aside = 0;
  for (; aside < moves.size(); ++aside) {
    if (!moves[aside].replaces) {
      continue;
    }
    moves[aside].aside = FreeAside(moves[aside].to);
    error.clear();
    std::filesystem::rename(moves[aside].to, moves[aside].aside, error);
    if (error) {
      const std::string why = error.message();
      for (std::size_t i = 0; i < aside; ++i) {
        if (moves[i].replaces) {
          std::error_code undoError;
          std::filesystem::rename(moves[i].aside, moves[i].to, undoError);
        }
      }
      return "can't replace " + moves[aside].entry + ": " + why;
    }
  }

  std::size_t moved = 0;
  for (; moved < moves.size(); ++moved) {
    error.clear();
    std::filesystem::create_directories(moves[moved].to.parent_path(), error);
    error.clear();
    std::filesystem::rename(moves[moved].from, moves[moved].to, error);
    if (error) {
      const std::string why = error.message();
      for (std::size_t i = 0; i < moves.size(); ++i) {
        if (i < moved) {
          std::error_code undoError;
          std::filesystem::rename(moves[i].to, moves[i].from, undoError);
        }
        if (moves[i].replaces) {
          std::error_code undoError;
          std::filesystem::rename(moves[i].aside, moves[i].to, undoError);
        }
      }
      return "can't install " + moves[moved].entry + ": " + why;
    }
  }

  // fafData is now completely updated: clean up all backups and staging before syncing startBin.
  for (const Move& move : moves) {
    if (move.replaces) {
      std::error_code removeError;
      std::filesystem::remove(move.aside, removeError);
    }
  }
  std::error_code cleanupError;
  std::filesystem::remove_all(staging, cleanupError);

  for (const Move& move : moves) {
    if (Lower(move.entry).starts_with("bin/")) {
      if (const std::string why = GAMEFILES_CopyBinFileToStart(initScript, move.to); !why.empty()) {
        return why;
      }
    }
  }
  return {};
}

const moho::GameFilesApply& moho::GAMEFILES_LastApply()
{
  return gLastApply;
}
