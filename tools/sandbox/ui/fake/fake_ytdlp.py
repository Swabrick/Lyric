#!/usr/bin/env python3
"""Sandbox-only stand-in for yt-dlp: answers the same command lines Lyric uses, with made-up data.
Environment: FAKE_STREAM_URL (audio address), FAKE_YT_LOG (file that records every run)."""
import json, os, re, sys, time
args = sys.argv[1:]
log = os.environ.get("FAKE_YT_LOG")
if log:
    with open(log, "a") as f: f.write(json.dumps(args) + "\n")
def err(msg, code=1):
    sys.stderr.write(msg + "\n"); sys.exit(code)
if "--version" in args:
    print("2099.01.01"); sys.exit(0)
if "-U" in args:
    print("yt-dlp is up to date (2099.01.01)"); sys.exit(0)
target = args[-1]
if os.environ.get("FAKE_YT_FAIL") and "watch?v=" in target and "fail" not in target:
    pass
if "--extractor-args" in args and os.environ.get("FAKE_QUICK_FAIL"):
    err("ERROR: [youtube] the quick client is not available for this video")
if "--flat-playlist" in args:
    entries = []
    if "list=RDAMVM" in target:
        seed = target.split("watch?v=")[1].split("&")[0]
        entries.append({"id": seed, "title": "Seed song", "uploader": "Seed Artist - Topic", "duration": 200})
        for n in range(1, 7):
            entries.append({"id": f"rd{n:09d}", "title": f"Radio Song {n}", "uploader": "Radio Artist - Topic", "duration": 190 + n})
    elif target.startswith("ytsearch"):
        query = target.split(":", 1)[1]
        for n in range(1, 6):
            entries.append({"id": f"sr{n:09d}", "title": f"{query} result {n}", "uploader": "Some Artist - Topic" if n % 2 else "Some Channel",
                            "duration": 200 + n, "url": f"https://www.youtube.com/watch?v=sr{n:09d}",
                            "thumbnails": [{"url": "https://i.ytimg.com/a.jpg", "width": 100}, {"url": "https://i.ytimg.com/b.jpg", "width": 300}]})
    else:
        for n in range(1, 5):
            entries.append({"id": f"tr{n:09d}", "title": f"Track {n}", "uploader": "Album Artist - Topic", "duration": 180 + n, "url": f"https://www.youtube.com/watch?v=tr{n:09d}"})
    print(json.dumps({"_type": "playlist", "entries": entries})); sys.exit(0)
if "-J" in args and "watch?v=" in target:
    vid = target.split("watch?v=")[1]
    if vid.startswith("fail"): err("ERROR: [youtube] %s: Video unavailable" % vid)
    url = os.environ.get("FAKE_STREAM_URL", "http://127.0.0.1:1/none")
    size = 3 * 16000 * 2 + 44
    print(json.dumps({"id": vid, "url": url, "ext": "wav", "acodec": "opus", "abr": 160.0, "filesize": size, "protocol": "https",
                      "http_headers": {"User-Agent": "FakeUA/1.0", "X-Fake": "1", "Accept-Encoding": "gzip"},
                      "duration": 3.0, "title": "Fake Title " + vid, "artist": "Fake Artist", "channel": "Fake Channel - Topic",
                      "thumbnail": "https://i.ytimg.com/vi/%s/hq.jpg" % vid}))
    sys.exit(0)
if "--print" in args and "-o" in args:
    vid = target.split("watch?v=")[1]
    if vid.startswith("fail"): err("ERROR: [youtube] %s: Video unavailable" % vid)
    template = args[args.index("-o") + 1]
    audio = "-x" in args
    ext = args[args.index("--audio-format") + 1] if audio else args[args.index("--merge-output-format") + 1]
    if ext == "vorbis": ext = "ogg"
    path = template.replace("%(title)s", "Fake Title " + vid).replace("%(id)s", vid).replace("%(ext)s", ext)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    steps = 40 if vid.startswith("slow") else 4
    for streams in range(2 if not audio else 1):
        print("[download] Destination: part%d" % streams, flush=True)
        for i in range(1, steps + 1):
            print("LYRICP %d %d 0 1500000 %d" % (i * 100000, steps * 100000, steps - i), flush=True); time.sleep(0.05)
    print("[ExtractAudio] Destination: " + path if audio else "[Merger] Merging formats into " + path, flush=True)
    time.sleep(0.1)
    with open(path, "wb") as f: f.write(b"X" * 4096)
    print("LYRICFILE " + path, flush=True)
    sys.exit(0)
err("ERROR: unsupported arguments in the fake: " + " ".join(args))
