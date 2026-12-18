"""Verify the published captures, including exact 17 ms timing and sound."""
import json
from pathlib import Path
import subprocess
import sys


MONO = (1200, 720)
STEREO = (2400, 720)
COMPARISON = (1616, 544)
# Number of fixed steps, image dimensions, chapter count.
MOVIES = {
    "fez-check": (1384, MONO, 0),
    "fez-save": (870, MONO, 0),
    "fez-rear-continue": (773, MONO, 0),
    "fez-rear-save": (463, MONO, 0),
    "fez-before-after": (4034, COMPARISON, 6),
    "fez-rear-comparison": (512, COMPARISON, 0),
    "fez-continue": (758, MONO, 0),
    "fez-rear-jump": (512, MONO, 0),
    "fez-rear-before": (512, MONO, 0),
    "fez-shard-turn-stereo": (283, STEREO, 0),
    "fez-gold-15": (848, MONO, 0),
    "fez-four-door-stereo": (4494, STEREO, 0),
    "fez-four-cubes": (60994, MONO, 40),
    "fez-four-door": (4494, MONO, 0),
    "fez-3ds": (23581, MONO, 17),
    "fez-stereo": (23581, STEREO, 17),
    "fez-dot": (6001, MONO, 0),
    "fez-beam": (1860, MONO, 0),
    "fez-behind": (623, MONO, 0),
    "fez-behind-stereo": (623, STEREO, 0),
    "fez-hexahedron": (3059, MONO, 0),
    "fez-award-stereo": (3059, STEREO, 0),
}


def verify(stem):
    movie = Path("build") / (stem + ".mp4")
    ticks, dimensions, count = MOVIES[stem]
    duration = ticks * .017
    meta = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-show_streams", "-show_chapters", "-of", "json", movie]))
    streams = {s["codec_type"]: s for s in meta["streams"]}
    video, audio = streams["video"], streams["audio"]
    assert video["codec_name"] == "h264" and video["pix_fmt"] == "yuv420p", stem
    assert (video["width"], video["height"]) == dimensions, stem
    assert video["avg_frame_rate"] == "1000/17" and int(video["nb_frames"]) == ticks, stem
    assert (audio["channels"], audio["sample_rate"], audio["codec_name"]) == (2, "48000", "aac"), stem
    assert abs(float(video["duration"]) - duration) < .0001, stem
    assert abs(float(audio["duration"]) - duration) < .002, stem
    chapters = meta.get("chapters", [])
    assert len(chapters) == count, stem
    end = 0
    for chapter in chapters:
        assert abs(float(chapter["start_time"]) - end) < .001, stem
        assert float(chapter["end_time"]) > end and chapter["tags"]["title"].strip(), stem
        end = float(chapter["end_time"])
    if chapters:
        assert abs(end - duration) < .001, stem
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "3",
                    "-i", movie, "-map", "0:v:0", "-map", "0:a:0", "-f", "null", "-"], check=True)
    print(f"OK: {movie.name}, {ticks} frames, {dimensions[0]}x{dimensions[1]}, "
          f"{duration:.3f}s, {count} chapters, AAC 48 kHz stereo", flush=True)


if __name__ == "__main__":
    for name in sys.argv[1:] or MOVIES:
        verify(name)
