#!/bin/sh
# Generates the two original clips of the decoder test and their expected checksum:
# the XOR of the CRC-32 of each picture (visible area, YUV 4:2:0), whatever their order.
# The files are committed: another x264 version gives other bytes.
set -eu
cd "$(dirname "$0")/.."
out=assets/video
mkdir -p $out
gen() {
  ffmpeg -v error -y -f lavfi -i "testsrc2=size=$1:rate=24,noise=alls=12:allf=t" -t 2 \
    -pix_fmt yuv420p -c:v libx264 -preset medium -profile:v high -level "$3" -b:v "$2" -maxrate "$2" \
    -bufsize "$2" -bf 2 -refs 4 -g 48 -x264-params aud=1:slices=4 -f h264 "$out/$4.h264"
  ffmpeg -v error -i "$out/$4.h264" -f rawvideo -pix_fmt yuv420p - | python3 -c "
import sys, zlib
w, h = map(int, '$1'.split('x')); n = w * h * 3 // 2; x = c = 0
while True:
    b = sys.stdin.buffer.read(n)
    if len(b) < n: break
    x ^= zlib.crc32(b); c += 1
print('$4: %d pictures, checksum 0x%08X' % (c, x))"
}
gen 1280x720 4M 3.1 test720
gen 1920x1080 10M 4.1 test1080
