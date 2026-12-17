// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (dedicated-server plan WPL.4, WPR.11):
// VCR_SetupReplaySession, which reads a replay file into a replay session's launch
// info, moved unchanged out of moho/misc/SessionStartup.cpp (the front end's
// session launch, user side): headless and the game server set up replay sessions
// without a user side.
#include "moho/misc/SessionStartup.h"

#include <utility>
#include <Windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <typeinfo>

#include <memory>
#include "scfa/core/containers/String.h"
#include "scfa/core/reflection/Reflection.h"
#include "scfa/core/streams/BinaryReader.h"
#include "scfa/core/utils/Logging.h"
#include "lua/LuaObject.h"
#include "moho/console/CConCommand.h"
#include "moho/lua/SCR_String.h"
#include "moho/misc/FileWaitHandleSet.h"
#include "moho/misc/LaunchInfoBase.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/misc/StringUtils.h"
#include "moho/net/CClientManagerImpl.h"
#include "moho/net/CReplayClient.h"
#include "moho/net/CMessage.h"
#include "moho/net/CMessageStream.h"
#include "moho/net/Common.h"
#include "moho/net/ECmdStreamOp.h"
#include "moho/net/INetTCPSocket.h"
#include "moho/sim/FafGameVersion.h"
#include "moho/sim/WldSessionInfo.h"

// Added in our engine implementation: helpers shared with the file these
// functions came from.
namespace
{
  using moho::ELinkStreamMode;

  // Added in our engine implementation: /noversioncheck at runtime. The in-game launcher turns it on, so its
  // replays screen also plays replays older than the oldest FAF game version this engine models, or naming none,
  // with the nearest version's engine patches. Off by default: the original game refuses them.
  bool rep_PlayAnyVersion = false;
  moho::TConVar<bool> gTConVar_rep_PlayAnyVersion(
    "rep_PlayAnyVersion",
    "1: play a replay whose header names a FAF game version older than this engine models, or none, with the "
    "engine patches of the nearest version it does, as /noversioncheck; 0 (default): refuse it. Newer ones always "
    "play.",
    &rep_PlayAnyVersion
  );

  /**
   * Opens one local file stream for replay/network URI fallback according to
   * launcher link mode semantics.
   */
  [[nodiscard]] std::unique_ptr<scfa::Stream> OpenLinkStream(
    const scfa::StrArg filename,
    const ELinkStreamMode mode
  )
  {
    switch (mode) {
    case ELinkStreamMode::Read: {
      fa::auto_ptr<scfa::Stream> openedStream = moho::DISK_OpenFileRead(filename);
      return std::unique_ptr<scfa::Stream>(openedStream.release());
    }
    case ELinkStreamMode::Write: {
      fa::auto_ptr<scfa::Stream> openedStream = moho::DISK_OpenFileWrite(filename);
      return std::unique_ptr<scfa::Stream>(openedStream.release());
    }
    default:
      throw std::runtime_error("bad mode passed to OpenGPGNet.");
    }
  }
  /**
   * Connects to launcher link host endpoint, emits one mode byte plus replay request
   * path payload, and returns the live TCP stream lane.
   */
  [[nodiscard]]
  std::unique_ptr<scfa::Stream> OpenLinkStreamSocket(
    const scfa::StrArg host,
    const fa::string& requestPath,
    const ELinkStreamMode mode
  )
  {
    constexpr u_short kDefaultLauncherLinkPort = 15000;

    u_long address = 0;
    u_short port = 0;
    if (!moho::NET_GetAddrInfo(host, kDefaultLauncherLinkPort, true, address, port)) {
      scfa::Logf("NET_GetAddrInfo(%s) errors: %s", host, moho::NET_GetWinsockErrorString());
      return {};
    }

    moho::INetTCPSocket* socket = moho::NET_TCPConnect(address, port);
    if (socket == nullptr) {
      const fa::string hostName = moho::NET_GetHostName(address);
      scfa::Logf("NET_TCPConnect(%s:%d) errors.", hostName.c_str(), static_cast<int>(port));
      return {};
    }

    std::unique_ptr<scfa::Stream> socketStream(socket);

    const char modeByte = [&]() -> char {
      switch (mode) {
      case ELinkStreamMode::Read:
        return 'G';
      case ELinkStreamMode::Write:
        return 'P';
      default:
        throw std::runtime_error("bad mode passed to OpenGPGNet.");
      }
    }();

    socketStream->Write(&modeByte, 1u);
    socketStream->Write(requestPath);
    socketStream->VirtFlush();
    return socketStream;
  }

  /**
   * Resolves `gpgnet://` URI streams or falls back to local file open policy
   * for plain/drive-letter paths.
   */
  [[nodiscard]]
  std::unique_ptr<scfa::Stream> OpenLinkStreamURI(
    const scfa::StrArg uri,
    const ELinkStreamMode mode
  )
  {
    fa::string scheme{};
    fa::string authority{};
    fa::string uriPath{};
    fa::string uriQuery{};
    fa::string uriFragment{};
    if (!moho::URI_Split(uri, &scheme, &authority, &uriPath, &uriQuery, &uriFragment)) {
      return OpenLinkStream(uri, mode);
    }

    if (scfa::STR_CompareNoCase(scheme.c_str(), "gpgnet:") == 0 && scfa::STR_StartsWith(authority.c_str(), "//")) {
      const fa::string requestPath = uriPath + uriQuery + uriFragment;
      return OpenLinkStreamSocket(authority.c_str() + 2, requestPath, mode);
    }

    if (scheme.size() == 2u) {
      return OpenLinkStream(uri, mode);
    }

    return {};
  }

  /**
   * Copies one `shared_ptr<LaunchInfoNew>` lane into a `shared_ptr<LaunchInfoBase>` output slot through swap-based
   * temporary ownership transfer.
   */
  std::shared_ptr<moho::LaunchInfoBase>* CopyLaunchInfoBasePtr(
    std::shared_ptr<moho::LaunchInfoBase>* const outBase,
    const std::shared_ptr<moho::LaunchInfoNew>& source
  )
  {
    if (outBase == nullptr) {
      return nullptr;
    }

    std::shared_ptr<moho::LaunchInfoBase> temp(source);
    temp.swap(*outBase);
    return outBase;
  }
  constexpr std::uint8_t kInvalidSourceIndex = 255u;
} // namespace

void moho::VCR_WriteReplayHeader(
  scfa::Stream& stream,
  const SWldSessionInfo& sessionInfo
)
{
  constexpr char kReplayFormatBanner[] = "Replay v1.9\r\n";
  constexpr std::size_t kReplayFormatBannerBytes = sizeof(kReplayFormatBanner) - 1u;
  constexpr double kReplayEngineVersion = 1.5;
  constexpr std::uint8_t kReplayUnitSourceListEnd = 0xFFu;

  const LaunchInfoNew* const launchInfo = sessionInfo.mLaunchInfo->GetNew();
  // Added in our engine implementation: the build is the game version this session runs as
  // (`SCFA_BeginSession` ran before the sink was opened), so a replay always names the
  // patches it was recorded with.
  stream.Write(scfa::STR_Printf("Supreme Commander v%1.2f.%4i", kReplayEngineVersion, SCFA_GetSessionGameVersion()));
  stream.Write("\r\n");
  stream.Write(kReplayFormatBanner, kReplayFormatBannerBytes);
  stream.Write(sessionInfo.mMapName);
  // Our readers stop at the NUL either way, but FAF's replay server skips exactly these 4 bytes: without the \x1a it
  // misreads the rest of the header and throws the replay away.
  stream.Write("\r\n\x1a");

  const std::int32_t gameModsBytes = static_cast<std::int32_t>(launchInfo->mGameMods.size());
  stream.Write(gameModsBytes);
  stream.Write(launchInfo->mGameMods.c_str(), static_cast<std::size_t>(gameModsBytes));

  const std::int32_t scenarioInfoBytes = static_cast<std::int32_t>(launchInfo->mScenarioInfo.size());
  stream.Write(scenarioInfoBytes);
  stream.Write(launchInfo->mScenarioInfo.c_str(), static_cast<std::size_t>(scenarioInfoBytes));

  const fa::vector<SSTICommandSource>& commandSources = launchInfo->mCommandSources.mSrcs;
  const auto commandSourceCount = static_cast<std::uint8_t>(commandSources.size());
  stream.Write(commandSourceCount);
  for (const SSTICommandSource& commandSource : commandSources) {
    // Names go out with their terminator - the reader scans for it.
    stream.Write(commandSource.mName.c_str(), commandSource.mName.size() + 1u);
    stream.Write(commandSource.mTimeouts);
  }

  stream.Write(static_cast<std::uint8_t>(launchInfo->mCheatsEnabled ? 1 : 0));

  const fa::vector<fa::string>& armyNames = launchInfo->mStrVec;
  const auto armyCount = static_cast<std::uint8_t>(armyNames.size());
  stream.Write(armyCount);
  for (std::size_t armyIndex = 0; armyIndex < armyNames.size(); ++armyIndex) {
    const fa::string& armyName = armyNames[armyIndex];
    const std::int32_t armyNameBytes = static_cast<std::int32_t>(armyName.size());
    stream.Write(armyNameBytes);
    stream.Write(armyName.c_str(), static_cast<std::size_t>(armyNameBytes));

    const BVIntSet& unitSources = launchInfo->mArmyLaunchInfo[armyIndex].mUnitSources;
    const unsigned int endOfSet = unitSources.Max();
    for (unsigned int source = unitSources.GetNext(~0u); source != endOfSet; source = unitSources.GetNext(source)) {
      stream.Write(static_cast<std::uint8_t>(source));
    }
    stream.Write(kReplayUnitSourceListEnd);
  }

  stream.Write(launchInfo->mInitSeed);
}

std::unique_ptr<scfa::Stream> moho::VCR_OpenLinkStreamURI(
  const scfa::StrArg uri,
  const ELinkStreamMode mode
)
{
  return OpenLinkStreamURI(uri, mode);
}

namespace moho
{
  /**
   * Added in our engine implementation: whether the serialized Lua values a replay or saved game carries (game mods,
   * scenario, army setups) decode.
   */
  bool LaunchInfoStringsDecode(
    const LaunchInfoBase& launchInfo,
    const fa::vector<fa::string>& armySetups
  )
  {
    LuaPlus::LuaState scratch(LuaPlus::LuaState::LIB_NONE);
    // Each of them is a table where it is used (Sim::Setup writes into the
    // army setups and the scenario), so anything else is refused too.
    const auto decodesTo = [&scratch](const fa::string& text, const bool nilAllowed) {
      try {
        LuaPlus::LuaObject value;
        (void)SCR_FromString(&value, text, &scratch);
        return value.IsTable() || (nilAllowed && value.IsNil());
      } catch (const std::exception&) {
        return false;
      }
    };

    // An empty mods string means no mods (RRuleGameRules skips the decode),
    // and so does an encoded nil (a launch without a mods table).
    if (!launchInfo.mGameMods.empty() && !decodesTo(launchInfo.mGameMods, true)) {
      return false;
    }
    if (!decodesTo(launchInfo.mScenarioInfo, false)) {
      return false;
    }
    for (const fa::string& armySetup : armySetups) {
      if (!decodesTo(armySetup, false)) {
        return false;
      }
    }
    return true;
  }

  ReplayLocalClientNameHook sReplayLocalClientName = nullptr;

  namespace
  {
    /// The local client's name: localised by the user side when there is one.
    [[nodiscard]] fa::string ReplayLocalClientName()
    {
      if (sReplayLocalClientName != nullptr) {
        return sReplayLocalClientName();
      }
      fa::string name;
      name.assign_owned("Local");
      return name;
    }
  } // namespace

  bool gVcrScanReplayLength = false;
  std::int32_t gVcrReplayBeats = 0;

  std::int32_t VCR_ScanReplayBeats(
    scfa::Stream& stream
  )
  {
    std::int32_t beats = 0;
    try {
      const std::uint64_t start = stream.VirtTell(scfa::Stream::ModeReceive);
      CMessage message;
      while (message.Read(&stream)) {
        if (
          message.GetType().raw() == std::to_underlying(ECmdStreamOp::CMDST_Advance) &&
          message.GetMessageSize() >= static_cast<int>(sizeof(std::int32_t))
        ) {
          CMessageStream input(message, CMessageStream::Access::kReadOnly);
          scfa::BinaryReader reader(&input);
          std::int32_t delta = 0;
          reader.ReadExact(delta);
          beats += std::max(delta, 0);
        }
        message.Clear();
      }
      (void)stream.Seek(scfa::Stream::OriginBegin, static_cast<std::int64_t>(start));
    } catch (const std::exception& error) {
      scfa::Warnf("Couldn't read the length of a replay: %s", error.what());
      return 0;
    }
    return beats;
  }

  /**
   * Loads a replay into one `SWldSessionInfo`. A FAF game version older than `kFafGameVersionOldestSupported`, or
   * none, is refused; one newer than `kFafGameVersionLatest` plays with a warning, as a live game on its data does.
   */
  fa::auto_ptr<SWldSessionInfo> VCR_SetupReplaySession(
    const scfa::StrArg filename,
    fa::string* const failureReason,
    std::unique_ptr<scfa::Stream>* const commandStream,
    const int skipBeats
  )
  {
    const auto refuse = [failureReason](const fa::string& reason) {
      if (failureReason != nullptr) {
        *failureReason = reason;
      }
      return fa::auto_ptr<SWldSessionInfo>();
    };

    if (filename == nullptr || filename[0] == '\0') {
      return refuse("No replay file was given.");
    }

    std::unique_ptr<scfa::Stream> replayStream{};
    try {
      replayStream = OpenLinkStreamURI(filename, ELinkStreamMode::Read);
    } catch (...) {
      return refuse("The file could not be opened.");
    }

    if (replayStream == nullptr) {
      return refuse("The file could not be opened.");
    }

    return VCR_SetupReplaySessionFromStream(std::move(replayStream), filename, failureReason, commandStream, skipBeats);
  }

  /**
   * Added in our engine implementation (issue #275): `VCR_SetupReplaySession` from a stream already open, the body of
   * the function from its header read on.
   */
  fa::auto_ptr<SWldSessionInfo> VCR_SetupReplaySessionFromStream(
    std::unique_ptr<scfa::Stream> replayStream,
    const scfa::StrArg filename,
    fa::string* const failureReason,
    std::unique_ptr<scfa::Stream>* const commandStream,
    const int skipBeats
  )
  {
    const auto refuse = [failureReason](const fa::string& reason) {
      if (failureReason != nullptr) {
        *failureReason = reason;
      }
      return fa::auto_ptr<SWldSessionInfo>();
    };

    // Added in our engine implementation: the header is read under a handler. A
    // replay is a file anyone can hand out; such a replay is now refused like
    // one of the wrong version.
    std::shared_ptr<LaunchInfoNew> launchInfo;
    BVIntSet replayCommandSources{};
    fa::string replayMapName{};
    try {
      scfa::BinaryReader replayReader(replayStream.get());
      fa::string replayVersion{};
      replayReader.ReadString(&replayVersion);

      // This engine plays every FAF game version it models, each with that version's engine
      // patches, so a replay is accepted when its build lies in that range.
      int recordedGameVersion = SCFA_ParseReplayGameVersion(replayVersion.view());
      if (recordedGameVersion > kFafGameVersionLatest) {
        // Added in our engine implementation: a newer FAF release plays like a live game on its data, with every
        // patch this engine carries, so a release that changes only Lua never stops its replays.
        scfa::Warnf(
          "Replay %s was recorded on FAF game version %d, newer than this engine's patches (up to %d); it may desync.",
          filename,
          recordedGameVersion,
          kFafGameVersionLatest
        );
      } else if (recordedGameVersion < kFafGameVersionOldestSupported) {
        // Added in our engine implementation: /noversioncheck plays a replay
        // whose header names another engine version instead of refusing it, with
        // the patches of the nearest version this engine models.
        if (!CFG_GetArgOption("/noversioncheck", 0, nullptr) && !rep_PlayAnyVersion) {
          return refuse(
            scfa::STR_Printf(
              "It was recorded by \"%s\"; this game plays replays of FAF game versions %d to %d.",
              replayVersion.c_str(),
              kFafGameVersionOldestSupported,
              kFafGameVersionLatest
            )
          );
        }
        const int playedGameVersion = recordedGameVersion != 0 ? kFafGameVersionOldestSupported : kFafGameVersionLatest;
        scfa::Warnf(
          "Replay %s was recorded by \"%s\", this engine plays FAF game versions %d..%d; playing it as %d anyway "
          "(/noversioncheck or rep_PlayAnyVersion).",
          filename,
          replayVersion.c_str(),
          kFafGameVersionOldestSupported,
          kFafGameVersionLatest,
          playedGameVersion
        );
        recordedGameVersion = playedGameVersion;
      }

      // Added in our engine implementation (issue #535): the watcher simulates the game on its own game data, and the
      // version above only picks the engine patches. A live stream on other data goes out of step at its first
      // checksum, so it is refused before loading, with both versions named; only /noversioncheck overrides it, not
      // rep_PlayAnyVersion, which the launcher's Replays page leaves on for versions this engine doesn't model. A
      // replay file is only logged: the launcher plays files on their own version's files, and a file can be watched
      // again.
      if (const int dataVersion = SCFA_GetGameDataVersion(); dataVersion != recordedGameVersion) {
        if (filename != nullptr && SCFA_IsLiveReplayStream(filename)) {
          const std::string mismatch = SCFA_LiveStreamDataMismatch(recordedGameVersion, dataVersion);
          if (!CFG_GetArgOption("/noversioncheck", 0, nullptr)) {
            scfa::Warnf("Live game %s refused: %s", filename, mismatch.c_str());
            return refuse(fa::string(mismatch.c_str()));
          }
          scfa::Warnf("Live game %s: %s Watching anyway (/noversioncheck).", filename, mismatch.c_str());
        } else {
          scfa::Logf(
            "Replay %s was recorded on FAF game version %d, and the game data is version %d.",
            filename,
            recordedGameVersion,
            dataVersion
          );
        }
      }
      SCFA_SetReplayGameVersion(recordedGameVersion);

      fa::string ignoredString{};
      replayReader.ReadString(&ignoredString);

      std::array<char, 14> replaySignature{};
      replayReader.Read(replaySignature.data(), 13);

      replayReader.ReadString(&replayMapName);
      replayReader.ReadString(&ignoredString);

      if (std::strcmp(replaySignature.data(), "Replay v1.9\r\n") != 0) {
        return refuse("It is not a Supreme Commander: Forged Alliance replay.");
      }

      launchInfo.reset(new LaunchInfoNew());
      replayReader.ReadLengthPrefixedString(&launchInfo->mGameMods);
      replayReader.ReadLengthPrefixedString(&launchInfo->mScenarioInfo);

      std::uint8_t commandSourceCount = 0;
      replayReader.ReadExact(commandSourceCount);

      launchInfo->mCommandSources.mSrcs.clear();
      launchInfo->mCommandSources.mSrcs.reserve(commandSourceCount);

      for (std::uint32_t sourceIndex = 0; sourceIndex < commandSourceCount; ++sourceIndex) {
        SSTICommandSource source{};
        source.mIndex = sourceIndex;
        replayReader.ReadString(&source.mName);
        replayReader.ReadExact(source.mTimeouts);
        moho::AppendSSTICommandSource(launchInfo->mCommandSources.mSrcs, source);
        (void)replayCommandSources.Add(sourceIndex);
      }

      std::uint8_t cheatsEnabled = 0;
      replayReader.ReadExact(cheatsEnabled);
      launchInfo->mCheatsEnabled = cheatsEnabled != 0;

      std::uint8_t armyCount = 0;
      replayReader.ReadExact(armyCount);

      launchInfo->mArmyLaunchInfo.clear();
      launchInfo->mArmyLaunchInfo.resize(armyCount, moho::ArmyLaunchInfo{});
      launchInfo->mStrVec.clear();
      launchInfo->mStrVec.reserve(armyCount);

      for (std::uint32_t armyIndex = 0; armyIndex < armyCount; ++armyIndex) {
        fa::string armyLabel{};
        replayReader.ReadLengthPrefixedString(&armyLabel);
        launchInfo->mStrVec.push_back(armyLabel);

        while (true) {
          std::uint8_t sourceIndex = kInvalidSourceIndex;
          replayReader.ReadExact(sourceIndex);
          if (sourceIndex == kInvalidSourceIndex) {
            break;
          }
          (void)launchInfo->mArmyLaunchInfo[armyIndex].mUnitSources.Add(sourceIndex);
        }
      }

      replayReader.ReadExact(launchInfo->mInitSeed);
      launchInfo->mCommandSources.mOriginalSource = -1;

      // Added in our engine implementation: the game settings in the header are
      // decoded again when the session starts, where a malformed one is not
      // caught.
      if (!LaunchInfoStringsDecode(*launchInfo, launchInfo->mStrVec)) {
        scfa::Warnf("Unable to read the game settings in replay %s.", filename);
        return refuse("The game settings stored in the file are damaged.");
      }
    } catch (const scfa::BinaryReader::PrematureEOF&) {
      scfa::Warnf("Unable to read the header of replay %s: it ends early.", filename);
      return refuse("The file ends early: it is incomplete or damaged.");
    } catch (const std::exception& error) {
      scfa::Warnf("Unable to read the header of replay %s: %s", filename, error.what());
      return refuse(scfa::STR_Printf("The file is damaged (%s).", error.what()));
    }

    if (gVcrScanReplayLength && replayStream != nullptr) {
      gVcrReplayBeats = VCR_ScanReplayBeats(*replayStream);
    }

    fa::auto_ptr<SWldSessionInfo> sessionInfo(new SWldSessionInfo());
    sessionInfo->mMapName = replayMapName;
    (void)CopyLaunchInfoBasePtr(&sessionInfo->mLaunchInfo, launchInfo);
    sessionInfo->mIsBeingRecorded = false;
    sessionInfo->mIsReplay = true;
    sessionInfo->mIsMultiplayer = false;
    sessionInfo->mSourceId = kInvalidSourceIndex;
    if (commandStream != nullptr) {
      *commandStream = std::move(replayStream);
      return sessionInfo;
    }
    sessionInfo->mClientManager = CLIENT_CreateClientManager(2u, nullptr, 0, true);

    if (sessionInfo->mClientManager != nullptr) {
      scfa::Stream* replayStreamOwnership = replayStream.release();
      IClient* const replayClient =
        sessionInfo->mClientManager->CreateReplayClient(&replayStreamOwnership, &replayCommandSources);
      if (skipBeats > 0) {
        static_cast<CReplayClient*>(replayClient)
          ->SkipBeats(skipBeats); // Added in our engine implementation (replay keyframes)
      }
      if (replayStreamOwnership != nullptr) {
        delete replayStreamOwnership;
      }

      const fa::string localName = ReplayLocalClientName();
      sessionInfo->mClientManager->CreateLocalClient(localName.c_str(), 1, 1, kInvalidSourceIndex);
    }

    return sessionInfo;
  }

} // namespace moho
