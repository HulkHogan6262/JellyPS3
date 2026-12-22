<p align="center"><img src="assets/images/ICON0.PNG" alt="JellyPS3"></p>

# JellyPS3

**Bring Jellyfin to your PlayStation 3.** An unofficial, open source, native Jellyfin client for
PS3 consoles with CFW or HEN, built only with free tools (PSL1GHT).

> **Early development: it lists the films and episodes of a Jellyfin server and plays them, without
> pause or seeking. Playback from a server is confirmed on a HEN console; its sound was fixed in 0.7.1, checked in RPCS3 only so far.**
> Version 0.2.0 is confirmed on one PS3 with HEN. So is sign-in (0.3.1). CFW is not tested yet.

## Status

| | |
|---|---|
| **Works** | PKG with XMB icon and background, RSX interface at 60 FPS, controller, English and French, settings kept between launches, storage self-check, rotating log, HTTPS with TLS 1.2 and 1.3 and full certificate checks, server address entry and check, sign-in by password or Quick Connect, session kept between launches, speed measurement |
| **Started** | Video: H.264 decoding by the console, 720p and 1080p, 117 and 64 pictures per second on a HEN console. A built-in 1080p clip plays without a dropped picture; its AAC sound is in step and without gaps. Films and episodes: a plain list, and playback from the server, which converts what the console cannot decode |
| **Not started** | Posters, search, image cache, pause and seeking, resuming, choice of tracks, subtitles, remote control |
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
3. Sign-in, Quick Connect, sessions (done, confirmed on a HEN console)
4. Playback proof of concept: H.264 720p with AAC (in progress: picture and sound confirmed on a console, and streaming too; sound of 0.7.1 to be confirmed)
5. Persistent image and metadata cache
6. Library interface
7. Player integration, progress, tracks, subtitles
8. Optimisation and first alpha

## Licence

GPL-3.0-or-later. Components and their licences: [THIRD_PARTY.md](THIRD_PARTY.md).
Not affiliated with, endorsed by or supported by Jellyfin or Sony Interactive Entertainment.
