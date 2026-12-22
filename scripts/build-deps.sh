#!/usr/bin/env bash
# Fetches, checks and cross-compiles the libraries used by the PS3 build into
# build/deps/ps3. Nothing is written to the toolchain directory.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
. "$root/scripts/versions.env"
export PS3DEV=${PS3DEV:-/usr/local/ps3dev}
export PATH=$PS3DEV/bin:$PS3DEV/ppu/bin:$PATH
out=$root/build/deps/ps3
stamp=$out/mbedtls-$MBEDTLS_VERSION-$(cat "$root"/third_party/mbedtls/*.h "$0" | sha256sum | cut -c1-12)
[ ! -e "$stamp" ] || exit 0

src=$root/build/deps/src
mkdir -p "$src"
tarball=$src/mbedtls-$MBEDTLS_VERSION.tar.bz2
[ -e "$tarball" ] || { curl -fL --retry 3 -o "$tarball.part" "$MBEDTLS_URL"; mv "$tarball.part" "$tarball"; }
echo "$MBEDTLS_SHA256  $tarball" | sha256sum -c -
rm -rf "$src/mbedtls-$MBEDTLS_VERSION" "$out"
tar xf "$tarball" -C "$src"
m=$src/mbedtls-$MBEDTLS_VERSION
t=$m/tf-psa-crypto
mkdir -p "$out/obj" "$out/lib" "$out/include"

export FLAGS="-std=gnu99 -O2 -mcpu=cell -mhard-float -ffunction-sections -fdata-sections -Wall \
 -I$root/third_party/mbedtls -DMBEDTLS_USER_CONFIG_FILE='\"tls_user_config.h\"' \
 -DTF_PSA_CRYPTO_USER_CONFIG_FILE='\"crypto_user_config.h\"' \
 -I$m/include -I$m/library -I$t/include -I$t/core -I$t/dispatch -I$t/platform -I$t/utilities -I$t/extras \
 -I$t/drivers/builtin/include -I$t/drivers/builtin/src -I$t/drivers/everest/include -I$t/drivers/p256-m"
export OBJ=$out/obj
ls "$m"/library/*.c "$t"/{core,platform,utilities,extras}/*.c "$t"/drivers/builtin/src/*.c |
  xargs -P "${JOBS:-$(nproc)}" -I{} sh -c 'eval "ppu-gcc $FLAGS -c \"$1\" -o \"$OBJ/$(basename "$1" .c).o\""' _ {}
ppu-ar rcs "$out/lib/libmbedtls.a" "$out"/obj/*.o
cp -r "$m/include/." "$t/include/." "$t/drivers/builtin/include/." "$out/include/"
rm -rf "$out/obj"
touch "$stamp"
echo "mbedTLS $MBEDTLS_VERSION in $out"
