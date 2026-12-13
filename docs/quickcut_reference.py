"""Run with python3 docs/quickcut_reference.py. Requires ffmpeg and ffprobe.
Desktop reference measurements only. No device or user media needed.
"""
import array
import json
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


def ff(*args):
    return subprocess.check_output(["ffmpeg", "-v", "error", "-nostdin", *args])


def probe(path):
    data = subprocess.check_output(["ffprobe", "-v", "error", "-show_entries",
                                    "stream=codec_type,duration,nb_frames,width,height",
                                    "-of", "json", path])
    return {s["codec_type"]: s for s in json.loads(data)["streams"]}


def flat(folder):
    src = folder / "source.mp4"
    # Bright markers and louder 440 Hz tone at 2 s and 4 s.
    ff("-f", "lavfi", "-i", "testsrc2=size=1920x1080:rate=30:duration=6",
       "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=6",
       "-vf", "drawbox=w=120:h=120:c=black:t=fill,"
       "drawbox=w=120:h=120:c=white:t=fill:enable='between(n,60,65)+between(n,120,125)'",
       "-af", "volume='if(between(t,2,2.2)+between(t,4,4.2),5,1)':eval=frame",
       "-c:v", "libx264", "-preset", "ultrafast", "-c:a", "aac", src)
    for speed, keep_sound in [(0.5, False), (1, True), (2, False), (0.5, True), (2, True)]:
        dst = folder / f"cut-{speed}-{keep_sound}.mp4"
        audio_filter = "atrim=start=1:end=5,asetpts=PTS-STARTPTS"
        if speed != 1:
            audio_filter += f",atempo={speed}"
        audio_options = ["-af", audio_filter, "-c:a", "aac"] if keep_sound else ["-an"]
        ff("-i", src, "-vf", f"trim=start=1:end=5,settb=1/90000,setpts=(PTS-STARTPTS)/{speed},"
           "fps=30,eq=contrast=1.05", *audio_options,
           "-c:v", "libx264", "-preset", "ultrafast", dst)
        streams = probe(dst)
        video = ff("-i", dst, "-vf", "crop=64:64:0:0,scale=1:1,format=gray", "-an", "-f", "rawvideo", "-")
        assert len(video) == 120 / speed
        assert ("audio" in streams) == keep_sound
        if not keep_sound:
            print(f"{speed}x", "frames", len(video), "video_s", streams["video"]["duration"], "muted")
            continue
        if speed != 1:
            print("Optional pitch preservation check", end=" ")
        audio = array.array("h", ff("-i", dst, "-vn", "-ar", "48000", "-ac", "1", "-f", "s16le", "-"))
        # Estimate pitch via positive zero crossings on a quiet 0.3-second interval.
        tone = audio[4800:19200]
        hz = sum(a <= 0 < b for a, b in zip(tone, tone[1:])) / 0.3
        offsets = []
        for expected in (1 / speed, 3 / speed):
            start = expected - 0.15
            flash = next(i for i in range(round(start * 30), len(video)) if video[i] > 200)
            peak = next(i for i in range(round(start * 48000), len(audio)) if abs(audio[i]) > 10000)
            offsets.append(round(1000 * (peak / 48000 - flash / 30), 1))
        print(f"{speed}x", "frames", len(video), "video_s", streams["video"]["duration"],
              "audio_s", streams["audio"]["duration"], "approx_hz", round(hz, 1),
              "sound_minus_flash_ms", offsets)
        assert abs(hz - 440) < 8
        assert max(map(abs, offsets)) <= 1000 / 30
        assert abs(float(streams["audio"]["duration"]) - 4 / speed) <= 1 / 30


def panorama(folder):
    # Longitude markers at 0, 90 and +/-180 degrees on a synthetic ERP grid.
    src = folder / "erp.mp4"
    ff("-f", "lavfi", "-i", "color=black:s=3840x1920:r=30:d=1",
       "-vf", "drawgrid=w=240:h=240:t=2:c=gray," +
       ",".join(f"drawbox=x={x}:y=840:w=240:h=240:c={c}:t=fill"
                for x, c in [(1800, "red"), (2760, "lime"), (-120, "blue"), (3720, "blue")]),
       "-c:v", "libx264", "-preset", "ultrafast", src)
    for yaw, channel in [(0, 0), (90, 1), (179, 2), (-179, 2)]:
        dst = folder / f"view-{yaw}.mp4"
        ff("-i", src, "-vf", f"v360=input=equirect:output=flat:yaw={yaw}:h_fov=90:v_fov=58.7155:w=1920:h=1080",
           "-c:v", "libx264", "-preset", "ultrafast", dst)
        rgb = ff("-i", dst, "-vf", "crop=32:32,scale=1:1,format=rgb24", "-frames:v", "1", "-f", "rawvideo", "-")
        v = probe(dst)["video"]
        print("yaw", yaw, "center_rgb", list(rgb), "frames", v["nb_frames"])
        assert (v["width"], v["height"], v["nb_frames"]) == (1920, 1080, "30")
        assert rgb[channel] > 220 and sum(rgb) - rgb[channel] < 30

    # Follow the short arc across the ERP seam. At each frame the center
    # must see blue only inside the marker. reset_rot makes yaw absolute.
    start, end = 162, -162
    delta = (end - start + 180) % 360 - 180
    yaws = [(start + delta * i / 29 + 180) % 360 - 180 for i in range(30)]
    commands = ";".join(f"{(i - 0.5) / 30:.6f} v360 yaw {yaws[i]:.6f}" for i in range(1, 30))
    frames = ff("-i", src, "-vf", f"sendcmd=c='{commands}',"
                f"v360=input=equirect:output=flat:reset_rot=1:yaw={start}:h_fov=90:v_fov=58.7155:w=640:h=360,"
                "crop=4:4,scale=1:1,format=rgb24", "-f", "rawvideo", "-")
    assert len(frames) == 30 * 3
    seen = [i for i in range(30) if frames[3*i+2] - frames[3*i] > 120]
    expected = [i for i, yaw in enumerate(yaws) if 180 - abs(yaw) < 120 * 360 / 3840]
    print("blue frames along short arc", seen, "expected", expected)
    assert seen == expected


if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        flat(Path(tmp))
        panorama(Path(tmp))
