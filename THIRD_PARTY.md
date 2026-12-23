# Third-party components

The full texts are in `licenses/`, here and in the installed package (`USRDIR/licenses/`). The exact sources of what
is linked into the program are pinned in `scripts/versions.env`, with the scripts that build them.

| Component | Version | Licence | Use |
|---|---|---|---|
| [stb_truetype](https://github.com/nothings/stb) | 1.28, commit `21866938` | MIT or public domain | Font rasterisation |
| [stb_image](https://github.com/nothings/stb) | 2.34, commit `21866938` | MIT or public domain | JPEG decoding |
| [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic) | Fedora `google-noto-sans-fonts` 20260601 | OFL-1.1 | Interface font |
| [PSL1GHT](https://github.com/ps3dev/PSL1GHT) | see `scripts/versions.env` | MIT | Runtime libraries linked into the PS3 program |
| newlib, libgcc, libstdc++ | from ps3toolchain | BSD-style; GPL-3.0 with GCC Runtime Library Exception | C and C++ runtime |
| [mbedTLS](https://github.com/Mbed-TLS/mbedtls) | 4.1.2 | Apache-2.0 or GPL-2.0-or-later | TLS and cryptography |
| [curl](https://curl.se) | 8.24.0 | curl licence (MIT-like) | HTTP |
| [cJSON](https://github.com/DaveGamble/cJSON) | 1.7.19 | MIT | JSON parsing |
| [FFmpeg](https://ffmpeg.org) | 8.1.4 | LGPL-2.1-or-later (no GPL or non-free option enabled) | Audio decoding: libavcodec, libswresample, libavutil |
| [Mozilla certificate list](https://curl.se/docs/caextract.html) | 2026-12-03 | MPL-2.0 | `cacert.pem` |

The whole program is distributed under GPL-3.0-or-later (`LICENSE`), with which all of these are compatible: mbedTLS is
used under Apache-2.0, FFmpeg under LGPL-2.1-or-later. The certificate list is a separate file, under
[MPL-2.0](https://mozilla.org/MPL/2.0/), unmodified.
