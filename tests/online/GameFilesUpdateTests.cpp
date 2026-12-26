// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (standalone install): FAF game files staged by the launcher go into
// place at the next start (moho/app/GameFilesUpdate.h).

#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <thread>

#include "moho/misc/GameFilesUpdate.h"
#include "platform/PlatformDefines.h"

namespace
{
  std::filesystem::path FreshFolder(
    const std::string& name
  )
  {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path dir =
      std::filesystem::temp_directory_path() / ("scfa-gamefiles-" + name + "-" + std::to_string(stamp));
    std::filesystem::create_directories(dir / "bin");
    std::filesystem::create_directories(dir / "gamedata");
    return dir;
  }

  void Write(
    const std::filesystem::path& file,
    const std::string& text
  )
  {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
  }

  std::string Read(
    const std::filesystem::path& file
  )
  {
    std::ifstream in(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }

  /** FAF's data folder with version 3841 in place and 3842's lua.nx2 and init file staged. */
  std::filesystem::path Staged(
    const std::string& name
  )
  {
    const std::filesystem::path faf = FreshFolder(name);
    Write(faf / "bin" / "init_faf.lua", "-- 3841");
    Write(faf / "gamedata" / "lua.nx2", "lua 3841");
    Write(faf / "gamedata" / "units.nx2", "units");
    Write(
      faf / "fa_path.lua",
      "fa_path = \"G:/FA\"\r\ncustom_vault_path = \"V:/vault\"\r\nGameType = \"faf\"\r\n"
      "GameVersion = \"3841\"\r\nForceAffinity = \"true\"\r\n"
    );
    const std::filesystem::path staging = moho::GAMEFILES_StagingFolder(faf);
    Write(staging / "bin" / "init_faf.lua", "-- 3842");
    Write(staging / "gamedata" / "lua.nx2", "lua 3842");
    return faf;
  }
} // namespace

TEST(
  GameFilesUpdate,
  NothingStagedChangesNothing
)
{
  const std::filesystem::path faf = FreshFolder("none");
  Write(faf / "bin" / "init_faf.lua", "-- 3841");
  EXPECT_EQ(moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua"), "");
  EXPECT_EQ(Read(faf / "bin" / "init_faf.lua"), "-- 3841");
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  AFolderWithoutItsListIsNotApplied
)
{
  // A download the game closed in the middle of: files staged, no list.
  const std::filesystem::path faf = Staged("nolist");
  EXPECT_EQ(moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua"), "");
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3841");
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  ACompleteStageGoesIntoPlace
)
{
  const std::filesystem::path faf = Staged("apply");
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/init_faf.lua", "gamedata/lua.nx2"}}));
  moho::GameFilesStage read;
  ASSERT_TRUE(moho::GAMEFILES_ReadStage(faf, read));
  EXPECT_EQ(read.mod, "faf");
  EXPECT_EQ(read.version, 3842);
  EXPECT_EQ(read.files.size(), 2u);

  const std::string log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua");
  EXPECT_NE(log.find("2 file(s) moved"), std::string::npos) << log;
  EXPECT_EQ(Read(faf / "bin" / "init_faf.lua"), "-- 3842");
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3842");
  EXPECT_EQ(Read(faf / "gamedata" / "units.nx2"), "units");
  EXPECT_FALSE(std::filesystem::exists(moho::GAMEFILES_StagingFolder(faf)));
  // FAF's own lines stay; the version is the new one.
  EXPECT_EQ(
    Read(faf / "fa_path.lua"),
    "fa_path = \"G:/FA\"\ncustom_vault_path = \"V:/vault\"\nForceAffinity = \"true\"\nGameType = \"faf\"\n"
    "GameVersion = \"3842\"\n"
  );
  // Once applied, the next start finds nothing.
  EXPECT_EQ(moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua"), "");
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  ASecondUpdateInOneSessionFindsAFreeNameToPutTheOldFileAside
)
{
  // The first update's lua.nx2 put aside can keep its name until the game closes (still open in the file system
  // built before it). A folder that can't be removed stands in for it here: the second update goes in all the same.
  const std::filesystem::path faf = Staged("aside");
  const std::filesystem::path held = faf / "gamedata" / "lua.nx2.scfa-old";
  Write(held / "open", "3840");
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/init_faf.lua", "gamedata/lua.nx2"}}));
  const std::string log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua", moho::GameFilesApplyWait::None);
  EXPECT_TRUE(moho::GAMEFILES_LastApply().ok) << log;
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3842");
  EXPECT_EQ(Read(held / "open"), "3840");
  EXPECT_FALSE(std::filesystem::exists(faf / "gamedata" / "lua.nx2.scfa-old.1"));
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  AStageNoNewerThanTheFolderIsDropped
)
{
  // FAF's client brought the folder to 3843 after the launcher staged 3842: the start keeps 3843.
  const std::filesystem::path faf = Staged("older");
  Write(faf / "fa_path.lua", "fa_path = \"G:/FA\"\nGameType = \"faf\"\nGameVersion = \"3843\"\n");
  Write(faf / "gamedata" / "lua.nx2", "lua 3843");
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/init_faf.lua", "gamedata/lua.nx2"}}));
  const std::string log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua");
  EXPECT_NE(log.find("dropped"), std::string::npos) << log;
  EXPECT_FALSE(moho::GAMEFILES_LastApply().tried);
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3843");
  EXPECT_NE(Read(faf / "fa_path.lua").find("GameVersion = \"3843\""), std::string::npos);
  EXPECT_FALSE(std::filesystem::exists(moho::GAMEFILES_StagingFolder(faf)));
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  TheFoldersOwnVersionRepairsADamagedFile
)
{
  // The folder has FAF's 3842 but one file differs from FAF's (damaged, removed by a virus scanner, changed by hand):
  // the launcher staged 3842's copy, and the start puts it in place instead of dropping it as "not newer".
  const std::filesystem::path faf = Staged("repair");
  Write(faf / "fa_path.lua", "fa_path = \"G:/FA\"\nGameType = \"faf\"\nGameVersion = \"3842\"\n");
  Write(faf / "gamedata" / "lua.nx2", "damaged");
  std::filesystem::last_write_time(
    faf / "gamedata" / "lua.nx2", std::filesystem::file_time_type::clock::now() - std::chrono::hours(1)
  );
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"gamedata/lua.nx2"}}));
  const std::string log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua");
  EXPECT_TRUE(moho::GAMEFILES_LastApply().ok) << log;
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3842");
  EXPECT_NE(Read(faf / "fa_path.lua").find("GameVersion = \"3842\""), std::string::npos);
  EXPECT_FALSE(std::filesystem::exists(moho::GAMEFILES_StagingFolder(faf) / "ready.txt"));
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  FafsClientPuttingTheSameVersionInAfterStagingWins
)
{
  // The launcher staged 3842's lua.nx2, then FAF's client brought the folder to 3842 itself: the version is the same,
  // so only the file's write time shows the staged copy is no longer needed. FAF's file stays.
  const std::filesystem::path faf = Staged("clientsame");
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"gamedata/lua.nx2"}}));
  Write(faf / "fa_path.lua", "fa_path = \"G:/FA\"\nGameType = \"faf\"\nGameVersion = \"3842\"\n");
  Write(faf / "gamedata" / "lua.nx2", "lua 3842 from FAF's client");
  std::filesystem::last_write_time(
    faf / "gamedata" / "lua.nx2", std::filesystem::file_time_type::clock::now() + std::chrono::seconds(10)
  );
  const std::string log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua", moho::GameFilesApplyWait::None);
  EXPECT_NE(log.find("changed after they were staged"), std::string::npos) << log;
  EXPECT_FALSE(moho::GAMEFILES_LastApply().ok);
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3842 from FAF's client");
  EXPECT_FALSE(std::filesystem::exists(moho::GAMEFILES_StagingFolder(faf)));
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  AFolderChangedAfterStagingIsLeftAlone
)
{
  // FAF's client played coop since: faf's files are newer, and fa_path.lua names coop, so the version can't tell.
  const std::filesystem::path faf = Staged("changed");
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/init_faf.lua", "gamedata/lua.nx2"}}));
  Write(faf / "fa_path.lua", "fa_path = \"G:/FA\"\nGameType = \"coop\"\nGameVersion = \"3843\"\n");
  Write(faf / "gamedata" / "lua.nx2", "lua 3843");
  std::filesystem::last_write_time(
    faf / "gamedata" / "lua.nx2", std::filesystem::file_time_type::clock::now() + std::chrono::seconds(10)
  );
  const std::string log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua");
  EXPECT_NE(log.find("changed after they were staged"), std::string::npos) << log;
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3843");
  EXPECT_EQ(Read(faf / "bin" / "init_faf.lua"), "-- 3841");
  EXPECT_FALSE(std::filesystem::exists(moho::GAMEFILES_StagingFolder(faf)));
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  AnotherFeaturedModsStartLeavesItStaged
)
{
  const std::filesystem::path faf = Staged("othermod");
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/init_faf.lua", "gamedata/lua.nx2"}}));
  Write(faf / "bin" / "init_coop.lua", "-- coop");
  const std::string log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_coop.lua");
  EXPECT_NE(log.find("stay staged"), std::string::npos) << log;
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3841");
  moho::GameFilesStage read;
  EXPECT_TRUE(moho::GAMEFILES_ReadStage(faf, read));
  std::filesystem::remove_all(faf);
}

namespace
{
  /** `link` leads to the folder `target`: a symbolic link on POSIX, a junction on Windows (no rights needed). */
  bool LinkFolder(
    const std::filesystem::path& target,
    const std::filesystem::path& link
  )
  {
    std::error_code error;
    std::filesystem::remove(link, error);
#if SCFA_PLATFORM_WINDOWS
    const std::string command = "cmd /c mklink /J \"" + link.string() + "\" \"" + target.string() + "\" >nul";
    return std::system(command.c_str()) == 0;
#else
    std::filesystem::create_directory_symlink(target, link, error);
    return !error;
#endif
  }
} // namespace

#if SCFA_PLATFORM_WINDOWS
TEST(
  GameFilesUpdate,
  TheGameBeforeTheRestartIsWaitedFor
)
{
  // The launcher's restart: the new start runs while the game before it still holds its files for a moment.
  const std::filesystem::path faf = Staged("restart");
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/init_faf.lua", "gamedata/lua.nx2"}}));
  auto held = std::make_unique<std::ifstream>(faf / "gamedata" / "lua.nx2", std::ios::binary);
  ASSERT_TRUE(held->is_open());
  std::thread closer([&held] {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    held.reset();
  });
  const std::string log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua");
  closer.join();
  EXPECT_NE(log.find("2 file(s) moved"), std::string::npos) << log;
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3842");
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  AFileInUseChangesNothing
)
{
  // Windows refuses to move a file another program has open: FAF's client or a second game on the same folder.
  const std::filesystem::path faf = Staged("inuse");
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/init_faf.lua", "gamedata/lua.nx2"}}));
  std::string log;
  {
    std::ifstream held(faf / "gamedata" / "lua.nx2", std::ios::binary);
    ASSERT_TRUE(held.is_open());
    log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua");
  }
  EXPECT_NE(log.find("not applied"), std::string::npos) << log;
  EXPECT_TRUE(moho::GAMEFILES_LastApply().tried);
  EXPECT_FALSE(moho::GAMEFILES_LastApply().ok);
  // Every file as it was, fa_path.lua too, and the update still staged for a start without the file in use.
  EXPECT_EQ(Read(faf / "bin" / "init_faf.lua"), "-- 3841");
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3841");
  EXPECT_NE(Read(faf / "fa_path.lua").find("GameVersion = \"3841\""), std::string::npos);
  EXPECT_FALSE(std::filesystem::exists(faf / "bin" / "init_faf.lua.scfa-old"));
  moho::GameFilesStage read;
  EXPECT_TRUE(moho::GAMEFILES_ReadStage(faf, read));
  log = moho::GAMEFILES_ApplyStaged(faf / "bin" / "init_faf.lua");
  EXPECT_NE(log.find("2 file(s) moved"), std::string::npos) << log;
  EXPECT_TRUE(moho::GAMEFILES_LastApply().ok);
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3842");
  std::filesystem::remove_all(faf);
}
#endif

TEST(
  GameFilesUpdate,
  AStartFolderOfItsOwnUpdatesFafsFolder
)
{
  // scfa-launch (Linux) or a test folder (Windows junction): the start folder holds copies of FAF's init files and a
  // link to FAF's gamedata. The update goes into FAF's folder, and this start's copy of the init file is the new one.
  const std::filesystem::path faf = Staged("launch");
  const std::filesystem::path start = FreshFolder("launch-start");
  Write(start / "bin" / "init_faf.lua", "-- 3841");
  ASSERT_TRUE(LinkFolder(faf / "gamedata", start / "gamedata"));
  EXPECT_TRUE(std::filesystem::equivalent(moho::GAMEFILES_DataFolder(start / "bin" / "init_faf.lua"), faf))
    << moho::GAMEFILES_DataFolder(start / "bin" / "init_faf.lua").string();
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/init_faf.lua", "gamedata/lua.nx2"}}));

  const std::string log = moho::GAMEFILES_ApplyStaged(start / "bin" / "init_faf.lua");
  EXPECT_NE(log.find("2 file(s) moved"), std::string::npos) << log;
  EXPECT_EQ(Read(faf / "bin" / "init_faf.lua"), "-- 3842");
  EXPECT_EQ(Read(faf / "gamedata" / "lua.nx2"), "lua 3842");
  EXPECT_EQ(Read(start / "bin" / "init_faf.lua"), "-- 3842");
  std::filesystem::remove_all(start);
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  ListEntriesStayInsideFafsFolder
)
{
  const std::filesystem::path faf = FreshFolder("escape");
  EXPECT_FALSE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"../outside.lua"}}));
  EXPECT_FALSE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/../../x"}}));
  EXPECT_FALSE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin\\x.lua"}}));
  // A list written by hand with such a line is refused whole.
  Write(moho::GAMEFILES_StagingFolder(faf) / "ready.txt", "scfa-game-update 1\nmod faf\nversion 3842\nfile ../x/y\n");
  moho::GameFilesStage read;
  EXPECT_FALSE(moho::GAMEFILES_ReadStage(faf, read));
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  InstallStagedInstallsModWithoutTouchingFaPathOrUpdateStage
)
{
  const std::filesystem::path faf = Staged("install-mod");
  const std::string faPathBefore = Read(faf / "fa_path.lua");
  ASSERT_TRUE(moho::GAMEFILES_WriteStage(faf, {"faf", 3842, {"bin/init_faf.lua", "gamedata/lua.nx2"}}));

  const std::filesystem::path modStage = faf / ".scfa-mod-coop";
  Write(modStage / "bin" / "init_coop.lua", "-- coop init");
  Write(modStage / "gamedata" / "lobby.cop", "coop lobby");

  const std::string why =
    moho::GAMEFILES_InstallStaged(faf / "bin" / "init_faf.lua", modStage, {"bin/init_coop.lua", "gamedata/lobby.cop"});
  EXPECT_EQ(why, "");
  EXPECT_EQ(Read(faf / "bin" / "init_coop.lua"), "-- coop init");
  EXPECT_EQ(Read(faf / "gamedata" / "lobby.cop"), "coop lobby");
  EXPECT_FALSE(std::filesystem::exists(modStage));
  // Running mod's fa_path.lua and update staging folder stay untouched.
  EXPECT_EQ(Read(faf / "fa_path.lua"), faPathBefore);
  moho::GameFilesStage read;
  EXPECT_TRUE(moho::GAMEFILES_ReadStage(faf, read));
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  InstallStagedCopiesBinFilesToSeparateStartFolder
)
{
  const std::filesystem::path faf = FreshFolder("install-mod-launch");
  const std::filesystem::path start = FreshFolder("install-mod-start");
  Write(faf / "bin" / "init_faf.lua", "-- faf");
  Write(start / "bin" / "init_faf.lua", "-- faf");
  ASSERT_TRUE(LinkFolder(faf / "gamedata", start / "gamedata"));

  const std::filesystem::path modStage = faf / ".scfa-mod-coop";
  Write(modStage / "bin" / "init_coop.lua", "-- coop init");
  Write(modStage / "gamedata" / "lobby.cop", "coop lobby");

  const std::string why = moho::GAMEFILES_InstallStaged(
    start / "bin" / "init_faf.lua", modStage, {"bin/init_coop.lua", "gamedata/lobby.cop"}
  );
  EXPECT_EQ(why, "");
  EXPECT_EQ(Read(faf / "bin" / "init_coop.lua"), "-- coop init");
  EXPECT_EQ(Read(start / "bin" / "init_coop.lua"), "-- coop init");
  EXPECT_EQ(Read(faf / "gamedata" / "lobby.cop"), "coop lobby");
  std::filesystem::remove_all(start);
  std::filesystem::remove_all(faf);
}

TEST(
  GameFilesUpdate,
  InstallStagedRejectsInvalidAndMissingEntries
)
{
  const std::filesystem::path faf = FreshFolder("install-mod-invalid");
  Write(faf / "bin" / "init_faf.lua", "-- faf");
  const std::filesystem::path modStage = faf / ".scfa-mod-coop";
  Write(modStage / "bin" / "init_coop.lua", "-- coop init");

  EXPECT_NE(moho::GAMEFILES_InstallStaged(faf / "bin" / "init_faf.lua", modStage, {"../outside.lua"}), "");
  EXPECT_NE(
    moho::GAMEFILES_InstallStaged(
      faf / "bin" / "init_faf.lua", modStage, {"bin/init_coop.lua", "gamedata/missing.cop"}
    ),
    ""
  );
  EXPECT_FALSE(std::filesystem::exists(faf / "bin" / "init_coop.lua"));
  EXPECT_TRUE(std::filesystem::exists(modStage / "bin" / "init_coop.lua"));
  std::filesystem::remove_all(faf);
}
