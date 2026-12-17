# Share to phone

The Android app needs Forged Alliance's files and FAF's game files before its first game. **Share to phone** lets it
take both from a computer that runs the game, over the local network. No cable is needed, and FAF's packages don't
have to be downloaded a second time.

## Using it

1. On the computer, open **Options > Share to phone** in the game's launcher and press **Start sharing**. The tab
   shows a QR code, the computer's address and a six-digit PIN.
2. On the phone, do one of these:
   - Scan the QR code with the camera and open the link. The app opens and takes the game files the phone lacks at
     once. Without the app, the page that opens says to install it, and its **Open in the app** works afterwards.
   - In the app's first-start page, press **From computer**. Computers that share on the network show up in the list.
     Pick one and enter the PIN. This also takes the files again when the phone has them already: hold the app's icon
     and choose **Game files** to get back to the page.
   - If no computer shows up, enter the address and the PIN by hand.
3. The app takes Forged Alliance's files first, then FAF's. Keep the game open on the computer until the app says
   **Ready**.

The phone and the computer must be on the same network. When Windows asks whether the game may use the network, allow
it on private networks. Otherwise the phone can't reach the computer.

The tab exists on Windows, Linux and macOS. The Android build has no tab, because there the phone is the other side.

## What it sends

| Name in the share | Taken from | Goes to on the phone |
|---|---|---|
| `fa/<folder>/...` | `gamedata`, `fonts`, `sounds`, `movies` and `maps` below `fa_path` | `fa/` (as *Choose folder* lays it out) |
| `faf/bin/init_faf.lua` | FAF's data folder | (not used, see below) |
| `faf/gamedata/<package>.nx2` | FAF's data folder, the ten packages FAF's init file mounts | `.faforever/gamedata/` |

`fa_path` comes from the `fa_path.lua` beside FAF's `bin` folder. FAF's data folder is the one the game runs on (the
folder above its init file).

The computer doesn't claim a FAF version. The app still asks FAF for its newest version and each package's size, as a
download from FAF does. It takes a package from the computer only when the computer's copy has that size, and
downloads every other package from FAF. The init file always comes from FAF. So the phone needs internet access for
FAF's file list, but most bytes come over the local network.

A transfer that stops goes on where it stopped, also inside a file. While the app is open it tries Forged Alliance's
files again by itself until nothing has come in for two minutes, so a phone that loses its Wi-Fi for a moment only
pauses. A FAF package is tried twice more; once the computer can't give one, that package and the ones after it come
from FAF. After a failure, or when the app was closed during a transfer, the dialog has the computer's address and PIN
filled in: **Take files** goes on while the computer still shares. A share started again has a new PIN: the old one is
refused as wrong, the app forgets the computer, and it is chosen again with the new PIN. Otherwise the address and PIN
are kept until both kinds of files are in, or **Cancel** is tapped.

## Protocol

The share borrows [LocalSend](https://github.com/localsend/localsend)'s protocol (v2) instead of its code. LocalSend
is written in Dart and Rust, while the game and the app are C++ and Java. The share uses port **53318** for TCP and UDP
(LocalSend's 53317 plus one), so LocalSend's own apps neither collide with the share nor list the computer.

- **Announcement.** Every second, UDP to LocalSend's multicast group `224.0.0.167:53318`, TTL 1, on every IPv4 network
  of the computer. The group is in `224.0.0.0/24` because some Android phones take multicast only there. The payload
  is LocalSend's JSON: `alias` (the computer's name), `version` `"2.0"`, `deviceModel`, `deviceType` `"desktop"`,
  `fingerprint` (random for each start), `port`, `protocol` `"http"`, `download` `true`, `announce` `true`. The app
  holds a Wi-Fi multicast lock while its list is open.
- **`POST /api/localsend/v2/prepare-download?pin=<PIN>`** answers `401` without the right PIN. With it, the answer is
  `{"info": {...}, "sessionId": "<32 hex>", "files": {"<id>": {"id", "fileName", "size", "fileType"}}}`.
- **`GET /api/localsend/v2/download?sessionId=<id>&fileId=<id>`** sends the file with `200`. With `Range: bytes=N-`,
  it sends the rest from byte N with `206` and `Content-Range`. A range at or past the end gets `416`, an unknown
  session `403`, an unknown file `404`. A file sent whole leaves the connection open for the next request, for up to
  ten seconds and unless the request says `Connection: close`; every other answer ends it. The app takes four files at
  a time. Most of the game's files are small, and over Wi-Fi a new connection for each takes longer than its bytes.
- **`GET /?pin=<PIN>`** is what the QR code (`http://<address>:53318/?pin=<PIN>`) opens. With the right PIN and a
  `Host` header it leads into the app by
  `intent://share?host=&port=&pin=&name=#Intent;scheme=scfare;package=dev.draiget.scfare;S.browser_fallback_url=...;end`:
  for a browser whose `User-Agent` names Android as a `302` redirect, which the browser follows into the app as the
  camera opened the address, else as a page with the link. The fallback is this address with `&page`, the page; the
  browser opens it when the app isn't installed.

## Security

- Sharing is off until the player starts it on the computer. It stops after **five wrong PINs**, and after **15
  minutes** in which no phone asks for anything or downloads a file.
- Everything goes over plain HTTP on the local network, behind the PIN. The app therefore allows cleartext HTTP
  (`usesCleartextTraffic`). FAF's and GitHub's servers stay HTTPS.
- The share gives only the files listed above, by number. A request can't name a path.
- The app takes a link only while game files are missing, so a link can't replace the files the phone has. It takes
  it only for an address on a local network: in the subnet of one of the phone's own networks, or in `10/8`,
  `172.16/12`, `192.168/16` or `169.254/16`. So a web page can't send the app to a server elsewhere.
- A path in the share's list that leaves the game's folders (`..`, a root, a backslash) isn't taken.

## Code

| Side | Where |
|---|---|
| Server, file list, announcements | `src/online/PhoneShare.h`, `.cpp` |
| QR code (byte mode, level M, versions 1 to 9) | `src/online/QrCode.h`, `.cpp` |
| Launcher bindings `ScfaPhoneShare_Start`, `_Stop`, `_State`, `_Qr` | `src/moho/app/LauncherPhoneShare.cpp` |
| Options tab | `data/scfa/modules/lua/ui/launcher/phonepage.lua` |
| App: finding computers, the PIN, the download | `android/.../PcShare.java`, `GameFiles.receive`, `FafFiles.download` |
| Tests | `tests/online/PhoneShareTests.cpp`, `tests/online/QrCodeTests.cpp` (`scfa_online_tests`) |
