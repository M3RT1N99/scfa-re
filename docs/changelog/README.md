<!-- Made by tools/docs/changelog.py from the files in data/: run its `render` after changing one. -->

# Changelog

What changed in each release, newest first. The first row is what master has that no release has yet: `python tools/docs/changelog.py next` adds the notes of the commits that came since. Every entry has a type:

| | |
|---|---|
| <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> | something the game didn't have before |
| <img src="badges/changed.svg" alt="Changed" height="18" align="absmiddle"> | something that works differently now |
| <img src="badges/faster.svg" alt="Faster" height="18" align="absmiddle"> | the same result in less time |
| <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> | something that was broken and works now |
| <img src="badges/removed.svg" alt="Removed" height="18" align="absmiddle"> | something the game no longer has |

The mark <img src="badges/commit.svg" alt="commit" height="14" align="absmiddle"> after an entry opens the commit that made the change. An entry that sums up several commits lists their hashes instead, and one without a mark is in the release's list of every commit, linked at the top of its page.

The data behind each page is in [data/](data/), one JSON file per version: programs and agents read those.

| Version | Date | New | Changed | Faster | Fixed | Removed | Highlights |
|---|---|---:|---:|---:|---:|---:|---|
| [**Not released yet**](next.md) | 2026-12-26 | 9 | 1 | 3 | 11 |  |  |
| [**2026.12.005**](2026.12.005.md) | 2026-12-25 | 161 | 2 | 104 | 227 |  | A Mac app, modern lighting with snow and grass, simpler video settings, a new look for the interface and lobby, co-op over LAN, carried players, smoother games on servers, and faster big games. |
| [**2026.12.004**](2026.12.004.md) | 2026-12-18 | 29 | 8 | 2 | 18 |  | Android, the campaign works again, multiplayer saves, Instant Assist, updated UI visuals and the replay timeline. |
| [**2026.12.003**](2026.12.003.md) | 2026-12-12 | 3 | 1 | 3 | 5 |  | Big games simulate faster, the launcher shows our servers' state, and build mode fixes. |
| [**2026.12.002**](2026.12.002.md) | 2026-12-10 | 1 | 3 | 2 | 9 |  | The FAF client can start the game again, a Visual preset for the graphics additions, and faster big games. |
| [**2026.12.001**](2026.12.001.md) | 2026-12-09 | 10 | 7 | 2 | 13 |  | Install without FAF's client, FAF game updates while you play, rejoin on our servers, and hills that stop shadows. |
| [**2026.11.016**](2026.11.016.md) | 2026-11-30 | 33 | 1 | 3 | 7 |  | One-click setup with automatic updates, a launcher inside the game, a new lobby, transport and factory pre-orders, HDR lighting, sky and weather. |
| [**2026.11.015**](2026.11.015.md) | 2026-11-24 | 2 | 1 |  | 10 |  | Enter opens the chat again, surround sound plays as in the original game, and desync and crash fixes. |
| [**2026.11.014**](2026.11.014.md) | 2026-11-21 | 5 | 3 |  | 6 |  | Orders reach the other players sooner, large orders no longer freeze the game, and detailed water on Direct3D 12 and Vulkan. |
