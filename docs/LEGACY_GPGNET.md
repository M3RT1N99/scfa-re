# Starting the game from FAF's Java client (legacy GPGNet launch)

FAF's Java client starts the original game with `/gpgnet 127.0.0.1:<port>`: the game connects to that port, and the client's ICE adapter runs the lobby over that socket (GPGNet) and carries every peer link through local UDP ports. This engine takes that way of starting again, for any featured mod, so the unchanged FAF client can run it. It is the first stage of [FAF_CLIENT_INTEGRATION.md](FAF_CLIENT_INTEGRATION.md).

In this mode the game's own network ([LAUNCHER_NATIVE_NETWORK.md](LAUNCHER_NATIVE_NETWORK.md)) is off: the adapter, not the engine, decides how fast and how reliably the game's packets travel. The game says so in the lobby (see [The notice](#the-notice)).

## Who may start the game this way

The startup check (`src/moho/app/OutsideLaunch.h`) takes a `/gpgnet` start for any featured mod and from any build of ours (an official release, a test build, or one built locally) when both of these hold. Otherwise it shows the reason and the game ends.

- **Not a refused launcher**, as for the handoff.
- **Through the adapter only:** not with `/scfahandoff` (a launcher takes one way or the other), `/nativenet`, `/rejoin` or `/connectserver`.

A build says it takes this start in its version resource: `ScfaLegacyGpgNet` lists the featured mods the wrapper below hands to it (`fafdevelop`); the engine itself takes any. `ScfaOutsideLaunch` stays `handoff-signed`, as clients compare that value whole.

## Getting FAF's client to start this engine

Before each game FAF's client copies the featured mod's files into its `bin` folder, `ForgedAlliance.exe` included, replacing any file that differs from FAF's list, and then writes the game version into that exe. An exe of ours put in its place is gone at the next game, and the version stamp would break it. So the engine stays in its own folder, and a wrapper decides which exe the client's command line starts:

1. Install an official release (scfa-re-setup), and put `scfa-faf-wrap.exe` (`tools/cmd/scfa-faf-wrap`) beside its `main_x64.exe`.
2. In FAF's client, Settings, Forged Alliance, set **Executable decorator** to `"<release folder>\scfa-faf-wrap.exe" %s`. The client replaces `%s` with the quoted path of its own `ForgedAlliance.exe` and adds the game's arguments.
3. Start or join a FAF Develop game as usual.

The wrapper reads the command line's `/init`. For a FAF Develop game it starts the `main_x64.exe` beside it with the same arguments, the init file given by its full path. The client starts replays through the decorator too, so FAF Develop replays (vault files and live streams) also play in the engine. For any other game, when there is no engine beside the wrapper, or when that engine's version resource doesn't list `fafdevelop` in `ScfaLegacyGpgNet` (a release from before the legacy launch), it starts FAF's exe with the arguments unchanged. Either game keeps the working folder the client gave the wrapper. It waits for the game and exits with its code; the game runs in a job object that closes with the wrapper, so the client stopping the wrapper stops the game. Each start is one line in `scfa-faf-wrap.log` beside the wrapper, without the player's country, clan or replay name. `SCFA_FAF_WRAP_ENGINE` names another engine exe, for testing.

Clearing the decorator setting puts everything back as it was.

## Inside the game

- `/gpgnet` is answered by `CFG_GetArgOption` only after the startup check allowed it (`CFG_SetLegacyGpgNetAllowed`), so FAF's lobby script sees it through `HasCommandLineArg` as in the original game.
- Startup (`src/moho/app/CScApp.cpp`, `StartLegacyGpgNetFromCommandLine`) attaches the launcher link to the adapter's socket (`LAUNCHLINK_AttachSocket`) and starts FAF's `/lua/multiplayer/gpgnet.lua` screen.
- The link (`src/moho/net/LauncherLink.cpp`) connects and reads on a thread of its own, and writes each of the game's commands whole under a lock of its own. The framing is GPGNet's (`NET_EncodeSocketCommand`, `NET_ReadSocketCommand` in `src/moho/net/Common.cpp`): the name's length and bytes, the argument count, then each argument's type byte and value, little-endian.
- The adapter's commands go to the lobby as in the original game: `CreateLobby`, `HostGame`, `JoinGame` and `ConnectToPeer` with the adapter's local addresses, and so on. Native-mode handling (`NATIVENET_HandleCommand`) stays off, as the game wasn't started with `/nativenet`.
- The adapter closing the socket queues `ConnectionShutdown`; a read error queues `CommunicationError`. Both are logged with `GPGNET:`.
- The live replay goes to the client's replay server through `/savereplay gpgnet://...`, unchanged.

## The notice

The engine sets the Lua global `ScfaLegacyAdapterLink` for this start. The lobby hooks (`data/scfa/lua/ui/lobby/lobby.lua` for custom games, `data/scfa/lua/ui/lobby/autolobby/autolobbycontroller.lua` for the matchmaker) then show `/scfa/modules/lua/ui/lobby/legacy_notice.lua`: a panel at the top of the screen saying that the game connects through the FAF client's ICE adapter, not the engine's own network, and that connection speed and game performance aren't guaranteed in this mode. It closes after 15 seconds, or at once with its **X**, and shows once per game start.

## Limits

- The wrapper hands only FAF Develop games to the engine and passes other featured mods to FAF's exe; the engine would take them too (`ScfaLegacyGpgNet` decides).
- No return to a match after a crash (`/rejoin`).
- The game's own network, its network panel and tray icon aren't used; the adapter's own window and tray icon are FAF's.
- Peer links are the adapter's: their latency, relays and reconnects are as good as the adapter in use (FAF's Java adapter today).

## Testing

- `tests/online/UpdateRulesTests.cpp`: who may start the game this way.
- `tests/startup/StartupArgsTests.cpp`: `/gpgnet` is answered only once the startup check allowed it.
- `tests/net/TcpStreamTests.cpp`: GPGNet's framing byte for byte, both directions over a real socket, and a clean close told from one inside a command.
- `tools/fafwrap`: the wrapper's choice of exe and arguments, games and replays (`go test ./fafwrap` in `tools`; no workflow runs the tools' Go tests yet).
- The multiplayer rig plays it with FAF's own adapter: `tools/scenarios/2p-legacy-jar.yaml`, the original exe and a test build of ours, each behind a `faf-ice-adapter.jar`.
