// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "remote/client/NetworkSimDriver.h"
#include "remote/ContentCheck.h"
#include "remote/FocusAndCameras.h"
#include "remote/SaveVoteMessages.h"
#include "moho/net/SessionSave.h"
#include "moho/particles/SParticleBuffer.h"
#include "moho/render/camera/GeomCamera3.h"
#include "remote/SpeedLimit.h"
#include "remote/client/ServerLaneMeter.h"

#include <cstdarg>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "scfa/core/diagnostics/BuildInfo.h"
#include "scfa/core/streams/MemBufferStream.h"
#include "scfa/core/utils/Logging.h"
#include "lua/LuaObject.h"
#include "moho/ai/EAiTargetType.h"
#include "moho/command/SSTICommandIssueData.h"
#include "moho/console/CConCommand.h"
#include "moho/render/camera/VTransform.h"
#include "moho/lua/SCR_String.h"
#include "moho/misc/LaunchInfoBase.h"
#include "moho/resource/CSimResources.h"
#include "moho/resource/blueprints/RUnitBlueprint.h"
#include "moho/containers/SCoordsVec2.h"
#include "moho/net/CMessage.h"
#include "moho/net/CMessageStream.h"
#include "moho/net/MatchLobbyMsg.h"
#include "moho/sim/RRuleGameRules.h"
#include "moho/sim/SSTIArmyConstantData.h"
#include "moho/sim/SSTIArmyVariableData.h"
#include "moho/sim/CWldSession.h"
#include "moho/sim/STIMap.h"
#include "moho/animation/CAniPose.h"
#include "moho/animation/CAniSkel.h"
#include "moho/entity/EntityId.h"
#include "moho/resource/RScaResource.h"
#include "moho/sim/SimDriver.h"
#include "moho/unit/core/Unit.h"
#include "remote/ArmyRecords.h"
#include "moho/net/IClientMgrUIInterface.h"
#include "moho/ui/IUIManager.h"
#include "remote/SeatRoster.h"
#include "remote/AnimationTracks.h"
#include "remote/client/FirstTargets.h"
#include "remote/client/PredictMotion.h"
#include "remote/client/WalkPhase.h"
#include "remote/client/ServerConnect.h"
#include "remote/net/Datagram.h"
#include "remote/net/GameLinks.h"
#include "remote/wire/BitStream.h"
#include "remote/wire/BeatState.h"
#include "remote/wire/EffectLane.h"
#include "remote/wire/LuaSyncLane.h"
#include "remote/wire/PathLane.h"

// Added in our engine implementation, server mode: see NetworkSimDriver.h.

namespace scfa::remote::client
{
  namespace
  {
    /** One line of the network stats panel (ren_ShowNetworkStats in a server game), formatted, in `color` (ARGB). */
    [[gnu::format(printf, 3, 4)]] void AddStatsLine(
      std::vector<moho::SNetworkStatsLine>& lines,
      const std::uint32_t color,
      const char* const format,
      ...
    )
    {
      char text[256];
      va_list args;
      va_start(args, format);
      std::vsnprintf(text, sizeof(text), format, args);
      va_end(args);
      lines.push_back(moho::SNetworkStatsLine{text, color});
    }

    constexpr std::uint32_t kSummaryEveryViews = 600; // one minute of game time

    // Plan WP10.9, WPR.14: the view buffer's switches (docs/reference/SWITCHES.md, server mode), read live. They change
    // only when this client shows what the server sent, never what it sends or what any sim computes.
    std::int32_t net_ClientInterp = 1;
    std::int32_t net_ClientInterpAdaptive = 1;
    std::int32_t net_ClientInterpTicks = 1;
    std::int32_t net_ClientInterpMaxTicks = 10;
    std::int32_t net_ClientExtrapolateBeats = 2;

    moho::TConVar<std::int32_t> gTConVar_net_ClientInterp(
      "net_ClientInterp",
      "Server-mode games: 1 (default) keeps the display a few beats behind the server's views and makes up a beat "
      "that comes late; 0 shows each view as it comes.",
      &net_ClientInterp
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientInterpAdaptive(
      "net_ClientInterpAdaptive",
      "Server-mode games: 1 (default) sizes the view buffer from how late the views come; 0 keeps it at "
      "net_ClientInterpTicks.",
      &net_ClientInterpAdaptive
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientInterpTicks(
      "net_ClientInterpTicks",
      "Server-mode games: the fewest beats the view buffer keeps (default 1).",
      &net_ClientInterpTicks
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientInterpMaxTicks(
      "net_ClientInterpMaxTicks",
      "Server-mode games: the most beats the adaptive view buffer keeps (default 10).",
      &net_ClientInterpMaxTicks
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientExtrapolateBeats(
      "net_ClientExtrapolateBeats",
      "Server-mode games: beats past the last view the display may make up while the next is late, carrying moving "
      "entities on (default 2; 0 waits instead).",
      &net_ClientExtrapolateBeats
    );

    // docs/servers/CLIENT_SERVER.md "Own units on the client": the player's own units shown ahead of the rest
    // (docs/reference/SWITCHES.md, server mode), read live. Only what this client shows changes, never what it sends.
    std::int32_t net_ClientPredict = 1;
    std::int32_t net_ClientPredictMaxLead = 8;
    std::int32_t net_ClientPredictSmoothMs = 150;
    std::int32_t net_ClientPredictPoses = 1;
    std::int32_t net_ClientPredictAir = 1;
    std::int32_t net_ClientPredictWalk = 1;
    std::int32_t net_ClientPredictShotsMs = 300;
    std::int32_t net_ClientPredictTrace = 0;

    moho::TConVar<std::int32_t> gTConVar_net_ClientPredict(
      "net_ClientPredict",
      "Server-mode games: 1 (default) shows your own units where the server will have them when an order given now "
      "goes in, so they answer a click at once; 0 shows them with everything else.",
      &net_ClientPredict
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientPredictMaxLead(
      "net_ClientPredictMaxLead",
      "Server-mode games: the most beats your own units are shown ahead of the rest (default 8).",
      &net_ClientPredictMaxLead
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientPredictSmoothMs(
      "net_ClientPredictSmoothMs",
      "Server-mode games: how long a correction of your own units' predicted place takes to fade, in milliseconds "
      "(default 150; 0 applies it at once).",
      &net_ClientPredictSmoothMs
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientPredictPoses(
      "net_ClientPredictPoses",
      "Server-mode games: 1 (default) draws your own units' bodies and animation where they are predicted; 0 moves "
      "only their position (selection ring, bars) and leaves the body on the display's beat.",
      &net_ClientPredictPoses
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientPredictAir(
      "net_ClientPredictAir",
      "Server-mode games: 1 (default) shows your own gunships ahead too while they are under way, flown by the sim's "
      "rule for aircraft that hover; 0 shows every aircraft with everything else.",
      &net_ClientPredictAir
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientPredictTrace(
      "net_ClientPredictTrace",
      "Server-mode games, for diagnosis: an own unit's entity id whose prediction goes to the log every display tick "
      "(PREDLOG lines: beats, the server's place, the predicted and the shown place, its goal); 0 (default) none.",
      &net_ClientPredictTrace
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientPredictWalk(
      "net_ClientPredictWalk",
      "Server-mode games: 1 (default) starts and stops your own walking units' legs with them when they are shown "
      "ahead of the server's data; 0 leaves the legs as the data has them (needs net_ClientPredictPoses 1).",
      &net_ClientPredictWalk
    );
    moho::TConVar<std::int32_t> gTConVar_net_ClientPredictShotsMs(
      "net_ClientPredictShotsMs",
      "Server-mode games: your own units' new shots start where the unit that fired them is shown ahead and join "
      "their real path over this many milliseconds (default 300); 0 shows them where the server has them.",
      &net_ClientPredictShotsMs
    );

    [[nodiscard]] double NowSeconds() noexcept
    {
      return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    [[nodiscard]] SSynthTransform ToSynth(
      const moho::VTransform& transform
    ) noexcept
    {
      SSynthTransform out;
      out.px = transform.pos_.x;
      out.py = transform.pos_.y;
      out.pz = transform.pos_.z;
      out.qw = transform.orient_.w;
      out.qx = transform.orient_.x;
      out.qy = transform.orient_.y;
      out.qz = transform.orient_.z;
      return out;
    }

    void FromSynth(
      const SSynthTransform& transform,
      moho::VTransform& out
    ) noexcept
    {
      out.pos_.x = transform.px;
      out.pos_.y = transform.py;
      out.pos_.z = transform.pz;
      out.orient_.w = transform.qw;
      out.orient_.x = transform.qx;
      out.orient_.y = transform.qy;
      out.orient_.z = transform.qz;
    }

    /** The client's real data of a live entity, as the session was last given it. */
    [[nodiscard]] CBeatSynthesizer::Lookup HeldLookup(
      const CSyncRebuilder& rebuilder
    )
    {
      return [&rebuilder](const std::uint32_t id, SSynthTransform& last, SSynthTransform& cur) {
        CSyncRebuilder::SHeldView held;
        if (!rebuilder.FindHeld(id, false, held) || held.data == nullptr) {
          return false;
        }
        last = ToSynth(held.data->mLastTransform);
        cur = ToSynth(held.data->mCurTransform);
        return true;
      };
    }

    /** Issue #529: whether a held entity is an air unit (its blueprint's motion type), for the made-up beats' stats. */
    [[nodiscard]] std::function<bool(std::uint32_t)> AirLookup(
      const CSyncRebuilder& rebuilder
    )
    {
      return [&rebuilder](const std::uint32_t id) {
        CSyncRebuilder::SHeldView held;
        if (!rebuilder.FindHeld(id, false, held) || !held.isUnit || held.blueprint == nullptr) {
          return false;
        }
        return static_cast<const moho::RUnitBlueprint*>(held.blueprint)->Physics.MotionType == moho::RULEUMT_Air;
      };
    }

    /** A packet's entity updates as transforms, in its order. */
    [[nodiscard]] std::vector<SSynthUpdate> UpdatesOf(
      const moho::SSyncData& packet
    )
    {
      std::vector<SSynthUpdate> out;
      out.reserve(packet.mEntityUpdates.size());
      for (const moho::SEntityVariableUpdateEntry& entry : packet.mEntityUpdates) {
        SSynthUpdate update;
        update.id = static_cast<std::uint32_t>(entry.mEntityId);
        update.last = ToSynth(entry.mVariableData.mLastTransform);
        update.cur = ToSynth(entry.mVariableData.mCurTransform);
        out.push_back(update);
      }
      return out;
    }

    /** The bytes `LuaObject::ToByteStream` writes for an empty table: a beat whose Lua lane carries nothing. */
    [[nodiscard]] std::vector<std::uint8_t> EmptyTableBytes(
      LuaPlus::LuaState& state
    )
    {
      LuaPlus::LuaObject table;
      table.AssignNewTable(&state, 0, 0u);
      // As the server writes its tables (`server::MakeLaunchInfo`): into a message, then its payload.
      moho::CMessage message(moho::EMatchLobbyMsg::LOBMSG_DirectScriptData);
      {
        moho::CMessageStream stream(message, moho::CMessageStream::Access::kReadWrite);
        (void)table.ToByteStream(stream);
      }
      constexpr std::size_t kHeaderBytes = 3u;
      const auto* const bytes = reinterpret_cast<const std::uint8_t*>(message.mBuff.start_);
      const std::size_t size = message.mBuff.Size();
      return size > kHeaderBytes ? std::vector<std::uint8_t>(bytes + kHeaderBytes, bytes + size)
                                 : std::vector<std::uint8_t>{};
    }

    /** Whether two poses hold the same bones, each in the same place on its skeleton. */
    [[nodiscard]] bool SameBones(
      const moho::CAniPose& a,
      const moho::CAniPose& b
    )
    {
      bool same = a.mBones.size() == b.mBones.size();
      for (std::size_t i = 0; same && i < a.mBones.size(); ++i) {
        same = std::memcmp(
                 &a.mBones.begin()[i].mLocalTransform, &b.mBones.begin()[i].mLocalTransform, sizeof(moho::VTransform)
               ) == 0;
      }
      return same;
    }
  } // namespace

  /**
   * Plan WP10.9: what a made-up beat repeats of the last real packet, as the session sets them from every packet:
   * the focus, fog and pause flags, and the height field and deposits it keeps a reference to. (The views carry no
   * `mSyncExtraUnitData`: every packet here has it empty, and a made-up one too.)
   */
  struct CNetworkSimDriver::SCarried
  {
    std::int32_t focusArmy = -1;
    bool fogOfWar = false;
    std::int32_t pausedBy = -1;
    std::shared_ptr<moho::CHeightField> terrain;
    std::shared_ptr<moho::CSimResources> resources;

    SCarried() = default;
    SCarried(const SCarried&) = delete;
    SCarried& operator=(const SCarried&) = delete;
  };

  /** docs/servers/CLIENT_SERVER.md "Own units on the client": each led unit's data as the session was last given it. */
  // A blueprint's walk clip (`Display.AnimationWalk`, `AnimationWalkRate`), bound to the skeleton last used.
  struct CNetworkSimDriver::SWalkClip
  {
    bool walks = false;
    float timePerDistance = 0.0f; // the clip's rate over the unit's MaxSpeed
    std::string path;
    const moho::CAniSkel* skeleton = nullptr;
    SAnimBinding binding;
  };

  struct CNetworkSimDriver::SOwnDelivered
  {
    // Issue #793: the unit ids the session holds, from the beats handed to it. The predictor knows ids from the
    // newest view, beats ahead of the session, and the sim reuses a dead unit's id: an update made up for an id the
    // session doesn't hold (yet, or any more) crashed `DoBeat`.
    std::unordered_set<std::uint32_t> sessionUnits;
    std::unordered_map<std::uint32_t, moho::SSTIEntityVariableData> units;
    // Own units' unit data as the views last gave it, and the pose each led unit was last shown with (its world
    // transform where the predictor put it): the next tick blends from there.
    std::unordered_map<std::uint32_t, moho::SSTIUnitVariableData> unitData;
    // What the focus army knows of each (the word a unit update carries beside its data): a led unit's own update
    // has to carry it too, or its panel says "Unknown Unit".
    std::unordered_map<std::uint32_t, std::int32_t> unitRecon;
    std::unordered_map<std::uint32_t, std::shared_ptr<moho::CAniPose>> shownPose;
    // The led pose of a unit no longer led, still on the screen until the data's next pose goes on from it.
    std::unordered_map<std::uint32_t, std::shared_ptr<moho::CAniPose>> endedPose;
    // Each own unit's last/current transforms as the data last gave them (`units` holds the led place the session was
    // given).
    std::unordered_map<std::uint32_t, std::pair<moho::VTransform, moho::VTransform>> dataTransforms;
    // The walk clip of each led unit that walks (docs/servers/CLIENT_SERVER.md "Own units on the client"): its time on
    // the screen, and the data's as read from the views whose bones it was shown with.
    struct SWalkLead
    {
      CWalkPhase phase;
      std::int32_t dataBeat = -1;     // the view whose bones were read last
      moho::math::Vector3f dataPos{}; // the unit's place in that view
      bool dataWalking = false;
      float dataTime = 0.0f; // the data's clip time there, from the distance it walked
    };
    std::unordered_map<std::uint32_t, SWalkLead> walk;
    // Own shots made while units were led (docs/servers/CLIENT_SERVER.md): the lead of the unit that fired each (the
    // nearest led own unit where it appeared) and the ticks it has been shown; the lead fades over
    // net_ClientPredictShotsMs.
    std::unordered_map<std::uint32_t, CShotLead> shots;
    std::unordered_map<const moho::REntityBlueprint*, SWalkClip> walkClips;
  };

  CNetworkSimDriver::CNetworkSimDriver(
    moho::RRuleGameRules& rules,
    const moho::LaunchInfoBase& launch,
    const char* const playerName,
    const int clientIndex,
    const std::int32_t uid,
    const unsigned int sourceId,
    const moho::CHeightField* const heights
  )
    : mRules(rules)
    , mClientManager(
        [this](moho::CMessage& message) {
          SendCommandFrame(message);
        },
        nullptr
      )
    , mMarshaller(&mClientManager)
    , mEmptySyncLua(new LuaPlus::LuaState(LuaPlus::LuaState::LIB_BASE))
    , mCarried(std::make_unique<SCarried>())
  {
    ConfigureBuffer();
    SetSessionDisplayPace(1.0); // until this game's server has been measured
    mOwnDelivered = std::make_unique<SOwnDelivered>();
    ConfigurePredictor();
    // Land units stand on the terrain the client holds now: the server's edits (the last packet's), else the map's.
    mPredict.SetHeights([this](const float x, const float z) {
      const moho::CHeightField* const field = mCarried && mCarried->terrain ? mCarried->terrain.get() : mSeedHeights;
      return field != nullptr ? field->GetElevation(x, z) : 0.0f;
    });
    mPredict.SetRoutePlanner([this](
                               const std::uint32_t id,
                               const float fromX,
                               const float fromZ,
                               const float toX,
                               const float toZ,
                               std::vector<std::array<float, 2>>& corners
                             ) {
      GuessRoute(id, fromX, fromZ, toX, toZ, corners);
    });
    mEmptySync = EmptyTableBytes(*mEmptySyncLua);
    mResources.reset(new moho::CSimResources());
    mSeedHeights = heights;
    // The armies, as `CArmyImpl`'s constructor names them from each army's setup (`PlayerName`, `Civilian`);
    // their intel grids stay null, which user code reads as unknown (research WP11.3).
    if (const auto* const launchNew = dynamic_cast<const moho::LaunchInfoNew*>(&launch); launchNew != nullptr) {
      for (std::size_t index = 0; index < launchNew->mStrVec.size(); ++index) {
        moho::SSTIArmyConstantData army{};
        army.mArmyIndex = static_cast<std::int32_t>(index);
        try {
          LuaPlus::LuaObject setup;
          (void)moho::SCR_FromString(&setup, launchNew->mStrVec[index], mEmptySyncLua.get());
          if (setup.IsTable()) {
            const LuaPlus::LuaObject armyName = setup["ArmyName"];
            const LuaPlus::LuaObject playerName = setup["PlayerName"];
            const LuaPlus::LuaObject civilian = setup["Civilian"];
            army.mArmyName.assign_owned(armyName.IsString() ? armyName.GetString() : "");
            army.mPlayerName.assign_owned(playerName.IsString() ? playerName.GetString() : "");
            army.mIsCivilian = static_cast<std::uint8_t>(civilian.IsBoolean() && civilian.GetBoolean() ? 1u : 0u);
          }
        } catch (const std::exception& error) {
          scfa::Warnf("server driver: army %zu's setup doesn't read: %s", index, error.what());
        }
        mArmyConstants.push_back(army);
      }
    }
    mAvailable = ::CreateEventW(nullptr, TRUE, FALSE, nullptr); // manual reset: set while packets wait
    mUid = uid;
    // Issue #577: the server runs this game's save vote; the save panel's ask and answer go to it.
    moho::SESSIONSAVE_ClearRemoteVote();
    moho::gSessionSaveRemoteAsk = [] {
      const std::vector<std::uint8_t> message = EncodeSaveVoteAsk();
      return SendServerGameMessage(message);
    };
    moho::gSessionSaveRemoteAnswer = [](const bool yes) {
      const std::vector<std::uint8_t> message = EncodeSaveVoteAnswer(yes);
      return SendServerGameMessage(message);
    };
    (void)mClientManager.CreateLocalClient(playerName, clientIndex, uid, sourceId);
    mClientManager.SetLoadedHandler([] {
      const std::uint8_t loaded = static_cast<std::uint8_t>(net::ESeatMessage::Loaded);
      (void)SendServerGameMessage(std::span<const std::uint8_t>(&loaded, 1u));
      scfa::Logf("server driver: loaded; told the server");
    });
    scfa::Logf(
      "server driver: on, as client %d (uid %d, source %u), %zu armies",
      clientIndex,
      static_cast<int>(uid),
      sourceId,
      mArmyConstants.size()
    );
  }

  CNetworkSimDriver::~CNetworkSimDriver()
  {
    LogSummary("end");
    SetSessionDisplayPace(1.0); // the next game's display is its own
    moho::gSessionSaveRemoteAsk = nullptr;
    moho::gSessionSaveRemoteAnswer = nullptr;
    moho::SESSIONSAVE_ClearRemoteVote();
    if (mAvailable != nullptr) {
      (void)::CloseHandle(mAvailable);
    }
  }

  void CNetworkSimDriver::LogSummary(
    const char* const when
  ) const
  {
    const SServerViewStats noStats{};
    const SServerViewStats& views = mViews ? mViews->Stats() : noStats;
    scfa::Logf(
      "server driver %s: %llu views (%llu applied, %llu bad, %llu frame failures), beat %d, %llu commands sent, "
      "answers %llu applied / "
      "%llu refused / %llu dropped (issue lead %d beats, largest %d, %llu applied past their beat), %llu Lua lanes "
      "bad, "
      "%llu without their LuaSync; session tables: %llu records (%llu bad, %llu resets), "
      "%zu deposits, %llu terrain edits, %llu unknown ids; clock: server rate %+d, %.1f beats/s on its clock, %.1f "
      "arriving, "
      "backlog %lld, skew %.2f (display depth %.1f of %d); roster: %llu (%llu bad), %zu clients; chat: %llu sent, "
      "%llu not sent to clients out of the game, %llu received, %llu bad; "
      "KB by lane: entities %.0f, armies %.0f, grids %.0f, Lua %.0f, poses %.0f, effects %.0f",
      when,
      static_cast<unsigned long long>(mViewsTaken),
      static_cast<unsigned long long>(views.applied),
      static_cast<unsigned long long>(mViewsBad),
      static_cast<unsigned long long>(views.frameFailures),
      static_cast<int>(mLastBeat),
      static_cast<unsigned long long>(mCommandsSent),
      static_cast<unsigned long long>(mAnswers[0]),
      static_cast<unsigned long long>(mAnswers[1]),
      static_cast<unsigned long long>(mAnswers[2]),
      static_cast<int>(mIssueLead),
      static_cast<int>(mLargestLead),
      static_cast<unsigned long long>(mAnswersPastEstimate),
      static_cast<unsigned long long>(mLuaLanesBad),
      static_cast<unsigned long long>(mLuaMissing),
      static_cast<unsigned long long>(views.tableRecords),
      static_cast<unsigned long long>(views.tableFailures + mTablesBad),
      static_cast<unsigned long long>(views.tableResets),
      mViews ? mViews->Tables().Deposits().size() : 0uz,
      static_cast<unsigned long long>(mViews ? mViews->RebuildStats().terrainEdits : 0u),
      static_cast<unsigned long long>(mViews ? mViews->RebuildStats().unknownTableIds : 0u),
      static_cast<int>(mClock.ServerSimRate()),
      mClock.ServerBeatsPerSecond(),
      mClock.ArrivalBeatsPerSecond(),
      static_cast<long long>(mClock.Backlog()),
      // Issue #797: the skew the display clock follows (`GetSimSpeed`), not the beat clock's own.
      mInterp.HasViews() ? mInterp.Skew(NowSeconds()) : 0.0,
      mInterp.HasViews() ? mInterp.Depth(NowSeconds()) : 0.0,
      static_cast<int>(mInterp.TargetDepth()),
      static_cast<unsigned long long>(mRosters),
      static_cast<unsigned long long>(mRostersBad),
      mClientManager.RosterCount(),
      static_cast<unsigned long long>(mChatSent),
      static_cast<unsigned long long>(mClientManager.ChatToGone()),
      static_cast<unsigned long long>(mChatReceived),
      static_cast<unsigned long long>(mChatBad),
      static_cast<double>(mLaneBytes[0]) / 1024.0,
      static_cast<double>(mLaneBytes[1]) / 1024.0,
      static_cast<double>(mLaneBytes[2]) / 1024.0,
      static_cast<double>(mLaneBytes[3]) / 1024.0,
      static_cast<double>(mLaneBytes[4]) / 1024.0,
      static_cast<double>(mLaneBytes[5]) / 1024.0
    );
    // The decals and sounds lanes as this client applied them.
    scfa::Logf(
      "server driver %s: decals %llu added (%llu splats), %llu removed; sounds %llu one-shots, %llu loops started; "
      "%llu "
      "bad lanes or unknown names",
      when,
      static_cast<unsigned long long>(views.decalsAdded),
      static_cast<unsigned long long>(views.splatsAdded),
      static_cast<unsigned long long>(views.decalsRemoved),
      static_cast<unsigned long long>(views.oneShots),
      static_cast<unsigned long long>(views.loopStarts),
      static_cast<unsigned long long>(views.decalSoundFailures)
    );
    // Plan WP5.14: the command-records lanes as this client applied them.
    if (mViews) {
      const wire::SCommandLaneCounts& commands = mViews->Commands().Counts();
      scfa::Logf(
        "server driver %s: command records %.1f KB in %llu lanes (%llu bad, %llu whole): %llu descriptors, %llu "
        "updates, %llu removals, %llu releases, %llu forgotten at a whole lane; dropped %llu updates and %llu removals "
        "of commands not sent; %llu unknown blueprints; %zu commands held",
        when,
        static_cast<double>(mLaneBytes[static_cast<std::size_t>(EServerLane::Commands)]) / 1024.0,
        static_cast<unsigned long long>(commands.lanes),
        static_cast<unsigned long long>(commands.failures),
        static_cast<unsigned long long>(commands.wholes),
        static_cast<unsigned long long>(commands.descriptors),
        static_cast<unsigned long long>(commands.updates),
        static_cast<unsigned long long>(commands.removals),
        static_cast<unsigned long long>(commands.releases),
        static_cast<unsigned long long>(commands.forgotten),
        static_cast<unsigned long long>(commands.droppedUpdates),
        static_cast<unsigned long long>(commands.droppedRemovals),
        static_cast<unsigned long long>(mViews->Commands().UnknownBlueprints()),
        mViews->Commands().Receiver().Held()
      );
    }
    // Plan WP10.9, WPR.14: the view buffer: its depth, the views' lateness, and what late views cost the display.
    const SInterpStats& buffer = mInterp.Stats();
    const SSynthStats& made = mSynth.Stats();
    scfa::Logf(
      "server driver %s: view buffer %s, target %d beats (floor %d, most %d; raised %llu, lowered %llu), views late "
      "95%% %.0f ms, median %.0f ms, server at %.0f%% of the game speed; %llu late views, %llu underruns: %llu made "
      "up, %llu stalled (%.2f s, longest "
      "%.2f s), %llu caught up, %llu outages; made-up beats moved %llu entities, %llu eased back (%llu added), made-up "
      "positions %.3f off on average, %.3f at most (%llu compared); air units %.3f off on average, %.3f at most "
      "(%llu compared); %llu frames waited for a pause asked here instead of making a beat up",
      when,
      !mInterp.Config().enabled ? "off" : (mInterp.Config().adaptive ? "adaptive" : "fixed"),
      static_cast<int>(mInterp.TargetDepth()),
      static_cast<int>(mInterp.Config().floorBeats),
      static_cast<int>(buffer.mostTarget),
      static_cast<unsigned long long>(buffer.raised),
      static_cast<unsigned long long>(buffer.lowered),
      buffer.lateness95Ms,
      buffer.latenessMedianMs,
      buffer.serverPace * 100.0,
      static_cast<unsigned long long>(buffer.lateViews),
      static_cast<unsigned long long>(buffer.underruns),
      static_cast<unsigned long long>(buffer.synthesized),
      static_cast<unsigned long long>(buffer.stalls),
      buffer.stallSeconds,
      buffer.longestStall,
      static_cast<unsigned long long>(buffer.catchUps),
      static_cast<unsigned long long>(buffer.outages),
      static_cast<unsigned long long>(made.moved),
      static_cast<unsigned long long>(made.eased),
      static_cast<unsigned long long>(made.easedAdded),
      made.compared != 0u ? made.errorSum / static_cast<double>(made.compared) : 0.0,
      made.errorMost,
      static_cast<unsigned long long>(made.compared),
      made.comparedAir != 0u ? made.errorSumAir / static_cast<double>(made.comparedAir) : 0.0,
      made.errorMostAir,
      static_cast<unsigned long long>(made.comparedAir),
      static_cast<unsigned long long>(mBeatsNotMadeUp)
    );
    if (mViews) {
      LogEffects(when, mViews->Effects().Total());
      // Issue #529: entities shown jumping (a warp in the sim, drawn at once) and steps a screen would draw sliding.
      const SRebuildStats& rebuild = mViews->Rebuilder().Stats();
      scfa::Logf(
        "server driver %s: %llu jumps shown at once (%llu on units); %llu steps over 8 units in one beat (longest "
        "%.1f)",
        when,
        static_cast<unsigned long long>(rebuild.jumps),
        static_cast<unsigned long long>(rebuild.unitJumps),
        static_cast<unsigned long long>(rebuild.largeSteps),
        rebuild.largestStep
      );
      // The pose lane as this client took it: poses made, beats with new bones, bones from the lane and from its own
      // playback, the animation lists taken and those it couldn't load or play.
      scfa::Logf(
        "server driver %s: poses: %llu made, %llu new from the lane (%llu bones), %llu bones from own playback, %llu "
        "track lists (%llu animations unplayable), %llu bones bad, %llu without a mesh, %llu unknown names",
        when,
        static_cast<unsigned long long>(rebuild.posesMade),
        static_cast<unsigned long long>(rebuild.poseBeats),
        static_cast<unsigned long long>(rebuild.poseBonesApplied),
        static_cast<unsigned long long>(rebuild.poseBonesPlayed),
        static_cast<unsigned long long>(rebuild.poseTrackLists),
        static_cast<unsigned long long>(rebuild.poseTracksUnplayable),
        static_cast<unsigned long long>(rebuild.poseBonesBad),
        static_cast<unsigned long long>(rebuild.posesWithoutMesh),
        static_cast<unsigned long long>(rebuild.unknownTableIds)
      );
    }
  }

  void CNetworkSimDriver::ConfigureBuffer()
  {
    SInterpConfig config;
    config.enabled = net_ClientInterp != 0;
    config.adaptive = net_ClientInterpAdaptive != 0;
    config.floorBeats = net_ClientInterpTicks;
    config.maxBeats = net_ClientInterpMaxTicks;
    config.synthBeats = net_ClientExtrapolateBeats;
    if (mBufferConfigured && config == mBufferSwitches) {
      return;
    }
    mBufferConfigured = true;
    mBufferSwitches = config;
    mInterp.Configure(config);
    const SInterpConfig& used = mInterp.Config();
    scfa::Logf(
      "server driver: view buffer %s, %d to %d beats, up to %d made up",
      !used.enabled ? "off" : (used.adaptive ? "adaptive" : "fixed"),
      static_cast<int>(used.floorBeats),
      static_cast<int>(used.adaptive ? used.maxBeats : used.floorBeats),
      static_cast<int>(used.enabled ? used.synthBeats : 0)
    );
  }

  void CNetworkSimDriver::ConfigurePredictor()
  {
    SPredictConfig config;
    config.enabled = net_ClientPredict != 0;
    config.maxLeadBeats = std::clamp<std::int32_t>(net_ClientPredictMaxLead, 0, 30);
    config.smoothSeconds = static_cast<float>(std::clamp<std::int32_t>(net_ClientPredictSmoothMs, 0, 2000)) / 1000.0f;
    config.leadAircraft = net_ClientPredictAir != 0;
    if (config == mPredict.Config() && mPredictLogged != 0u) {
      return;
    }
    mPredict.SetConfig(config);
    mPredictLogged = std::max<std::uint64_t>(mPredictLogged, 1u);
    scfa::Logf(
      "server driver: own units %s, up to %d beats ahead, corrections fade over %d ms",
      config.enabled ? "predicted" : "not predicted",
      static_cast<int>(config.maxLeadBeats),
      static_cast<int>(config.smoothSeconds * 1000.0f)
    );
  }

  std::int32_t CNetworkSimDriver::PredictLead() const
  {
    const std::vector<std::int32_t> leads(mRecentLeads.begin(), mRecentLeads.end());
    return COwnUnitPredictor::LeadFromAnswers(leads);
  }

  void CNetworkSimDriver::FeedPredictor(
    const moho::SSyncData& packet,
    const std::span<const std::uint8_t> paths,
    const bool ticked
  )
  {
    const std::int32_t army = packet.mFocusArmy;
    if (army != mPredictArmy) {
      // Another army in focus (an observer's switch, a defeat): none of the old one's units are led any more.
      std::vector<std::uint32_t> all;
      mPredict.ForEachUnit([&all](const std::uint32_t id) {
        all.push_back(id);
      });
      for (const std::uint32_t id : all) {
        mPredict.Forget(id);
      }
      mOwnDelivered->units.clear();
      mOwnDelivered->unitData.clear();
      mOwnDelivered->unitRecon.clear();
      mOwnDelivered->shownPose.clear();
      mOwnDelivered->endedPose.clear();
      mOwnDelivered->walk.clear();
      mOwnDelivered->shots.clear();
      mOwnDelivered->dataTransforms.clear();
      mPredictArmy = army;
    }
    if (army < 0) {
      return;
    }
    const CSyncRebuilder& rebuilder = mViews->Rebuilder();
    for (const moho::SEntityVariableUpdateEntry& entry : packet.mEntityUpdates) {
      const auto id = static_cast<std::uint32_t>(entry.mEntityId);
      if (!IsArmyUnitId(id, army)) {
        continue;
      }
      CSyncRebuilder::SHeldView held;
      const bool found = rebuilder.FindHeld(id, false, held);
      const SPredictMotion motion = PredictMotionOf(
        found ? held.blueprint : nullptr,
        found && held.isUnit,
        entry.mVariableData,
        {held.speedMult, held.accelerationMult, held.turnMult}
      );
      mPredict.OnServerTransform(packet.mCurBeat, id, ToSynth(entry.mVariableData.mCurTransform), motion);
    }
    if (!paths.empty()) {
      wire::SPathLane lane;
      if (!wire::ReadPathLane(paths, lane)) {
        ++mPathLanesBad;
      } else {
        if (lane.whole) {
          mPredict.ForgetPaths();
        }
        std::vector<std::array<float, 2>> corners;
        for (const wire::SUnitPath& path : lane.paths) {
          corners.clear();
          for (const wire::SPathPoint& point : path.points) {
            corners.push_back({wire::PathPointWorld(point[0]), wire::PathPointWorld(point[1])});
          }
          mPredict.OnServerPath(packet.mCurBeat, path.id, corners);
        }
      }
    }
    mPredict.EndServerBeat(packet.mCurBeat, ticked);
    // Units the view no longer holds (dead, given away, out of the game).
    std::vector<std::uint32_t> gone;
    mPredict.ForEachUnit([&](const std::uint32_t id) {
      CSyncRebuilder::SHeldView held;
      if (!rebuilder.FindHeld(id, false, held) || held.data == nullptr || held.data->mIsDead != 0u) {
        gone.push_back(id);
      }
    });
    for (const std::uint32_t id : gone) {
      mPredict.Forget(id);
      mOwnDelivered->units.erase(id);
      mOwnDelivered->unitData.erase(id);
      mOwnDelivered->unitRecon.erase(id);
      mOwnDelivered->shownPose.erase(id);
      mOwnDelivered->endedPose.erase(id);
      mOwnDelivered->walk.erase(id);
      mOwnDelivered->dataTransforms.erase(id);
    }
  }

  bool CNetworkSimDriver::EffectLead(
    const std::uint32_t id,
    const std::uint32_t beat,
    moho::VTransform& last,
    moho::VTransform& cur
  ) const
  {
    // The beat this view will be shown at, with the lead the screen draws own units at now.
    if (mPredictArmy < 0 || !IsArmyUnitId(id, mPredictArmy)) {
      return false;
    }
    const std::int32_t at = static_cast<std::int32_t>(beat) + mPredict.ShownLead();
    SSynthTransform before;
    SSynthTransform then;
    if (!mPredict.LeadAt(id, at - 1, before) || !mPredict.LeadAt(id, at, then)) {
      return false;
    }
    FromSynth(before, last);
    FromSynth(then, cur);
    return true;
  }

  namespace
  {
    /** The map the active session shows; null without one. */
    [[nodiscard]] moho::STIMap* SessionMap() noexcept
    {
      moho::CWldSession* const session = moho::WLD_GetActiveSession();
      return session != nullptr && session->mWldMap != nullptr && session->mWldMap->mTerrainRes != nullptr
        ? session->mWldMap->mTerrainRes->mMap
        : nullptr;
    }
  } // namespace

  void CNetworkSimDriver::GuessRoute(
    const std::uint32_t id,
    const float fromX,
    const float fromZ,
    const float toX,
    const float toZ,
    std::vector<std::array<float, 2>>& corners
  )
  {
    corners.clear();
    const moho::STIMap* const map = SessionMap();
    if (!mViews || map == nullptr) {
      return;
    }
    (void)mGuesser.Guess(*map, mViews->Rebuilder(), mViewsTaken, id, fromX, fromZ, toX, toZ, corners);
  }

  void CNetworkSimDriver::PredictOwnUnits(
    moho::SSyncData& packet,
    const SBeatStamp& stamp,
    const std::vector<SHostedEffectSpan>& effectSpans
  )
  {
    ConfigurePredictor();
    // Helper: rebase any buffered effect spans even when `mPredictArmy < 0` (e.g. observer switch) or when a unit died
    // or switched armies after its view arrived, falling back to transforms carried directly in `packet`.
    const auto rebaseSpans =
      [&](
        const std::unordered_map<std::uint32_t, std::pair<moho::VTransform, moho::VTransform>>& ledMap,
        const std::unordered_map<std::uint32_t, std::pair<moho::VTransform, moho::VTransform>>& stillLedMap
      ) {
      if (effectSpans.empty() || !packet.mParticleBuffer) {
        return;
      }
      assert(packet.mParticleBuffer.use_count() == 1);
      RebaseOwnEffects(
        *static_cast<moho::SParticleBuffer*>(packet.mParticleBuffer.get()),
        packet.mCurBeat,
        effectSpans,
        ledMap,
        stillLedMap,
        mOwnDelivered->dataTransforms,
        packet.mEntityUpdates,
        mLastBeams,
        mLastBeamsBeat
      );
    };
    if (mPredictArmy < 0) {
      rebaseSpans({}, {});
      return;
    }
    const std::int32_t displayBeat = stamp.kind == EBeatKind::Synthesized ? stamp.beat + stamp.ahead : stamp.beat;
    // Own units are shown at the beat an order sent now takes effect: an order goes in its lead past the newest view,
    // and the unit acts on it the predictor's reaction later. Measured from the newest view, not from the buffer's
    // target depth: the display can stand further behind than that (slow frames), and orders then showed late.
    const std::int32_t behind = mPredict.NewestBeat() >= displayBeat ? mPredict.NewestBeat() - displayBeat : 0;
    const std::int32_t wanted = behind + PredictLead() + mPredict.ReactionBeats();
    // The lead shown moves with the display, a beat a tick: a view that comes a tick late (or two at once) changes
    // `behind` for a tick, and following it stopped every own unit for a tick and moved it two the next. The lead
    // follows what it should be once that has stood a while, a beat at a time, or at once when far off.
    constexpr std::int32_t kLeadSettleTicks = 5;
    constexpr std::int32_t kLeadFarBeats = 3;
    if (mLeadHeld < 0 || std::abs(wanted - mLeadHeld) > kLeadFarBeats) {
      mLeadHeld = wanted;
      mLeadDrift = 0;
    } else if (stamp.advanced) {
      const std::int32_t way = wanted > mLeadHeld ? 1 : (wanted < mLeadHeld ? -1 : 0);
      mLeadDrift = way == 0 ? 0 : (mLeadDrift * way > 0 ? mLeadDrift + way : way);
      if (std::abs(mLeadDrift) >= kLeadSettleTicks) {
        mLeadHeld += way;
        mLeadDrift = 0;
      }
    }
    const std::int32_t lead = mLeadHeld;
    mPredict.BeginDisplay(displayBeat, lead, stamp.advanced);
    std::unordered_map<std::uint32_t, moho::SSTIEntityVariableData>& delivered = mOwnDelivered->units;
    std::unordered_set<std::uint32_t> inPacket;
    // The led units this tick, with the transforms they are shown at, and where the data has each against that.
    std::unordered_map<std::uint32_t, std::pair<moho::VTransform, moho::VTransform>> led;
    // Led units unchanged this tick (omitted from `led` so poses aren't re-emitted, still led for effect rebasing).
    std::unordered_map<std::uint32_t, std::pair<moho::VTransform, moho::VTransform>> stillLed;
    std::vector<SLedOffset> offsets;
    for (const moho::SUnitVariableUpdateEntry& entry : packet.mUnitUpdates) {
      if (mPredict.Knows(static_cast<std::uint32_t>(entry.mEntityId))) {
        mOwnDelivered->unitData.insert_or_assign(static_cast<std::uint32_t>(entry.mEntityId), entry.mVariableData);
        mOwnDelivered->unitRecon.insert_or_assign(
          static_cast<std::uint32_t>(entry.mEntityId), static_cast<std::int32_t>(entry.mReconFlags)
        );
      }
    }
    for (moho::SEntityVariableUpdateEntry& entry : packet.mEntityUpdates) {
      const auto id = static_cast<std::uint32_t>(entry.mEntityId);
      if (!mPredict.Knows(id)) {
        continue;
      }
      inPacket.insert(id);
      if (stamp.kind != EBeatKind::Synthesized) {
        mOwnDelivered->dataTransforms.insert_or_assign(
          id, std::pair{entry.mVariableData.mLastTransform, entry.mVariableData.mCurTransform}
        );
      }
      SSynthTransform last;
      SSynthTransform cur;
      if (mPredict.Display(id, last, cur)) {
        const moho::math::Vector3f dataPos = entry.mVariableData.mCurTransform.pos_;
        FromSynth(last, entry.mVariableData.mLastTransform);
        FromSynth(cur, entry.mVariableData.mCurTransform);
        led.insert_or_assign(id, std::pair{entry.mVariableData.mLastTransform, entry.mVariableData.mCurTransform});
        offsets.push_back({dataPos, entry.mVariableData.mCurTransform.pos_ - dataPos});
      }
      delivered.insert_or_assign(id, entry.mVariableData);
    }
    // Led units this packet doesn't update still move on the screen: an update from the data the session holds.
    mPredict.ForEachUnit([&](const std::uint32_t id) {
      if (inPacket.contains(id) || !mOwnDelivered->sessionUnits.contains(id)) {
        return;
      }
      const auto held = delivered.find(id);
      SSynthTransform last;
      SSynthTransform cur;
      if (held == delivered.end()) {
        return;
      }
      if (!mPredict.Display(id, last, cur)) {
        // No longer led without a packet update (e.g. `net_ClientPredict 0`): return the unit to its server transform
        // so the drawn unit and its rebased effects stay together.
        if (const auto data = mOwnDelivered->dataTransforms.find(id); data != mOwnDelivered->dataTransforms.end()) {
          if (
            held->second.mLastTransform.Compare(data->second.first) ||
            held->second.mCurTransform.Compare(data->second.second)
          ) {
            held->second.mLastTransform = data->second.first;
            held->second.mCurTransform = data->second.second;
            moho::SEntityVariableUpdateEntry& entry = packet.mEntityUpdates.emplace_back();
            entry.mEntityId = static_cast<moho::EntId>(id);
            entry.mVariableData = held->second;
          }
        }
        return;
      }
      if (ToSynth(held->second.mLastTransform) == last && ToSynth(held->second.mCurTransform) == cur) {
        stillLed.insert_or_assign(id, std::pair{held->second.mLastTransform, held->second.mCurTransform});
        return; // the session holds this already
      }
      const auto data = mOwnDelivered->dataTransforms.find(id);
      const moho::math::Vector3f dataPos =
        data != mOwnDelivered->dataTransforms.end() ? data->second.second.pos_ : held->second.mCurTransform.pos_;
      FromSynth(last, held->second.mLastTransform);
      FromSynth(cur, held->second.mCurTransform);
      moho::SEntityVariableUpdateEntry& entry = packet.mEntityUpdates.emplace_back();
      entry.mEntityId = static_cast<moho::EntId>(id);
      entry.mVariableData = held->second;
      led.insert_or_assign(id, std::pair{held->second.mLastTransform, held->second.mCurTransform});
      offsets.push_back({dataPos, held->second.mCurTransform.pos_ - dataPos});
    });
    if (net_ClientPredictTrace != 0) {
      const auto id = static_cast<std::uint32_t>(net_ClientPredictTrace);
      SSynthTransform data;
      SSynthTransform raw;
      const bool hasData = mPredict.RawAt(id, mPredict.NewestBeat(), data);
      const bool hasRaw = mPredict.RawAt(id, mPredict.LedBeat(), raw);
      const auto shown = led.find(id);
      float gx = 0.0f;
      float gz = 0.0f;
      const bool hasGoal = mPredict.NewestGoal(id, gx, gz);
      // Issue #795: the yaws too (radians about the vertical, 0 along +z), to see whether the drawn facing follows the
      // path.
      const auto yawOf = [](const float w, const float x, const float y, const float z) {
        return std::atan2(2.0f * (x * z + w * y), 1.0f - 2.0f * (x * x + y * y));
      };
      if (hasData || shown != led.end()) {
        const moho::math::Quaternionf q = shown != led.end() ? shown->second.second.orient_ : moho::math::Quaternionf{};
        scfa::Logf(
          "PREDLOG %.4f display %d led %d newest %d adv %d data %.3f %.3f raw %.3f %.3f shown %.3f %.3f goal %.3f %.3f "
          "react %d yaw data %.3f shown %.3f",
          std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(),
          displayBeat,
          mPredict.LedBeat(),
          mPredict.NewestBeat(),
          stamp.advanced ? 1 : 0,
          hasData ? data.px : 0.0f,
          hasData ? data.pz : 0.0f,
          hasRaw ? raw.px : 0.0f,
          hasRaw ? raw.pz : 0.0f,
          shown != led.end() ? shown->second.second.pos_.x : 0.0f,
          shown != led.end() ? shown->second.second.pos_.z : 0.0f,
          hasGoal ? gx : 0.0f,
          hasGoal ? gz : 0.0f,
          mPredict.ReactionBeats(),
          hasData ? yawOf(data.qw, data.qx, data.qy, data.qz) : 0.0f,
          shown != led.end() ? yawOf(q.w, q.x, q.y, q.z) : 0.0f
        );
      }
    }
    rebaseSpans(led, stillLed);
    LeadOwnPoses(packet, led, stamp.advanced);
    LeadOwnShots(packet, offsets, stamp.advanced);
    if (mViewsTaken >= mPredictLogged + kSummaryEveryViews) {
      mPredictLogged = mViewsTaken;
      const SPredictStats& stats = mPredict.Stats();
      scfa::Logf(
        "server driver: own units: %llu moves, %llu stops and %llu approaches predicted of %llu commands (%llu took "
        "units off a prediction, %llu refused), lead %d beats "
        "(orders start %d beats after they go in, %llu measured), %llu of "
        "%llu places ahead (%llu past the newest view, %llu held while the game stood), %llu corrections (mean %.3f, "
        "most %.3f), %llu snapped, "
        "%llu steps held to the facing, %llu answers unpaired; %llu poses placed with them (%llu with a view's bones "
        "ahead of the display, %llu started from other bones, those shown before, %llu given back from other bones), "
        "%llu "
        "with their walk led (%llu while the data still stood); %llu own shots started at a led unit; %llu led poses "
        "a step on, %llu of them with the bones unchanged; %llu routes from the server (%llu for units not held, %llu "
        "lanes bad); routes guessed: %llu straight, %llu round something, %llu to the nearest reachable, %llu boxed "
        "in, "
        "%llu cut short (%.1f ms)",
        static_cast<unsigned long long>(stats.moveCommands),
        static_cast<unsigned long long>(stats.stopCommands),
        static_cast<unsigned long long>(stats.approachCommands),
        static_cast<unsigned long long>(stats.commands),
        static_cast<unsigned long long>(stats.otherCommands),
        static_cast<unsigned long long>(stats.refused),
        static_cast<int>(mPredict.LedBeat() - displayBeat), // as shown: held to net_ClientPredictMaxLead
        static_cast<int>(mPredict.ReactionBeats()),
        static_cast<unsigned long long>(stats.reactionsMeasured),
        static_cast<unsigned long long>(stats.ledDisplayed),
        static_cast<unsigned long long>(stats.displayed),
        static_cast<unsigned long long>(stats.predictedDisplayed),
        static_cast<unsigned long long>(stats.heldUnticked),
        static_cast<unsigned long long>(stats.corrections),
        stats.corrections != 0u ? stats.correctionSum / static_cast<double>(stats.corrections) : 0.0,
        stats.correctionMost,
        static_cast<unsigned long long>(stats.snaps),
        static_cast<unsigned long long>(stats.slidesHeld),
        static_cast<unsigned long long>(stats.answerOrderLost),
        static_cast<unsigned long long>(mPosesLed),
        static_cast<unsigned long long>(mPosesAhead),
        static_cast<unsigned long long>(mPosesStarted),
        static_cast<unsigned long long>(mPosesEnded),
        static_cast<unsigned long long>(mWalksLed),
        static_cast<unsigned long long>(mWalksStarted),
        static_cast<unsigned long long>(mShotsLed),
        static_cast<unsigned long long>(mLedMoved),
        static_cast<unsigned long long>(mLedBonesStill),
        static_cast<unsigned long long>(stats.paths),
        static_cast<unsigned long long>(stats.pathsUnknown),
        static_cast<unsigned long long>(mPathLanesBad),
        static_cast<unsigned long long>(mGuesser.Counts()[0]),
        static_cast<unsigned long long>(mGuesser.Counts()[1]),
        static_cast<unsigned long long>(mGuesser.Counts()[2]),
        static_cast<unsigned long long>(mGuesser.Counts()[3]),
        static_cast<unsigned long long>(mGuesser.Counts()[4]),
        mGuesser.Milliseconds()
      );
    }
  }

  void CNetworkSimDriver::LeadOwnPoses(
    moho::SSyncData& packet,
    const std::unordered_map<std::uint32_t, std::pair<moho::VTransform, moho::VTransform>>& led,
    const bool advanced
  )
  {
    // A unit's body is drawn from its pose's bones in world space, placed by the pose's own world transform (the
    // root bones compose with it), not by the entity's transform. So a led unit gets copies of its poses placed where
    // the predictor shows it: the body and everything on its bones (beams, muzzles) move with it, not only its
    // selection ring and bars. The bones are those of the beat it is shown at when the view buffer already holds that
    // beat, else of the newest view holding the unit, so its animation runs on the led beat as far as the data goes.
    // The prior pose is the one shown last tick, so the session blends on from what the screen showed.
    if (net_ClientPredictPoses == 0) {
      mOwnDelivered->shownPose.clear(); // switched back on, each unit starts again from the data's pose
      mOwnDelivered->endedPose.clear();
      mOwnDelivered->walk.clear();
      return;
    }
    std::unordered_map<std::uint32_t, std::size_t> inPacket;
    for (std::size_t i = 0; i < packet.mUnitUpdates.size(); ++i) {
      inPacket.emplace(static_cast<std::uint32_t>(packet.mUnitUpdates[i].mEntityId), i);
    }
    // A unit shown with everything else again stays in its led pose until the data's next one, which goes on from
    // it. Drawn from the data's own prior pose, its bones went back in one frame by as far as the lead had them ahead.
    for (auto it = mOwnDelivered->shownPose.begin(); it != mOwnDelivered->shownPose.end();) {
      if (led.contains(it->first)) {
        ++it;
        continue;
      }
      if (it->second) {
        mOwnDelivered->endedPose.insert_or_assign(it->first, std::move(it->second));
      }
      it = mOwnDelivered->shownPose.erase(it);
    }
    for (auto it = mOwnDelivered->endedPose.begin(); it != mOwnDelivered->endedPose.end();) {
      const auto own = inPacket.find(it->first);
      moho::SSTIUnitVariableData* const data =
        own != inPacket.end() ? &packet.mUnitUpdates[own->second].mVariableData : nullptr;
      if (led.contains(it->first) || data == nullptr || !data->mSharedPose) {
        ++it; // led again (taken up below), or no pose from the data yet: the screen still shows this one
        continue;
      }
      if (it->second->mBones.size() == data->mSharedPose->mBones.size()) {
        // Counted when the data's own prior pose, which this one replaces, had other bones: a step back unseen.
        mPosesEnded += data->mPriorSharedPose && SameBones(*it->second, *data->mPriorSharedPose) ? 0u : 1u;
        data->mPriorSharedPose = std::move(it->second);
      }
      it = mOwnDelivered->endedPose.erase(it);
    }
    for (auto it = mOwnDelivered->walk.begin(); it != mOwnDelivered->walk.end();) {
      it = led.contains(it->first) ? std::next(it) : mOwnDelivered->walk.erase(it);
    }
    const std::int32_t ledBeat = mPredict.LedBeat();
    for (const auto& [id, at] : led) {
      std::shared_ptr<moho::CAniPose>& shown = mOwnDelivered->shownPose[id];
      std::shared_ptr<moho::CAniPose> pose;
      if (!advanced && shown) {
        pose = shown; // a held tick: the screen keeps what it shows
      } else {
        const moho::SSTIUnitVariableData* bones = nullptr;
        bool ahead = false;          // the bones are of a view the display hasn't reached
        std::int32_t bonesBeat = -1; // the view's beat, when known
        if (const auto own = inPacket.find(id); own != inPacket.end()) {
          bones = &packet.mUnitUpdates[own->second].mVariableData;
          bonesBeat = packet.mCurBeat;
        } else if (const auto data = mOwnDelivered->unitData.find(id); data != mOwnDelivered->unitData.end()) {
          bones = &data->second;
        }
        for (const std::unique_ptr<moho::SSyncData>& queued : mPackets) {
          if (queued->mCurBeat > ledBeat) {
            break;
          }
          for (const moho::SUnitVariableUpdateEntry& entry : queued->mUnitUpdates) {
            if (static_cast<std::uint32_t>(entry.mEntityId) == id && entry.mVariableData.mSharedPose) {
              bones = &entry.mVariableData;
              ahead = true;
              bonesBeat = queued->mCurBeat;
              break;
            }
          }
        }
        if (bones == nullptr || !bones->mSharedPose) {
          shown.reset();
          continue;
        }
        pose = std::make_shared<moho::CAniPose>(*bones->mSharedPose);
        pose->SetWorldTransform(at.second);
        ++mPosesLed;
        mPosesAhead += ahead ? 1u : 0u;
        LeadWalk(id, bones->mSharedPose->mLocalTransform.pos_, bonesBeat, at, *pose);
      }
      if (shown && pose != shown && std::memcmp(&at.first.pos_, &at.second.pos_, sizeof(at.second.pos_)) != 0) {
        ++mLedMoved;
        mLedBonesStill += SameBones(*pose, *shown) ? 1u : 0u;
      }
      std::shared_ptr<moho::CAniPose> prior = shown;
      if (!prior) {
        // The first tick a unit is led: it goes on from the pose the screen showed, the data's last one. Started from
        // a copy of its new pose, a standing unit whose bones began to move (an arm raised to build, a turret turning)
        // was drawn in one frame as far into that as the views ahead of the display already had it.
        const moho::CAniPose* from = nullptr;
        const auto ended = mOwnDelivered->endedPose.find(id);
        if (ended != mOwnDelivered->endedPose.end()) {
          from = ended->second.get(); // led again before the data's pose came: that led pose is still on the screen
        } else if (const auto own = inPacket.find(id); own != inPacket.end()) {
          from = packet.mUnitUpdates[own->second].mVariableData.mPriorSharedPose.get();
        }
        if (from == nullptr) {
          const auto data = mOwnDelivered->unitData.find(id);
          from = data != mOwnDelivered->unitData.end() ? data->second.mSharedPose.get() : nullptr;
        }
        if (from == nullptr) {
          from = pose.get();
        }
        if (from->mBones.size() != pose->mBones.size()) {
          from = pose.get(); // another skeleton (the mesh changed): nothing to blend from
        }
        mPosesStarted += SameBones(*from, *pose) ? 0u : 1u;
        prior = std::make_shared<moho::CAniPose>(*from);
        prior->SetWorldTransform(at.first);
        if (ended != mOwnDelivered->endedPose.end()) {
          mOwnDelivered->endedPose.erase(ended);
        }
      }
      shown = pose;
      moho::SSTIUnitVariableData* target = nullptr;
      if (const auto own = inPacket.find(id); own != inPacket.end()) {
        target = &packet.mUnitUpdates[own->second].mVariableData;
      } else if (
        const auto data = mOwnDelivered->unitData.find(id);
        data != mOwnDelivered->unitData.end() && mOwnDelivered->sessionUnits.contains(id)
      ) {
        moho::SUnitVariableUpdateEntry& entry = packet.mUnitUpdates.emplace_back();
        entry.mEntityId = static_cast<moho::EntId>(id);
        entry.mVariableData = data->second;
        if (const auto recon = mOwnDelivered->unitRecon.find(id); recon != mOwnDelivered->unitRecon.end()) {
          entry.mReconFlags = recon->second;
        }
        target = &entry.mVariableData;
      }
      if (target != nullptr) {
        target->mPriorSharedPose = std::move(prior);
        target->mSharedPose = std::move(pose);
      }
    }
  }

  void CNetworkSimDriver::LeadOwnShots(
    moho::SSyncData& packet,
    const std::vector<SLedOffset>& offsets,
    const bool advanced
  )
  {
    // A shot is made where the server has its unit, beats behind where the screen shows a led unit: it would leave
    // from behind the muzzle drawn. A new own shot takes the lead of the led own unit nearest to where it appeared
    // (the one that fired it), and the lead fades over net_ClientPredictShotsMs, so the shot leaves the drawn muzzle
    // and is on its real path, and at its real target, from then on. Others' shots stay as the data has them.
    auto& shots = mOwnDelivered->shots;
    if (net_ClientPredictShotsMs <= 0 || mPredictArmy < 0) {
      shots.clear();
      return;
    }
    const float fadeTicks = static_cast<float>(net_ClientPredictShotsMs) / 100.0f;
    const std::int32_t beat = packet.mCurBeat;
    for (moho::SEntityVariableUpdateEntry& entry : packet.mEntityUpdates) {
      const auto id = static_cast<std::uint32_t>(entry.mEntityId);
      if (
        moho::ClassifyEntityIdFamily(id) != moho::EEntityIdFamily::Projectile ||
        ((id >> 20u) & 0xFFu) != static_cast<std::uint32_t>(mPredictArmy)
      ) {
        continue;
      }
      auto [it, made] = shots.try_emplace(id);
      CShotLead& shot = it->second;
      if (made) {
        mShotsLed += shot.Start(entry.mVariableData.mCurTransform.pos_, offsets) ? 1u : 0u;
      } else if (advanced && mPredict.GameBeat(beat) > mPredict.GameBeat(beat - 1)) {
        shot.Advance(); // not through a beat the game stood in: the shot stands, and its lead with it
      }
      shot.lastBeat = beat;
      entry.mVariableData.mCurTransform.pos_ += shot.Shift(fadeTicks);
      entry.mVariableData.mLastTransform.pos_ += shot.Shift(fadeTicks, made ? 0 : 1);
    }
    // Shots no packet has had for a while are gone.
    for (auto it = shots.begin(); it != shots.end();) {
      it = beat - it->second.lastBeat > 50 ? shots.erase(it) : std::next(it);
    }
  }

  void CNetworkSimDriver::LeadWalk(
    const std::uint32_t id,
    const moho::math::Vector3f& dataPos,
    const std::int32_t dataBeat,
    const std::pair<moho::VTransform, moho::VTransform>& at,
    moho::CAniPose& pose
  )
  {
    // The walk clip runs on the distance walked (WalkPhase.h): the data's from the views whose bones the unit is
    // shown with, the screen's from the led steps; where they differ the clip is moved on the pose's bones.
    if (net_ClientPredictWalk == 0) {
      mOwnDelivered->walk.erase(id);
      return;
    }
    CSyncRebuilder::SHeldView held;
    if (!mViews->Rebuilder().FindHeld(id, false, held) || !held.isUnit || held.blueprint == nullptr) {
      return;
    }
    const std::shared_ptr<const moho::CAniSkel> skeleton = pose.GetSkeleton();
    SWalkClip* const clip = WalkClipOf(held.blueprint, skeleton.get());
    if (clip == nullptr) {
      return;
    }
    SOwnDelivered::SWalkLead& lead = mOwnDelivered->walk[id];
    const auto flat = [](const moho::math::Vector3f& a, const moho::math::Vector3f& b) {
      const float dx = a.x - b.x;
      const float dz = a.z - b.z;
      return std::sqrt(dx * dx + dz * dz);
    };
    if (dataBeat > lead.dataBeat) {
      // Counted in beats the game ticked: through a pause the sim's clip stands where it is, mid-stride. Read as a
      // unit that stopped walking, the clip's time went back to 0 there, and a led unit's legs jumped when the game
      // went on (they start a beat or two before the data's bones do).
      const std::int32_t ticked = mPredict.GameBeat(dataBeat) - mPredict.GameBeat(lead.dataBeat);
      if (lead.dataBeat >= 0 && ticked > 0) {
        const float step = flat(dataPos, lead.dataPos);
        lead.dataWalking = step > CWalkPhase::kStandStep * static_cast<float>(ticked);
        // The sim lets go of the walk when the unit stops, and starts it again from 0.
        lead.dataTime = lead.dataWalking ? lead.dataTime + step * clip->timePerDistance : 0.0f;
      }
      lead.dataBeat = dataBeat;
      lead.dataPos = dataPos;
    }
    CWalkPhase::SInput in;
    in.ledStep = flat(at.second.pos_, at.first.pos_);
    in.dataWalking = lead.dataWalking;
    in.dataTime = lead.dataTime;
    in.timePerDistance = clip->timePerDistance;
    CWalkPhase::SShift shift;
    if (!lead.phase.Step(in, shift)) {
      return;
    }
    thread_local std::vector<moho::VTransform> locals;
    thread_local std::vector<std::uint8_t> written;
    const std::size_t count = pose.mBones.size();
    locals.resize(count);
    written.assign(count, 0u);
    for (std::size_t i = 0; i < count; ++i) {
      locals[i] = pose.mBones[i].mLocalTransform;
    }
    ShiftLoopingTrack(*skeleton, pose.mScale, clip->binding, shift.fromTime, shift.toTime, locals, written);
    for (std::size_t i = 0; i < count; ++i) {
      if (written[i] != 0u) {
        pose.mBones[i].SetLocalTransform(locals[i]);
      }
    }
    ++mWalksLed;
    mWalksStarted += shift.fromTime < 0.0f ? 1u : 0u;
  }

  CNetworkSimDriver::SWalkClip* CNetworkSimDriver::WalkClipOf(
    const moho::REntityBlueprint* const blueprint,
    const moho::CAniSkel* const skeleton
  )
  {
    if (skeleton == nullptr) {
      return nullptr;
    }
    auto [it, made] = mOwnDelivered->walkClips.try_emplace(blueprint);
    SWalkClip& clip = it->second;
    if (made) {
      // `WalkingLandUnit.OnMotionHorzEventChange` plays `Display.AnimationWalk` at `AnimationWalkRate` on an animator
      // bound to the unit (`CreateAnimator(self, true)`); a unit with an idle animation plays its walk on the idle's
      // animator, which this doesn't model, so it is left to the data. The blueprints' Lua tables are in the
      // session's own state (`CWldSessionLoaderImpl` exports the rules into `mState`), not in the one
      // `USER_GetLuaState` gives while the views start; `GetLuaBlueprint` indexes `__blueprints` unchecked, so a state
      // without it is skipped and asked again on a later tick.
      moho::CWldSession* const session = moho::WLD_GetActiveSession();
      LuaPlus::LuaState* const state = session != nullptr ? session->mState : nullptr;
      const LuaPlus::LuaObject all = state != nullptr ? state->GetGlobal("__blueprints") : LuaPlus::LuaObject();
      LuaPlus::LuaObject table = all.IsTable() ? blueprint->GetLuaBlueprint(state) : LuaPlus::LuaObject();
      if (all.IsTable() && !table.IsTable()) {
        table = all.GetByName(blueprint->mBlueprintId.c_str()); // keyed by id too
      }
      if (!table.IsTable()) {
        if (++mWalkLookupsEarly == 1u) {
          scfa::Logf(
            "server driver: walk lead: blueprint %s not in the UI's __blueprints yet (%s); asking again later",
            blueprint->mBlueprintId.c_str(),
            all.IsTable() ? "no entry" : "no table"
          );
        }
        mOwnDelivered->walkClips.erase(it);
        return nullptr;
      }
      const float maxSpeed = static_cast<const moho::RUnitBlueprint*>(blueprint)->Physics.MaxSpeed;
      const LuaPlus::LuaObject display = table.GetByName("Display");
      if (display.IsTable() && maxSpeed > 0.0f) {
        const LuaPlus::LuaObject walk = display.GetByName("AnimationWalk");
        const LuaPlus::LuaObject rate = display.GetByName("AnimationWalkRate");
        const LuaPlus::LuaObject idle = display.GetByName("AnimationIdle");
        if (walk.IsString() && idle.IsNil()) {
          clip.path = walk.GetString();
          const float walkRate = rate.IsNumber() ? static_cast<float>(rate.GetNumber()) : 1.0f;
          clip.timePerDistance = walkRate / maxSpeed;
          clip.walks = clip.timePerDistance > 0.0f;
        }
      }
    }
    if (!clip.walks) {
      return nullptr;
    }
    if (clip.skeleton != skeleton) {
      clip.binding = BindAnimation(moho::GetScaResource(clip.path.c_str()), *skeleton);
      clip.skeleton = skeleton;
      if (!clip.binding.Plays()) {
        scfa::Warnf(
          "server driver: walk clip %s doesn't play; own units of its kind walk as the data shows", clip.path.c_str()
        );
        clip.walks = false;
        return nullptr;
      }
    }
    return &clip;
  }

  void CNetworkSimDriver::RecordBuffer(
    const double now
  ) const
  {
    const SInterpStats& stats = mInterp.Stats();
    SServerInterpSnapshot snapshot;
    snapshot.on = mInterp.Config().enabled;
    snapshot.adaptive = mInterp.Config().adaptive;
    snapshot.target = mInterp.TargetDepth();
    snapshot.depth = mInterp.Depth(now);
    snapshot.lateness95Ms = stats.lateness95Ms;
    snapshot.lateViews = stats.lateViews;
    snapshot.underruns = stats.underruns;
    snapshot.synthesized = stats.synthesized;
    snapshot.stalls = stats.stalls;
    snapshot.stallSeconds = stats.stallSeconds;
    snapshot.catchUps = stats.catchUps;
    CServerLaneMeter::Get().RecordInterp(snapshot);

    const SPredictStats& predicted = mPredict.Stats();
    SServerPredictSnapshot predict;
    predict.on = mPredict.Config().enabled;
    predict.commands = predicted.commands;
    predict.moveCommands = predicted.moveCommands;
    predict.answered = predicted.answered;
    predict.refused = predicted.refused;
    predict.corrections = predicted.corrections;
    predict.snaps = predicted.snaps;
    predict.correctionSum = predicted.correctionSum;
    predict.correctionMost = predicted.correctionMost;
    predict.displayed = predicted.displayed;
    predict.ledDisplayed = predicted.ledDisplayed;
    predict.predictedDisplayed = predicted.predictedDisplayed;
    CServerLaneMeter::Get().RecordPredict(predict);
  }

  void CNetworkSimDriver::StampView(
    const SViewMessage& view,
    moho::SSyncData& packet
  )
  {
    const double now = NowSeconds();
    ConfigureBuffer();
    mInterp.SetBeatSeconds(1.0 / mClock.ExpectedBeatsPerSecond());
    const wire::SViewFrame* const shown = mViews->Shown();
    // The server's clock when it built the beat; without a frame, where the beat would be at speed 0.
    const double serverSeconds =
      shown != nullptr ? static_cast<double>(shown->serverMs) / 1000.0 : static_cast<double>(view.beat) * 0.1;
    const SBeatStamp stamp = mInterp.OnView(static_cast<std::int32_t>(view.beat), serverSeconds, now, shown != nullptr);
    SetSessionDisplayPace(mInterp.ServerPace()); // the session's display runs at the server's pace
    mFirstViewAt = mFirstViewAt < 0.0 ? now : mFirstViewAt;
    packet.mCurTick = stamp.tick;
    packet.mAdvanced = stamp.advanced;

    const CSyncRebuilder& rebuilder = mViews->Rebuilder();
    const CBeatSynthesizer::Lookup lookup = HeldLookup(rebuilder);
    mSynth.CompareWithReal(static_cast<std::int32_t>(view.beat), lookup, AirLookup(rebuilder));
    if (stamp.kind == EBeatKind::CatchUp) {
      mSynth.OnCatchUp(UpdatesOf(packet));
    } else if (mSynth.Shown() != 0u) {
      // The first beat with display time after made-up ones: each entity starts from where the screen showed it.
      std::vector<SSynthUpdate> updates = UpdatesOf(packet);
      std::vector<SSynthUpdate> added;
      mSynth.OnAdvance(updates, lookup, added);
      for (std::size_t i = 0; i < updates.size(); ++i) {
        FromSynth(updates[i].last, packet.mEntityUpdates[i].mVariableData.mLastTransform);
      }
      for (const SSynthUpdate& update : added) {
        CSyncRebuilder::SHeldView held;
        if (!rebuilder.FindHeld(update.id, false, held) || held.data == nullptr) {
          continue;
        }
        moho::SEntityVariableUpdateEntry& entry = packet.mEntityUpdates.emplace_back();
        entry.mEntityId = static_cast<moho::EntId>(update.id);
        entry.mVariableData = *held.data;
        FromSynth(update.last, entry.mVariableData.mLastTransform);
        FromSynth(update.cur, entry.mVariableData.mCurTransform);
      }
    }

    // What a made-up beat repeats of this one.
    mCarried->focusArmy = packet.mFocusArmy;
    mCarried->fogOfWar = packet.mFogOfWar;
    mCarried->pausedBy = packet.mPausedBy;
    mCarried->terrain = packet.mTerrainUpdate;
    mCarried->resources = packet.mSimResources;
    mStamps.push_back(stamp);

    if (const std::int32_t target = mInterp.TargetDepth(); target != mTargetLogged && mTargetChangesLogged < 20u) {
      ++mTargetChangesLogged;
      scfa::Logf(
        "server driver: view buffer target %d beats at beat %u (views late 95%% %.0f ms, median %.0f ms)",
        static_cast<int>(target),
        view.beat,
        mInterp.Stats().lateness95Ms,
        mInterp.Stats().latenessMedianMs
      );
      mTargetLogged = target;
    }
    RecordBuffer(now);
  }

  void CNetworkSimDriver::KeepBeams(
    moho::SSyncData& packet
  )
  {
    // The view's beams, for the beats made up after it. A view whose tick the display already made up is taken with no
    // display time, which leaves the made-up beat's beams on the screen: its own would be drawn over them, so they
    // wait here for the next made-up beat and the view after shows that one's.
    KeepBeamsFromPacket(packet, mLastBeams, mLastBeamsBeat);
  }

  void CNetworkSimDriver::QueueSynthesized(
    const SBeatStamp& stamp
  )
  {
    auto packet = std::make_unique<moho::SSyncData>();
    packet->mCurBeat = stamp.beat;
    packet->mCurTick = stamp.tick;
    packet->mAdvanced = true;
    packet->mFocusArmy = mCarried->focusArmy;
    packet->mFogOfWar = mCarried->fogOfWar;
    packet->mPausedBy = mCarried->pausedBy;
    packet->mTerrainUpdate = mCarried->terrain;
    if (mCarried->resources.get() != nullptr) {
      packet->mSimResources = mCarried->resources;
    } else {
      packet->mSimResources = mResources;
    }

    // Every moving entity carried on by its last beat's motion, from where the screen shows it; units whose pose moved
    // hold it. Nothing else changes: no creation, death, army, effect or Lua `Sync` is made up.
    const CSyncRebuilder& rebuilder = mViews->Rebuilder();
    const CBeatSynthesizer::Lookup lookup = HeldLookup(rebuilder);
    const CBeatSynthesizer::ForEach forEach = [&rebuilder](const auto& visit) {
      rebuilder.ForEachLive([&visit](const std::uint32_t id, const moho::SSTIEntityVariableData& data) {
        visit(id, ToSynth(data.mLastTransform), ToSynth(data.mCurTransform));
      });
    };
    std::vector<SSynthUpdate> updates;
    mSynth.Synthesize(stamp.tick, stamp.ahead, forEach, lookup, updates);
    packet->mEntityUpdates.reserve(updates.size());
    for (const SSynthUpdate& update : updates) {
      CSyncRebuilder::SHeldView held;
      if (!rebuilder.FindHeld(update.id, false, held) || held.data == nullptr) {
        continue;
      }
      moho::SEntityVariableUpdateEntry& entry = packet->mEntityUpdates.emplace_back();
      entry.mEntityId = static_cast<moho::EntId>(update.id);
      entry.mVariableData = *held.data;
      FromSynth(update.last, entry.mVariableData.mLastTransform);
      FromSynth(update.cur, entry.mVariableData.mCurTransform);
    }
    rebuilder.HeldPoseUpdates(packet->mEntityUpdates, packet->mUnitUpdates);
    // The session draws a beat's beams until its next beat with display time, and a made-up beat ticks no effects:
    // with none in it every beam (build and reclaim beams, the lines between adjacent buildings) went out until the
    // next view. It shows the last view's again, held where that view left them.
    if (mLastBeams && !mLastBeams->mBeams.empty()) {
      auto held = std::make_shared<moho::SParticleBuffer>();
      held->mBeams = mLastBeams->mBeams;
      for (moho::SWorldBeam& beam : held->mBeams) {
        beam.mLastStart = beam.mCurStart;
        beam.mLastEnd = beam.mCurEnd;
      }
      packet->mParticleBuffer = std::move(held);
    }

    auto* const stream = new scfa::MemBufferStream(static_cast<unsigned int>(mEmptySync.size() + 16u));
    stream->Write(mEmptySync.data(), mEmptySync.size());
    packet->mStream = stream;
    if (mInterp.Stats().synthesized <= 5u) {
      scfa::Logf(
        "server driver: beat made up at display tick %d, %d past view %d: %zu entities moved, %zu poses held",
        static_cast<int>(stamp.tick),
        static_cast<int>(stamp.ahead),
        static_cast<int>(stamp.beat),
        packet->mEntityUpdates.size(),
        packet->mUnitUpdates.size()
      );
    }
    mPackets.push_back(std::move(packet));
    mStamps.push_back(stamp);
    mEffectSpans.emplace_back();
    (void)::SetEvent(mAvailable);
  }

  void CNetworkSimDriver::LogEffects(
    const char* const when,
    const SEffectApplyCounts& counts
  ) const
  {
    // Plan WP9.3: the effects lane as this client applied it (`when`: a beat, or "so far" / "end" for every lane).
    const CEffectLaneApplier& effects = mViews->Effects();
    scfa::Logf(
      "server driver effects %s: %llu ops in %llu lanes (most %llu in one), %llu applied: %llu created (%llu replacing "
      "one held), %llu setters, %llu lights, %llu destroyed by script; dropped %llu with their entity, %llu at a whole "
      "view, %llu aged out; skipped %llu (entity not held %llu, unknown effect %llu, name not sent %llu, blueprint "
      "not held %llu); %llu lanes didn't decode; %zu held now",
      when,
      static_cast<unsigned long long>(counts.ops),
      static_cast<unsigned long long>(counts.lanes),
      static_cast<unsigned long long>(effects.MostOps()),
      static_cast<unsigned long long>(counts.applied),
      static_cast<unsigned long long>(counts.created),
      static_cast<unsigned long long>(counts.replaced),
      static_cast<unsigned long long>(counts.setters),
      static_cast<unsigned long long>(counts.lights),
      static_cast<unsigned long long>(counts.destroyedByScript),
      static_cast<unsigned long long>(counts.droppedWithEntity),
      static_cast<unsigned long long>(counts.droppedWhole),
      static_cast<unsigned long long>(counts.agedOut),
      static_cast<unsigned long long>(counts.Skipped()),
      static_cast<unsigned long long>(counts.skipped[static_cast<std::size_t>(EEffectSkip::EntityNotHeld)]),
      static_cast<unsigned long long>(counts.skipped[static_cast<std::size_t>(EEffectSkip::UnknownEffect)]),
      static_cast<unsigned long long>(counts.skipped[static_cast<std::size_t>(EEffectSkip::UnknownName)]),
      static_cast<unsigned long long>(counts.skipped[static_cast<std::size_t>(EEffectSkip::UnknownBlueprint)]),
      static_cast<unsigned long long>(counts.badLanes),
      effects.Live()
    );
    // Plan WP9.3: what the hosted effects drew, over the session (the per-beat lines carry the same totals so far).
    if (const CClientEffects* const hosted = mViews->Hosted(); hosted != nullptr) {
      const SHostedEffectCounts& drawn = hosted->Counts();
      scfa::Logf(
        "server driver hosted effects %s: %llu beats, %llu made (%llu not: blueprint or entity), %llu ended by "
        "themselves, %zu alive now (most %llu), %zu entities followed (most %llu, own units where drawn %llu times); "
        "to the session: %llu particles, %llu trail segments, %llu beams, %llu lights; %zu cameras",
        when,
        static_cast<unsigned long long>(drawn.beats),
        static_cast<unsigned long long>(drawn.created),
        static_cast<unsigned long long>(drawn.createFailed),
        static_cast<unsigned long long>(drawn.endedByThemselves),
        hosted->Alive(),
        static_cast<unsigned long long>(drawn.mostAlive),
        hosted->Targets(),
        static_cast<unsigned long long>(drawn.mostTargets),
        static_cast<unsigned long long>(drawn.ledTargets),
        static_cast<unsigned long long>(drawn.particles),
        static_cast<unsigned long long>(drawn.trails),
        static_cast<unsigned long long>(drawn.beams),
        static_cast<unsigned long long>(drawn.lights),
        hosted->Cameras().size()
      );
    }
  }

  void CNetworkSimDriver::SendChat(
    const int clientIndex,
    const scfa::MemBuffer<const char>& data
  )
  {
    const moho::IClient* const local = mClientManager.GetLocalClient();
    if (local != nullptr && local->GetIndex() == clientIndex) {
      // To itself (a line to everyone includes the sender): as a lockstep game's local client shows it.
      DeliverChat(
        clientIndex, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(data.mBegin), data.Size())
      );
      return;
    }
    if (data.Size() > kMaxChatBytes) {
      ++mChatBad;
      return;
    }
    const std::vector<std::uint8_t> message = EncodeChatMessage(
      clientIndex, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(data.mBegin), data.Size())
    );
    if (SendServerGameMessage(message)) {
      ++mChatSent;
    }
  }

  void CNetworkSimDriver::DeliverChat(
    const int senderIndex,
    const std::span<const std::uint8_t> payload
  )
  {
    const CRosterClient* const sender = mClientManager.RosterClient(senderIndex);
    if (sender == nullptr || mClientManager.mInterface == nullptr) {
      ++mChatBad;
      return;
    }
    ++mChatReceived;
    mClientManager.mInterface->ReceiveChat(sender, scfa::CopyMemBuffer(payload.data(), payload.size()));
  }

  void CNetworkSimDriver::Take(
    const std::vector<std::uint8_t>& message
  )
  {
    if (message.empty()) {
      return;
    }
    switch (static_cast<net::ESeatMessage>(message[0])) {
    case net::ESeatMessage::GameInfo: {
      SServerGameInfo info;
      if (!ReadGameInfo(message, info)) {
        scfa::Warnf("server driver: a malformed GameInfo");
        return;
      }
      // Again after a reconnect: the client keeps what it holds; the next view comes whole.
      if (!mViews) {
        scfa::Logf(
          "server driver: army %d, command source %u, map %.0f x %.0f, fog of war %s",
          static_cast<int>(info.army),
          static_cast<unsigned>(info.source),
          static_cast<double>(info.mapSizeX),
          static_cast<double>(info.mapSizeZ),
          info.fogOfWar ? "on" : "off"
        );
        mViews = std::make_unique<CServerViewClient>(mRules, info);
        // Plan WP9.3: the effects lane makes real effects, drawn from this session's cameras over its map.
        SEffectHostWorld world;
        world.cameras = [this](fa::vector<moho::GeomCamera3>& out) {
          const std::lock_guard<std::mutex> lock(mCameraLock);
          out = mCameras;
        };
        world.map = []() -> moho::STIMap* {
          moho::CWldSession* const session = moho::WLD_GetActiveSession();
          if (session == nullptr || session->mWldMap == nullptr || session->mWldMap->mTerrainRes == nullptr) {
            return nullptr;
          }
          return session->mWldMap->mTerrainRes->mMap;
        };
        mViews->HostEffects(mRules, std::move(world));
        // The predictor takes each view's own units before its effects tick, so the effects that follow a led unit go
        // where the screen draws it (the server's place is beats behind), as its tread marks and footprints do.
        mViews->SetFrameAppliedHandler([this](const SViewMessage& applied, const moho::SSyncData& packet) {
          // Before the buffer eases its transforms: the server's own. A beat the sim didn't tick (the game paused or
          // over) holds the led units where drawn: the view's state lane says so (wire/BeatState.h).
          const bool ticked = wire::BeatTicked({applied.pausedBy, applied.ticked}, applied.effects);
          FeedPredictor(packet, applied.paths, ticked);
        });
        mViews->SetEffectLead(
          [this](const std::uint32_t id, const std::uint32_t beat, moho::VTransform& last, moho::VTransform& cur) {
          return EffectLead(id, beat, last, cur);
        }
        );
        if (mSeedHeights != nullptr) {
          mViews->SeedTerrain(
            *mSeedHeights
          ); // no edit has reached the session's field yet: none is applied before a view
        }
        if (mServerContent) {
          UseServerContent(*mServerContent);
          mServerContent.reset();
        }
        scfa::Logf(
          "server driver: map %.0f x %.0f, army %d, source %u, %llu blueprints known",
          info.mapSizeX,
          info.mapSizeZ,
          static_cast<int>(info.army),
          info.source,
          static_cast<unsigned long long>(mViews->Stats().blueprintsKnown)
        );
      }
      return;
    }
    case net::ESeatMessage::ContentNames: {
      wire::SContentTables tables;
      if (!DecodeContentNames(message, tables)) {
        scfa::Warnf("server driver: a malformed ContentNames");
        return;
      }
      if (mViews) {
        UseServerContent(tables);
      } else {
        mServerContent = std::move(tables);
      }
      return;
    }
    case net::ESeatMessage::View: {
      SViewMessage view;
      if (!mViews || !ReadViewMessage(message, view)) {
        ++mViewsBad;
        return;
      }
      SPendingView pending;
      pending.message = message;
      pending.beat = view.beat;
      if (const auto early = mEarlyLua.find(view.beat); early != mEarlyLua.end()) {
        pending.lua = std::move(early->second);
        pending.haveLua = true;
        mEarlyLua.erase(early);
      }
      mPendingViews.push_back(std::move(pending));
      ReleaseViews();
      return;
    }
    case net::ESeatMessage::LuaSync: {
      // Plan WP11: the beat's Lua lane, after the server routed the beat's `Sync`.
      net::ByteReader reader(message.data() + 1, message.size() - 1u);
      const auto beat = static_cast<std::uint32_t>(reader.Varint());
      const std::uint64_t size = reader.Varint();
      const std::uint8_t* const bytes = reader.Bytes(static_cast<std::size_t>(size));
      if (!reader.Ok()) {
        ++mLuaLanesBad;
        return;
      }
      std::vector<std::uint8_t> lane(bytes, bytes + size);
      const auto pending = std::find_if(mPendingViews.begin(), mPendingViews.end(), [beat](const SPendingView& view) {
        return view.beat == beat;
      });
      if (pending != mPendingViews.end()) {
        pending->lua = std::move(lane);
        pending->haveLua = true;
        ReleaseViews();
      } else if (mEarlyLua.size() < 64u) {
        mEarlyLua[beat] = std::move(lane);
      }
      return;
    }
    case net::ESeatMessage::SessionTables: {
      // Plan WP11 step 4: before the views that name its entries (or a reset, then every record again).
      STablesMessage tables;
      if (!mViews || !ReadTablesMessage(message, tables) || !mViews->ApplyTables(tables)) {
        ++mTablesBad;
      }
      return;
    }
    case net::ESeatMessage::Beat: {
      net::ByteReader reader(message.data() + 1, message.size() - 1u);
      const std::uint64_t beat = reader.Varint();
      if (reader.Ok()) {
        mServerBeat = static_cast<std::int32_t>(beat);
      }
      return;
    }
    case net::ESeatMessage::CommandAnswer: {
      // Plan WP3.7: the beat the command went in (or refused, or dropped), for each command in the order sent.
      net::ByteReader reader(message.data() + 1, message.size() - 1u);
      const auto beat = static_cast<std::int32_t>(reader.Varint());
      const std::uint8_t answer = reader.Byte();
      if (!reader.Ok() || answer > 2u) {
        return;
      }
      ++mAnswers[answer];
      if (mSentAtShown.empty()) {
        return;
      }
      const std::int32_t shownAtSending = mSentAtShown.front();
      mSentAtShown.pop_front();
      mPredict.OnCommandAnswered(answer == 0u ? std::optional<std::int32_t>(beat) : std::nullopt);
      if (!mSentAtSend.empty()) {
        mSentAtSend.pop_front();
      }
      if (answer != 0u) {
        return; // refused or dropped: no beat
      }
      // #99: how far ahead of the beat shown at sending it went in; the issue beat follows the largest lately.
      const std::int32_t lead = beat - shownAtSending;
      mAnswersPastEstimate += lead > mIssueLead ? 1u : 0u;
      mLargestLead = std::max(mLargestLead, lead);
      mRecentLeads.push_back(lead);
      if (mRecentLeads.size() > kLeadWindow) {
        mRecentLeads.pop_front();
      }
      mIssueLead = std::max<std::int32_t>(1, *std::max_element(mRecentLeads.begin(), mRecentLeads.end()) + 1);
      return;
    }
    case net::ESeatMessage::Roster: {
      // Plan WP11.4: from now on the session's roster questions are answered from the server's.
      const std::optional<wire::SRoster> roster = DecodeRosterMessage(message);
      if (!roster) {
        ++mRostersBad;
        return;
      }
      ++mRosters;
      mClientManager.ApplyRoster(*roster, [this](const int index, const scfa::MemBuffer<const char> data) {
        SendChat(index, data);
      });
      if (mRosters == 1u) {
        scfa::Logf(
          "server driver: roster from the server, %zu clients, this one %d",
          roster->entries.size(),
          static_cast<int>(roster->localIndex)
        );
      }
      return;
    }
    case net::ESeatMessage::Chat: {
      int sender = 0;
      std::span<const std::uint8_t> payload;
      if (!DecodeChatMessage(message, sender, payload)) {
        ++mChatBad;
        return;
      }
      DeliverChat(sender, payload);
      return;
    }
    case net::ESeatMessage::SaveVote: {
      // Issue #577: the server's save vote as it stands, for the save panel.
      const std::optional<SSaveVoteState> state = DecodeSaveVoteState(message);
      if (!state) {
        return;
      }
      moho::SRemoteSaveVote vote;
      vote.id = state->id;
      constexpr const char* kPhases[] = {"idle", "voting", "saving", "saved", "failed"};
      vote.phase = kPhases[static_cast<std::size_t>(state->phase)];
      vote.text = state->text;
      vote.path = state->file;
      vote.asker = state->asker;
      vote.askerIsLocal = state->askerUid == mUid;
      vote.secondsLeft = static_cast<double>(state->secondsLeft);
      for (const SSaveVoteVoter& voter : state->voters) {
        constexpr const char* kAnswers[] = {"waiting", "no", "yes"};
        vote.voters.push_back(
          moho::SRemoteSaveVoter{voter.name, kAnswers[static_cast<std::size_t>(voter.answer)], voter.uid == mUid}
        );
      }
      scfa::Logf("SAVE: server vote %u %s: %s", vote.id, vote.phase.c_str(), vote.text.c_str());
      moho::SESSIONSAVE_SetRemoteVote(std::move(vote));
      return;
    }
    case net::ESeatMessage::FocusArmy: {
      // Plan WP11.1: the army the server grants; the client shows it from the next view on.
      if (const std::optional<int> granted = DecodeFocusArmy(message); granted) {
        mFocusGranted.store(*granted, std::memory_order_relaxed);
        scfa::Logf("server driver: the server grants focus on army %d", *granted);
        // Issue #796: kept on another army than asked. FAF's spawn menu asks when an army is picked in it and spawns
        // for that army whatever the answer, so the player is told the units they spawn there aren't theirs.
        if (
          const int asked = std::exchange(mFocusAsked, kNoFocusGranted); asked != kNoFocusGranted && asked != *granted
        ) {
          moho::UI_NoteServerFocusRefused(asked, *granted);
        }
      }
      return;
    }
    default:
      return; // LaunchInfo (the session was made from it), ViewCheck (the probe compares; not yet here)
    }
  }

  void CNetworkSimDriver::UseServerContent(
    const wire::SContentTables& tables
  )
  {
    if (!mViews->UseServerContent(mRules, tables)) {
      return; // the tables in use: the client's own are the server's, or a reconnect sent them again
    }
    const SServerViewStats& stats = mViews->Stats();
    scfa::Logf(
      "server driver: this game's data differs from the server's; its views are read through the server's tables: "
      "%llu blueprints known, %llu blueprints and %llu meshes this game doesn't have (units of those aren't shown: %s)",
      static_cast<unsigned long long>(stats.blueprintsKnown),
      static_cast<unsigned long long>(stats.blueprintsMissing),
      static_cast<unsigned long long>(stats.meshesMissing),
      stats.missingExamples.empty() ? "none" : stats.missingExamples.c_str()
    );
  }

  void CNetworkSimDriver::ReleaseViews()
  {
    // In order: a view waits for its beat's `LuaSync`, unless the next beat's view is here (none is coming then).
    while (!mPendingViews.empty() && (mPendingViews.front().haveLua || mPendingViews.size() > 1u)) {
      SPendingView pending = std::move(mPendingViews.front());
      mPendingViews.pop_front();
      SViewMessage view;
      if (!ReadViewMessage(pending.message, view)) {
        ++mViewsBad;
        continue;
      }
      if (!pending.haveLua) {
        ++mLuaMissing;
      }
      QueueView(view, pending.haveLua ? std::span<const std::uint8_t>(pending.lua) : view.lua);
    }
  }

  void CNetworkSimDriver::QueueView(
    const SViewMessage& view,
    const std::span<const std::uint8_t> lua
  )
  {
    ++mViewsTaken;
    // Plan WP10.10: this view's bytes by lane, for the network panel and the summary.
    std::array<std::uint64_t, kServerLaneCount> laneBytes{};
    laneBytes[static_cast<std::size_t>(EServerLane::Entities)] = view.own.size() + view.team.size();
    laneBytes[static_cast<std::size_t>(EServerLane::Armies)] = view.armies.size();
    laneBytes[static_cast<std::size_t>(EServerLane::Grids)] = view.grids.size();
    laneBytes[static_cast<std::size_t>(EServerLane::Lua)] = lua.size();
    laneBytes[static_cast<std::size_t>(EServerLane::Poses)] = view.hasPoses ? view.poses.size() : 0u;
    laneBytes[static_cast<std::size_t>(EServerLane::Effects)] = view.effects.size();
    laneBytes[static_cast<std::size_t>(EServerLane::Commands)] = view.commands.size();
    if (mViewsTaken == 1u) {
      CServerLaneMeter::Get().Reset(); // a new game
    }
    CServerLaneMeter::Get().Record(laneBytes);
    static_assert(std::tuple_size_v<decltype(mLaneBytes)> == kServerLaneCount, "a total per lane");
    for (std::size_t lane = 0; lane < kServerLaneCount; ++lane) {
      mLaneBytes[lane] += laneBytes[lane];
    }
    auto packet = std::make_unique<moho::SSyncData>();
    packet->mCurBeat = static_cast<std::int32_t>(view.beat);
    packet->mCurTick = static_cast<std::int32_t>(view.beat);
    packet->mAdvanced = true;
    // The game's fog setting, as a lockstep sim's beat carries it (SimTick): the session copies it into ren_FogOfWar,
    // which decides the fog overlay, terrain and unit visibility. Left false, every server game showed the whole map.
    packet->mFogOfWar = mViews->Info().fogOfWar;
    // Who paused the game (the view's beat-state lane): the session's pause state (`SessionIsPaused`) is the beat's,
    // as a lockstep sim's beat gives it. Left -1, the engine took a paused game for running, so FAF's pause button
    // asked for a pause again where it meant to resume.
    packet->mPausedBy = view.pausedBy;
    if (view.pausedBy >= 0) {
      mPauseAskedAt = -1.0; // the pause asked for is here (or someone else's is)
    }
    if (view.pausedBy != mPausedByLogged) {
      mPausedByLogged = view.pausedBy;
      scfa::Logf("server driver: beat %u %s", view.beat, view.pausedBy < 0 ? "runs" : "is paused");
    }
    packet->mFocusArmy = mFocusGranted.load(std::memory_order_relaxed) == kNoFocusGranted
      ? mViews->Info().army
      : mFocusGranted.load(std::memory_order_relaxed);
    if (!mArmiesGiven) {
      mArmiesGiven = true;
      for (const moho::SSTIArmyConstantData& army : mArmyConstants) {
        packet->mNewGrids.push_back(army);
      }
    }
    const auto applyStart = std::chrono::steady_clock::now();
    if (!mViews->Apply(view, *packet)) {
      ++mViewsBad;
      return;
    }
    // Plan WP9.3: the beat's effects lane, applied with the view: its counts for the panel, and for the log the first
    // beats with ops and the first that skipped any.
    {
      const CEffectLaneApplier& effects = mViews->Effects();
      const SEffectApplyCounts& beat = effects.LastLane();
      CServerLaneMeter::Get().RecordEffects(effects.Live(), effects.Total().applied, effects.Total().Skipped());
      const bool first = beat.ops != 0u && mEffectLanesLogged < 3u;
      const bool skipped = beat.Skipped() != 0u && mEffectSkipsLogged < 10u;
      if (first || skipped) {
        mEffectLanesLogged += first ? 1u : 0u;
        mEffectSkipsLogged += skipped ? 1u : 0u;
        char when[32];
        std::snprintf(when, sizeof(when), "beat %u", view.beat);
        LogEffects(when, beat);
      }
    }
    // Plan WP10.7: what applying a view costs this machine is its share of a beat, as a lockstep client's sim beat is;
    // the speed step it allows goes to the server whenever it changes (lockstep's `CLIMSG_IntParam`).
    mSpeedMeter.Add(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - applyStart).count());
    if (const std::optional<int> limit = mSpeedMeter.Settled(); limit) {
      const bool sent = SendServerGameMessage(EncodeSpeedLimit(*limit));
      scfa::Logf(
        "server driver: this game keeps up with speed %+d%s", *limit, sent ? "" : " (not sent: no server link)"
      );
    }
    // #178: the frame's header carries the server's sim rate and clock; the session paces by them.
    if (const wire::SViewFrame* const shown = mViews->Shown(); shown != nullptr) {
      const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
      mClock.OnFrame(view.beat, shown->simRate, shown->serverMs, now);
      mClientManager.SetServerSimRate(shown->simRate);
    }
    if (packet->mSimResources.get() == nullptr) {
      packet->mSimResources = mResources;
    }
    // Every army's record as this client holds it.
    const std::vector<wire::SArmyRecord>& armies = mViews->Armies();
    packet->mArmyUpdates.resize(armies.size());
    for (std::size_t index = 0; index < armies.size(); ++index) {
      ArmyFromWire(armies[index], packet->mArmyUpdates[index], &mRules);
    }
    // The beat's Lua `Sync` table (the session deserialises it every beat): the view's Lua lane, or an empty table.
    std::vector<std::uint8_t> table;
    std::vector<std::string> prints;
    if (!lua.empty()) {
      wire::BitReader reader(lua);
      if (!wire::DecodeLuaSyncLane(reader, table, prints)) {
        ++mLuaLanesBad;
        table.clear();
      }
    }
    const std::vector<std::uint8_t>& sync = table.empty() ? mEmptySync : table;
    if (mViewsTaken <= 3u || (!table.empty() && mLuaTablesLogged < 3u)) {
      // The first beats' Lua `Sync` (what the session's `OnSync` gets), for the log.
      static constexpr char kPlayableArea[] = "NewPlayableArea";
      const bool playableArea =
        std::search(table.begin(), table.end(), std::begin(kPlayableArea), std::end(kPlayableArea) - 1) != table.end();
      mLuaTablesLogged += table.empty() ? 0u : 1u;
      scfa::Logf(
        "server driver: beat %u Lua lane %zu bytes, Sync table %zu bytes%s, %zu prints",
        view.beat,
        lua.size(),
        table.size(),
        playableArea ? " (NewPlayableArea)" : "",
        prints.size()
      );
    }
    auto* const stream = new scfa::MemBufferStream(static_cast<unsigned int>(sync.size() + 16u));
    stream->Write(sync.data(), sync.size());
    packet->mStream = stream;
    StampView(view, *packet); // plan WP10.9: its display tick, with its stamp queued beside it
    KeepBeams(*packet);
    mLastBeat = packet->mCurBeat;
    mPackets.push_back(std::move(packet));
    mEffectSpans.push_back(
      mViews->Hosted() != nullptr ? mViews->Hosted()->TakeLastSpans() : std::vector<SHostedEffectSpan>{}
    );
    (void)::SetEvent(mAvailable);
    if (mViewsTaken % kSummaryEveryViews == 0u) {
      LogSummary("so far");
    }
  }

  void CNetworkSimDriver::SendCommandFrame(
    moho::CMessage& message
  )
  {
    // As the probe sends one: the kind, then the whole message (type, 16-bit size, payload).
    std::vector<std::uint8_t> frame;
    frame.reserve(1u + message.mBuff.Size());
    frame.push_back(static_cast<std::uint8_t>(net::ESeatMessage::Command));
    const auto* const bytes = reinterpret_cast<const std::uint8_t*>(message.mBuff.start_);
    frame.insert(frame.end(), bytes, bytes + message.mBuff.Size());
    if (SendServerGameMessage(frame)) {
      ++mCommandsSent;
      mSentAtShown.push_back(mLastBeat < 0 ? 0 : mLastBeat); // answered in this order (CommandAnswer)
      // Every command goes to the predictor in the same order, so its answers pair up; a move carries its order.
      mPredict.OnCommandSent(std::exchange(mNextCommand, std::nullopt).value_or(COwnUnitPredictor::SSentCommand{}));
      mSentAtSend.push_back(ServerSessionReliableSends());
    }
  }

  moho::CmdId CNetworkSimDriver::IssueBeat() const noexcept
  {
    // #99: the beat the server is likely to apply it in, as the last answers measured it from the beat shown.
    return static_cast<moho::CmdId>((mLastBeat < 0 ? 0 : mLastBeat) + mIssueLead);
  }

  void CNetworkSimDriver::DisconnectClients()
  {
    // `SessionEndGame` (the score screen): a lockstep client closes its peers here. Issue #190: the server's silence
    // stops being the other players' quiet time, so the Connectivity dialog doesn't open over the score screen.
    // The server's game goes on without this player: it sends the score history the score screen waits for, then
    // lets them go. Once, as the score screen and a quit each end the game.
    if (!std::exchange(mGameLeft, true) && !mShutDown) {
      const std::uint8_t ending = static_cast<std::uint8_t>(net::ESeatMessage::EndingGame);
      (void)SendServerGameMessage(std::span<const std::uint8_t>(&ending, 1u));
    }
    mClientManager.SetServerQuietMs(0.0f);
  }

  void CNetworkSimDriver::ShutDown()
  {
    if (!std::exchange(mShutDown, true)) {
      const std::uint8_t leaving = static_cast<std::uint8_t>(net::ESeatMessage::Leaving);
      (void)SendServerGameMessage(std::span<const std::uint8_t>(&leaving, 1u));
    }
  }

  moho::CClientManagerImpl* CNetworkSimDriver::GetClientManager()
  {
    return &mClientManager;
  }

  void CNetworkSimDriver::NoOp() {}

  void CNetworkSimDriver::Dispatch()
  {
    std::vector<std::uint8_t> message;
    // Issue #529: commands sent on a lost channel and not answered yet get no answer: they leave the pairing.
    if (const std::uint32_t reconnects = ServerSessionReconnects(); reconnects != mReconnectsSeen) {
      mReconnectsSeen = reconnects;
      const std::uint64_t atLoss = ServerSessionReliableSendsAtLoss();
      while (!mSentAtSend.empty() && mSentAtSend.front() <= atLoss) {
        mSentAtSend.pop_front();
        mSentAtShown.pop_front();
      }
    }
    while (TakeServerGameMessage(message)) {
      Take(message);
    }
    NoteServerQuiet();
  }

  void CNetworkSimDriver::NoteServerQuiet()
  {
    // Issue #190: the server's keepalives come every 250 ms on an idle link, so a second without a datagram is the
    // server gone quiet; every other player then reports that as their quiet time, as lockstep peers do when they
    // stop (FAF's Connectivity dialog opens past 5 s). Past 3 s the UI is told once, and again when the server is back:
    // a player whose score the server sent (their game is over: a defeat with `DefeatedPlayerView = "disconnect"`, or
    // the game's end) gets the score screen; one with no other player connected, whom that dialog wouldn't show, a
    // message.
    constexpr std::uint64_t kQuietUs = 1'000'000;
    constexpr std::uint64_t kQuietToldUs = 3'000'000;
    const std::uint64_t quietUs = mShutDown || mGameLeft ? 0u : ServerSessionQuietUs();
    mClientManager.SetServerQuietMs(quietUs >= kQuietUs ? static_cast<float>(quietUs / 1000u) : 0.0f);
    if (quietUs < kQuietUs) {
      if (std::exchange(mServerQuietSaid, false) && !mGameLeft) {
        scfa::Logf("Server session: the game server is heard from again.");
        moho::UI_NoteServerGameQuiet(false);
      }
      return;
    }
    if (quietUs >= kQuietToldUs && !mServerQuietSaid) {
      mServerQuietSaid = true;
      scfa::Logf(
        "Server session: nothing from the game server for %.1f s (%s).",
        static_cast<double>(quietUs) / 1e6,
        ServerSessionUp() ? "the link waits" : "the link is lost"
      );
      moho::UI_NoteServerGameQuiet(true);
    }
  }

  void CNetworkSimDriver::IncrementOutstandingRequests() {}

  void CNetworkSimDriver::DecrementOutstandingRequestsAndSignal() {}

  bool CNetworkSimDriver::HasSyncData()
  {
    // Plan WP10.9: the session asks when its clock reached its next tick (`CWldSession::SessionFrame`).
    if (!mPackets.empty()) {
      // The game's start: the first beat waits until the buffer holds its depth (a second at the most).
      constexpr double kMostStartHold = 1.0;
      return mRealTaken != 0u || !mInterp.HoldStart() || NowSeconds() - mFirstViewAt >= kMostStartHold;
    }
    if (mRealTaken == 0u || mShutDown || !mViews) {
      return false;
    }
    // None has come for that tick: the buffer may let one be made up, or the picture waits.
    ConfigureBuffer();
    const double now = NowSeconds();
    // A pause this client asked for takes effect in a view on its way: a beat made up now would carry every moving
    // unit past the place the game stops at and the paused view would draw it back. The picture waits instead, for
    // as long as an order takes to show at the most.
    constexpr double kPauseAskedSeconds = 1.5;
    const bool pauseComing = mPauseAskedAt >= 0.0 && now - mPauseAskedAt < kPauseAskedSeconds;
    const std::optional<SBeatStamp> stamp = mInterp.OnUnderrun(now, !pauseComing);
    mBeatsNotMadeUp += pauseComing && !stamp ? 1u : 0u;
    if (!stamp) {
      RecordBuffer(now);
      return false;
    }
    QueueSynthesized(*stamp);
    return true;
  }

  void CNetworkSimDriver::GetSyncData(
    moho::SSyncData*& outSyncData
  )
  {
    // Never blocks: the session asks only after `HasSyncData`.
    outSyncData = nullptr;
    if (!mPackets.empty()) {
      assert(mStamps.size() == mPackets.size() && mEffectSpans.size() == mPackets.size());
      outSyncData = mPackets.front().release();
      mPackets.pop_front();
      // The beat's units exist for its updates; its erases and deletes come after them (`CWldSession::DoBeat`).
      for (const moho::SCreateUnitParams& created : outSyncData->mNewUnits) {
        mOwnDelivered->sessionUnits.insert(static_cast<std::uint32_t>(created.mEntityId));
      }
      if (!mStamps.empty()) {
        const SBeatStamp stamp = mStamps.front();
        mStamps.pop_front();
        std::vector<SHostedEffectSpan> spans;
        if (!mEffectSpans.empty()) {
          spans = std::move(mEffectSpans.front());
          mEffectSpans.pop_front();
        }
        const double now = NowSeconds();
        PredictOwnUnits(*outSyncData, stamp, spans);
        mInterp.OnTaken(stamp, now);
        mRealTaken += stamp.kind != EBeatKind::Synthesized ? 1u : 0u;
        RecordBuffer(now);
      }
      ForgetSessionUnits(*outSyncData);
      mClock.OnShown(static_cast<std::uint32_t>(outSyncData->mCurBeat));
    }
    if (mPackets.empty()) {
      (void)::ResetEvent(mAvailable);
    }
  }

  void CNetworkSimDriver::ForgetSessionUnits(
    const moho::SSyncData& packet
  )
  {
    // Gone from the session: what was kept of the unit goes too, so a unit given its id later starts afresh.
    const auto forget = [this](const moho::EntId entityId) {
      const auto id = static_cast<std::uint32_t>(entityId);
      if (mOwnDelivered->sessionUnits.erase(id) == 0u) {
        return;
      }
      mOwnDelivered->units.erase(id);
      mOwnDelivered->unitData.erase(id);
      mOwnDelivered->unitRecon.erase(id);
      mOwnDelivered->shownPose.erase(id);
      mOwnDelivered->endedPose.erase(id);
      mOwnDelivered->walk.erase(id);
      mOwnDelivered->dataTransforms.erase(id);
    };
    for (const moho::EntId id : packet.mEraseIds) {
      forget(id);
    }
    for (const moho::EntId id : packet.mDeleteIds) {
      forget(id);
    }
  }

  HANDLE CNetworkSimDriver::GetSyncDataAvailableEvent()
  {
    return mAvailable;
  }

  double CNetworkSimDriver::GetSimSpeed()
  {
    // #178, plan WP10.9: `WLD_GetSimRate`'s skew, so the display keeps the view buffer's depth behind the server's
    // beats. The pace the server really makes its beats at is a rate of its own on the session's clock
    // (`SessionDisplayPace`): the depth's skew alone settles as far short of its target as that pace is off.
    return mInterp.HasViews() ? mInterp.Skew(NowSeconds()) : 0.0;
  }

  void CNetworkSimDriver::SetArmyIndex(
    const int army
  )
  {
    // Plan WP11.1: a request; the server answers with the army it grants (`FocusArmy`), which the views then carry.
    const int shown = mFocusGranted.load(std::memory_order_relaxed);
    if (army == shown || (shown == kNoFocusGranted && mViews && army == mViews->Info().army)) {
      return;
    }
    const bool sent = SendServerGameMessage(EncodeFocusArmy(army));
    scfa::Logf(
      "server driver: focus on army %d asked of the server%s", army, sent ? "" : " (not sent: no server link)"
    );
    if (sent) {
      mFocusAsked = army;
    }
  }

  void CNetworkSimDriver::SetGeomCams(
    const fa::vector<moho::GeomCamera3>& cameras
  )
  {
    // Plan WP9.3: the hosted effects see what the session's cameras see, as a lockstep sim's effects see the cameras
    // this call gives its sync filter.
    {
      const std::lock_guard<std::mutex> lock(mCameraLock);
      mCameras = cameras;
    }
    // Plan WP11.1: what the cameras see goes to the server at most every kCameraPeriodMs (for WP8.2's camera order).
    const auto now = std::chrono::steady_clock::now();
    if (now - mCamerasSentAt < std::chrono::milliseconds(kCameraPeriodMs)) {
      return;
    }
    std::vector<SCameraReport> reports;
    for (const moho::GeomCamera3& camera : cameras) {
      if (reports.size() == kMaxCameras) {
        break;
      }
      static_assert(sizeof(camera.viewProjection) == sizeof(float) * 16, "a 4x4 float matrix");
      SCameraReport report;
      std::memcpy(report.viewProjection.data(), &camera.viewProjection, sizeof(float) * 16);
      report.lodScale = camera.lodScale;
      reports.push_back(report);
    }
    if (SendServerGameMessage(EncodeCameras(reports))) {
      mCamerasSentAt = now;
      ++mCamerasSent;
    }
  }

  // The sync filters choose what a local sim passes to the UI; a server game's views are the server's (plan WP4), so
  // nothing here changes what it sends.
  void CNetworkSimDriver::SetSyncFilterMaskA(
    const moho::SSyncFilterMaskBlock&
  )
  {}
  void CNetworkSimDriver::SetSyncFilterMaskB(
    const moho::SSyncFilterMaskBlock&
  )
  {}
  void CNetworkSimDriver::SetSyncFilterOptionFlag(
    const bool
  )
  {}

  void CNetworkSimDriver::RequestPause(
    std::int32_t* const outCommandCookie
  )
  {
    mMarshaller.RequestPause();
    mPauseAskedAt = NowSeconds();
    if (outCommandCookie != nullptr) {
      *outCommandCookie = static_cast<std::int32_t>(IssueBeat());
    }
  }

  void CNetworkSimDriver::Resume(
    std::int32_t* const outCommandCookie
  )
  {
    mMarshaller.Resume();
    if (outCommandCookie != nullptr) {
      *outCommandCookie = static_cast<std::int32_t>(IssueBeat());
    }
  }

  // Commands as a lockstep client sends them; the server refuses those a player may not give (single step, creating,
  // destroying and warping entities, Lua in the sim, debug commands: remote/ServerClient.cpp).
  moho::CmdId CNetworkSimDriver::SingleStep()
  {
    mMarshaller.SingleStep();
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::CreateUnit(
    const uint32_t armyIndex,
    const moho::RResId& id,
    const moho::SCoordsVec2& pos,
    const float heading
  )
  {
    mMarshaller.CreateUnit(armyIndex, id, pos, heading);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::CreateProp(
    const char* const id,
    const moho::math::Vector3f& loc
  )
  {
    mMarshaller.CreateProp(id, loc);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::DestroyEntity(
    const moho::EntId entityId
  )
  {
    mMarshaller.DestroyEntity(entityId);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::WarpEntity(
    const moho::EntId entityId,
    const moho::VTransform& transform
  )
  {
    mMarshaller.WarpEntity(entityId, transform);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::ProcessInfoPair(
    const moho::EntId entityId,
    const scfa::StrArg key,
    const scfa::StrArg val
  )
  {
    mMarshaller.ProcessInfoPair(entityId, key, val);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::IssueCommand(
    const moho::BVSet<moho::EntId, moho::EntIdUniverse>& entities,
    const moho::SSTICommandIssueData& data,
    const bool clear
  )
  {
    // docs/servers/CLIENT_SERVER.md "Own units on the client": what the client predicts of an order, for the units it
    // is the next thing to do for (all of them when it replaces their orders, else those with nothing queued): a move
    // or a patrol to a ground point, a Stop, the start of an order towards a target (an attack, a build, a reclaim, a
    // repair, a capture); any other order that replaces the units' orders takes them off what was predicted.
    // `SendCommandFrame` hands it over with the frame the marshaller sends now.
    using moho::EUnitCommandType;
    const EUnitCommandType type = data.mCommandType;
    const bool ground = data.mTarget.mType == moho::EAiTargetType::AITARGET_Ground;
    const bool moves = type == EUnitCommandType::UNITCOMMAND_Move || type == EUnitCommandType::UNITCOMMAND_FormMove ||
      type == EUnitCommandType::UNITCOMMAND_AggressiveMove || type == EUnitCommandType::UNITCOMMAND_FormAggressiveMove;
    const bool patrol =
      type == EUnitCommandType::UNITCOMMAND_Patrol || type == EUnitCommandType::UNITCOMMAND_FormPatrol;
    COwnUnitPredictor::SSentCommand order;
    // The point the order sends its units to, and the size of what stands (or will stand) there.
    bool havePoint = false;
    float extent = 0.0f;
    if (ground) {
      havePoint = true;
      order.x = data.mTarget.mPos.x;
      order.y = data.mTarget.mPos.y;
      order.z = data.mTarget.mPos.z;
      extent = type == EUnitCommandType::UNITCOMMAND_BuildMobile ? TargetExtentOf(data.mBlueprint, true) : 0.0f;
    } else if (data.mTarget.mType == moho::EAiTargetType::AITARGET_Entity && mViews) {
      CSyncRebuilder::SHeldView target;
      if (mViews->Rebuilder().FindHeld(data.mTarget.mEntityId, false, target) && target.data != nullptr) {
        havePoint = true;
        order.x = target.data->mCurTransform.pos_.x;
        order.y = target.data->mCurTransform.pos_.y;
        order.z = target.data->mCurTransform.pos_.z;
        extent = TargetExtentOf(target.blueprint, target.isUnit);
      }
    }
    order.move = (moves || patrol) && ground;
    order.guess = patrol;
    order.engages =
      type == EUnitCommandType::UNITCOMMAND_AggressiveMove || type == EUnitCommandType::UNITCOMMAND_FormAggressiveMove;
    order.inFormation = type == EUnitCommandType::UNITCOMMAND_FormMove ||
      type == EUnitCommandType::UNITCOMMAND_FormAggressiveMove || type == EUnitCommandType::UNITCOMMAND_FormPatrol;
    order.queued = !clear;
    order.stop = clear && type == EUnitCommandType::UNITCOMMAND_Stop;
    order.approach = !order.move && havePoint && IsApproachOrder(type);
    order.other = clear && !order.move && !order.stop && !order.approach;
    if (order.move || order.stop || order.approach || order.other) {
      for (const moho::EntId entity : entities) {
        const auto id = static_cast<std::uint32_t>(entity);
        if (!clear) {
          // Added to the queue: the next thing to do only for a unit with nothing queued, as the views last had it.
          const auto held = mOwnDelivered->unitData.find(id);
          if (held == mOwnDelivered->unitData.end() || !held->second.mCommands.empty()) {
            continue;
          }
        }
        order.ids.push_back(id);
        if (order.approach) {
          CSyncRebuilder::SHeldView unit;
          const bool found = mViews && mViews->Rebuilder().FindHeld(id, false, unit);
          order.reach.push_back(PredictReachOf(found ? unit.blueprint : nullptr, found && unit.isUnit, type, extent));
        }
      }
      if (!order.ids.empty()) {
        if (order.move && mViews) {
          // An engineer on an attack-move or a patrol reclaims what is on its way first.
          FillFirstTargets(mViews->Rebuilder(), SessionMap(), mViews->Armies(), mViews->Info().army, type, order);
        }
        order.expectedBeat = (mLastBeat < 0 ? 0 : mLastBeat) + PredictLead();
        mNextCommand = std::move(order);
      }
    }
    mMarshaller.IssueCommand(entities, data, clear);
    mNextCommand.reset();
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::IssueFactoryCommand(
    const moho::BVSet<moho::EntId, moho::EntIdUniverse>& entities,
    const moho::SSTICommandIssueData& data,
    const bool clear
  )
  {
    mMarshaller.IssueFactoryCommand(entities, data, clear);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::IncreaseCommandCount(
    const moho::CmdId id,
    const int count
  )
  {
    mMarshaller.IncreaseCommandCount(id, count);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::DecreaseCommandCount(
    const moho::CmdId id,
    const int count
  )
  {
    mMarshaller.DecreaseCommandCount(id, count);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::SetCommandTarget(
    const moho::CmdId id,
    const moho::SSTITarget& target
  )
  {
    mMarshaller.SetCommandTarget(id, target);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::SetCommandType(
    const moho::CmdId id,
    const moho::EUnitCommandType type
  )
  {
    mMarshaller.SetCommandType(id, type);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::SetCommandCells(
    const moho::CmdId id,
    const scfa::core::FastVector<moho::SOCellPos>& cells,
    const moho::math::Vector3<float>& target
  )
  {
    mMarshaller.SetCommandCells(id, cells, target);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::RemoveCommandFromUnitQueue(
    const moho::CmdId id,
    const moho::EntId unitId
  )
  {
    mMarshaller.RemoveCommandFromUnitQueue(id, unitId);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::ExecuteLuaInSim(
    const char* const lua,
    const LuaPlus::LuaObject& args
  )
  {
    mMarshaller.ExecuteLuaInSim(lua, args);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::LuaSimCallback(
    const char* const fnName,
    const LuaPlus::LuaObject& args,
    const moho::BVSet<moho::EntId, moho::EntIdUniverse>& entities
  )
  {
    mMarshaller.LuaSimCallback(fnName, args, entities);
    return IssueBeat();
  }

  moho::CmdId CNetworkSimDriver::ExecuteDebugCommand(
    const char* const command,
    const moho::math::Vector3<float>& worldPos,
    const uint32_t focusArmy,
    const moho::BVSet<moho::EntId, moho::EntIdUniverse>& entities
  )
  {
    mMarshaller.ExecuteDebugCommand(command, worldPos, focusArmy, entities);
    return IssueBeat();
  }

  moho::Sim* CNetworkSimDriver::ProcessEvents()
  {
    return nullptr;
  }

  void CNetworkSimDriver::ReleaseInterlockRef() {}

  void CNetworkSimDriver::RequestSaveGame(
    moho::ISaveRequest* const request
  )
  {
    // A client with no sim has nothing to save; the server keeps the game (and its replay).
    (void)request;
    scfa::Warnf("server driver: a save was asked for; a server game can't be saved by a player");
  }

  void CNetworkSimDriver::DrawNetworkStats(
    moho::CD3DPrimBatcher* const batcher,
    const float anchorX,
    const float anchorY,
    const float scaleX,
    const float scaleY
  )
  {
    // Issue #797 follow-up: ren_ShowNetworkStats in a game on our servers. The lockstep panel's columns (peers' beats
    // and acks) mean nothing here; this one tells how the views from the server come, whether the display keeps up
    // with them, and each player's link as the server measures it, so a stalled link shows on every screen.
    if (moho::sNetworkStatsLinesDraw == nullptr) {
      return;
    }
    constexpr std::uint32_t kPlain = 0xFFFFFFFFu;
    constexpr std::uint32_t kWarn = 0xFFFFD040u;
    constexpr std::uint32_t kBad = 0xFFFF5050u;
    constexpr double kWarnSeconds = 2.0; // the server's own line between a far link and a lagging one
    constexpr double kBadSeconds = 5.0;
    const auto severity = [](const double seconds) {
      return seconds >= kBadSeconds ? kBad : (seconds >= kWarnSeconds ? kWarn : kPlain);
    };
    std::vector<moho::SNetworkStatsLine> lines;

    lines.push_back(moho::SNetworkStatsLine{std::string(scfa::diag::BuildLabel()), kPlain});
    const double now = NowSeconds();
    if (const std::optional<SServerLinkView> link = ServerSessionLinkView()) {
      AddStatsLine(
        lines,
        link->queueing ? kWarn : kPlain,
        "server: ping %.0f ms (lowest %.0f), loss %.1f %%, %u reconnects%s",
        link->rttMs,
        link->rttMinMs,
        link->lossPercent,
        static_cast<unsigned>(link->reconnects),
        link->queueing ? ", a queue on the line" : ""
      );
    } else {
      AddStatsLine(lines, kBad, "server: no link");
    }
    if (mClock.HasFrames()) {
      // A paused game sends no views: their gap is no stall then.
      const bool paused = mPausedByLogged >= 0;
      const double sinceView = now - mClock.LastFrameSeconds();
      AddStatsLine(
        lines,
        paused ? kPlain : severity(sinceView),
        "views: beat %d, last %.1f s ago%s",
        static_cast<int>(mLastBeat),
        sinceView,
        paused ? ", the game is paused" : (sinceView >= kBadSeconds ? ": the link to the server is stalled" : "")
      );
      const double depth = mInterp.HasViews() ? mInterp.Depth(now) : 0.0;
      const double depthSeconds = depth / std::max(mClock.ExpectedBeatsPerSecond(), 1.0);
      AddStatsLine(
        lines,
        severity(depthSeconds),
        "display: %.1f beats behind the newest view (target %d), skew %.2f, server speed %+d, running at %.0f%% of it",
        depth,
        static_cast<int>(mInterp.TargetDepth()),
        mInterp.HasViews() ? mInterp.Skew(now) : 0.0,
        static_cast<int>(mClock.ServerSimRate()),
        mInterp.ServerPace() * 100.0
      );
      const SInterpStats& interp = mInterp.Stats();
      AddStatsLine(
        lines,
        kPlain,
        "views late: 95%% %.0f ms, median %.0f ms; %llu stalls (%.1f s), %llu outages",
        interp.lateness95Ms,
        interp.latenessMedianMs,
        static_cast<unsigned long long>(interp.stalls),
        interp.stallSeconds,
        static_cast<unsigned long long>(interp.outages)
      );
    } else {
      AddStatsLine(lines, kWarn, "views: none yet");
    }
    AddStatsLine(
      lines,
      mAnswers[1] + mAnswers[2] != 0u ? kWarn : kPlain,
      "orders: %llu sent, %llu applied, %llu refused, %llu dropped; issue lead %d beats",
      static_cast<unsigned long long>(mCommandsSent),
      static_cast<unsigned long long>(mAnswers[0]),
      static_cast<unsigned long long>(mAnswers[1]),
      static_cast<unsigned long long>(mAnswers[2]),
      static_cast<int>(mIssueLead)
    );

    // The players as the server's roster has them: its ping, how long since it heard them, and how long the oldest
    // view it sent them has waited for their confirmation (a stalled link grows it by a second a second).
    lines.push_back(moho::SNetworkStatsLine{"     player                ping   quiet  behind", kPlain});
    const int localIndex =
      mClientManager.GetLocalClient() != nullptr ? mClientManager.GetLocalClient()->GetIndex() : -1;
    for (std::size_t i = 0; i < mClientManager.NumberOfClients(); ++i) {
      const CRosterClient* const client = mClientManager.RosterClient(static_cast<int>(i));
      if (client == nullptr) {
        continue;
      }
      const wire::SRosterEntry& entry = client->Entry();
      if (!entry.connected) {
        continue; // out of the game: a seat nobody took, a player who left
      }
      const double behind = entry.behind;
      AddStatsLine(
        lines,
        severity(behind),
        "%2d%s %-20.20s %5.0f %6.1f s %5.1f s%s",
        static_cast<int>(entry.index),
        static_cast<int>(entry.index) == localIndex ? "*" : " ",
        entry.name.c_str(),
        static_cast<double>(entry.ping),
        static_cast<double>(entry.quiet) / 1000.0,
        behind,
        behind >= kBadSeconds ? " stalled?" : ""
      );
    }
    moho::sNetworkStatsLinesDraw(batcher, anchorX, anchorY, scaleX, scaleY, lines);
  }

  namespace
  {
    SServerLaunch sLaunch;
    bool sHaveLaunch = false;
  } // namespace

  void SetServerLaunch(
    const SServerLaunch& launch
  )
  {
    sLaunch = launch;
    sHaveLaunch = true;
  }

  bool HasServerLaunch() noexcept
  {
    return sHaveLaunch;
  }

  void ClearServerLaunch() noexcept
  {
    sLaunch = SServerLaunch{};
    sHaveLaunch = false;
  }

  moho::ISTIDriver* CreateServerSessionDriver(
    moho::RRuleGameRules& rules,
    const moho::LaunchInfoBase& launch,
    const moho::CHeightField* const heights
  )
  {
    return new CNetworkSimDriver(
      rules, launch, sLaunch.playerName.c_str(), sLaunch.clientIndex, sLaunch.uid, sLaunch.source, heights
    );
  }
} // namespace scfa::remote::client
