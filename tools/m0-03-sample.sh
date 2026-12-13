#!/usr/bin/env bash
# 供两端复用，生成后保留同一文件并记录指纹。
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p local-media
out=local-media/ZhouCut-M0.mp4
ffmpeg -hide_banner -loglevel error -n \
    -f lavfi -i "testsrc2=size=1920x1080:rate=30:duration=6" \
    -f lavfi -i "aevalsrc=0.6*sin(2*PI*440*t)*between(mod(t\\,2)\\,1\\,1.1):s=48000:d=6" \
    -vf "scale=in_color_matrix=bt601:out_color_matrix=bt709,drawbox=x=0:y=0:w=320:h=320:color=0x404040:t=fill,drawbox=x=1600:y=0:w=320:h=320:color=0xbfbfbf:t=fill,drawbox=x=800:y=380:w=320:h=320:color=black:t=fill,drawbox=x=800:y=380:w=320:h=320:color=white:t=fill:enable='eq(mod(n,60),30)',setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709" \
    -c:v libx264 -pix_fmt yuv420p -g 30 -bf 0 -crf 18 -color_range tv \
    -colorspace bt709 -color_trc bt709 -color_primaries bt709 -c:a aac -b:a 128k -movflags +faststart "$out"
shasum -a 256 "$out"
