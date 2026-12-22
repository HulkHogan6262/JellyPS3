# JellyPS3

Native Jellyfin client for PS3 (CFW/HEN), C++14 with PSL1GHT. Status and limits: `README.md`,
`docs/FEASIBILITY.md`. Design: `docs/ARCHITECTURE.md`.

## Commands

- `make` / `make pkg`: PS3 executable / package. `make desktop`: Linux build.
- `make test` (PC, sanitizers), `make test-ps3` and `make test-tls-ps3` (RPCS3, about 10 s each).
- `make test-net` and `make test-net-ps3`: HTTP/TLS client against local servers. Run both after any
  change in `src/network`, `src/tls` or `third_party`.
- UI change: `build/desktop/jellyps3 --screenshot x.ppm --tab N --lang fr` (`--press KEYS` to move), then compare with a
  screenshot from RPCS3 (`docs/BUILDING.md`).

Run `make test` and `make test-ps3` before committing. The version lives in `Makefile`.

## Rules

- Never weaken TLS: no disabled certificate check, no PRNG fallback, nothing below TLS 1.2.
- Never log passwords, tokens or query strings. Tokens must not follow a redirect to another host.
- Never present a stub as a feature. A codec is "supported" only once played on a console.
- "Works in RPCS3" and "works on a PS3" are different statements: always say which.
- No file, key or header from Sony's SDK or firmware in the repository.
- Do not write to the toolchain directory; dependencies go to `build/deps`.
- Secrets go in the `Authorization` header only: it is the one dropped on a redirect to another host.
- Pin every download with a checksum in `scripts/versions.env`.

## Traps

- Big-endian: use `utils/endian.h`, never cast a byte buffer to an integer pointer.
- 209 MB of usable main memory, 234 MB of video memory. Buffers are bounded.
- No disk or network access on the main thread after `App::start`: use a `JobQueue`.
- All network code runs on the network thread: mbedTLS and `gethostbyname` are not thread-safe here.
- Sockets carry bit 30: never use `select` or `FD_SET`. Only `poll`.
- `/dev_hdd0/game/<ID>` cannot be created by the program, only by installing the PKG.
- `rename` may not overwrite: use `write_file_atomic` / `recover_file`.
- PSL1GHT declares some `void` system calls as `s32` (`gcmGetConfiguration`): check before
  testing a result.
- `config.yml` of RPCS3: `Renderer: Null` without quotes is ignored, and the tests are then heard.
- RPCS3 opens the system keyboard with any settings; a console may refuse them: see `osk.cpp`.
- `ioPadGetData` returns `len == 0` when nothing changed; keep the previous state.
- Keep the render target `A8R8G8B8` (see `rsx_renderer.cpp`).
- Memory read by the RSX (posters, pictures) must not be rewritten for 3 frames after its last use.
- stdout is fully buffered on the console: `fflush` after `printf`.

## Style

Comments explain constraints, not what the line does. Portable code includes only
`platform/platform.h` for system services. New interface text goes in `src/ui/i18n.h`, both languages.
