#!/bin/zsh
# encode.sh <takedir> : the recorded f_%06d.png frames to take.mp4 (60 fps, near-lossless intermediate; frame N = f_N).
T=$1
ffmpeg -v error -y -framerate 60 -i $T/f_%06d.png -c:v libx264 -crf 10 -preset fast -pix_fmt yuv420p -r 60 $T/take.mp4 && \
  echo "frames png $(ls $T | grep -c '^f_.*png$') mp4 $(ffprobe -v error -count_frames -select_streams v -show_entries stream=nb_read_frames -of csv=p=0 $T/take.mp4)"
