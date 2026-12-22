#!/usr/bin/env bash
# Fetches, checks and compiles mbedTLS and curl into build/deps/TARGET.
#   scripts/build-deps.sh ps3|host
# Both targets use the same sources and options, so that the network code tested
# on the PC is the one that runs on the console. The toolchain is not modified.
set -euo pipefail
target=${1:?usage: build-deps.sh ps3|host}
root=$(cd "$(dirname "$0")/.." && pwd)
. "$root/scripts/versions.env"
export PS3DEV=${PS3DEV:-/usr/local/ps3dev}
export PATH=$PS3DEV/bin:$PS3DEV/ppu/bin:$PATH
case $target in
  ps3) cc=ppu-gcc ar=ppu-ar machine="-mcpu=cell -mhard-float -isystem $PS3DEV/ppu/include" ;;
  host) cc=${CC:-cc} ar=ar machine=-g ;;
  *) echo "unknown target $target" >&2; exit 2 ;;
esac
out=$root/build/deps/$target
stamp=$out/ready-$( (cat "$root"/third_party/{mbedtls,curl}/*.h "$root/scripts/versions.env" "$0"; $cc --version) | sha256sum | cut -c1-16)
[ ! -e "$stamp" ] || exit 0

src=$root/build/deps/src
work=$root/build/deps/work-$target
rm -rf "$out" "$work"
mkdir -p "$src" "$work/obj" "$out/lib" "$out/include"

unpack() {  # URL SHA256
  local file=$src/${1##*/}
  [ -e "$file" ] || { curl -fL --retry 3 -o "$file.part.$target" "$1"; mv "$file.part.$target" "$file"; }
  echo "$2  $file" | sha256sum -c -
  tar xf "$file" -C "$work"
}
unpack "$MBEDTLS_URL" "$MBEDTLS_SHA256"
unpack "$CURL_URL" "$CURL_SHA256"
m=$work/mbedtls-$MBEDTLS_VERSION
t=$m/tf-psa-crypto
c=$work/curl-$CURL_VERSION

common="$cc -std=gnu99 -O2 $machine -ffunction-sections -fdata-sections -Wall -I$root/third_party/mbedtls \
 -DMBEDTLS_USER_CONFIG_FILE='\"tls_user_config.h\"' -DTF_PSA_CRYPTO_USER_CONFIG_FILE='\"crypto_user_config.h\"'"
# Reads source files, compiles them in parallel and archives them.
build() {  # LIBRARY FLAGS
  mkdir -p "$work/obj/$1"
  CMD="$common $2" OBJ=$work/obj/$1 TOP=$work xargs -P "${JOBS:-$(nproc)}" -I{} sh -c \
    'f=${1#"$TOP"/}; eval "$CMD -c \"\$1\" -o \"\$OBJ/$(echo "${f%.c}" | tr / _).o\""' _ {}
  $ar rcs "$out/lib/lib$1.a" "$work/obj/$1"/*.o
}

ls "$m"/library/*.c "$t"/{core,platform,utilities,extras}/*.c "$t"/drivers/builtin/src/*.c |
  build mbedtls "-I$m/include -I$m/library -I$t/include -I$t/core -I$t/dispatch -I$t/platform -I$t/utilities \
 -I$t/extras -I$t/drivers/builtin/include -I$t/drivers/builtin/src -I$t/drivers/everest/include -I$t/drivers/p256-m"
cp -r "$m/include/." "$t/include/." "$t/drivers/builtin/include/." "$out/include/"

find "$c/lib" -name '*.c' |
  build curl "-DHAVE_CONFIG_H -DBUILDING_LIBCURL -I$root/third_party/curl -I$c/include -I$c/lib -isystem $out/include"
cp -r "$c/include/curl" "$out/include/"

rm -rf "$work"
touch "$stamp"
echo "mbedTLS $MBEDTLS_VERSION and curl $CURL_VERSION for $target in $out"
