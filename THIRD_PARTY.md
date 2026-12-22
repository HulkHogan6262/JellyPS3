# Third-party components

| Component | Version | Licence | Use |
|---|---|---|---|
| [stb_truetype](https://github.com/nothings/stb) | 1.28, commit `21866938` | MIT or public domain | Font rasterisation |
| [stb_image](https://github.com/nothings/stb) | 2.34, commit `21866938` | MIT or public domain | JPEG decoding |
| [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic) | Fedora `google-noto-sans-fonts` 20260601 | OFL-1.1 (`assets/fonts/OFL.txt`) | Interface font |
| [PSL1GHT](https://github.com/ps3dev/PSL1GHT) | see `scripts/versions.env` | MIT | Runtime libraries linked into the PS3 program |
| newlib, libgcc, libstdc++ | from ps3toolchain | BSD-style; GPL-3.0 with GCC Runtime Library Exception | C and C++ runtime |
| [mbedTLS](https://github.com/Mbed-TLS/mbedtls) | 4.1.2 | Apache-2.0 or GPL-2.0-or-later | TLS and cryptography |
| [curl](https://curl.se) | 8.24.0 | curl licence (MIT-like), below | HTTP |
| [cJSON](https://github.com/DaveGamble/cJSON) | 1.7.19 | MIT (`third_party/cjson/LICENSE`) | JSON parsing |
| [FFmpeg](https://ffmpeg.org) | 8.1.4 | LGPL-2.1-or-later (no GPL or non-free option enabled) | Audio decoding: libavcodec, libswresample, libavutil |
| [Mozilla certificate list](https://curl.se/docs/caextract.html) | 2026-12-03 | MPL-2.0 | `cacert.pem` |

## curl

COPYRIGHT AND PERMISSION NOTICE

Copyright (c) 1996 - 2026, Daniel Stenberg, <daniel@haxx.se>, and many
contributors, see the THANKS file.

All rights reserved.

Permission to use, copy, modify, and distribute this software for any purpose
with or without fee is hereby granted, provided that the above copyright
notice and this permission notice appear in all copies.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF THIRD PARTY RIGHTS. IN
NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE
OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of a copyright holder shall not
be used in advertising or otherwise to promote the sale, use or other dealings
in this Software without prior written authorization of the copyright holder.
