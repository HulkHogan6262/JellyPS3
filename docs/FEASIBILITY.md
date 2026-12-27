# Technical feasibility

State of knowledge on 2026-12-22. Each statement says how it is known:
**[run]** executed as a PS3 program in RPCS3 0.0.44 with firmware 4.93,
**[built]** compiled and linked with ppu-gcc, **[source]** read in the source
code, **[open]** still to be proven, **[console]** confirmed on a physical PS3.

Console results so far come from one machine with HEN, on a wired network (2026-12-22).
CFW, Wi-Fi and other models are not tested.

## Verdict

| Area | Verdict | Basis |
|---|---|---|
| Native UI on the RSX | Feasible, 60 FPS | [console] |
| Persistent storage in the title's directory | Feasible | [console] |
| Secure random source | Available: `sysGetRandomNumber` | [console] |
| TLS 1.2 and 1.3, HTTP | Works; fast enough for video with ChaCha20 only | [console] |
| H.264 decoding by the system library (`cellVdec`, on SPUs) | Works at 720p and 1080p, fast enough for both | [console] |
| MPEG-2 decoding | Same library, used by Movian | [source] |
| AAC decoding | Software, FFmpeg 8.1 with AltiVec; fast enough beside 1080p | [console] |
| AC3, E-AC3, MP3, FLAC decoding | Compiled in, not tried yet | [built] |
| HEVC, VP9, AV1, HDR | Not on this hardware: server transcoding | [source] |
| IPv6 | Not with PSL1GHT's socket API | [source] |

## Memory

A process gets 209 MB of main memory, not 256: the system keeps the rest. The RSX
exposes 234 MB of its 256. JellyPS3 0.1.0 uses 9.6 MB and 13.5 MB of them at 720p. [run]

## Video decoder

Memory taken by the H.264 decoder, as reported by the library in RPCS3: 32 MB at level 3.1 (720p),
55 MB at level 4.1 (1080p), which leaves about 135 MB beside the interface. [run]

- Limits taken from Movian: level 4.2, 8 bits, and at 1080p at most 4 reference pictures. Anything
  else must be transcoded by the server. [source]
- Speed on the HEN console: 117 pictures/s at 720p (4 Mbit/s), 64 at 1080p (10 Mbit/s), copy to main
  memory included, nothing else running. [console]
- Every picture is bit-exact. [console]
- The 1080p clip of version 0.5.0 plays on screen without a dropped picture. [console]
- PSL1GHT declares `pic_order_count` in `vdecH264Info` with the wrong size: every later member is
  shifted. Only width and height are read; time stamps give the display order.

## TLS

**Choice: mbedTLS 4.1 LTS**, linked statically, configured as a client only.

- Compiles with ppu-gcc 7.2 and 13.2 without a patch: 110 files, no warning. The
  library adds about 440 KB of code. [built]
- AES, AES-GCM, ChaCha20-Poly1305, SHA-2, elliptic curves and RSA pass mbedTLS's
  known-answer tests on big-endian PowerPC; TLS 1.2 and TLS 1.3 client contexts
  can be created. `make test-tls-ps3` repeats this. [run]
- Entropy and time are supplied through official hooks (`src/tls`). If the system
  cannot supply entropy the operation fails; there is no weaker fallback.
- 4.1 is supported until March 2029, 3.6 only until March 2027. ps3libraries ships
  2.28, which is no longer maintained and has no complete TLS 1.3.
- Licence: Apache-2.0 or GPL-2.0-or-later, compatible with GPL-3.0.

Others: OpenSSL is much larger and expects a POSIX system; wolfSSL is GPL and would
work, without an advantage here; the firmware's own `libssl` is what we must avoid.

- Handshakes in TLS 1.2 and 1.3 with local servers and public ones, including a Jellyfin
  server; expired, untrusted, misnamed and weak certificates are refused, as is TLS 1.0. [run]

- On the console, TLS 1.3 to a server behind Cloudflare: about 250 ms for the first request
  (name, TCP, handshake), 40 ms for the next ones on the same connection. [console]

- Decryption on the console: ChaCha20-Poly1305 43.6 MB/s, AES-128-GCM and AES-256-GCM 1.7 MB/s.
  Download through Cloudflare: 4.7 MB/s, about 39 Mbit/s. [console]

A 10 Mbit/s video over ChaCha20 costs about 3 % of the PPU's time; over AES-GCM, about 70 %.
Playback over HTTPS is therefore feasible only when the server accepts ChaCha20.

**HTTP:** libcurl 8.24 builds unmodified with a hand-written `curl_config.h`. PSL1GHT needs two
adaptations, both in that file: non-blocking sockets through `SO_NBIO`, and `poll` instead of
`select`, because its descriptors carry bit 30. Details: [NETWORK.md](NETWORK.md). [run]

**IPv6:** PSL1GHT defines `AF_INET6` but neither `sockaddr_in6` nor `getaddrinfo`; name
resolution is `gethostbyname`, IPv4 only. Alternative: servers reachable through IPv4,
which reverse proxies and Cloudflare provide.

## Video

`codec/vdec.h` gives access to the firmware's decoder, which runs on the SPUs: H.264 and
MPEG-2, output in YUV420 or RGBA. Movian uses the same library on the PS3
(`src/arch/ps3/ps3_vdec.c`): [source]

- H.264 opened at level 4.2 with 4 SPUs; High 10 and above refused.
- MPEG-2 Main Profile at High Level with 1 SPU.
- The decoder's memory is asked from the system with `vdecQueryAttr` and rounded to
  1 MB; at 1080p it is a large part of the 209 MB, to be measured.

So 1080p H.264 is realistic in hardware; the work is around it: demuxing, audio, sync,
buffers, YUV conversion on the RSX.

**Direction:** FFmpeg reduced to demuxers and audio decoders + `vdec` for video + our own
player. Movian as a whole is not reusable (last commit 2021, its own UI, network and
object system), but it is GPL-3.0 and is the reference for `vdec` and audio output.
First target: Jellyfin transcoding to H.264/AAC in MPEG-TS, then Direct Play as formats
are verified.

## Storage

- Only the package installer can create `/dev_hdd0/game/<ID>`; `mkdir` there returns
  `EACCES`. JellyPS3 must therefore be installed from its PKG before anything can be
  saved, including for builds sent with ps3load. [run]
- `rename` may refuse to overwrite on LV2: `write_file_atomic` handles both cases and
  recovers after a cut at any step. [run]
- RPCS3 does not reproduce the speed of a console disk. The Storage tab measures it. [open]
- Installing a newer PKG keeps `USRDIR/config`. [console]

## To check on a physical console, in order

Done on the HEN console: 1 to 9. Repeat on CFW and with each release.

1. The PKG installs and starts from the XMB (CFW, then HEN).
2. Picture at 720p, 1080p and 576p; text sharp, nothing outside the visible area.
3. Every button and stick in the Controller tab; unplugging and reconnecting.
4. Storage tab: all green; note both speeds.
5. The launch counter grows after a full power cycle.
6. PS button, then Quit: return to the XMB without freezing.
7. Installing the PKG again keeps the counter and the language.
8. Network tab: Square opens the console's keyboard; type your server's address; the answer,
   the TLS version and the response time appear. Try it over Wi-Fi and over cable.
9. Cancel the keyboard, then open it again.

Version 0.3.0: 10 and 13 done on the HEN console; 11 works since 0.3.1; the user
reports that 0.3.1 works, without detailing 12.

10. Account tab: Cross shows a Quick Connect code; enter it on another device; your name appears.
11. SELECT signs out; Square signs in with name and password; the password is hidden while typed.
12. Quit and start again: still signed in.
13. Cross measures the speeds: note the four values.

Version 0.4.0, done on the HEN console:

14. Video tab, Cross: note every value for 720p and 1080p, and whether the interface stays fluid.

Version 0.5.0, done on the HEN console, no picture dropped:

15. Video tab, Square: the 1080p clip plays for 20 s (it jumps back every 2 s, that is the clip);
    movement regular, colours clean, no tearing. Note the pictures shown (480 at most) and dropped.

Version 0.6.0, done on the HEN console, in step and without gaps:

16. Video tab, Square: a steady tone, and a beep at the same time as the white flash, each second.
    A very short click when the clip starts again is expected. Note the three counters.

Version 0.7.0, playback works on the HEN console, with cut and saturated sound:

17. Films tab: the list appears; up, down, L2 and R2 move in it. Accents are displayed.
18. Cross plays an H.264 film for a few minutes: note the time before the first picture, then the
    counters after Circle. The list answers again at once.
19. The same with a HEVC film, and with an episode.

Version 0.7.1, done on the HEN console:

20. The same films as in 17 to 19: sound without cuts or saturation, and no picture dropped by the
    decoding of 5.1.

Version 0.8.0, no details reported (21 and 22 now apply to the home page and the libraries):

21. Films tab: posters appear, accents and long titles are right; moving with the four directions
    stays fluid. Note roughly how long a full screen of posters takes the first time.
22. Quit, start again: list and posters appear at once.
23. Storage tab: the size of the cache; left and right change its limit; Square empties it.
24. Start a film while posters are still arriving: no delay, no cut.

Version 0.9.0, reported as perfect and quick to load on the HEN console, without details by item:

25. Home page: libraries, "Continue watching", recent additions. Moving is fluid; note anything slow.
    After a restart it shows at once.
26. A library: hold Down, then L2/R2 across it; posters follow. Note how long the first screen takes.
27. A series: seasons with left and right, episodes with their pictures; Cross plays, Square opens the page.
28. The page of a film: summary, background picture. Cross plays, Circle comes back to the same page.
29. Triangle: the keyboard opens; search a title with an accent.
30. START opens the settings; Circle comes back.
31. On a 1080p television: texts and posters are sharp, nothing touches the edges.
32. During a film: no thin horizontal streaks around what moves. One was seen in RPCS3, in about one
    capture out of ten; stale pages of its texture cache are the likely cause, the player being unchanged.

Version 0.9.1, reported as perfect on the HEN console, without details by item. Converted films take a
little while to start again after a move: the server is slow. 37 was confirmed with 0.9.2:

33. During a film, Cross: picture and sound stop at once; Cross again: both go on in step.
34. Right a few times, then R1: the bar moves, the film follows. Note how long it takes to start again,
    with an H.264 film and with a HEVC one.
35. Circle in the middle, then the page of the film: "Resume at" the right place, here and in another
    Jellyfin client. Square plays from the start.
36. A pause of more than five minutes, then Cross: the film goes on, if need be after a short wait.
37. A film watched to its end is marked as watched and leaves "Continue watching".

Version 0.9.2, not done yet:

38. Home page: "Continue watching" and "Next up" show wide pictures, sharp, with the title below.

Version 0.9.3, reported as good on the HEN console, without details by item. Not done: 41, picture subtitles:

39. During a film, Triangle: the languages of the film. Another audio track: the film goes on from the
    same place in that language.
40. Text subtitles (SUBRIP, ASS): note how long they take to appear the first time, then whether they are in
    step, also after a move. The film must not stop meanwhile.
41. Picture subtitles (PGSSUB, DVDSUB): the film starts again with them. Since then checked in RPCS3 with
    made-up PGS and DVDSUB: they are in the decoded pictures at the right times, also after a jump. Not on a console.
42. A converted film in 1080p, then in 720p: note how long each takes to start.

Version 0.9.4 on the HEN console: 45 and 47 confirmed. 43: the screens work, but the server was not found by
itself, as expected since it is in its own VLAN; discovery on a console therefore remains to be proven.
44 not tried, 46 not reported. To see the first launch again, sign out and delete `config/settings.cfg`
and `config/session.cfg` in USRDIR by FTP, the application being closed:

43. First launch: language, then "Your server". Note whether your server is found by itself: the broadcast was
    only checked in RPCS3, whose network is the PC's.
44. A wrong address: the reason is shown, and the address can be changed.
45. Quick Connect with the code, up to "All set", then the home page.
46. Settings, Account, sign out, then Circle: the sign-in screen comes back without asking for the server.
47. Network cable unplugged at the first launch: the screen says that the console is not connected.

Version 0.9.5 on the HEN console: 48 and 50 confirmed, without a measured time. 49 cannot be tried there: a
server that restarts was only simulated in RPCS3. 51 not done yet:

48. During a film, unplug the network cable: the film goes on for what was received, then says that it is
    trying again. Plug it back within five minutes: it goes on from the same place. Note how long it takes.
49. During a film, restart the Jellyfin server: same thing.
50. In Jellyfin's dashboard, remove the console from the devices, then open a library: the sign-in screen, with
    the reason.
51. A film of two hours, or a pause of more than one, without anything odd.
52. In RPCS3, the system video decoder keeps 16 KB, the stack of its thread, each time it is opened. To know whether
    a console does too: compare two "left to the process" lines of the log, several playbacks apart.

A full disk was tried on the PC, on a file system of 1 MB: the settings file stays whole, the failure is in the
log, and saving works again once there is room. Not tried on a console.

Version 0.9.6, reported as good on the HEN console, without details by item. The test server has no plugin: its marks come from the test itself, in the format
of the server's own description. Only a real server with Intro Skipper proves 53 and 54:

53. An episode with an intro known to the server: "Skip the intro" appears, Square goes to its end. Note how long
    the film takes to go on.
54. The credits: the next episode is offered, starts after ten seconds, and the one before is marked as watched.
55. An episode without marks, up to its end: the next one is offered on a page of its own.
56. Triangle, "Skip intros by itself": the next intro is left out without a button.

Version 0.9.7: playback without conversion reported as working on the HEN console, with a time to
start of 1.7 s through Cloudflare. The bit rate is only known to be under 20 Mbit/s and the dropped pictures were not
given, so 57 to 59 stay open. In RPCS3 a film of 16 Mbit/s plays without a dropped picture; it proves nothing
about the speed of a console's decoder:

57. An H.264 1080p film between 10 and 20 Mbit/s, a few minutes: then the Video tab, for the pictures dropped, the
    waits and the start.
58. The same with the limit at 30 and a film above 20, if there is one.
59. The time to start of a converted film, in the Video tab.

Version 0.9.8 (limits on what a server sends, sound decoded frame by frame): reported as good on the HEN console, without
details by item. Picture subtitles were not mentioned, so 41 stays open.

Version 0.9.9, control from another device: reported as working on the HEN console, without details by item.

Favourites, sorting and small pictures were added to 0.9.9 afterwards. The first two were tried on the HEN console
and nothing wrong was reported, without details by item. The small pictures could not be tried, so 62 and 63 stay open:

60. Triangle then SELECT on a film's page: the heart and the mark appear at once, and in Jellyfin's web page after a refresh. The film
    is in the "Favourites" row of the home page.
61. SELECT in a library: each order, then a genre, then "Unwatched only"; back, and in again: still sorted.
62. A film the server has small pictures for: wait thirty seconds, hold Right. The picture follows the place. In the log,
    the line "small pictures: decoded" tells how long the console took.
63. The same film without touching anything for its first minute, then the Video tab: no more pictures dropped than before.
