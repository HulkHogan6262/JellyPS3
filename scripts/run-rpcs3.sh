#!/usr/bin/env bash
# Run a PS3 .self in RPCS3 with a configuration private to this repository
# (build/rpcs3), so the developer's own RPCS3 setup is never modified.
#
#   scripts/run-rpcs3.sh [-m REGEX] [-t SECONDS] [-r RENDERER] FILE.self
#
#   -m  stop as soon as this regex shows up on the TTY (otherwise run until -t)
#   -t  hard limit in seconds (default 45)
#   -r  Vulkan (default) or Null (no picture, for pure logic tests)
#   -i  interactive: no limit, stop by closing the window
#
# Exit status: 0 marker seen (or no marker asked), 1 emulator stopped or limit hit.
#
# The PS3 firmware is not distributed here: it is copied from an RPCS3 install
# that already has it (RPCS3_FIRMWARE_FROM, default ~/.config/rpcs3).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
marker='' limit=45 renderer=Vulkan interactive=0
while getopts 'm:t:r:i' o; do
  case $o in
    m) marker=$OPTARG ;; t) limit=$OPTARG ;; r) renderer=$OPTARG ;; i) interactive=1 ;;
    *) exit 2 ;;
  esac
done
shift $((OPTIND - 1))
self=$(realpath "${1:?usage: run-rpcs3.sh [options] FILE.self}")

bin=${RPCS3_BIN:-$(command -v rpcs3 || true)}
[ -n "$bin" ] || bin=$(ls -t "$HOME"/Téléchargements/rpcs3-*.AppImage "$HOME"/Downloads/rpcs3-*.AppImage 2>/dev/null | head -1 || true)
[ -x "$bin" ] || { echo "RPCS3 not found: set RPCS3_BIN" >&2; exit 2; }

base=$root/build/rpcs3${RPCS3_INSTANCE:+-$RPCS3_INSTANCE}
cfg=$base/config/rpcs3 log=$base/cache/rpcs3
mkdir -p "$cfg" "$log"
if [ ! -d "$cfg/dev_flash/sys/external" ]; then
  from=${RPCS3_FIRMWARE_FROM:-$HOME/.config/rpcs3}
  [ -d "$from/dev_flash/sys/external" ] || {
    echo "No PS3 firmware in $from: install it in RPCS3 first (File > Install Firmware)." >&2; exit 2; }
  cp -r --reflink=auto "$from"/dev_flash "$from"/dev_flash2 "$from"/dev_flash3 "$cfg/"
  cp -r "$from/config.yml" "$from/Icons" "$from/GuiConfigs" "$cfg/" 2>/dev/null || true
fi
# The first run compiles the firmware modules (cached afterwards); leave the
# developer some CPU meanwhile.
sed -i -E "/^Video:/,/^[A-Z]/s/^  Renderer: .*/  Renderer: $renderer/
  /^Audio:/,/^[A-Z]/s/^  Renderer: .*/  Renderer: ${RPCS3_AUDIO:-Null}/
  s/^  Internet enabled: .*/  Internet enabled: Connected/
  s/^  LLVM Precompilation: .*/  LLVM Precompilation: false/
  s/^  Max LLVM Compile Threads: .*/  Max LLVM Compile Threads: ${RPCS3_LLVM_THREADS:-10}/" "$cfg/config.yml"

# Unattended runs use a virtual screen instead of the developer's desktop.
xvfb=
if [ "$interactive" = 0 ] && command -v Xvfb >/dev/null; then
  fifo=$base/xvfb.fifo
  rm -f "$fifo"; mkfifo "$fifo"; exec 9<>"$fifo"; rm -f "$fifo"
  Xvfb -displayfd 9 -screen 0 1280x720x24 -nolisten tcp 2>/dev/null &
  xvfb=$!
  read -r -t 10 num <&9 || { echo "Xvfb did not start" >&2; exit 2; }
  export DISPLAY=:$num QT_QPA_PLATFORM=xcb
  unset WAYLAND_DISPLAY
fi

rm -f "$log/TTY.log" "$log/RPCS3.log"
XDG_CONFIG_HOME=$base/config XDG_CACHE_HOME=$base/cache \
  setsid "$bin" --no-gui "$self" >"$base/stdout.txt" 2>&1 &
pid=$!
stop() { kill -TERM -- "-$pid" 2>/dev/null || true; sleep 0.5; kill -KILL -- "-$pid" 2>/dev/null || true
  [ -z "$xvfb" ] || kill "$xvfb" 2>/dev/null || true; }
trap stop EXIT

if [ "$interactive" = 1 ]; then wait "$pid" || true; exit 0; fi
status=1
[ -n "$marker" ] || status=0
for ((i = 0; i < limit * 4; i++)); do
  sleep 0.25
  if [ -n "$marker" ] && grep -aqE "$marker" "$log/TTY.log" 2>/dev/null; then status=0; break; fi
  if grep -aqE 'Emulation is stopped|Booting .* failed' "$base/stdout.txt" || ! kill -0 "$pid" 2>/dev/null; then
    echo "run-rpcs3: emulation stopped early" >&2; status=1; break
  fi
done
# Optional hook, run while the emulator is still alive (e.g. a screenshot).
[ -z "${RPCS3_HOOK:-}" ] || eval "$RPCS3_HOOK" || echo "run-rpcs3: hook failed" >&2
echo "run-rpcs3: $((i / 4))s, status $status"
cat "$log/TTY.log" 2>/dev/null || true
grep -aE '^·[FU] ' "$log/RPCS3.log" 2>/dev/null | cut -c1-300 | head -20 || true
exit $status
