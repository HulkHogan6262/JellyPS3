# Changelog

## 0.9.9 (unreleased)

- Control from another device: the console is in the "Play on" list of the other Jellyfin applications and can be
  driven from the dashboard. Start a film or an episode, pause, stop, move, next episode, audio, subtitles, and
  messages shown on the television.
- Favourites and watched: Triangle and SELECT on the page of a film, an episode or a series. The favourites have
  their own row on the home page.
- Libraries can be sorted by name, date added, rating, release date or at random, and show only what is not watched, the
  favourites, or a genre: SELECT in a library.
- Small pictures of the film while seeking, when the server has made them ("trickplay" in its settings).
  Tested on a PC against a real server, not on a console yet.

## 0.9.8 (2026-12-23), first alpha

The first version to be published. It was used on one PS3 with HEN, on a wired network: custom firmwares, Wi-Fi and
picture subtitles were never tried on a console. How to install it, the buttons and the known limits are in
`docs/INSTALL.md`.


- Security: a hostile server could stop the program with an oversized list or sound packet, or freeze it with a
  very long name or a crafted picture; with the home page, again at each start. All are now bounded.
- Security: the password could stay in freed memory after signing in.
- A server found on the local network cannot hide that it is not encrypted behind a long address, and the sign-in
  screen shows the address before the name.
- The package contains the licences of all its components. New installation guide, `docs/INSTALL.md`.

## 0.9.7 (unreleased)

- H.264 films up to 20 Mbit/s are played without conversion, instead of 10. Triangle during a film sets the
  limit: 10, 20 or 30.
- When the console or the network does not follow, the film goes on converted by the server, and says so.
- A playback starts as soon as two seconds are ready, instead of waiting up to three seconds more when a
  light film, or a slow server, did not fill the reserve.
- The Video tab tells how long the last playback took to start.

## 0.9.6 (unreleased)

- At the end of an episode the next one starts by itself, after ten seconds during which Cross starts it at
  once and Circle refuses. It keeps the audio and subtitle languages. After four episodes without a button
  being touched, it waits.
- Square skips the intro, the recap, the commercials or the credits, when the server knows where they are:
  Jellyfin 10.10 or later, with a plugin such as Intro Skipper. During the last credits, the next episode is
  offered; a scene after the credits is not cut.
- Triangle during a film: intros skipped without asking (off at first), next episode by itself (on).
- Each playback left about 2 KB of memory behind, through the log. Films opened and moved in twenty times
  now leave the application's own memory as it was.
- The log says how much memory is left after each playback.

## 0.9.5 (unreleased)

- A film whose server goes away waits for it, up to five minutes, and goes on from the same place. Circle
  leaves at any time. Before, a server that restarted ended the film at once.
- A connection that dies without being closed is noticed after 25 seconds instead of 60.
- An account removed or signed out from another device leads to the sign-in screen, which says so, instead
  of errors until the next start of the application.
- A page that could not be loaded because the server was away is asked for again every 15 seconds.

## 0.9.4 (unreleased)

- First launch: language, server, account, then a reminder of the buttons, instead of the settings tabs. The
  same screens come back, from the server's check, when the console is signed out.
- Jellyfin servers of the local network are found by themselves (UDP port 7359) and listed with their address.
- An address that does not answer in https says why. For a local one, connecting without encryption is
  offered as a choice, never done silently, and never when the certificate is what is wrong.

## 0.9.3 (unreleased)

- Triangle during a film: choice of the audio track and of the subtitles. The server remembers it.
- Subtitles that are text are drawn by the console, sharp, without any conversion. They are fetched while
  the film plays: finding them in a large file can take the server minutes the first time.
- Subtitles that are pictures (Blu-ray, DVD), or in an alphabet the console's font does not have, are
  drawn into the pictures by the server, which must then convert the film.
- Quality of conversions, 1080p or 720p, in the Video settings and in the same list. Films the console
  reads as they are stay whole.
- The server refused the first report of a film started at 0:00.

## 0.9.2 (unreleased)

- "Continue watching" and "Next up" show the 16:9 picture of the film or series, chosen as the web
  client does, with the title below, instead of a poster in a wide frame.
- Wide pictures are sharper at 1080p.

## 0.9.1 (unreleased)

- Pause (Cross or START), and moving in the film: left and right 10 s, L1/R1 1 min, L2/R2 5 min.
  Presses add up; the film goes there once they stop. A bar shows the place and the length.
- A started film resumes where it was left, on this console or on another client; Square plays it
  from the start.
- The server is told what is played, where, and when it is paused or stopped.
- A film whose connection is cut goes on from the same place, three times at most in a row.
- Sound well ahead of the pictures no longer blocks the start of a playback.
- The version in the XMB has two digits after the point: `make` now refuses a version it cannot show.

## 0.9.0 (unreleased)

- Home page: libraries, what was started on another device, next episodes, recent additions. The
  last one shows at once at start-up, then is refreshed.
- Each library on its own page, whatever its size: items are fetched as the selection moves.
  L1/R1 and L2/R2 move faster.
- Series by season, with the pictures, summaries and lengths of the episodes.
- Page of a film or an episode: summary, rating, genres, format, background picture.
- Search among films, series and episodes, with the console's keyboard (Triangle).
- Items already watched, started, and the number of episodes left are shown.
- The former tabs are now the settings: START opens them. The Films tab is gone.
- Not there yet: a started film plays from its beginning, and the console does not tell the server
  what it plays. Music, books, photos and live television libraries are not shown.

## 0.8.0 (unreleased)

- Films tab: posters, two rows of eight. An episode shows the poster of its series.
- Posters are kept on the console's disk, 1 GB at most by default (256 MB to 4 GB in the Storage
  tab, where the cache can also be emptied); the least recently used go first. Damaged files are
  detected and fetched again. At least 512 MB of the disk is always left free.
- The last list of films is kept too: it shows at once, then is refreshed.
- Signing out or changing server deletes the list and the posters.
- Left and right no longer change tab where they move something.

## 0.7.1 (unreleased)

- Sound of films no longer cut: a stream carries it well after its pictures, more than the player
  read ahead. Sound and pictures are now decoded by separate threads. The counter of cuts missed these.
- Sound of 5.1 films no longer saturated: the console mixes it down, with a limiter, instead of the
  server, which doubles the volume.
- An interruption of the network longer than 5 s no longer stops the playback with an error.

## 0.7.0 (unreleased)

- Films tab: films and episodes of the server, 100 at a time, and their playback. The server sends
  H.264 and AAC as they are when the console can decode them, and converts the rest to at most 1080p,
  30 pictures per second and 10 Mbit/s. Circle stops, and tells the server to stop converting.
- 16 MB of reserve against slow moments of the network; playback pauses to refill it.
- Not there yet: pause, seeking, resuming, subtitles, choice of tracks, progress sent to the server.
- The "Project status" tab is gone: the README holds it.

## 0.6.0 (unreleased)

- Sound for the built-in clip: AAC decoded by FFmpeg 8.1, pictures synchronised with what is heard.
  AC3, E-AC3, MP3 and FLAC decoders are included but not used yet.

## 0.5.0 (unreleased)

- Video tab: Square plays a built-in 1080p clip full screen, paced by its time stamps, and counts
  dropped pictures. No sound, and nothing from the server yet.
- MPEG transport stream reader, the format Jellyfin sends when it converts a video.

## 0.4.0 (unreleased)

- Video tab: decodes two clips, 720p and 1080p, with the console's H.264 decoder, compares every
  picture with a reference and measures speed and memory. No playback yet.

## 0.3.1 (unreleased)

- User name and password: open the console's keyboard with the settings Movian uses, after a report
  that Square did nothing on a HEN console. Confirmed on that console.
- A keyboard that cannot open is now reported on screen with its error code.

## 0.3.0 (unreleased)

- Account tab: sign-in with Quick Connect or a user name and password, session restored at
  start-up, sign-out. Tested with Jellyfin 12.4.
- The password is never stored. The session token is, in `config/session.cfg`, for one server only.
- Speed measurement: download from the server and decryption by the console.
- ChaCha20-Poly1305 is now offered before AES, which is much slower without AES instructions.

Still no library or playback.

## 0.2.0 (unreleased)

- HTTPS with TLS 1.2 and 1.3 (curl 8.24, mbedTLS 4.1) and Mozilla's certificate authorities.
- Optional certificate authority of your own, in `config/ca.pem`.
- Network tab: connection state, server address typed with the console's keyboard, server check.

Still no sign-in, library or playback.

## 0.1.0 (unreleased)

First foundation. No network, no Jellyfin, no playback.

- Installable package with original icon and background.
- RSX interface at the console's output resolution, English and French.
- Controller support with key repeat and stick navigation.
- Settings that survive power cuts, storage self-check, rotating log.
- mbedTLS 4.1 verified on the PS3 target (tests only, not linked into the application).
