"""核对 M0 标记样片在真机上以 1.5 倍对比度导出的成片。"""
import array
import json
import subprocess
import sys


def probe(path, *options):
    return json.loads(subprocess.check_output(
        ["ffprobe", "-v", "error", *options, "-of", "json", path]
    ))


def decode(path, *options):
    return subprocess.check_output([
        "ffmpeg", "-nostdin", "-v", "error", "-xerror", "-i", path, *options, "-"
    ])


def check(path):
    metadata = probe(path, "-show_streams", "-show_format")
    tracks = {s["codec_type"]: s for s in metadata["streams"]}
    video = tracks["video"]
    assert (video["width"], video["height"], video["codec_name"]) == (1920, 1080, "h264")
    assert (video["color_space"], video["color_range"], video["color_transfer"]) == ("bt709", "tv", "bt709")
    assert video["pix_fmt"] == "yuv420p" and tracks["audio"]["codec_name"] == "aac"
    duration = float(metadata["format"]["duration"])
    assert abs(duration - 6) <= 1 / 30
    frames = probe(path, "-select_streams", "v", "-show_entries", "frame=pts_time")["frames"]
    pts = [float(frame["pts_time"]) for frame in frames]
    assert len(pts) == 180
    error = max(abs(t - i / 30) for i, t in enumerate(pts))
    assert error <= 0.000020
    print("frames", len(pts), "duration_s", duration, "max_pts_error_us", round(error * 1e6, 2))

    # 保留原分辨率，避免缩放或帧率补偿掩盖采样错误。
    markers = decode(path, "-vf", "crop=4:4:960:540", "-fps_mode", "passthrough",
                     "-an", "-pix_fmt", "yuv420p", "-f", "rawvideo")
    flashes = [i for i, y in enumerate(markers[::24]) if y > 200]
    assert flashes == [30, 90, 150], flashes
    samples = decode(path, "-vf", "select='eq(n,0)+eq(n,90)+eq(n,179)'",
                     "-fps_mode", "passthrough", "-an", "-pix_fmt", "rgb24", "-f", "rawvideo")
    for n, frame in enumerate((0, 90, 179)):
        def pixel(x, y):
            offset = ((n * 1080 + y) * 1920 + x) * 3
            return list(samples[offset:offset + 3])
        colors = [pixel(160, 160), pixel(1760, 160), pixel(280, 430), pixel(450, 800)]
        print("frame", frame, "RGB", colors)
        for rgb, expected in zip(colors, ([32]*3, [223]*3, [255, 0, 0], [0, 255, 0])):
            assert len(rgb) == 3 and max(abs(a-b) for a, b in zip(rgb, expected)) <= 5

    audio = array.array("h", decode(path, "-vn", "-ar", "48000", "-ac", "1", "-f", "s16le"))
    start = float(tracks["audio"]["start_time"])
    for i in flashes:
        begin = round((pts[i] - start - 0.15) * 48000)
        peak = next(j for j in range(begin, begin + 14400) if abs(audio[j]) > 10000)
        offset = 1000 * (start + peak / 48000 - pts[i])
        tone = audio[peak:peak + 4700]
        crossings = [j for j, (a, b) in enumerate(zip(tone, tone[1:])) if a <= 0 < b]
        hz = (len(crossings) - 1) * 48000 / (crossings[-1] - crossings[0])
        print("flash", i, "offset_ms", round(offset, 2), "hz", round(hz, 2))
        assert abs(offset) <= 40 and abs(hz - 440) < 8


if __name__ == "__main__":
    if not __debug__ or len(sys.argv) != 2:
        sys.exit("请运行 python3 tools/check-m0-video.py <成片.mp4>，保持断言开启")
    check(sys.argv[1])
