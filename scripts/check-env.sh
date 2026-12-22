#!/usr/bin/env bash
# Reports what this Fedora machine lacks to build JellyPS3. Installs nothing.
PS3DEV=${PS3DEV:-/usr/local/ps3dev}
missing=()
need() { command -v "$1" >/dev/null || missing+=("$2"); }
need g++ gcc-c++; need make make; need curl curl; need sha256sum coreutils; need awk gawk
need bzip2 bzip2; need xz xz; need python3 python3; need openssl openssl
status=0
if [ ${#missing[@]} -gt 0 ]; then
  echo "missing:   sudo dnf install ${missing[*]}"; status=1
fi
if [ -x "$PS3DEV/ppu/bin/ppu-g++" ]; then
  echo "toolchain: $("$PS3DEV/ppu/bin/ppu-g++" --version | head -1) in $PS3DEV"
  for t in fself make_self_npdrm sprxlinker sfo pkg package_finalize rsx-cgc bin2s; do
    if [ ! -x "$PS3DEV/bin/$t" ]; then echo "missing:   $PS3DEV/bin/$t"; status=1
    # ldd reports a missing library on stdout and a too old glibc on stderr.
    elif why=$(ldd "$PS3DEV/bin/$t" 2>&1 | grep -oE "[^ \`']+('| =>) not found" | sort -u | xargs -d '\n') && [ -n "$why" ]; then
      echo "unusable:  $t ($why); use the container build"; status=1
    fi
  done
else
  echo "missing:   PS3 toolchain. scripts/fetch-toolchain.sh DIR, or use the container build"; status=1
fi
echo "optional:  SDL2 $(pkg-config --modversion sdl2 2>/dev/null || echo 'absent (sdl2-compat-devel): no desktop window')"
echo "optional:  RPCS3 ${RPCS3_BIN:-$(command -v rpcs3 || echo 'not in PATH: set RPCS3_BIN')}"
command -v Xvfb >/dev/null || echo "optional:  Xvfb absent (xorg-x11-server-Xvfb): RPCS3 tests open a window"
[ $status = 0 ] && echo "ready"
exit $status
