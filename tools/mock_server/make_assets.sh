#!/usr/bin/env bash
# Generates the mock server's assets into tools/mock_server/assets/ with ffmpeg:
#   poster_01..10.jpg (600x900), backdrop_1..5.jpg (1280x720), test.mp4 (60 s, h264 + 2 aac + mov_text), hls/ (transcode stand-in), and .webp copies of the images (needs PIL).
# Text on the images is stamped with Python PIL when it is installed (ffmpeg builds without freetype
# have no drawtext); without PIL the images are plain gradients.
set -e
cd "$(dirname "$0")"
OUT=assets
mkdir -p "$OUT"
command -v ffmpeg >/dev/null || { echo "ffmpeg not found" >&2; exit 1; }
FF="ffmpeg -hide_banner -loglevel error -y"

COLORS="2F7BFF E4572E 17BEBB 76B041 9B5DE5 F15BB5 FEE440 00BBF9 FF8C42 6A4C93"
i=0
for c in $COLORS; do
    i=$((i + 1))
    n=$(printf "%02d" $i)
    # second colour: rotate the hue-ish by reversing channels
    c2=$(echo "$c" | sed 's/\(..\)\(..\)\(..\)/\3\1\2/')
    $FF -f lavfi -i "gradients=s=600x900:c0=0x$c:c1=0x$c2:x0=0:y0=0:x1=600:y1=900:d=1:r=1" -frames:v 1 -q:v 3 "$OUT/poster_$n.jpg"
done
i=0
for c in 2F7BFF E4572E 17BEBB 9B5DE5 FF8C42; do
    i=$((i + 1))
    c2=$(echo "$c" | sed 's/\(..\)\(..\)\(..\)/\3\1\2/')
    $FF -f lavfi -i "gradients=s=1280x720:c0=0x$c:c1=0x$c2:x0=0:y0=0:x1=1280:y1=720:d=1:r=1" -frames:v 1 -q:v 3 "$OUT/backdrop_$i.jpg"
done

# optional text stamp
python3 - "$OUT" <<'PY' 2>/dev/null || echo "(PIL not available: images have no text)"
import sys, glob, os
from PIL import Image, ImageDraw, ImageFont
out = sys.argv[1]
font = None
for p in ("/System/Library/Fonts/STHeiti Medium.ttc", "/System/Library/Fonts/Hiragino Sans GB.ttc",
          "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc", "/System/Library/Fonts/Helvetica.ttc"):
    if os.path.exists(p):
        font = p
        break
for f in sorted(glob.glob(out + "/poster_*.jpg")) + sorted(glob.glob(out + "/backdrop_*.jpg")):
    im = Image.open(f).convert("RGB")
    d = ImageDraw.Draw(im)
    label = os.path.basename(f)[:-4].replace("_", " ").upper()
    big = ImageFont.truetype(font, im.width // 5, index=0) if font else ImageFont.load_default()
    num = "".join(ch for ch in os.path.basename(f) if ch.isdigit()).lstrip("0") or "0"
    d.text((im.width / 2, im.height / 2), num, font=big, fill="white", anchor="mm")
    small = ImageFont.truetype(font, im.width // 16, index=0) if font else ImageFont.load_default()
    d.text((im.width / 2, im.height * 0.9), label, font=small, fill="white", anchor="mm")
    im.save(f, quality=88)
    im.save(f[:-4] + ".webp", quality=80)  # the real server serves webp posters
PY

# 60 s test video: 1280x720 h264, 2 aac tracks (chi 440 Hz, eng 660 Hz), 1 mov_text subtitle (chi)
cat > "$OUT/sub.srt" <<'SRT'
1
00:00:01,000 --> 00:00:05,000
你好，NiuTV 测试字幕

2
00:00:10,000 --> 00:00:15,000
第二条字幕

3
00:00:30,000 --> 00:00:35,000
Third subtitle
SRT
# Picture: a slow zoom over backdrop_2.jpg (nicer in screenshots; tools/mock-posters.js in nx-zoo
# draws designed backdrops), or the ffmpeg test pattern when the image is missing.
if [ -f "$OUT/backdrop_2.jpg" ]; then
    VIDEO_IN=(-loop 1 -framerate 24 -t 60 -i "$OUT/backdrop_2.jpg")
    VIDEO_VF=(-vf "scale=1600:900,zoompan=z='min(zoom+0.0004,1.15)':d=1:x='iw/2-(iw/zoom/2)':y='ih/2-(ih/zoom/2)':s=1280x720:fps=24")
else
    VIDEO_IN=(-f lavfi -i "testsrc2=s=1280x720:r=24:d=60")
    VIDEO_VF=()
fi
$FF "${VIDEO_IN[@]}" \
    -f lavfi -i "sine=frequency=440:sample_rate=48000:d=60" \
    -f lavfi -i "sine=frequency=660:sample_rate=48000:d=60" \
    -i "$OUT/sub.srt" \
    -map 0:v -map 1:a -map 2:a -map 3:s "${VIDEO_VF[@]}" \
    -c:v libx264 -preset veryfast -pix_fmt yuv420p -g 24 -b:v 800k \
    -c:a aac -b:a 64k -ac 2 -c:s mov_text \
    -metadata:s:a:0 language=chi -metadata:s:a:1 language=eng -metadata:s:s:0 language=chi \
    -movflags +faststart "$OUT/test.mp4"
rm -f "$OUT/sub.srt"

# Transcoded variant served as HLS for play/play (640x360, first audio track only).
rm -rf "$OUT/hls"; mkdir -p "$OUT/hls"
$FF -i "$OUT/test.mp4" -map 0:v -map 0:a:0 -vf scale=640:360 -c:v libx264 -preset veryfast -pix_fmt yuv420p -g 24 \
    -b:v 300k -c:a aac -b:a 48k -ac 2 -f hls -hls_time 4 -hls_playlist_type vod \
    -hls_segment_filename "$OUT/hls/seg%d.ts" "$OUT/hls/preset.m3u8"
ls -la "$OUT" | head -30
