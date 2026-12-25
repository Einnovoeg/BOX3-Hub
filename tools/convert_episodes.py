#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Convert episodes to BOX3-Hub TV format (same as Martin78b/corem5s3-tv).
.mjpeg = [u32 LE len][JPEG]...  .pcm = raw 44100 s16 mono LE.
Usage: python3 convert_episodes.py -i ~/Videos -o /Volumes/SDCARD --fps 15 --quality 8
Requires ffmpeg on PATH.
"""
import argparse, os, re, struct, subprocess, sys

def ep_tag(name):
    m = re.search(r'[Ss](\d+)[Ee](\d+)', name) or re.search(r'(\d+)x(\d+)', name)
    if m: return f"S{int(m.group(1)):02d}E{int(m.group(2)):02d}"
    m = re.search(r'[Ss]eason.?(\d+).?[Ee]pisode.?(\d+)', name, re.I)
    if m: return f"S{int(m.group(1)):02d}E{int(m.group(2)):02d}"
    return None

def convert_one(src, outbase, fps, q, w, h, arate):
    mjpeg = outbase + ".mjpeg"; pcm = outbase + ".pcm"
    # video -> mjpeg raw frames. yuvj420p is required: the on-device decoder
    # (TJpgDec) does not support the 4:4:4 output ffmpeg picks by default.
    v = subprocess.run(["ffmpeg", "-y", "-i", src, "-vf", f"fps={fps},scale={w}:{h}",
                        "-pix_fmt", "yuvj420p", "-q:v", str(q), "-f", "mjpeg", "-"],
                       capture_output=True)
    if v.returncode != 0: print("video fail", src); return False
    data = v.stdout
    # split JPEGs by SOI marker
    frames = []
    i = 0
    while True:
        s = data.find(b"\xff\xd8", i)
        if s < 0: break
        e = data.find(b"\xff\xd9", s)
        if e < 0: break
        frames.append(data[s:e + 2]); i = e + 2
    with open(mjpeg, "wb") as f:
        for fr in frames:
            f.write(struct.pack("<I", len(fr))); f.write(fr)
    subprocess.run(["ffmpeg", "-y", "-i", src, "-ac", "1", "-ar", str(arate),
                    "-f", "s16le", pcm], check=False)
    print(f"{os.path.basename(src)} -> {len(frames)} frames {os.path.basename(mjpeg)}");
    return True

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-i", "--input"); ap.add_argument("-s", "--single")
    ap.add_argument("-o", "--output", default="./output")
    ap.add_argument("--fps", type=int, default=15)
    ap.add_argument("--quality", "-q", type=int, default=8)
    ap.add_argument("--width", type=int, default=320)
    ap.add_argument("--height", type=int, default=240)
    ap.add_argument("--audio-rate", type=int, default=44100)
    ap.add_argument("-n", "--dry-run", action="store_true")
    a = ap.parse_args()
    srcs = []
    if a.single: srcs = [a.single]
    elif a.input:
        for f in sorted(os.listdir(a.input)):
            if f.lower().endswith((".mp4", ".mkv", ".avi", ".mov")):
                srcs.append(os.path.join(a.input, f))
    if a.dry_run:
        print(f"{len(srcs)} files, ~466MB per 22min ep @15fps/Q8 (video ~350 + audio ~116).")
        return
    os.makedirs(a.output, exist_ok=True)
    for k, s in enumerate(srcs):
        tag = ep_tag(os.path.basename(s)) or f"EPISODE_{k:03d}"
        convert_one(s, os.path.join(a.output, tag), a.fps, a.quality, a.width, a.height, a.audio_rate)

if __name__ == "__main__":
    main()
