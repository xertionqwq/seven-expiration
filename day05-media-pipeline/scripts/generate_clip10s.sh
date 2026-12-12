#!/usr/bin/env bash
set -euo pipefail

OUT_DIR="${1:-$HOME/ffmpeg_builds/day05/samples}"
mkdir -p "$OUT_DIR"

echo "[1/1] Generating clip_10s.mp4 (720p, 30fps, 10s=300f, H.264 with B-frames -bf 2)..."
ffmpeg -nostdin -y -hide_banner -loglevel error \
  -f lavfi -i testsrc2=size=1280x720:rate=30:duration=10 \
  -c:v libx264 -pix_fmt yuv420p -g 30 -bf 2 -crf 23 \
  "$OUT_DIR/clip_10s.mp4"

echo ""
echo "=== ffprobe verification ==="
echo "--- clip_10s.mp4 ($(stat -c%s "$OUT_DIR/clip_10s.mp4") bytes) ---"
ffprobe -v error -select_streams v:0 -count_frames \
  -show_entries stream=codec_name,width,height,pix_fmt,r_frame_rate,nb_read_frames,has_b_frames \
  -of default=noprint_wrappers=1 "$OUT_DIR/clip_10s.mp4"
