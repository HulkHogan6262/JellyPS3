<p align="center"><img src="assets/images/ICON0.PNG" alt="JellyPS3"></p>

# JellyPS3

**Bring Jellyfin to your PlayStation 3.** An unofficial, open source, native Jellyfin client for
PS3 consoles with CFW or HEN, built only with free tools (PSL1GHT).

> **Early development: it can sign in to a Jellyfin server, but not browse or play anything yet.**
> Version 0.2.0 is confirmed on one PS3 with HEN. Quick Connect works there too;
> sign-in by password does not yet, a fix awaits confirmation. CFW is not tested yet.

## Status

| | |
|---|---|
| **Works** | PKG with XMB icon and background, RSX interface at 60 FPS, controller, English and French, settings kept between launches, storage self-check, rotating log, HTTPS with TLS 1.2 and 1.3 and full certificate checks, server address entry and check, Quick Connect, speed measurement |
| **Works in RPCS3, console check pending** | Sign-in by password, session kept between launches, sign-out |
| **Not started** | Libraries, search, image cache, playback, subtitles, remote control |
| **Not possible** | IPv6 with the current SDK; local decoding of HEVC, VP9, AV1 and HDR (the server will transcode) |

## Documentation

- [Building, testing, installing](docs/BUILDING.md)
- [Feasibility study](docs/FEASIBILITY.md): what the console allows, and what remains to be proven
- [Network, TLS and certificates](docs/NETWORK.md), including servers with their own certificate
- [Architecture](docs/ARCHITECTURE.md)
- [Changelog](CHANGELOG.md)

## Roadmap

1. **Foundations** (done, confirmed on a HEN console)
2. **Modern network**: HTTP, TLS 1.2 and 1.3, certificates (done, confirmed on a HEN console)
3. Sign-in, Quick Connect, sessions (password entry to be confirmed on a console)
4. Playback proof of concept: H.264 720p with AAC
5. Persistent image and metadata cache
6. Library interface
7. Player integration, progress, tracks, subtitles
8. Optimisation and first alpha

## Licence

GPL-3.0-or-later. Components and their licences: [THIRD_PARTY.md](THIRD_PARTY.md).
Not affiliated with, endorsed by or supported by Jellyfin or Sony Interactive Entertainment.
