# Android launcher integration

The launcher can open the installed app's main activity for an offline game. Replay, status and log access require
`com.faforever.rustclient` signed by the Android v1.1.0 release certificate. The SHA-256 fingerprint is
`01d2419f0b25b57c53dfaf214148f2574245690bf37a60774b7ac109b0c9d5a0`. Clients signed with other keys receive
no data. The launcher should declare the package `dev.draiget.scfare` in its manifest queries.

To try a client you built yourself, build this app with `./gradlew assembleDebug`. A debug build also takes a client
signed with the same key as itself, such as the debug key of your computer. A release build never does.

## Status and replays

1. Query `content://dev.draiget.scfare.status/game_data`. An allowed client gets one row. `game_running` is 0 or 1.
   `game_versions` is the ready FAF version from the active installation's `fa_path.lua`, or an empty string.
   This build holds one active FAF installation. A refused caller gets no row.
2. Call `play_token` on `content://dev.draiget.scfare.status` just before the start. Read the string `token` from
   the returned Bundle. A newer token replaces it. Use it once within 60 seconds.
3. Start `dev.draiget.scfare.action.PLAY` for a result with the package set to `dev.draiget.scfare`.
   Extras use the prefix `dev.draiget.scfare.extra.`. Supply `TOKEN` (String), optionally `GAME_VERSION` (int)
   and `MAP` (lowercase map folder hint). The replay itself selects its map. Set the intent data to the
   client's `content://com.faforever.rustclient.fileprovider/…` URI and grant read access. The engine copies
   up to 256 MiB into its own cache. For a live source, omit data and pass `LAUNCHER_ARGUMENTS` as a String
   array containing only `/replay` and `gpgnet://127.0.0.1:<port>/<game id>/<name>.SCFAreplay`.
4. The player must have imported FA and installed the required FAF version and map. The launcher cannot
   download files into this app or start a lobby. An early refusal returns `RESULT_FIRST_USER` with
   `failure` and `message`. The game reports `RESULT_OK` when its activity finishes normally. A successful
   handoff does not verify the replay contents or guarantee that the engine can load the map.

## Game logs

Only on user request, call `game_logs` on the same status authority off the UI thread. The response has
a Parcelable `uri` with a read grant for one ZIP, or a string `message` explaining failure. A refused
caller gets null. Copy the ZIP immediately. The next request revokes the previous grant.

The ZIP contains available files among `game.log`, `game.previous.log` and `scfa_diag.log`. Logs can include
personal information. Review before sharing. Crash reports, exit history and desync dumps remain part of the
app's separate manual **Share log** action.
