# Starting the game from a FAF client (handoff)

Retail Forged Alliance took `/gpgnet <host:port>` and let the FAF client (and its ICE adapter) run its lobby and peer links over that socket. This engine takes that switch again, for any featured mod, through the client's adapter ([LEGACY_GPGNET.md](LEGACY_GPGNET.md)). With a handoff, a FAF client gives the game two things instead: the player's FAF sign-in and which game to play. The game then does the rest itself: it signs in to FAF's lobby server, joins, hosts or searches, and runs every peer link on its own network ([LAUNCHER_NATIVE_NETWORK.md](LAUNCHER_NATIVE_NETWORK.md)). The client runs no ICE adapter and relays no game messages.

Only an official, signed release of this engine takes a handoff (see [Who may start the game this way](#who-may-start-the-game-this-way)).

## What the client does

1. **Gets the game's files ready**, as it does today: the featured mod's files, the map, the mods. Then it **signs out of FAF's lobby server**. The server keeps one connection per account and closes the older one when the same player signs in again, so the game's sign-in would close the client's.
2. **Listens on 127.0.0.1**, on a port of its choosing, makes a one-time random nonce, and starts the game:

   ```
   <exe> /init init_<mod>.lua /scfahandoff 127.0.0.1:<port> <nonce> /windowed 1920 1080 ...
   ```

   The token never goes on the command line, where every program on the machine can read it.
3. **Takes one connection.** The game says hello first; the client checks the nonce and that the connection comes from 127.0.0.1, then answers with the token and the game to play. One JSON object per line, UTF-8, both ways:

   | From | Message | When |
   |---|---|---|
   | game | `{"hello": 1, "nonce": "<nonce>", "version": "<the build's version>"}` | first |
   | client | `{"token": "<FAF access token>", "intent": {...}}` | the answer to the hello |
   | client | `{"refused": "<why>"}` | instead, when the nonce is wrong; the game says why and quits |
   | game | `{"want": "token"}` | 45 minutes after the last token; FAF's access tokens last an hour |
   | client | `{"token": "<FAF access token>"}` | the answer |
   | game | `{"state": "<state>", "detail": "<text>"}` | at each stage, see below |

   The intent is one of:

   | Intent | Fields | What the game does |
   |---|---|---|
   | `{"kind": "join", "game": "<uid>", "password": "..."}` | the game's uid as the lobby server lists it | joins it (`game_join`) |
   | `{"kind": "host", "title", "map", "mod", "password", "visibility", "rating_min", "rating_max", "enforce_rating"}` | `map` is the map's folder name; `mod` empty means the featured mod the game runs; `visibility` is `public` (default) or `friends`; the rating fields are optional | hosts it (`game_host`) |
   | `{"kind": "queue", "queues": ["<name>", ...]}` | matchmaker queues, for example `ladder1v1`; `"queue": "<name>"` for one | searches in each (`game_matchmaking`) |

4. **Shows the states** and keeps the connection open while the game runs:

   | State | Meaning |
   |---|---|
   | `signed_in` | the game is in FAF's lobby; `detail` is the player's name |
   | `asked`, `searching` | the join or host went to the lobby server; the matchmaker search started |
   | `lobby` | the game's lobby is up; `detail` is the game's uid |
   | `game` | the match is being played |
   | `ended` | the match is over; the game quits |
   | `failed` | the game couldn't do what it was asked; `detail` says why, and the game quits |

5. **Signs in to FAF's lobby server again** when the game has quit or the connection has closed.

The game asks for nothing else and sends nothing else. A matchmaker search the game runs ends when the player quits the game: its lobby connection closes, and with it the search. The client, signed out meanwhile, hears nothing of the search itself. The lobby server needs no change: to it, the game is the player's client.

The game must be started on the featured mod of the game it plays. It checks that the game to join or host is on the featured mod it runs, and fails with `failed` otherwise. It reads that featured mod from the init file's name (`init_<mod>.lua`); a client whose init file doesn't name it (FAF's Java client writes `init.lua`) adds `"files": "<mod>"` to any intent.

## Who may start the game this way

The check runs before the game opens a window (`src/moho/app/OutsideLaunch.h`). When it refuses, the game shows the reason and ends.

- **A handoff or GPGNet, not both.** A command line with `/scfahandoff` and `/gpgnet` is refused in every build. `/gpgnet` alone is the legacy launch, with its own conditions ([LEGACY_GPGNET.md](LEGACY_GPGNET.md#who-may-start-the-game-this-way)).
- **An official release.** `release.json` and `release.json.sig` lie next to the exe, the signature checks against the release key compiled into the exe (`src/update/ReleaseSigning.h`; the public half is `tools/release/release-signing.pub.pem`, an Ed25519 key of this project, unrelated to any of FAF's keys), and `release.json` lists a game file (an entry that is neither a package nor a setup) with the SHA-256 the exe has. The match is by content, so the exe may have any name. scfa-re-setup and the game's updater put both files there. A build from source, a changed exe or a copy without the files isn't a release, and its handoff is refused.
- **No return to a match.** A handoff with `/rejoin` is refused: the game that crashed held the player's lobby connection, so a handed-over game can't come back after its own crash yet ([LAUNCHER_NATIVE_NETWORK.md](LAUNCHER_NATIVE_NETWORK.md#when-the-game-crashes-in-a-match)).
- **A supported launcher.** One launcher is refused outright, whatever it asks for: the engine looks at the programs above it (Windows: the process list and each program's product name; under Wine also the Unix processes above Wine's; Linux: `/proc`).

Test builds for the multiplayer test rigs (`build.ps1 -Name`, CMake `SCFA_EXTERNAL_LAUNCH_LINK`) take a handoff without being a signed release. They never refuse less than that: a handoff with `/gpgnet`, and the refused launcher, are refused there too. Builds players get come only from the release workflow, which signs them.

A build with this check says so in its version resource: `ScfaOutsideLaunch` is `handoff-signed`. A client starts no exe of ours without that value. To know beforehand whether a copy will accept the handoff, it checks the same files: `release.json.sig` is the 64-byte Ed25519 signature of `release.json`'s bytes, and `release.json` is `{"schema": 1, "tag": ..., "files": {"main_x64.exe": {"sha256": ...}, ...}}` (`tools/release/release_manifest.py`). How to tell our exe from the original is in [LAUNCHER_NATIVE_NETWORK.md](LAUNCHER_NATIVE_NETWORK.md#telling-our-exe-from-the-original).

## Inside the game

- `src/online/LauncherHandoff.h`: the game's side of the channel above.
- `src/moho/app/OnlineLauncher.cpp` (`StartHandoff`, `RunHandoff`): the in-game launcher's service with the handed token in place of its own sign-in; it signs in to FAF's lobby and runs the intent once, as its own Join, Create game and Search buttons do.
- The match then runs exactly as one the in-game launcher starts: FAF's game messages (`GameState`, `JoinGame`, `ConnectToPeer`, `IceMsg`, ...) pass between FAF's lobby connection and the game's launcher link in memory (`moho::LAUNCHLINK_AttachInProcess`, `src/online/GameLink.h`). Their names are FAF's lobby server's, and FAF's lobby script still calls `GpgNetSend`, but nothing of it leaves the process.

## Testing

`tests/online/LauncherHandoffTests.cpp` plays the client's side against the game's on 127.0.0.1: the hello and nonce, the intent, a fresh token, states, a refusal and a client that went away. `tests/online/UpdateRulesTests.cpp` and `tests/startup/StartupArgsTests.cpp` cover who may start the game this way.
