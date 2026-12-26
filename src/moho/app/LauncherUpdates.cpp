// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation: updates of this engine from its GitHub releases, and the game files of other FAF
// game versions for replays. Engine side of the launcher's update notice
// (data/scfa/modules/lua/ui/launcher/updates.lua) and of its Replays page (replays.lua).
//
// Updates: the launcher reads the release list (FafLibrary_Releases) and hands the newest release it wants to
// ScfaUpdate_Start. A thread fetches the release's release.json and release.json.sig, checks the signature against the
// key compiled into the exe (update/ReleaseSigning.h, shared with scfa-re-setup), then downloads the package for this
// build and that release's scfa-re-setup into a staging folder next to the exe (.scfa-re-update/<tag>/), each checked
// against release.json's SHA-256. Nothing installed changes while the game runs: ScfaUpdate_Install starts the staged
// setup, which waits for this process to end, swaps the files with its undo (tools/setup) and, when the player chose
// Restart, starts the game again.
//
// Game files: a replay plays on the FAF game files of the version that recorded it, as FAF's client does
// (SimpleHttpFeaturedModUpdaterTask.java). FafGameFiles_Prepare asks FAF's API for that version's file list
// (/featuredMods/<id>/files/<version>), takes each file from FAF's own folders when its MD5 matches, downloads the
// rest, and lays them out as FAF does (bin/, gamedata/, fa_path.lua) under our data folder
// (gamefiles/<mod>-<version>/), so FAF's own init file runs unchanged. The game then starts again on them
// (FafOnline_PlayReplayOn).

#include <algorithm>
#include "platform/EnvNames.h"
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "scfa/core/diagnostics/BuildInfo.h"
#include "scfa/core/utils/Logging.h"
#include "lua/LuaObject.h"
#include "moho/misc/GameFilesUpdate.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/sim/CWldSession.h"
#include "moho/app/LauncherPaths.h"
#include "moho/app/OnlineLauncher.h"
#include "update/ReleaseSigning.h"
#include "update/ResumableDownload.h"
#include "update/UpdateRules.h"
#include "moho/lua/CScrLuaBinder.h"
#include "moho/lua/CScrLuaInitForm.h"
#include "online/FafReplay.h"
#include "online/Json.h"
#include "platform/Http.h"
#include "platform/PlatformDefines.h"
#include "platform/Process.h"
#include "update/FafGameFiles.h"

namespace
{
  using namespace scfa::online;
  using scfa::update::FileMd5;
  using scfa::update::FileSha256;
  using scfa::update::GetSmall;
  using scfa::update::KeepLastOfEach;
  using scfa::update::Lower;
  using scfa::update::ModFile;
  using scfa::update::RenameNewFile;

  void LogLine(
    const std::string& line
  )
  {
    scfa::Logf("LAUNCHER: %s", line.c_str());
  }

  void SetField(
    lua_State* const L,
    const char* const key,
    const std::string& value
  )
  {
    lua_pushstring(L, key);
    lua_pushstring(L, value.c_str());
    lua_rawset(L, -3);
  }

  void SetField(
    lua_State* const L,
    const char* const key,
    const double value
  )
  {
    lua_pushstring(L, key);
    lua_pushnumber(L, static_cast<lua_Number>(value));
    lua_rawset(L, -3);
  }

  void SetBool(
    lua_State* const L,
    const char* const key,
    const bool value
  )
  {
    lua_pushstring(L, key);
    lua_pushboolean(L, value ? 1 : 0);
    lua_rawset(L, -3);
  }

  std::string TableString(
    lua_State* const L,
    const int table,
    const char* const key
  )
  {
    lua_pushstring(L, key);
    lua_rawget(L, table);
    std::string value = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
    lua_pop(L, 1);
    return value;
  }

  void PushResult(
    lua_State* const L,
    const std::expected<void, std::string>& result
  )
  {
    lua_pushboolean(L, result ? 1 : 0);
    if (result) {
      lua_pushnil(L);
    } else {
      lua_pushstring(L, result.error().c_str());
    }
  }

  std::expected<void, std::string> WriteWhole(
    const std::filesystem::path& path,
    const std::string_view bytes
  )
  {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::filesystem::path part = path;
    part += ".part";
    {
      std::ofstream out(part, std::ios::binary | std::ios::trunc);
      out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
      if (!out) {
        return std::unexpected("unwritable: " + moho::PathToUtf8(part));
      }
    }
    RenameNewFile(part, path, error);
    if (error) {
      return std::unexpected("can't put " + moho::PathToUtf8(path) + " in place: " + error.message());
    }
    return {};
  }

  std::string ReadWhole(
    const std::filesystem::path& path
  )
  {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }

  // ---------------------------------------------------------------------------------------------------------------
  // One background task of each kind (an update download, a game files download), asked after each frame.

  struct Task
  {
    std::mutex lock;
    std::thread thread;
    std::atomic<bool> busy{false};
    std::atomic<bool> stop{false}; ///< the game is ending: a download gives up
    std::atomic<std::uint64_t> received{0};
    std::atomic<std::uint64_t> total{0};
    std::string state = "idle"; ///< idle, working, ready, failed
    std::string step;           ///< what it does now, for the player
    std::string message;        ///< why it failed
    std::string key;            ///< what it was asked for: the release tag, "<mod>-<version>"
    std::string result;         ///< ready: the staging folder, the init file
    /// An update: the FAF game versions its release.json says (faf_game_versions): tested by its parity run, covered
    /// by its replay checks, and the newest whose engine patches it carries (0 when unknown).
    std::vector<int> tested;
    std::vector<int> replayChecked;
    int latest = 0;
    /// The file downloading now, which of how many, and, while the network is down, why and when it goes again.
    std::string item;
    int index = 0;
    int count = 0;
    std::string waitWhy;
    std::chrono::steady_clock::time_point waitUntil;

    /** The file downloading now: its name, which of how many (1-based; 0 of 0 for one file alone). */
    void Item(
      const std::string& name,
      const int index_,
      const int count_
    )
    {
      std::lock_guard<std::mutex> guard(lock);
      item = name;
      index = index_;
      count = count_;
      waitWhy.clear();
    }

    void Set(
      const std::string& state_,
      const std::string& text
    )
    {
      std::lock_guard<std::mutex> guard(lock);
      state = state_;
      (state_ == "failed" ? message : step) = text;
      // The file named last stays until the next download names its own (Item) or the task ends: between two
      // downloads (checking the next files) the launcher's indicator keeps showing it instead of going and coming.
      waitWhy.clear();
    }
  };

  // Stopped before the end by `UPDATES_Shutdown`.
  Task gUpdate;
  // Stopped before the end by `UPDATES_Shutdown`.
  Task gFiles;
  // Stopped before the end by `UPDATES_Shutdown`.
  Task gLatest; ///< FAF's latest game files staged for the next start (FafGameFiles_Update)

  /** Starts `work` on its own thread unless `task` is busy; its answer is the task's result, or why it failed. */
  bool StartTask(
    Task& task,
    const std::string& key,
    std::function<std::expected<std::string, std::string>(Task&)> work
  )
  {
    if (task.busy.exchange(true)) {
      return false;
    }
    if (task.thread.joinable()) {
      task.thread.join();
    }
    {
      std::lock_guard<std::mutex> guard(task.lock);
      task.state = "working";
      task.step.clear();
      task.message.clear();
      task.result.clear();
      task.key = key;
      task.item.clear();
      task.index = 0;
      task.count = 0;
      task.waitWhy.clear();
    }
    task.received = 0;
    task.total = 0;
    task.thread = std::thread([&task, work = std::move(work)] {
      std::expected<std::string, std::string> answer = std::unexpected(std::string("failed"));
      try {
        answer = work(task);
      } catch (const std::exception& exception) {
        answer = std::unexpected(std::string("failed: ") + exception.what());
      }
      {
        std::lock_guard<std::mutex> guard(task.lock);
        task.item.clear();
        task.waitWhy.clear();
        if (answer) {
          task.state = "ready";
          task.result = *answer;
        } else {
          task.state = "failed";
          task.message = answer.error();
        }
      }
      LogLine(task.key + (answer ? ": ready, " + *answer : ": failed, " + answer.error()));
      task.busy = false;
    });
    return true;
  }

  void PushTask(
    lua_State* const L,
    Task& task
  )
  {
    std::lock_guard<std::mutex> guard(task.lock);
    lua_newtable(L);
    SetField(L, "state", task.state);
    SetField(L, "step", task.step);
    SetField(L, "message", task.message);
    SetField(L, "key", task.key);
    SetField(L, "result", task.result);
    SetField(L, "received", static_cast<double>(task.received.load()));
    SetField(L, "total", static_cast<double>(task.total.load()));
    SetField(L, "latestGameVersion", static_cast<double>(task.latest));
    SetField(L, "item", task.item);
    SetField(L, "index", static_cast<double>(task.index));
    SetField(L, "count", static_cast<double>(task.count));
    if (!task.waitWhy.empty()) {
      const auto left = std::chrono::duration_cast<std::chrono::seconds>(
        task.waitUntil - std::chrono::steady_clock::now() + std::chrono::milliseconds(999)
      );
      SetField(L, "waiting", task.waitWhy);
      SetField(L, "retryIn", static_cast<double>(std::max<long long>(0, left.count())));
    }
    const std::pair<const char*, const std::vector<int>*> lists[] = {
      {"testedGameVersions", &task.tested},
      {"replayChecked", &task.replayChecked},
    };
    for (const auto& [name, list] : lists) {
      lua_pushstring(L, name);
      lua_newtable(L);
      int index = 1;
      for (const int version : *list) {
        lua_pushnumber(L, static_cast<lua_Number>(version));
        lua_rawseti(L, -2, index++);
      }
      lua_rawset(L, -3);
    }
  }

  /**
   * Downloads `url` into `target`: `sha256` or `md5` (lowercase hex) must match (scfa::update::DownloadChecked, shared
   * with scfa-re-setup). Progress into the task; the waits and a checksum that didn't match into the log.
   */
  std::expected<void, std::string> Download(
    Task& task,
    const std::string& url,
    const std::string& headers,
    const std::filesystem::path& target,
    const std::string& sha256,
    const std::string& md5
  )
  {
    platform::http::Call call;
    call.url = url;
    call.headers = headers;
    const std::string name = moho::PathToUtf8(target.filename());
    moho::DownloadWatch watch;
    watch.received = &task.received;
    watch.total = &task.total;
    watch.stop = &task.stop;
    watch.waiting = [&task, name](const std::string& why, const std::chrono::steady_clock::time_point next) {
      {
        std::lock_guard<std::mutex> guard(task.lock);
        task.waitWhy = why;
        task.waitUntil = next;
      }
      if (!why.empty()) {
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(next - std::chrono::steady_clock::now());
        LogLine(
          task.key + ": " + name + ": " + why + "; going on in " + std::to_string(seconds.count() + 1) +
          " s with what came (" + std::to_string(task.received.load()) + " bytes)"
        );
      } else {
        LogLine(task.key + ": " + name + ": downloading again from " + std::to_string(task.received.load()) + " bytes");
      }
    };
    const auto done =
      scfa::update::DownloadChecked(call, target, sha256, md5, watch, {}, [&task](const std::string& line) {
      LogLine(task.key + ": " + line);
    });
    if (!done) {
      return std::unexpected(
        done.error().message == name + ": stopped" ? name + ": the game is ending" : done.error().message
      );
    }
    return {};
  }

  // ---------------------------------------------------------------------------------------------------------------
  // Updates.

  /** The package this build installs from: release.json's `package` names (tools/release/release_manifest.py). */
  const char* PackageSystem()
  {
#if SCFA_PLATFORM_WINDOWS && SCFA_ARCH_64BIT
    return "windows-x64";
#elif SCFA_PLATFORM_WINDOWS
    return "windows-x86";
#elif SCFA_PLATFORM_ANDROID                  // an app comes whole, as its APK: no release package installs over it
    return "";
#elif SCFA_PLATFORM_LINUX && SCFA_ARCH_64BIT // _LINUX: releases carry a Linux package, none for macOS yet
    return "linux-x64";
#else
    return "";
#endif
  }

  /** The setup release.json lists for this system (`setup`), and its file name. */
  const char* SetupSystem()
  {
#if SCFA_PLATFORM_WINDOWS
    return "windows";
#elif SCFA_PLATFORM_LINUX // _LINUX: scfa-re-setup-linux; no macOS setup yet
    return "linux";
#else
    return "";
#endif
  }

  std::filesystem::path ExeFolder()
  {
    const auto program = platform::process::CurrentProgram();
    return program ? moho::PathFromUtf8(*program).parent_path() : std::filesystem::path();
  }

  std::filesystem::path StageRoot()
  {
    return ExeFolder() / ".scfa-re-update";
  }

  /** Whether this build may install a release by itself, and why not. */
  std::expected<void, std::string> CanInstall()
  {
    if (PackageSystem()[0] == '\0') {
      return std::unexpected(std::string("releases have no package for this system"));
    }
    const char* const any = std::getenv(SCFA_ENV("UPDATE_ANY_BUILD")); // tests: a build of any commit installs too
    if (!moho::IsReleaseVersion(scfa::diag::BuildVersion()) && (any == nullptr || std::string(any) != "1")) {
      return std::unexpected(
        "this is a development build (" + std::string(scfa::diag::BuildVersion()) + "), not a release"
      );
    }
    const std::filesystem::path folder = ExeFolder();
    if (folder.empty()) {
      return std::unexpected(std::string("the game's own folder can't be read"));
    }
    std::error_code error;
    std::filesystem::create_directories(StageRoot(), error);
    const std::filesystem::path probe = StageRoot() / "write-check";
    {
      std::ofstream out(probe, std::ios::binary | std::ios::trunc);
      if (!out) {
        return std::unexpected("the game's folder " + moho::PathToUtf8(folder) + " can't be written");
      }
    }
    std::filesystem::remove(probe, error);
    return {};
  }

  struct ReleaseAsset
  {
    std::string name;
    std::string url;
  };

  const ReleaseAsset* FindAsset(
    const std::vector<ReleaseAsset>& assets,
    const std::string& name
  )
  {
    const auto found = std::find_if(assets.begin(), assets.end(), [&](const ReleaseAsset& a) {
      return a.name == name;
    });
    return found != assets.end() ? &*found : nullptr;
  }

  /** The download and checks of one release into its staging folder (ScfaUpdate_Start's thread). */
  std::expected<std::string, std::string> StageRelease(
    Task& task,
    const std::string& tag,
    const std::vector<ReleaseAsset>& assets
  )
  {
    const ReleaseAsset* const manifestAsset = FindAsset(assets, "release.json");
    const ReleaseAsset* const signatureAsset = FindAsset(assets, "release.json.sig");
    if (manifestAsset == nullptr || signatureAsset == nullptr) {
      return std::unexpected(tag + " has no signed release.json; install it with scfa-re-setup");
    }
    if (!moho::AllowedReleaseUrl(manifestAsset->url) || !moho::AllowedReleaseUrl(signatureAsset->url)) {
      return std::unexpected(tag + "'s release.json isn't one of this project's release downloads");
    }
    task.Set("working", "checking " + tag + "'s signature");
    const auto manifestText = GetSmall(manifestAsset->url);
    if (!manifestText) {
      return std::unexpected(manifestText.error());
    }
    const auto signature = GetSmall(signatureAsset->url);
    if (!signature) {
      return std::unexpected(signature.error());
    }
    const auto manifest = moho::CheckReleaseManifest(*manifestText, *signature);
    if (!manifest) {
      return std::unexpected(tag + ": " + manifest.error());
    }
    if (manifest->String("tag") != tag) {
      return std::unexpected(tag + "'s release.json is for another release");
    }
    // The FAF game versions it says, for the launcher's notice (ScfaUpdate_State).
    if (const JsonNode* const versions = manifest->Get("faf_game_versions"); versions != nullptr) {
      std::lock_guard<std::mutex> guard(task.lock);
      const std::pair<const char*, std::vector<int>*> lists[] = {
        {"tested", &task.tested},
        {"replay_checked", &task.replayChecked},
      };
      for (const auto& [field, list] : lists) {
        list->clear();
        if (
          const JsonNode* const items = versions->Get(field); items != nullptr && items->kind == JsonNode::Kind::Array
        ) {
          for (const JsonNode& item : items->items) {
            list->push_back(static_cast<int>(item.number));
          }
        }
      }
      task.latest = static_cast<int>(versions->Number("latest"));
    }
    const auto package = moho::ManifestFile(*manifest, "package", PackageSystem());
    const auto setup = moho::ManifestFile(*manifest, "setup", SetupSystem());
    if (!package || !setup) {
      return std::unexpected(!package ? package.error() : setup.error());
    }
    const std::filesystem::path stage = StageRoot() / tag;
    for (const auto& [name, sha] : {*package, *setup}) {
      const std::filesystem::path target = stage / name;
      if (FileSha256(target) == sha) {
        continue; // staged by an earlier run
      }
      const ReleaseAsset* const asset = FindAsset(assets, name);
      if (asset == nullptr || !moho::AllowedReleaseUrl(asset->url)) {
        return std::unexpected(tag + " lists " + name + ", but its page has no download for it");
      }
      task.Set("working", "downloading " + name);
      task.Item(name, 0, 0);
      task.received = 0;
      if (const auto done = Download(task, asset->url, {}, target, sha, {}); !done) {
        return std::unexpected(done.error());
      }
    }
    if (const auto written = WriteWhole(stage / "release.json", *manifestText); !written) {
      return std::unexpected(written.error());
    }
    if (const auto written = WriteWhole(stage / "release.json.sig", *signature); !written) {
      return std::unexpected(written.error());
    }
    const std::string ready = ToJson(JsonObject({
      {"tag", JsonString(tag)},
      {"package", JsonString(package->first)},
      {"setup", JsonString(setup->first)},
    }));
    if (const auto written = WriteWhole(stage / "ready.json", ready); !written) {
      return std::unexpected(written.error());
    }
    LogLine("updates: " + tag + " is staged in " + moho::PathToUtf8(stage));
    return moho::PathToUtf8(stage);
  }

  /**
   * info = ScfaUpdate_System(): this build's package, its folder, and whether it can install a release by itself.
   * `app`, on a phone only: how the name of a release's file ends that is this app, which the player gets in the
   * browser.
   */
  int SystemBody(
    lua_State* const L
  )
  {
    lua_newtable(L);
    SetField(L, "package", std::string(PackageSystem()));
    SetField(L, "folder", moho::PathToUtf8(ExeFolder()));
#if SCFA_PLATFORM_ANDROID // an app that installs others needs a right for it, which phones warn of: the browser has it
    SetField(L, "app", std::string(SCFA_ARCH_ARM64 ? "-android-arm64.apk" : "-android-x64.apk"));
#endif
    // Once a run: options.lua asks too, in every Lua state, and the check writes a file into the game's folder.
    static const std::expected<void, std::string> can = CanInstall();
    SetBool(L, "canInstall", can.has_value());
    SetField(L, "why", can ? std::string() : can.error());
    return 1;
  }

  bool gSetupStarted = false; ///< setup waits for the game to end, to install the staged release

  /**
   * started = ScfaUpdate_Start(release): downloads and checks `release` (GitHub's release: tag_name and assets, each
   * with name and browser_download_url) into the staging folder.
   */
  int StartBody(
    lua_State* const L
  )
  {
    if (!lua_istable(L, 1) || gSetupStarted || !CanInstall()) {
      lua_pushboolean(L, 0);
      return 1;
    }
    const std::string tag = TableString(L, 1, "tag_name");
    std::vector<ReleaseAsset> assets;
    lua_pushstring(L, "assets");
    lua_rawget(L, 1);
    if (lua_istable(L, -1)) {
      const int list = lua_gettop(L);
      for (int i = 1;; ++i) {
        lua_rawgeti(L, list, i);
        if (!lua_istable(L, -1)) {
          lua_pop(L, 1);
          break;
        }
        const int entry = lua_gettop(L);
        assets.push_back({TableString(L, entry, "name"), TableString(L, entry, "browser_download_url")});
        lua_pop(L, 1);
      }
    }
    lua_pop(L, 1);
    if (!moho::IsReleaseVersion(tag)) {
      lua_pushboolean(L, 0);
      return 1;
    }
    LogLine("updates: staging " + tag + " (" + std::to_string(assets.size()) + " files on its page)");
    lua_pushboolean(L, StartTask(gUpdate, tag, [tag, assets](Task& task) {
      return StageRelease(task, tag, assets);
    }));
    return 1;
  }

  /** state = ScfaUpdate_State(): {state = idle|working|ready|failed, step, message, key = tag, result, received,
   * total}.
   */
  int StateBody(
    lua_State* const L
  )
  {
    PushTask(L, gUpdate);
    return 1;
  }

  /**
   * ok, why = ScfaUpdate_Install(restart): starts the staged release's setup, which waits for this game to end, then
   * installs it (its own undo puts the old files back if a step fails).
   */
  int InstallBody(
    lua_State* const L
  )
  {
    const bool restart = lua_toboolean(L, 1) != 0;
    std::string stageText;
    {
      std::lock_guard<std::mutex> guard(gUpdate.lock);
      if (gUpdate.state == "ready") {
        stageText = gUpdate.result;
      }
    }
    if (stageText.empty()) {
      PushResult(L, std::unexpected(std::string("no update is ready")));
      return 2;
    }
    const std::filesystem::path stage = moho::PathFromUtf8(stageText);
    const auto ready = ParseJson(ReadWhole(stage / "ready.json"));
    const auto program = platform::process::CurrentProgram();
    if (!ready || !program) {
      PushResult(L, std::unexpected(std::string("the staged update can't be read")));
      return 2;
    }
    if (restart) {
      // What setup starts once it has installed: this program with the same switches, less a replay to play.
      std::vector<JsonNode> args;
      const std::vector<std::string> current = platform::process::CurrentArgs();
      for (std::size_t i = 0; i < current.size(); ++i) {
        const std::string name = Lower(current[i]);
        if (name == "/replay" || name == "/replayid") {
          ++i;
        } else if (name != "/scfa_resume" && name != moho::kBesideFafClientArg) {
          args.push_back(JsonString(current[i]));
        }
      }
      if (moho::CFG_FafClientMayBeSignedIn()) {
        args.push_back(JsonString(moho::kBesideFafClientArg));
      }
      const std::string relaunch = ToJson(JsonObject({
        {"program", JsonString(*program)},
        {"args", JsonArray(std::move(args))},
      }));
      if (const auto written = WriteWhole(stage / "relaunch.json", relaunch); !written) {
        PushResult(L, written);
        return 2;
      }
    }
    if (gSetupStarted) {
      PushResult(L, {});
      return 2;
    }
    std::vector<std::string> args = {
      "--package",
      moho::PathToUtf8(stage / ready->String("package")),
      "--dir",
      moho::PathToUtf8(ExeFolder()),
      "--manifest",
      moho::PathToUtf8(stage / "release.json"),
      "--wait-pid",
      std::to_string(platform::process::CurrentProcessId()),
      "--relaunch-file",
      moho::PathToUtf8(stage / "relaunch.json"),
      "--result",
      moho::PathToUtf8(StageRoot() / "result.json"),
      "--adopt",
      "--no-shortcut",
      "--yes",
    };
#if SCFA_PLATFORM_WINDOWS && !SCFA_ARCH_64BIT
    args.push_back("--x86");
#endif
    const std::filesystem::path setup = stage / ready->String("setup");
#if SCFA_PLATFORM_POSIX
    std::error_code error;
    std::filesystem::permissions(
      setup,
      std::filesystem::perms::owner_exec | std::filesystem::perms::group_exec | std::filesystem::perms::others_exec,
      std::filesystem::perm_options::add,
      error
    );
#endif
    LogLine(
      "updates: starting " + moho::PathToUtf8(setup) + " to install " + ready->String("tag") + " when the game ends"
    );
    const auto started = platform::process::Start(moho::PathToUtf8(setup), args);
    gSetupStarted = started.has_value();
    PushResult(L, started);
    return 2;
  }

  /**
   * result|nil = ScfaUpdate_LastResult(): what the last install by setup came to ({tag, ok, message}), once: the file
   * goes. Staging folders of releases no newer than this build go with it, as nothing will install them.
   */
  int LastResultBody(
    lua_State* const L
  )
  {
    std::error_code error;
    const std::filesystem::path file = StageRoot() / "result.json";
    const std::string running = scfa::diag::BuildVersion();
    for (const auto& entry : std::filesystem::directory_iterator(StageRoot(), error)) {
      const std::string tag = moho::PathToUtf8(entry.path().filename());
      if (entry.is_directory(error) && moho::IsStaleStage(tag, running)) {
        std::filesystem::remove_all(entry.path(), error);
        LogLine("updates: removed the staged " + tag + ", this build is " + running);
      }
    }
#if SCFA_PLATFORM_ANDROID // the app's data folder held the downloaded APKs while the app installed them itself
    const std::filesystem::path apks = moho::ONLINE_DataFolder() / ".scfa-re-update";
    if (const std::uintmax_t removed = std::filesystem::remove_all(apks, error); !error && removed > 0U) {
      LogLine("updates: removed the downloaded app releases in " + moho::PathToUtf8(apks));
    }
#endif
    if (!std::filesystem::is_regular_file(file, error)) {
      lua_pushnil(L);
      return 1;
    }
    const auto result = ParseJson(ReadWhole(file));
    std::filesystem::remove(file, error);
    if (!result) {
      lua_pushnil(L);
      return 1;
    }
    lua_newtable(L);
    SetField(L, "tag", result->String("tag"));
    SetBool(L, "ok", result->Bool("ok"));
    SetField(L, "message", result->String("message"));
    LogLine(
      "updates: the last install of " + result->String("tag") +
      (result->Bool("ok") ? " worked" : " failed: " + result->String("message"))
    );
    return 1;
  }

  // ---------------------------------------------------------------------------------------------------------------
  // Game files of other FAF game versions.

  /** FAF's own featured mods; any other one plays on top of `faf`'s files (GameUpdaterImpl.java). */
  bool IsBaseMod(
    const std::string& mod
  )
  {
    return mod == "faf" || mod == "fafbeta" || mod == "fafdevelop";
  }

  std::filesystem::path GameFilesRoot()
  {
    return moho::ONLINE_CacheFolder() / "gamefiles";
  }

  /** The file list of `mod` at `version` ("latest" or a number) from FAF's API, with the player's sign-in. */
  std::expected<std::vector<ModFile>, std::string> ModFiles(
    const std::string& mod,
    const std::string& version
  )
  {
    const auto token = moho::ONLINE_AccessToken();
    if (!token) {
      return std::unexpected("sign in to FAF to download game files (" + token.error() + ")");
    }
    return scfa::update::FetchModFiles(moho::ONLINE_ApiBase(), *token, mod, version);
  }

  /** A copy of a file with that MD5 that is already on this computer: FAF's folders, our other game file folders. */
  std::filesystem::path LocalCopy(
    const ModFile& file
  )
  {
    std::vector<std::filesystem::path> candidates;
    for (const std::filesystem::path& root : moho::FafDataFolders(moho::ONLINE_InitFiles())) {
      candidates.push_back(root / file.group / file.name);
      candidates.push_back(root / "replaydata" / file.group / file.name);
    }
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(GameFilesRoot(), error)) {
      candidates.push_back(entry.path() / file.group / file.name);
    }
    for (const auto& path : candidates) {
      if (std::filesystem::is_regular_file(path, error) && FileMd5(path) == file.md5) {
        return path;
      }
    }
    return {};
  }

  /** `fa_path.lua` for our folder: FAF's own lines for the install and the vault, with this mod and version. */
  std::expected<std::string, std::string> FaPath(
    const std::string& mod,
    const int version
  )
  {
    const std::filesystem::path init = moho::ONLINE_InitFile();
    const std::string text = init.empty() ? std::string() : ReadWhole(init.parent_path().parent_path() / "fa_path.lua");
    scfa::update::FaPathLines lines;
    lines.mod = mod;
    lines.version = version;
    lines.clientVersion = scfa::diag::BuildVersion();
    auto faPath = scfa::update::FaPathText(text, lines);
    if (!faPath) {
      return std::unexpected(std::string("FAF's fa_path.lua isn't next to the game's init file"));
    }
    return faPath;
  }

  /** FafGameFiles_Prepare's thread: the files of `mod` at `version` laid out as FAF does, and its init file. */
  std::expected<std::string, std::string> PrepareFiles(
    Task& task,
    const std::string& mod,
    const int version,
    const std::string& modVersion
  )
  {
    const std::string key = mod + "-" + std::to_string(version);
    const std::filesystem::path folder = GameFilesRoot() / key;
    const std::filesystem::path init = folder / "bin" / ("init_" + mod + ".lua");
    task.Set("working", "asking FAF for " + key + "'s file list");
    std::vector<ModFile> files;
    if (!IsBaseMod(mod)) {
      auto base = ModFiles("faf", std::to_string(version));
      if (!base) {
        return std::unexpected(base.error());
      }
      files = std::move(*base);
    }
    auto own = ModFiles(mod, IsBaseMod(mod) ? std::to_string(version) : (modVersion.empty() ? "latest" : modVersion));
    if (!own) {
      return std::unexpected(own.error());
    }
    files.insert(files.end(), own->begin(), own->end());
    KeepLastOfEach(files);
    // Not the exe and its libraries: this engine is the exe.
    std::erase_if(files, [](const ModFile& f) {
      return scfa::update::IsEngineFile(f.name);
    });
    std::error_code error;
    std::uint64_t reused = 0, fetched = 0;
    for (std::size_t i = 0; i < files.size(); ++i) {
      const ModFile& file = files[i];
      const std::filesystem::path target = folder / file.group / file.name;
      task.Set(
        "working", "checking " + file.name + " (" + std::to_string(i + 1) + " of " + std::to_string(files.size()) + ")"
      );
      if (std::filesystem::is_regular_file(target, error) && FileMd5(target) == file.md5) {
        continue;
      }
      std::filesystem::create_directories(target.parent_path(), error);
      if (const std::filesystem::path copy = LocalCopy(file); !copy.empty()) {
        std::filesystem::remove(target, error);
        std::filesystem::create_hard_link(copy, target, error);
        if (error) {
          error.clear();
          std::filesystem::copy_file(copy, target, std::filesystem::copy_options::overwrite_existing, error);
        }
        if (!error) {
          ++reused;
          continue;
        }
      }
      task.Set(
        "working",
        "downloading " + file.name + " (" + std::to_string(i + 1) + " of " + std::to_string(files.size()) + ")"
      );
      task.Item(file.name, static_cast<int>(i + 1), static_cast<int>(files.size()));
      task.received = 0;
      if (const auto done = Download(task, file.url, scfa::update::ModFileHeaders(file), target, {}, file.md5); !done) {
        return std::unexpected(done.error());
      }
      ++fetched;
    }
    if (!std::filesystem::is_regular_file(init, error)) {
      return std::unexpected("FAF's files of " + key + " have no init_" + mod + ".lua");
    }
    const auto faPath = FaPath(mod, version);
    if (!faPath) {
      return std::unexpected(faPath.error());
    }
    if (const auto written = WriteWhole(folder / "fa_path.lua", *faPath); !written) {
      return std::unexpected(written.error());
    }
    LogLine(
      "game files: " + key + " ready in " + moho::PathToUtf8(folder) + " (" + std::to_string(files.size()) +
      " files, " + std::to_string(reused) + " taken from this computer, " + std::to_string(fetched) + " downloaded)"
    );
    return moho::PathToUtf8(init);
  }

  /**
   * started = FafGameFiles_Prepare(mod, version, modVersion): readies FAF's game files of featured mod `mod` at game
   * version `version` (another featured mod than faf's own: faf's files at that version, then the mod's at.
   */
  int PrepareBody(
    lua_State* const L
  )
  {
    const std::string mod = lua_isstring(L, 1) ? Lower(lua_tostring(L, 1)) : "";
    const int version = lua_isnumber(L, 2) ? static_cast<int>(lua_tonumber(L, 2)) : 0;
    const std::string modVersion = lua_isnumber(L, 3) ? std::to_string(static_cast<int>(lua_tonumber(L, 3))) : "";
    if (
      mod.empty() || mod.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
      version < 1 || version > 99999
    ) {
      lua_pushboolean(L, 0);
      return 1;
    }
    const std::string key = mod + "-" + std::to_string(version);
    LogLine("game files: readying " + key);
    lua_pushboolean(L, StartTask(gFiles, key, [mod, version, modVersion](Task& task) {
      return PrepareFiles(task, mod, version, modVersion);
    }));
    return 1;
  }

  int FilesStateBody(
    lua_State* const L
  )
  {
    PushTask(L, gFiles);
    return 1;
  }

  /**
   * FafGameFiles_Update's thread: FAF's latest files of featured mod `mod` (on top of faf's own for another featured
   * mod, as PrepareFiles takes them) that differ from those in FAF's data folder `fafData`.
   */
  std::expected<std::string, std::string> StageLatest(
    Task& task,
    const std::string& mod,
    const std::filesystem::path& fafData
  )
  {
    task.Set("working", "asking FAF for " + mod + "'s latest file list");
    std::vector<ModFile> files;
    if (!IsBaseMod(mod)) {
      auto base = ModFiles("faf", "latest");
      if (!base) {
        return std::unexpected(base.error());
      }
      files = std::move(*base);
    }
    auto own = ModFiles(mod, "latest");
    if (!own) {
      return std::unexpected(own.error());
    }
    const int version = scfa::update::ModFilesVersion(*own);
    files.insert(files.end(), own->begin(), own->end());
    KeepLastOfEach(files);
    std::erase_if(files, [](const ModFile& f) {
      return scfa::update::IsEngineFile(f.name);
    });
    const std::filesystem::path staging = moho::GAMEFILES_StagingFolder(fafData);
    std::error_code error;
    // A list left from an earlier check goes first: until the new one is written, nothing here is applied.
    std::filesystem::remove(staging / "ready.txt", error);
    moho::GameFilesStage stage{mod, version, {}};
    for (std::size_t i = 0; i < files.size(); ++i) {
      const ModFile& file = files[i];
      if (task.stop.load()) {
        return std::unexpected(std::string("the game is closing"));
      }
      if (FileMd5(fafData / file.group / file.name) == file.md5) {
        continue;
      }
      const std::filesystem::path target = staging / file.group / file.name;
      stage.files.push_back(file.group + "/" + file.name);
      if (std::filesystem::is_regular_file(target, error) && FileMd5(target) == file.md5) {
        continue;
      }
      std::filesystem::create_directories(target.parent_path(), error);
      task.Set(
        "working",
        "downloading " + file.name + " (" + std::to_string(i + 1) + " of " + std::to_string(files.size()) + ")"
      );
      task.Item(file.name, static_cast<int>(i + 1), static_cast<int>(files.size()));
      task.received = 0;
      if (const auto done = Download(task, file.url, scfa::update::ModFileHeaders(file), target, {}, file.md5); !done) {
        return std::unexpected(done.error());
      }
    }
    if (stage.files.empty()) {
      std::filesystem::remove_all(staging, error);
      LogLine("game files: " + mod + " " + std::to_string(version) + " is current in " + moho::PathToUtf8(fafData));
      return "current " + std::to_string(version);
    }
    if (!moho::GAMEFILES_WriteStage(fafData, stage)) {
      return std::unexpected("can't write the list of " + moho::PathToUtf8(staging));
    }
    LogLine(
      "game files: " + mod + " " + std::to_string(version) + ": " + std::to_string(stage.files.size()) +
      " file(s) staged in " + moho::PathToUtf8(staging) + " (into place without a restart, or at the next start)"
    );
    return "staged " + std::to_string(version);
  }

  /** The featured mod this game runs if `init` is one of FAF's init files (not a replay's own). */
  std::expected<std::string, std::string> ValidateFafInit(
    const std::filesystem::path& init
  )
  {
    const std::string name = Lower(moho::PathToUtf8(init.filename()));
    std::error_code error;
    const std::filesystem::path root = std::filesystem::weakly_canonical(GameFilesRoot(), error);
    const std::filesystem::path here = std::filesystem::weakly_canonical(init, error);
    if (init.empty() || name.size() <= 9 || !name.starts_with("init_") || !name.ends_with(".lua")) {
      return std::unexpected(std::string("the game wasn't started on a FAF init file"));
    }
    if (moho::PathToUtf8(here).starts_with(moho::PathToUtf8(root))) {
      return std::unexpected(std::string("the game runs on a replay's own game files"));
    }
    return name.substr(5, name.size() - 9);
  }

  /**
   * FafGameFiles_InstallMod's thread: downloads the missing or outdated files of an add-on featured mod (`coop`,
   * `tutorials`, `nomads`, ...) into a mod-specific staging folder and installs them atomically via
   * GAMEFILES_InstallStaged without modifying `fa_path.lua` or `.scfa-game-update`.
   */
  std::expected<std::string, std::string> InstallModFiles(
    Task& task,
    const std::string& mod,
    const std::filesystem::path& initScript
  )
  {
    std::error_code error;
    const std::filesystem::path fafData = moho::GAMEFILES_DataFolder(initScript);
    const std::filesystem::path startBin = std::filesystem::absolute(initScript, error).parent_path();
    const std::filesystem::path staging = fafData / (".scfa-mod-" + mod);
    const std::string initName = "init_" + mod + ".lua";

    task.Set("working", "asking FAF for " + mod + "'s file list");
    auto own = ModFiles(mod, "latest");
    if (!own) {
      return std::unexpected(own.error());
    }
    std::vector<ModFile> files = std::move(*own);
    KeepLastOfEach(files);
    std::erase_if(files, [](const ModFile& f) {
      return scfa::update::IsEngineFile(f.name);
    });
    const bool hasInit = std::ranges::any_of(files, [&](const ModFile& f) {
      return Lower(f.group) == "bin" && f.name == initName;
    });
    if (!hasInit) {
      return std::unexpected("FAF's files of " + mod + " have no " + initName);
    }

    std::vector<std::string> stagedEntries;
    std::uint64_t fetched = 0;
    for (std::size_t i = 0; i < files.size(); ++i) {
      const ModFile& file = files[i];
      if (task.stop.load()) {
        return std::unexpected(std::string("the game is closing"));
      }
      const std::filesystem::path installed = fafData / file.group / file.name;
      if (FileMd5(installed) == file.md5) {
        if (Lower(file.group) == "bin" && FileMd5(startBin / file.name) != file.md5) {
          if (const std::string why = moho::GAMEFILES_CopyBinFileToStart(initScript, installed); !why.empty()) {
            return std::unexpected(why);
          }
        }
        continue;
      }
      stagedEntries.push_back(file.group + "/" + file.name);
      const std::filesystem::path target = staging / file.group / file.name;
      error.clear();
      if (std::filesystem::is_regular_file(target, error) && !error && FileMd5(target) == file.md5) {
        continue;
      }
      error.clear();
      std::filesystem::create_directories(target.parent_path(), error);
      task.Set(
        "working",
        "downloading " + file.name + " (" + std::to_string(i + 1) + " of " + std::to_string(files.size()) + ")"
      );
      task.Item(file.name, static_cast<int>(i + 1), static_cast<int>(files.size()));
      task.received = 0;
      if (const auto done = Download(task, file.url, scfa::update::ModFileHeaders(file), target, {}, file.md5); !done) {
        return std::unexpected(done.error());
      }
      ++fetched;
    }

    if (!stagedEntries.empty()) {
      task.Set("working", "installing " + mod + "'s files");
      if (const std::string why = moho::GAMEFILES_InstallStaged(initScript, staging, stagedEntries); !why.empty()) {
        return std::unexpected(why);
      }
    } else {
      error.clear();
      std::filesystem::remove_all(staging, error);
    }

    const std::filesystem::path finalInit = startBin / initName;
    error.clear();
    if (!std::filesystem::is_regular_file(finalInit, error) || error) {
      return std::unexpected("FAF's files of " + mod + " have no " + initName + " in " + moho::PathToUtf8(startBin));
    }
    LogLine(
      "game files: featured mod " + mod + " ready in " + moho::PathToUtf8(fafData) + " (" +
      std::to_string(files.size()) + " file(s), " + std::to_string(stagedEntries.size()) + " installed, " +
      std::to_string(fetched) + " downloaded)"
    );
    return moho::PathToUtf8(finalInit);
  }

  /** started, why = FafGameFiles_InstallMod(mod): installs an add-on featured mod's latest files alongside faf. */
  int InstallModBody(
    lua_State* const L
  )
  {
    const std::string mod = lua_isstring(L, 1) ? Lower(lua_tostring(L, 1)) : "";
    if (mod.empty() || mod.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos) {
      lua_pushboolean(L, 0);
      lua_pushstring(L, ("not a featured mod: " + mod).c_str());
      return 2;
    }
    if (IsBaseMod(mod)) {
      lua_pushboolean(L, 0);
      lua_pushstring(L, "only add-on featured mods can be installed alongside the loaded game files");
      return 2;
    }
    const std::filesystem::path init = moho::ONLINE_InitFile();
    const auto loaded = ValidateFafInit(init);
    if (!loaded) {
      lua_pushboolean(L, 0);
      lua_pushstring(L, loaded.error().c_str());
      return 2;
    }
    LogLine("game files: installing featured mod " + mod + " alongside " + *loaded);
    const bool started = StartTask(gFiles, "mod-" + mod, [mod, init](Task& task) {
      return InstallModFiles(task, mod, init);
    });
    lua_pushboolean(L, started ? 1 : 0);
    lua_pushstring(L, started ? "" : "another game files download is already running");
    return 2;
  }

  /** started. */
  int UpdateBody(
    lua_State* const L
  )
  {
    const std::filesystem::path init = moho::ONLINE_InitFile();
    const auto mod = ValidateFafInit(init);
    if (!mod) {
      lua_pushboolean(L, 0);
      lua_pushstring(L, mod.error().c_str());
      return 2;
    }
    const std::filesystem::path fafData = moho::GAMEFILES_DataFolder(init);
    LogLine("game files: checking " + *mod + " in " + moho::PathToUtf8(fafData) + " against FAF's latest");
    const bool started = StartTask(gLatest, "latest-" + *mod, [mod = *mod, fafData](Task& task) {
      return StageLatest(task, mod, fafData);
    });
    lua_pushboolean(L, started ? 1 : 0);
    lua_pushstring(L, started ? "" : "a check runs already");
    return 2;
  }

  /**
   * applied, why = FafGameFiles_ApplyNow(): puts the game files the last check staged into place now and mounts them
   * (DISK_RemountGameData), with no restart.
   */
  int ApplyNowBody(
    lua_State* const L
  )
  {
    std::string why;
    if (moho::WLD_GetActiveSession() != nullptr || moho::WLD_GetFrameAction() != moho::EWldFrameAction::Inactive) {
      why = "a game is running";
    } else if (gLatest.busy.load()) {
      why = "a check is still downloading";
    } else {
      why = moho::DISK_RemountGameData();
    }
    if (!why.empty()) {
      LogLine("game files: not mounted now: " + why);
    } else {
      // The check's "staged <version>" is in place now: a launcher built after this sees it current.
      std::lock_guard<std::mutex> guard(gLatest.lock);
      if (gLatest.result.starts_with("staged ")) {
        gLatest.result = "current " + gLatest.result.substr(7);
      }
    }
    lua_pushboolean(L, why.empty() ? 1 : 0);
    lua_pushstring(L, why.c_str());
    return 2;
  }

  int UpdateStateBody(
    lua_State* const L
  )
  {
    PushTask(L, gLatest);
    // This start's apply of an earlier check's files: refused (a file in use) means a restart won't apply them either.
    const moho::GameFilesApply& apply = moho::GAMEFILES_LastApply();
    SetField(L, "applyRefused", apply.tried && !apply.ok ? apply.message : std::string());
    SetField(L, "applied", apply.ok ? apply.message : std::string());
    return 1;
  }

  /** The number at the end of a replay's engine line, "Supreme Commander v1.50.3841" -> 3841; 0 when none. */
  int VersionNumber(
    const std::string& line
  )
  {
    std::size_t end = line.size();
    while (end > 0 && std::isspace(static_cast<unsigned char>(line[end - 1])) != 0) {
      --end;
    }
    std::size_t start = end;
    while (start > 0 && std::isdigit(static_cast<unsigned char>(line[start - 1])) != 0) {
      --start;
    }
    return start < end && end - start <= 6 ? std::atoi(line.substr(start, end - start).c_str()) : 0;
  }

  /**
   * info, why = FafGameFiles_ReplayVersion(path): which game files a replay plays on: {mod = featured mod (FAF's
   * replays say it; the game's own are faf), version = the game version that recorded it.
   */
  int ReplayVersionBody(
    lua_State* const L
  )
  {
    const std::filesystem::path path = moho::PathFromUtf8(lua_isstring(L, 1) ? lua_tostring(L, 1) : "");
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > 512u * 1024u * 1024u) {
      lua_pushnil(L);
      lua_pushstring(L, ("can't read " + moho::PathToUtf8(path.filename())).c_str());
      return 2;
    }
    const std::string raw = ReadWhole(path);
    std::string mod = "faf";
    int modVersion = 0;
    std::string stream = raw;
    if (Lower(moho::PathToUtf8(path.extension())) == ".fafreplay") {
      const auto header = ReadFafReplayHeader(raw);
      auto file = DecodeFafReplay(raw);
      if (!header || !file) {
        lua_pushnil(L);
        lua_pushstring(L, (!header ? header.error() : file.error()).c_str());
        return 2;
      }
      if (const std::string named = Lower(header->String("featured_mod")); !named.empty()) {
        mod = named;
      }
      if (
        const JsonNode* const versions = header->Get("featured_mod_versions");
        versions != nullptr && versions->kind == JsonNode::Kind::Object
      ) {
        for (const auto& [id, value] : versions->members) {
          modVersion = std::max(modVersion, static_cast<int>(value.number));
        }
      }
      stream = std::move(file->stream);
    }
    const auto summary = ReadGameReplaySummary(stream);
    if (!summary) {
      lua_pushnil(L);
      lua_pushstring(L, summary.error().c_str());
      return 2;
    }
    // The featured mod this game runs: its init file's name (init_faf.lua -> faf).
    std::string loadedMod = Lower(moho::PathToUtf8(moho::ONLINE_InitFile().filename()));
    loadedMod = loadedMod.starts_with("init_") && loadedMod.size() > 9 ? loadedMod.substr(5, loadedMod.size() - 9) : "";
    lua_newtable(L);
    SetField(L, "mod", mod);
    SetField(L, "version", static_cast<double>(VersionNumber(summary->version)));
    SetField(L, "modVersion", static_cast<double>(modVersion));
    SetField(L, "engine", summary->version);
    SetField(L, "loadedMod", loadedMod);
    // The map: its scenario file (/maps/<folder>/<name>_scenario.lua) and the folder, as FAF's map vault names it.
    SetField(L, "mapPath", summary->map);
    std::string folder = Lower(summary->map);
    if (folder.rfind("/maps/", 0) == 0) {
      folder = folder.substr(6, folder.find('/', 6) == std::string::npos ? std::string::npos : folder.find('/', 6) - 6);
    } else {
      folder.clear();
    }
    SetField(L, "map", folder);
    // The sim mods it was played with, by uid (FAF's client downloads them before it plays: ReplayRunner.java).
    lua_pushstring(L, "mods");
    lua_newtable(L);
    for (std::size_t i = 0; i < summary->modUids.size(); ++i) {
      lua_pushstring(L, summary->modUids[i].c_str());
      lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    lua_rawset(L, -3);
    return 1;
  }

  template <int (*Body)(lua_State*)>
  int Binding(
    lua_State* const luaContext
  )
  {
    LuaPlus::LuaState* const state = moho::SCR_ResolveBindingState(luaContext);
    return state != nullptr && state->m_state != nullptr ? Body(state->m_state) : 0;
  }

  void RegisterUpdateBindings()
  {
    static moho::CScrLuaBinder system(
      moho::SCR_UserLuaInitSet(),
      "ScfaUpdate_System",
      &Binding<&SystemBody>,
      nullptr,
      "<global>",
      "table ScfaUpdate_System() - this build's package, its folder, canInstall and why not."
    );
    static moho::CScrLuaBinder start(
      moho::SCR_UserLuaInitSet(),
      "ScfaUpdate_Start",
      &Binding<&StartBody>,
      nullptr,
      "<global>",
      "bool ScfaUpdate_Start(release) - downloads and checks a GitHub release for install (ScfaUpdate_State)."
    );
    static moho::CScrLuaBinder state(
      moho::SCR_UserLuaInitSet(),
      "ScfaUpdate_State",
      &Binding<&StateBody>,
      nullptr,
      "<global>",
      "table ScfaUpdate_State() - the update download: state, step, message, key (tag), received, total."
    );
    static moho::CScrLuaBinder install(
      moho::SCR_UserLuaInitSet(),
      "ScfaUpdate_Install",
      &Binding<&InstallBody>,
      nullptr,
      "<global>",
      "bool, string ScfaUpdate_Install(restart) - installs the staged release once the game ends; restart: start the "
      "game again after (quit this one)."
    );
    static moho::CScrLuaBinder lastResult(
      moho::SCR_UserLuaInitSet(),
      "ScfaUpdate_LastResult",
      &Binding<&LastResultBody>,
      nullptr,
      "<global>",
      "table ScfaUpdate_LastResult() - the last install by setup ({tag, ok, message}) once, or nil."
    );
    static moho::CScrLuaBinder prepare(
      moho::SCR_UserLuaInitSet(),
      "FafGameFiles_Prepare",
      &Binding<&PrepareBody>,
      nullptr,
      "<global>",
      "bool FafGameFiles_Prepare(mod, version, modVersion) - readies FAF's game files of that version "
      "(FafGameFiles_State)."
    );
    static moho::CScrLuaBinder installMod(
      moho::SCR_UserLuaInitSet(),
      "FafGameFiles_InstallMod",
      &Binding<&InstallModBody>,
      nullptr,
      "<global>",
      "bool, string FafGameFiles_InstallMod(mod) - downloads and installs an add-on featured mod's latest files "
      "alongside the loaded FAF game files (FafGameFiles_State)."
    );
    static moho::CScrLuaBinder filesState(
      moho::SCR_UserLuaInitSet(),
      "FafGameFiles_State",
      &Binding<&FilesStateBody>,
      nullptr,
      "<global>",
      "table FafGameFiles_State() - the game files download: state, step, message, key, result (init file)."
    );
    static moho::CScrLuaBinder latest(
      moho::SCR_UserLuaInitSet(),
      "FafGameFiles_Update",
      &Binding<&UpdateBody>,
      nullptr,
      "<global>",
      "bool, string FafGameFiles_Update() - stages FAF's latest game files for the next start "
      "(FafGameFiles_UpdateState)."
    );
    static moho::CScrLuaBinder latestState(
      moho::SCR_UserLuaInitSet(),
      "FafGameFiles_UpdateState",
      &Binding<&UpdateStateBody>,
      nullptr,
      "<global>",
      "table FafGameFiles_UpdateState() - the latest game files check: state, step, message, result "
      "('current <version>' or 'staged <version>'), and this start's apply: applied, applyRefused (log lines)."
    );
    static moho::CScrLuaBinder applyNow(
      moho::SCR_UserLuaInitSet(),
      "FafGameFiles_ApplyNow",
      &Binding<&ApplyNowBody>,
      nullptr,
      "<global>",
      "bool, string FafGameFiles_ApplyNow() - puts the staged FAF game files into place and mounts them, no restart "
      "(no game running); then build the front end again (EngineStartFrontEndUI)."
    );
    static moho::CScrLuaBinder replayVersion(
      moho::SCR_UserLuaInitSet(),
      "FafGameFiles_ReplayVersion",
      &Binding<&ReplayVersionBody>,
      nullptr,
      "<global>",
      "table, string FafGameFiles_ReplayVersion(path) - a replay's featured mod and game version."
    );
  }

  struct UpdateLuaFuncDefBootstrap
  {
    UpdateLuaFuncDefBootstrap()
    {
      RegisterUpdateBindings();
    }
  };

  UpdateLuaFuncDefBootstrap gUpdateLuaFuncDefBootstrap;
} // namespace

bool moho::UPDATES_Downloading()
{
  return gUpdate.busy.load() || gFiles.busy.load() || gLatest.busy.load();
}

bool moho::UPDATES_GameFilesPending()
{
  if (gLatest.busy.load()) {
    return true;
  }
  std::lock_guard<std::mutex> guard(gLatest.lock);
  return gLatest.result.starts_with("staged ");
}

void moho::UPDATES_Shutdown()
{
  // A download gives up at its next piece or wait; the part it hadn't finished stays, and the next check goes on from
  // it.
  for (Task* const task : {&gUpdate, &gFiles, &gLatest}) {
    task->stop = true;
  }
  for (Task* const task : {&gUpdate, &gFiles, &gLatest}) {
    if (task->thread.joinable()) {
      task->thread.join();
    }
  }
}
