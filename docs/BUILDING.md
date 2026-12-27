# Building and testing

## Fedora

```sh
scripts/check-env.sh                      # lists what is missing, installs nothing
scripts/fetch-toolchain.sh ~/ps3dev       # only if you have no toolchain
export PS3DEV=~/ps3dev PSL1GHT=~/ps3dev   # default: /usr/local/ps3dev
make pkg
```

The published toolchain needs glibc 2.43 or later and OpenSSL 3. Where they are missing,
`check-env.sh` reports the tools as unusable: use the container.

## Container

```sh
podman build -t jellyps3-build .
podman run --rm -v "$PWD:/src:Z" jellyps3-build make pkg
```

The pinned toolchain uses ppu-gcc 13.2. An older installation may have 7.2; both work, but they
produce different programs. Releases come from the container.

Inputs are pinned with checksums in `scripts/versions.env`. The package itself differs at
each build because the signing tool draws its keys from the clock; compare
`build/ps3/JellyPS3.sprx.elf`, the executable before signing, between builds by the same toolchain.

## Tests

| Command | What it does |
|---|---|
| `make test` | Unit tests on the PC with ASan and UBSan |
| `make test-ps3` | The same tests as a PS3 program in RPCS3: big-endian, LV2 file system |
| `make test-net`, `make test-net-ps3` | HTTP and TLS client against local servers with good and bad certificates |
| `make test-online`, `make test-online-ps3` | Same client against public servers; needs Internet access |
| `make test-api`, `make test-api-ps3` | Sign-in, orders from another device, lists, search, streaming and the interface itself against a real Jellyfin server in a throwaway Podman container |
| `make test-all` | All of these, on a PC and in RPCS3, and the start of the packaged program. **Run it before a release**; GitHub only runs the first and third |
| `make test-tls-ps3` | mbedTLS known-answer tests as a PS3 program |
| `make desktop && build/desktop/jellyps3` | The interface in a window. Arrows, Q/W = L1/R1, T = Triangle, Enter = Cross |
| `build/desktop/jellyps3 --screenshot out.ppm --tab 1 --lang fr --size 1920x1080` | One picture |
| `build/desktop/jellyps3 --server https://...` | Sets the server and checks it; also works with `--screenshot` |
| `JELLYPS3_DATA=dir JELLYPS3_APP=session tests/jellyfin/run.py dir -- build/desktop/jellyps3 --screenshot out.ppm --press ".dx."` | The interface signed in to a test server, after these keys (see `main.cpp`) |
| `make run-rpcs3` | The installed application in RPCS3 |

RPCS3 runs use a private configuration in `build/rpcs3`. The firmware is copied from
`~/.config/rpcs3`, where you must have installed it. Set `RPCS3_BIN` if it is not found.
The first run of each program compiles it, and the firmware modules, and takes longer. Sound is off
unless `RPCS3_AUDIO=Cubeb`. `RPCS3_INSTANCE=name` uses a separate copy, to run several at once.

To drive it: `RPCS3_HOOK='sleep 2; scripts/rpcs3-keys.py e shot:build/a.png' scripts/run-rpcs3.sh -m 'I ready' <EBOOT.BIN>`.

**A test passing in RPCS3 is not proof for a console.** See the checklist in
[FEASIBILITY.md](FEASIBILITY.md).

## On the console (CFW or HEN)

Copy `build/JellyPS3-vX.Y.Z.pkg` to a FAT32 USB drive, then Package Manager > Install Package
Files. With HEN, enable HEN first. The log is
`/dev_hdd0/game/JFPS30001/USRDIR/logs/jellyps3.log`.

## Updating mbedTLS and curl

The clips in `assets/video` are original and made by `scripts/gen-video.sh` (ffmpeg with x264). If you
regenerate them, copy the printed checksums to `src/player/video_test.cpp`.

Change versions and checksums in `scripts/versions.env`, then run `make test-net test-net-ps3
test-tls-ps3`. For mbedTLS stay on an LTS branch. Certificates: [NETWORK.md](NETWORK.md).
