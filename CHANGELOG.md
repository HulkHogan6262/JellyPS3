# Changelog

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
