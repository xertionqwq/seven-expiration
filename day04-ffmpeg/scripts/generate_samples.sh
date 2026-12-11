#!/usr/bin/env bash
set -euo pipefail

OUT_DIR="${1:-$HOME/ffmpeg_builds/day04/samples}"
mkdir -p "$OUT_DIR"

echo "[1/2] Generating clip_bframes.mp4 (720p, 30fps, 5s=150f, H.264 with B-frames -bf 2)..."
ffmpeg -nostdin -y -hide_banner -loglevel error \
  -f lavfi -i testsrc2=size=1280x720:rate=30:duration=5 \
  -c:v libx264 -pix_fmt yuv420p -g 30 -bf 2 -crf 23 \
  "$OUT_DIR/clip_bframes.mp4"

echo "[2/2] Generating clip_nobframes.mp4 (720p, 30fps, 5s=150f, H.264 zero-B-frame -bf 0 -tune zerolatency)..."
ffmpeg -nostdin -y -hide_banner -loglevel error \
  -f lavfi -i testsrc2=size=1280x720:rate=30:duration=5 \
  -c:v libx264 -pix_fmt yuv420p -g 30 -bf 0 -tune zerolatency -crf 23 \
  "$OUT_DIR/clip_nobframes.mp4"

echo ""
echo "=== ffprobe verification ==="
for f in "$OUT_DIR/clip_bframes.mp4" "$OUT_DIR/clip_nobframes.mp4"; do
  echo "--- $(basename "$f") ($(stat -c%s "$f") bytes) ---"
  ffprobe -v error -select_streams v:0 -count_frames \
    -show_entries stream=codec_name,width,height,pix_fmt,r_frame_rate,nb_read_frames,has_b_frames \
    -of default=noprint_wrappers=1 "$f"
done
