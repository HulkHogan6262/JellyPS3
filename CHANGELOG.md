# Changelog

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
