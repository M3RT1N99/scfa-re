// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <functional>

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>

#include "lua/LuaObject.h"
#include "remote/ContentCheck.h"
#include "remote/client/OwnUnitPredictor.h"

namespace moho
{
  class STIMap;
}

namespace scfa::remote::wire
{
  struct SArmyRecord;
}

namespace scfa::remote::client
{
  class CSyncRebuilder;
}

// Plan WP11 step 1 (research/WP11-network-client-map.md): the probe as a client that keeps no sim. With
// `--rebuild <match.lua>` it starts the engine as the server does, loads the match's rules, and rebuilds each beat's
// game data from the server's view frames alone (`CSyncRebuilder` on a fresh `SSyncData` per view), as a remote client
// will. What the frames can't give yet shows in the rebuild's counts.

namespace scfa::probe
{
  class CProbeRebuild
  {
  public:
    CProbeRebuild();
    ~CProbeRebuild();

    /** The engine's services, then the match file's rules (as the server loads them). Or the error. */
    [[nodiscard]] std::expected<void, std::string> Load(const std::string& matchPath, int uid);
    /** The engine's services alone: the rules come with the server's `LaunchInfo` (plan WPR.55). */
    [[nodiscard]] std::expected<void, std::string> Start();
    /** `LaunchInfo`: the configuration the server launched, and its rules. Or the error. */
    [[nodiscard]] std::expected<void, std::string> OnLaunchInfo(std::span<const std::uint8_t> configuration, int uid);

    /**
     * Plan WP9.3: `--host-effects`, before `GameInfo`: the view client hosts the effects as the game client does
     * (remote/client/EffectHosting.h), under one camera that sees the whole map, so the report says what such a
     * client would draw.
     */
    void SetHostEffects(
      const bool host
    ) noexcept
    {
      mHostEffects = host;
    }
    /** `GameInfo`: the map's size makes the codec; the rebuilder starts here. `army`: the player's (-1: none). */
    void OnGameInfo(float mapSizeX, float mapSizeZ, std::int32_t army);
    /**
     * One view's own and team frames (empty team: none), merged and rebuilt; and its army and grid lanes, decoded
     * against what this client holds of them (plan WP11 step 2).
     */
    void OnView(
      std::span<const std::uint8_t> own,
      std::span<const std::uint8_t> team,
      std::span<const std::uint8_t> armies,
      std::span<const std::uint8_t> grids,
      std::span<const std::uint8_t> poses = {},
      bool hasPoses = false,
      std::span<const std::uint8_t> effects = {},
      std::span<const std::uint8_t> commands = {}
    );

    /** A whole `SessionTables` message (plan WP11 step 4). */
    void OnTables(std::span<const std::uint8_t> message);
    /**
     * A whole `ContentNames` message: the views' blueprints and meshes are read through the server's names, as the game
     * client reads them (`CServerViewClient::UseServerContent`). Held until `GameInfo` starts the rebuilder.
     */
    void OnContentNames(std::span<const std::uint8_t> message);

    /** The match's rules are loaded (from the file, or from the server's `LaunchInfo`). */
    [[nodiscard]] bool HasRules() const noexcept;
    /** Plan WP2.6: the content report for the loaded rules, as the game client sends it. False without rules. */
    [[nodiscard]] bool Content(remote::SContentReport& out) const;

    /**
     * docs/servers/CLIENT_SERVER.md (`--predict`): each of `army`'s units as rebuilt from the last view, with its
     * transform and how it moves (remote/client/PredictMotion.h).
     */
    void ForEachUnitOf(
      std::int32_t army,
      const std::function<
        void(std::uint32_t, const remote::client::SSynthTransform&, const remote::client::SPredictMotion&)>& visit
    ) const;

    /** Issue #795 (`--predict-guess`): the map and the views as rebuilt, for the route the client guesses
     * (GuessRoute.h). */
    [[nodiscard]] const moho::STIMap* Map() const noexcept;
    [[nodiscard]] const remote::client::CSyncRebuilder* Rebuilder() const noexcept;
    /** The armies' records as the client holds them (its own army's stores among them). */
    [[nodiscard]] std::span<const remote::wire::SArmyRecord> Armies() const noexcept;

    /** The rebuild's counts, one line each. */
    void Report(int uid) const;

  private:
    [[nodiscard]] std::expected<void, std::string> LoadRules(LuaPlus::LuaObject& config, int uid);

    struct SState;
    std::unique_ptr<SState> mState;
    bool mHostEffects = false;
  };
} // namespace scfa::probe
