#!/usr/bin/env bash
# Fetches, checks and compiles FFmpeg's audio decoders into build/deps/ffmpeg-TARGET.
#   scripts/build-ffmpeg.sh ps3|host
# LGPL parts only. The toolchain is not modified.
set -euo pipefail
target=${1:?usage: build-ffmpeg.sh ps3|host}
root=$(cd "$(dirname "$0")/.." && pwd)
. "$root/scripts/versions.env"
export PS3DEV=${PS3DEV:-/usr/local/ps3dev}
export PATH=$PS3DEV/bin:$PS3DEV/ppu/bin:$PATH
case $target in
  # newlib's assert.h predates static_assert. No threads: only the player's thread uses it.
  ps3) cc=ppu-gcc
       options=(--enable-cross-compile --cross-prefix=ppu- --arch=ppc64 --cpu=cell --target-os=none
         --enable-altivec --disable-vsx --disable-power8
         --extra-cflags="-mcpu=cell -mhard-float -ffunction-sections -fdata-sections -isystem $PS3DEV/ppu/include -D_GNU_SOURCE -Dstatic_assert=_Static_assert"
         --extra-ldflags="-mhard-float -L$PS3DEV/ppu/lib" --extra-libs="-lrt -llv2 -lm") ;;
  host) cc=${CC:-cc}; options=(--cc="$cc" --disable-asm --enable-pic) ;;
  *) echo "unknown target $target" >&2; exit 2 ;;
esac
out=$root/build/deps/ffmpeg-$target
stamp=$out/ready-$( (grep ^FFMPEG "$root/scripts/versions.env"; cat "$0"; $cc --version) | sha256sum | cut -c1-16)
[ ! -e "$stamp" ] || exit 0

src=$root/build/deps/src
work=$root/build/deps/work-ffmpeg-$target
rm -rf "$out" "$work"
mkdir -p "$src" "$work/build"
file=$src/${FFMPEG_URL##*/}
[ -e "$file" ] || { curl -fL --retry 3 -o "$file.part.$target" "$FFMPEG_URL"; mv "$file.part.$target" "$file"; }
echo "$FFMPEG_SHA256  $file" | sha256sum -c -
tar xf "$file" -C "$work"
cd "$work/build"
"../ffmpeg-$FFMPEG_VERSION/configure" --prefix="$out" --disable-everything --disable-autodetect \
  --disable-programs --disable-doc --disable-network --disable-avdevice --disable-avfilter \
  --disable-swscale --disable-avformat --disable-pthreads --disable-debug --disable-runtime-cpudetect \
  --enable-decoder=aac,ac3,eac3,mp3float,flac --enable-swresample "${options[@]}" > configure.log 2>&1 ||
  { tail -20 configure.log ffbuild/config.log; exit 1; }
# Not the caller's make flags: a job server from another make would be inherited.
env -u MAKEFLAGS -u MFLAGS make -j "${JOBS:-$(nproc)}" > make.log 2>&1 || { grep -iE "error" make.log | head -20; exit 1; }
env -u MAKEFLAGS -u MFLAGS make install > /dev/null 2>&1
cd "$root"
rm -rf "$work"
touch "$stamp"
echo "FFmpeg $FFMPEG_VERSION (audio) for $target in $out"
