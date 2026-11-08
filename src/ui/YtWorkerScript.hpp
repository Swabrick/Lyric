#pragma once

namespace lyric::ui {

/// The text of the helper program that keeps yt-dlp loaded (written to the tools folder when needed).
/// Kept in one place so the file on disk can be compared with it and rewritten after an update of Lyric.
inline constexpr const char* kYtWorkerScript = R"LYRICPY(# Lyric's yt-dlp helper. It stays running, so yt-dlp is loaded once (not for every song) and keeps what it
# learned about YouTube's player between songs. Lyric sends one JSON line per request, and gets one back.
#   {"cmd": "config", "cookies": "chrome"}          (optional, first)
#   {"id": 7, "video": "dQw4w9WgXcQ"}               ->  {"id": 7, "ok": true, "info": {...}}  or  {"id": 7, "ok": false, "error": "..."}
#   {"id": 8, "cmd": "flat", "target": "ytsearch10:lofi", "count": 10}  ->  {"id": 8, "ok": true, "info": {... entries ...}}
#   {"id": 9, "cmd": "streams", "video": "dQw4w9WgXcQ"}  ->  {"id": 9, "ok": true, "info": {... "requested_formats": [picture, sound] ...}}
#   {"cmd": "quit"}
import json
import sys

LYRIC_WORKER_VERSION = 3


def send(obj):
    sys.stdout.write(json.dumps(obj, ensure_ascii=False) + "\n")
    sys.stdout.flush()


try:
    import yt_dlp
except Exception as exc:  # the python Lyric found has no yt-dlp module
    send({"ready": False, "error": "no yt_dlp module (%s)" % exc})
    sys.exit(0)

KEEP = ("url", "ext", "acodec", "abr", "tbr", "filesize", "filesize_approx", "duration", "title", "track", "artist",
        "artists", "channel", "uploader", "album", "thumbnail", "http_headers", "protocol", "format_id", "age_limit")


def make_ydl(cookies):
    opts = {
        "quiet": True,
        "no_warnings": True,
        "noplaylist": True,
        "skip_download": True,
        "format": "bestaudio[protocol^=http]/bestaudio",
        "socket_timeout": 15,
        "retries": 1,
        "extractor_retries": 1,
        "extractor_args": {"youtube": {"skip": ["hls", "dash", "translated_subs"]}},
    }
    if cookies:
        opts["cookiesfrombrowser"] = (cookies,)
    return yt_dlp.YoutubeDL(opts)


# The picture and the sound of a video, as separate streams: H.264 + AAC up to 1080p first (the graphics chip
# decodes it, so it starts fast and plays smoothly), then anything up to 1080p, then the best single stream.
VIDEO_FORMAT = "bv*[height<=1080][vcodec^=avc1]+ba[acodec^=mp4a]/bv*[height<=1080]+ba/b[height<=1080]/b"


def make_streams(cookies):
    opts = {
        "quiet": True,
        "no_warnings": True,
        "noplaylist": True,
        "skip_download": True,
        "format": VIDEO_FORMAT,
        "socket_timeout": 15,
        "retries": 1,
        "extractor_retries": 1,
        "extractor_args": {"youtube": {"skip": ["translated_subs"]}},
    }
    if cookies:
        opts["cookiesfrombrowser"] = (cookies,)
    return yt_dlp.YoutubeDL(opts)


def make_flat(cookies):
    opts = {
        "quiet": True,
        "no_warnings": True,
        "skip_download": True,
        "extract_flat": "in_playlist",
        "socket_timeout": 15,
        "retries": 1,
        "extractor_retries": 1,
    }
    if cookies:
        opts["cookiesfrombrowser"] = (cookies,)
    return yt_dlp.YoutubeDL(opts)


def trim(info):
    out = {k: info[k] for k in KEEP if k in info and info[k] is not None}
    formats = info.get("requested_formats")
    if formats:
        out["requested_formats"] = [{k: f[k] for k in KEEP + ("vcodec", "height", "width", "fps") if k in f and f[k] is not None} for f in formats]
    for k in ("height", "width", "vcodec"):
        if k in info and info[k] is not None:
            out[k] = info[k]
    return out


def main():
    ydl = make_ydl(None)
    flat = make_flat(None)
    streams = make_streams(None)
    cookies = None
    send({"ready": True, "version": getattr(getattr(yt_dlp, "version", None), "__version__", "?"), "worker": LYRIC_WORKER_VERSION})
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            request = json.loads(line)
        except ValueError:
            continue
        command = request.get("cmd")
        if command == "quit":
            break
        if command == "config":
            try:
                cookies = request.get("cookies") or None
                ydl = make_ydl(cookies)
                flat = make_flat(cookies)
                streams = make_streams(cookies)
            except Exception as exc:
                send({"config_error": str(exc)})
            continue
        request_id = request.get("id")
        if command == "flat":
            try:
                flat.params["playlistend"] = int(request.get("count") or 20)
                info = flat.extract_info(request.get("target"), download=False)
                send({"id": request_id, "ok": True, "info": flat.sanitize_info(info)})
            except Exception as exc:
                message = str(exc)
                send({"id": request_id, "ok": False, "error": message if message.startswith("ERROR") else "ERROR: " + message})
            continue
        if command == "streams":
            try:
                info = streams.extract_info("https://www.youtube.com/watch?v=" + request.get("video"), download=False)
                send({"id": request_id, "ok": True, "info": trim(streams.sanitize_info(info))})
            except Exception as exc:
                message = str(exc)
                send({"id": request_id, "ok": False, "error": message if message.startswith("ERROR") else "ERROR: " + message})
            continue
        video = request.get("video")
        if not video:
            continue
        try:
            info = ydl.extract_info("https://www.youtube.com/watch?v=" + video, download=False)
            send({"id": request_id, "ok": True, "info": trim(ydl.sanitize_info(info))})
        except Exception as exc:
            message = str(exc)
            send({"id": request_id, "ok": False, "error": message if message.startswith("ERROR") else "ERROR: " + message})


main()
)LYRICPY";

} // namespace lyric::ui
