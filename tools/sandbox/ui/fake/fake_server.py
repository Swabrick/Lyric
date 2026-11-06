#!/usr/bin/env python3
"""Sandbox-only stand-in for YouTube: the feed endpoint (music + general), and an audio file that
understands Range requests. Usage: fake_server.py PORT
Mode file /tmp/fake_mode: "junk" makes the feed answer with something unreadable."""
import json, math, os, struct, sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

def wav(seconds=3.0, rate=16000):
    n = int(seconds * rate)
    data = b"".join(struct.pack("<h", int(12000 * math.sin(2 * math.pi * 440 * i / rate))) for i in range(n))
    return b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + b"data" + struct.pack("<I", len(data)) + data

AUDIO = wav()

def thumbs(name):
    return {"thumbnails": [{"url": f"https://lh3.googleusercontent.com/{name}=w60-h60-l90-rj", "width": 60, "height": 60},
                           {"url": f"https://lh3.googleusercontent.com/{name}=w226-h226-l90-rj", "width": 226, "height": 226}]}

def song(i, title, artist):
    vid = f"song{i:07d}"
    return {"musicResponsiveListItemRenderer": {
        "thumbnail": {"musicThumbnailRenderer": {"thumbnail": thumbs(f"s{i}")}},
        "flexColumns": [
            {"musicResponsiveListItemFlexColumnRenderer": {"text": {"runs": [{"text": title, "navigationEndpoint": {"watchEndpoint": {"videoId": vid}}}]}}},
            {"musicResponsiveListItemFlexColumnRenderer": {"text": {"runs": [{"text": artist}, {"text": " \u2022 "}, {"text": "Some Album"}]}}}],
        "playlistItemData": {"videoId": vid}}}

def two_row(title, subtitle, endpoint):
    return {"musicTwoRowItemRenderer": {
        "title": {"runs": [{"text": title}]}, "subtitle": {"runs": [{"text": subtitle}]},
        "thumbnailRenderer": {"musicThumbnailRenderer": {"thumbnail": thumbs(title.replace(" ", ""))}},
        "navigationEndpoint": endpoint}}

def shelf(title, items):
    return {"musicCarouselShelfRenderer": {"header": {"musicCarouselShelfBasicHeaderRenderer": {"title": {"runs": [{"text": title}]}}}, "contents": items}}

def music_home():
    sections = [
        shelf("Quick picks", [song(i, f"Quick Song {i}", f"Artist {i}") for i in range(1, 7)]),
        shelf("Albums for you", [two_row(f"Album {i}", f"Album \u2022 Artist {i} \u2022 202{i}", {"browseEndpoint": {"browseId": f"MPREb_album{i}"}}) for i in range(1, 5)]),
        shelf("Mixed for you", [two_row(f"Mix {i}", "Playlist \u2022 YouTube Music", {"watchPlaylistEndpoint": {"playlistId": f"RDCLAK5uy_mix{i}"}}) for i in range(1, 4)]),
        shelf("Music videos", [two_row(f"Video {i}", f"Video \u2022 Artist {i} \u2022 1M views", {"watchEndpoint": {"videoId": f"mvid{i:07d}"}}) for i in range(1, 4)]),
    ]
    return {"contents": {"singleColumnBrowseResultsRenderer": {"tabs": [{"tabRenderer": {"content": {"sectionListRenderer": {
        "contents": sections, "continuations": [{"nextContinuationData": {"continuation": "CONT_TOKEN_1"}}]}}}}]}}}

def music_more():
    return {"continuationContents": {"sectionListContinuation": {"contents": [shelf("Chill", [song(20 + i, f"Chill Song {i}", f"Chill Artist {i}") for i in range(1, 4)])], "continuations": []}}}

def web_home():
    def video(i):
        return {"richItemRenderer": {"content": {"videoRenderer": {
            "videoId": f"web{i:08d}", "title": {"runs": [{"text": f"Web video {i}"}]},
            "longBylineText": {"runs": [{"text": f"Channel {i}"}]},
            "thumbnail": {"thumbnails": [{"url": f"https://i.ytimg.com/vi/web{i:08d}/hq.jpg", "width": 480, "height": 360}]},
            "lengthText": {"simpleText": "12:34"}}}}}
    return {"contents": {"twoColumnBrowseResultsRenderer": {"tabs": [{"tabRenderer": {"content": {"richGridRenderer": {"contents": [video(i) for i in range(1, 13)]}}}}]}}}

def search_results(query):
    """What the music search endpoint answers: a Songs shelf (five songs named after the query) and an Albums shelf."""
    base = abs(hash(query)) % 100000
    songs = [song(base * 10 + i, f"{query} result {i}", f"{query} artist") for i in range(1, 6)]
    for i, s in enumerate(songs, 1):
        r = s["musicResponsiveListItemRenderer"]; vid = f"sr{base:05d}x{i:03d}"
        r["playlistItemData"] = {"videoId": vid}
        r["flexColumns"][0]["musicResponsiveListItemFlexColumnRenderer"]["text"]["runs"][0]["navigationEndpoint"]["watchEndpoint"]["videoId"] = vid
    albums = [two_row(f"{query} album {i}", f"Album \u2022 {query} artist \u2022 2025", {"browseEndpoint": {"browseId": f"MPREb_{base}_{i}"}}) for i in range(1, 3)]
    shelves = [{"musicShelfRenderer": {"title": {"runs": [{"text": "Songs"}]}, "contents": songs}},
               {"musicShelfRenderer": {"title": {"runs": [{"text": "Albums"}]}, "contents": albums}}]
    if any(w in query for w in ("artists", "similar", "fans")):
        artists = [two_row(f"{query} Artist {i}", "Artist", {"browseEndpoint": {"browseId": f"UC{base}x{i}"}}) for i in range(1, 4)]
        shelves.append({"musicShelfRenderer": {"title": {"runs": [{"text": "Artists"}]}, "contents": artists}})
    return {"contents": {"tabbedSearchResultsRenderer": {"tabs": [{"tabRenderer": {"content": {"sectionListRenderer": {"contents": shelves}}}}]}}}

class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def _send(self, code, body, ctype="application/json", extra=None):
        self.send_response(code)
        self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(len(body)))
        for k, v in (extra or {}).items(): self.send_header(k, v)
        self.send_header("Connection", "close"); self.end_headers(); self.wfile.write(body)
    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0")); raw = self.rfile.read(length)
        mode = open("/tmp/fake_mode").read().strip() if os.path.exists("/tmp/fake_mode") else ""
        if mode == "junk":
            return self._send(200, b'{"unexpected": {"shape": true}}')
        if "/search" in self.path:
            try: query = json.loads(raw).get("query", "")
            except Exception: query = ""
            with open("/tmp/fake_searches.log", "a") as f: f.write(query + "\n")
            return self._send(200, json.dumps(search_results(query)).encode())
        if "ctoken=" in self.path:
            return self._send(200, json.dumps(music_more()).encode())
        if self.headers.get("X-YouTube-Client-Name") == "67":
            return self._send(200, json.dumps(music_home()).encode())
        return self._send(200, json.dumps(web_home()).encode())
    def do_GET(self):
        if self.path.startswith("/audio"):
            total = len(AUDIO); rng = self.headers.get("Range")
            if rng and rng.startswith("bytes="):
                a, _, b = rng[6:].partition("-"); start = int(a); end = min(int(b) if b else total - 1, total - 1)
                body = AUDIO[start:end + 1]
                with open("/tmp/fake_ranges.log", "a") as f: f.write(f"{start}-{end}\n")
                return self._send(206, body, "audio/wav", {"Content-Range": f"bytes {start}-{end}/{total}", "Accept-Ranges": "bytes"})
            return self._send(200, AUDIO, "audio/wav", {"Accept-Ranges": "bytes"})
        if self.path == "/ping":
            return self._send(200, b"pong", "text/plain")
        self._send(404, b"")

if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
