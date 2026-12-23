#!/usr/bin/env bash
# Every test there is, to run before a release: make test-all. About five minutes. Needs what docs/BUILDING.md
# says: RPCS3 with its firmware, podman, and Internet access. It proves nothing about a console.
set -uo pipefail
cd "$(dirname "$0")/.."
logs=build/test-all
rm -rf "$logs" && mkdir -p "$logs"
[ -z "$(git status --porcelain)" ] || echo "note: some changes are not committed"
echo "testing $(git describe --always --dirty), $(sed -n 's/^VERSION *:= *//p' Makefile)"

# Everything is built first: the tests below run at the same time and must not build the same files.
make -j"${JOBS:-$(($(nproc) * 3 / 4))}" pkg desktop build/test/run-{tests,net-tests,api-tests,probe} \
  build/ps3/{JellyPS3,tests,net-tests,api-tests,probe,tls-selftest}.self > "$logs/build.log" 2>&1 ||
  { grep -i "error" "$logs/build.log" | head -20; echo "FAILED build"; exit 1; }
grep "warning:" "$logs/build.log"

run() {  # name, command...
  local name=$1 start=$SECONDS
  shift
  if "$@" > "$logs/$name.log" 2>&1; then echo "ok     $name ($((SECONDS - start)) s)"
  else echo "FAILED $name ($((SECONDS - start)) s), see $logs/$name.log"; touch "$logs/failed"; fi
}
# The program of the package, as installed, until its interface is ready.
starts() {
  export RPCS3_INSTANCE=app
  scripts/install-rpcs3.sh JFPS30001 &&
    scripts/run-rpcs3.sh -t 100 -m 'I ready' build/rpcs3-app/config/rpcs3/dev_hdd0/game/JFPS30001/USRDIR/EBOOT.BIN
}

# RPCS3 compiles each program at its start: more of them at once would reach their time limits.
(run test make test; run test-net make test-net; run test-api make test-api; run test-online make test-online) &
(export RPCS3_LLVM_THREADS=5
 run test-api-ps3 make test-api-ps3
 export RPCS3_LLVM_THREADS=8
 (run test-ps3 env RPCS3_INSTANCE=v3 make test-ps3) &
 (run test-net-ps3 env RPCS3_INSTANCE=v2 make test-net-ps3) &
 wait
 (run test-online-ps3 env RPCS3_INSTANCE=v2 make test-online-ps3) &
 (run test-tls-ps3 env RPCS3_INSTANCE=v3 make test-tls-ps3) &
 (run package-starts starts) &
 wait) &
wait
[ ! -e "$logs/failed" ] && echo "ALL PASSED" || { echo "NOT READY FOR A RELEASE"; exit 1; }
