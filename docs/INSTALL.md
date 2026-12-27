# Installing and using JellyPS3

An alpha: it was only used on one PS3 with HEN, on a wired network. Reports from other consoles are welcome.

## What you need

- A PS3 with HEN or a custom firmware (CFW). A console with the official firmware alone cannot run it.
  Only HEN was tried.
- A Jellyfin server. It was tested with 12.4; older versions may work but were not tried. Skipping intros needs
  10.10 or later and a plugin that fills in Jellyfin's media segments, such as Intro Skipper.
- A wired connection if you can: Wi-Fi was not tried.
- The right date and time on the console, or no certificate is valid.
- An HTTPS address with a valid certificate, or a server on your own network. Without encryption only local
  addresses are accepted. For your own certificate authority, see [NETWORK.md](NETWORK.md).

## Installing

1. Check the download: `sha256sum -c JellyPS3-vX.Y.Z.pkg.sha256`.
2. Copy the `.pkg` to the root of a FAT32 USB drive.
3. With HEN, enable HEN first. Then Package Manager > Install Package Files.
4. JellyPS3 is in the Game column. At its first start it asks for a language, a server and an account.

With Quick Connect, there is no password to type: the console shows a code to enter in Jellyfin, on a phone or a computer.

To update, install the new package over the old one: settings, session and cache are kept.
To remove everything, delete JellyPS3 from the Game column. Sign out before, or the console stays in the list of
devices of your server.

## Buttons

| | In the menus | During a film |
|---|---|---|
| Cross | Open, play, resume | Pause, or start the next episode when offered |
| Circle | Back | Stop, or refuse the next episode |
| Square | Refresh; on a film's page, play from the start | Skip the intro or the credits, when offered |
| Triangle | Search; on a page, add to the favourites or remove | Languages, subtitles, quality, automatic skipping |
| Arrows | Move | 10 seconds back or forward |
| L1 / R1 | | 1 minute back or forward |
| L2 / R2 | | 5 minutes back or forward |
| SELECT | In a library, sort and choose what is shown; on a page, watched or not | |
| START | Settings | |

"At random" draws a hundred films; Square draws again. A library stays sorted until JellyPS3 is left.

## Small pictures while seeking

They come from the server, which must have made them: in the dashboard, the library's settings, "Trickplay", then the
task "Generate Trickplay Images". With them, the place chosen is shown above the bar. They appear up to half a minute after the
start of the film, and take a few seconds again after a move to another part of it.

## From another device

While JellyPS3 is running and signed in, "PlayStation 3" is in the list of devices to play on ("Play on", the cast
button) of the other Jellyfin applications, and in the server's dashboard. From there: start a film or an episode, pause,
stop, move, next episode, languages and subtitles, or show a message on the television. There is no volume, and no list
of films to come: of several films only the first is played, "play next" and "add to queue" do nothing. A reverse proxy in
front of the server must let WebSockets through; everything else works without.

## What plays how

| | |
|---|---|
| H.264, 8 bits, up to 1080p, 30 pictures a second, level 4.1, 20 Mbit/s | Sent as it is. The limit can be set to 10 or 30 Mbit/s with Triangle |
| Everything else: HEVC, AV1, VP9, 10 bits, HDR, 4K, 50 or 60 pictures a second, interlaced | Converted by the server, to 1080p or 720p |
| Subtitles as text, in the Latin alphabet | Drawn by the console |
| Subtitles as pictures (Blu-ray, DVD), or in another alphabet | Drawn by the server, which then converts the film |

A conversion needs a server fast enough, and the right to do it for the account. 720p starts sooner.

## Known limits

- Never tried on a console: small pictures while seeking, CFW, Wi-Fi, picture subtitles, H.264 known to be above 10 Mbit/s, several hours in a row.
  They work in the RPCS3 emulator or in tests, which is not proof.
- Sound is stereo. 5.1 is mixed down.
- Films and series only: no music, photos, live television or books.
- No IPv6. No downloads to watch offline.
- Servers are found by themselves only on the same network; type the address otherwise.
- The session is kept **unencrypted** on the console's disk, as the system offers nothing better. Sign out before
  lending or selling the console. The password is never kept.

## When something goes wrong

- *The certificate is not valid*: check the date of the console, then that the server's certificate covers the name typed.
- *The server cannot be reached*: try the same address in a browser on the same network.
- A film stutters: lower the limit without conversion, or choose 720p, with Triangle.
- For a report: the version, the console's model, HEN or CFW and its version, what the Video tab says (START, then R1),
  and `/dev_hdd0/game/JFPS30001/USRDIR/logs/jellyps3.log`. The log holds no password or token, but it does
  hold your server's address: remove it before publishing.
