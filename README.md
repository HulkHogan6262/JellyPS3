<p align="center"><img src="assets/images/ICON0.PNG" alt="JellyPS3"></p>

# JellyPS3

**Bring Jellyfin to your PlayStation 3.** An unofficial, open source, native Jellyfin client for
PS3 consoles with CFW or HEN, built only with free tools (PSL1GHT).

> **Early development: it browses the films and series of a Jellyfin server and plays them.
> Version 0.9.9 is confirmed on one PS3 with HEN, except picture subtitles (Blu-ray, DVD), seen
> in RPCS3 with made-up ones only, and finding local servers, never seen to work there. CFW is not tested yet.**

## Status

| | |
|---|---|
| **Works** | PKG with XMB icon and background, RSX interface at 60 FPS, controller, English and French, settings kept between launches, storage self-check, rotating log, HTTPS with TLS 1.2 and 1.3 and full certificate checks, local servers found by themselves (seen in RPCS3 only), server address entry and check, sign-in by password or Quick Connect, session kept between launches, speed measurement |
| **Started** | Video: H.264 decoding by the console, 720p and 1080p, 117 and 64 pictures per second on a HEN console. A built-in 1080p clip plays without a dropped picture; its AAC sound is in step and without gaps. Films and episodes play from the server, which converts what the console cannot decode. Interface: home page, libraries, series by season, page of a film, search, posters kept on the disk. Pause, seeking, resuming, position shared with the other Jellyfin clients. Choice of audio track, subtitles, 720p conversions. Next episode by itself, intros and credits skipped with the marks of a server plugin. Favourites, watched or not, sorted and filtered libraries, small pictures while seeking (these tested on a PC only). Control from other Jellyfin applications and from the dashboard |
| **Not possible** | IPv6 with the current SDK; local decoding of HEVC, VP9, AV1 and HDR (the server will transcode) |

## Documentation

- [Installing and using it](docs/INSTALL.md), with the known limits
- [Building, testing, installing](docs/BUILDING.md)
- [Feasibility study](docs/FEASIBILITY.md): what the console allows, and what remains to be proven
- [Network, TLS and certificates](docs/NETWORK.md), including servers with their own certificate
- [Architecture](docs/ARCHITECTURE.md)
- [Changelog](CHANGELOG.md)

## Roadmap

1. **Foundations** (done, confirmed on a HEN console)
2. **Modern network**: HTTP, TLS 1.2 and 1.3, certificates (done, confirmed on a HEN console)
3. Sign-in, Quick Connect, sessions (done, confirmed on a HEN console)
4. Playback proof of concept: H.264 with AAC, from the server (done, confirmed on a HEN console)
5. Persistent image and metadata cache (done, confirmed on a HEN console)
6. Interface: home, libraries, series, film page, search (done, confirmed on a HEN console)
7. Player integration: pause, seeking, resuming, progress (done, confirmed on a HEN console); tracks and subtitles (done, confirmed on a HEN console except picture subtitles)
8. Optimisation and first alpha

## Licence

GPL-3.0-or-later. Components and their licences: [THIRD_PARTY.md](THIRD_PARTY.md).
Not affiliated with, endorsed by or supported by Jellyfin or Sony Interactive Entertainment.
