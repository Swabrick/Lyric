import time, os
class version: __version__ = "stub-1"
class YoutubeDL:
    def __init__(self, opts): self.opts = opts; self.params = dict(opts)
    def extract_info(self, url, download=False):
        if url.startswith("ytsearch"):
            n = int(url.split(":")[0][8:] or 5)
            time.sleep(0.1)
            return {"title": url, "entries": [{"id": "e%d" % i, "title": "Entry %d" % i, "url": "https://www.youtube.com/watch?v=e%d" % i} for i in range(min(n, self.params.get("playlistend", n)))]}
        vid = url.split("v=")[1]
        time.sleep(0.25)
        if vid == "bad": raise Exception("Video unavailable. This video is private")
        if vid == "hang": time.sleep(30)
        if vid == "die": os._exit(3)
        return {"url": "https://rr1.googlevideo.com/videoplayback?expire=1999999999&clen=1234567&id=" + vid, "ext": "webm", "acodec": "opus", "abr": 128.0,
                "title": "T " + vid, "duration": 200, "http_headers": {"User-Agent": "x"}, "extra_junk": [1,2,3], "protocol": "https"}
    def sanitize_info(self, info): return info
