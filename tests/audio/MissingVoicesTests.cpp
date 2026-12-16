// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// A copy of the game without a language's /sounds/voice folder plays no voices. The log names the
// language the first time a script asks for it, once per process, so each test has languages of its own.
#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "legacy/containers/String.h"
#include "legacy/containers/Vector.h"
#include "lua/LuaObject.h"
#include "lua/LuaPrimitives.h"
#include "moho/audio/AudioEngine.h"
#include "moho/misc/FileWaitHandleSet.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/sim/CVFSImpl.h"
#include "moho/sim/Sim.h"
#include "scfa/core/utils/Logging.h"

namespace
{
  /** Keeps the warnings about voices while it lives. */
  class VoiceWarnings final : public scfa::LogTarget
  {
  public:
    VoiceWarnings()
      : scfa::LogTarget(true)
    {}

    void OnMessage(
      const scfa::LogSeverity severity,
      const fa::string& message,
      const fa::vector<fa::string>&,
      const int
    ) override
    {
      std::string text = message.c_str();
      if (severity == scfa::LogSeverity::Warn && text.contains("no voices for language")) {
        mSeen.push_back(std::move(text));
      }
    }

    std::vector<std::string> mSeen;
  };

  /** The game's files with the voices of `us` alone, and the two Lua functions FAF's Localization.lua calls. */
  class MissingVoices : public ::testing::Test
  {
  protected:
    void SetUp() override
    {
      mRoot = std::filesystem::temp_directory_path() / ("scfa_voices_test_" + std::to_string(::GetCurrentProcessId()));
      std::filesystem::create_directories(mRoot / "sounds" / "Voice" / "US");
      moho::FILE_EnsureWaitHandleSet();
      fa::vector<moho::SVFSMountPoint> mounts;
      mounts.push_back(moho::SVFSMountPoint(mRoot.string().c_str(), "/"));
      mVfs = new moho::CVFSImpl(mounts, mRoot);
      mPrevious = moho::DISK_ExchangeVFS(mVfs);
      moho::DISK_InvalidateFileLookups();

      moho::SND_Shutdown();
      moho::CFG_SetLaunchArgs({"/nosound"}); // for the manager AudioSetLanguage makes
      lua_register(mState.GetCState(), "HasLocalizedVO", &moho::cfunc_HasLocalizedVOUser);
      lua_register(mState.GetCState(), "AudioSetLanguage", &moho::cfunc_AudioSetLanguageUser);
    }

    void TearDown() override
    {
      moho::CFG_ClearLaunchArgs();
      (void)moho::DISK_ExchangeVFS(mPrevious);
      delete mVfs;
      moho::DISK_InvalidateFileLookups();
      std::error_code ignored;
      std::filesystem::remove_all(mRoot, ignored);
    }

    /** The text `source` returns, or the error it ends with. */
    std::string Run(
      const std::string& source
    )
    {
      lua_State* const L = mState.GetCState();
      const bool ran = luaL_loadbuffer(L, source.data(), source.size(), "=test") == 0 && LuaCallProtected(L, 0, 1) == 0;
      const char* const text = lua_tostring(L, -1);
      std::string result = (ran ? "" : "error: ") + std::string(text != nullptr ? text : "?");
      lua_settop(L, 0);
      return result;
    }

    LuaPlus::LuaState mState{LuaPlus::LuaState::LIB_BASE};
    VoiceWarnings mWarnings;

  private:
    std::filesystem::path mRoot;
    moho::CVFSImpl* mVfs = nullptr;
    moho::CVirtualFileSystem* mPrevious = nullptr;
  };
} // namespace

TEST_F(
  MissingVoices,
  NamesTheLanguageAScriptAsksFor
)
{
  EXPECT_EQ(Run("return tostring(HasLocalizedVO('us'))"), "true");
  EXPECT_TRUE(mWarnings.mSeen.empty());

  EXPECT_EQ(Run("return tostring(HasLocalizedVO('de'))"), "false");
  EXPECT_EQ(Run("return tostring(HasLocalizedVO('de'))"), "false");
  ASSERT_EQ(mWarnings.mSeen.size(), 1u);
  EXPECT_TRUE(mWarnings.mSeen[0].contains("language 'de' (/sounds/voice/de)")) << mWarnings.mSeen[0];
}

TEST_F(
  MissingVoices,
  NamesTheLanguageAScriptSets
)
{
  EXPECT_EQ(Run("AudioSetLanguage('FR') return 'set'"), "set");
  EXPECT_EQ(Run("AudioSetLanguage('fr') return 'set'"), "set");
  ASSERT_EQ(mWarnings.mSeen.size(), 1u);
  EXPECT_TRUE(mWarnings.mSeen[0].contains("language 'fr' (/sounds/voice/fr)")) << mWarnings.mSeen[0];
}
