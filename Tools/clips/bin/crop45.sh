#!/bin/zsh
# crop45.sh <in.mp4> <out.mp4> : the 16:9 cut as a 4:5 (1080x1350) post for phones: the whole frame across the
# middle, over a blurred, darkened, zoomed copy of itself (as dodge_highlights_4x5.mp4). Audio copied as is.
ffmpeg -v error -y -i $1 -filter_complex \
  "[0:v]split[a][b];[a]scale=1080:1350:force_original_aspect_ratio=increase,crop=1080:1350,boxblur=28:2,eq=brightness=-0.14:saturation=0.85[bg];[b]scale=1080:608:flags=lanczos[fg];[bg][fg]overlay=0:371,format=yuv420p" \
  -c:v libx264 -profile:v high -level 4.2 -preset slow -b:v 12M -maxrate 14M -bufsize 24M -r 60 -g 60 -bf 2 \
  -color_primaries bt709 -color_trc bt709 -colorspace bt709 -c:a copy -movflags +faststart $2
