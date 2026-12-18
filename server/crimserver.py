#!/usr/bin/env python3
"""Small helper server for crimmusic on the iPhone.

The phone can't run yt-dlp or ffmpeg itself, so it asks this server (running
on the PC) to do it:

    GET /search?q=<text>&source=soundcloud|youtube  -> JSON list of tracks
    GET /download?url=<track page>                  -> the song as an MP3

And to sync the phone with desktop crimmusic's music folder:

    GET  /library                 -> JSON list of the .mp3/.lrc files in it
    GET  /file?name=<file name>   -> one of those files
    POST /upload?name=<file name> -> saves the request body as a new file
                                     (never replaces a file that's already there)

And to add up listening stats (see include/Stats.hpp):

    GET  /stats                   -> JSON list of every device's stats
    POST /stats?device=<id>       -> saves the phone's own stats (replaces
                                     its older copy, never anyone else's)

And for playlists, likes and sound presets (see include/Collection.hpp):

    GET  /collection              -> the PC's own collection.json
    POST /collection?device=<id>  -> saves the phone's copy in the sync folder;
                                     desktop crimmusic merges it into its own

Run it with:  python3 server/crimserver.py        (default port 8765)
Only uses the Python standard library, plus the yt-dlp and ffmpeg programs.
Anyone on your home network can use it while it runs.
"""
import json
import re
import subprocess
import sys
import tempfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
SYNC_TYPES = (".mp3", ".lrc")
MAX_UPLOAD = 300 * 1024 * 1024  # 300 MB, far more than any song
MAX_STATS = 20 * 1024 * 1024    # stats files are small; this is plenty
# Desktop crimmusic keeps its own stats in mine.json here; the phones' copies
# are saved next to it as <device>.json.
STATS_FOLDER = Path.home() / ".local" / "share" / "crimmusic" / "stats"
COLLECTION = STATS_FOLDER.parent / "collection.json"
SYNC_FOLDER = STATS_FOLDER.parent / "sync"
DEVICE_ID = re.compile(r"[a-z0-9-]{1,48}")


def music_folder():
    """The folder desktop crimmusic uses (read every time, in case it changed)."""
    settings = Path.home() / ".config" / "crimmusic" / "settings.txt"
    try:
        for line in settings.read_text().splitlines():
            if line.startswith("folder="):
                return Path(line[len("folder="):])
    except OSError:
        pass
    return Path.home() / "Music"


def sync_path(name):
    """The file for a name the phone sent, or None if the name isn't safe.
    Only plain .mp3/.lrc names, so the phone can't touch anything else."""
    if (not name or "/" in name or "\\" in name or "\0" in name or name.startswith(".")
            or not name.lower().endswith(SYNC_TYPES)):
        return None
    return music_folder() / name


def library():
    files = []
    for entry in music_folder().iterdir():
        if entry.is_file() and entry.name.lower().endswith(SYNC_TYPES) and not entry.name.startswith("."):
            files.append({"name": entry.name, "size": entry.stat().st_size})
    return files


def all_stats():
    result = []
    if not STATS_FOLDER.is_dir():
        return result
    for entry in sorted(STATS_FOLDER.glob("*.json")):
        try:
            data = json.loads(entry.read_text())
        except (OSError, ValueError):
            continue  # a broken file: skip it
        if isinstance(data, dict) and data.get("device"):
            result.append(data)
    return result


def save_stats(device, body):
    """Saves one device's stats. Returns an error message, or None if it worked."""
    if not DEVICE_ID.fullmatch(device) or device == "mine":
        return "bad device"
    try:
        data = json.loads(body)
    except ValueError:
        return "not json"
    if not isinstance(data, dict) or data.get("device") != device:
        return "device doesn't match"
    # Never let a phone replace the PC's own stats.
    mine = STATS_FOLDER / "mine.json"
    try:
        if json.loads(mine.read_text()).get("device") == device:
            return "that's the PC's id"
    except (OSError, ValueError, AttributeError):
        pass
    STATS_FOLDER.mkdir(parents=True, exist_ok=True)
    partial = STATS_FOLDER / f".{device}.json.part"
    partial.write_bytes(body)
    partial.replace(STATS_FOLDER / f"{device}.json")
    return None


def save_collection(device, body):
    """Saves a phone's playlists. Returns an error message, or None if it worked."""
    if not DEVICE_ID.fullmatch(device) or device == "pc":
        return "bad device"
    try:
        data = json.loads(body)
    except ValueError:
        return "not json"
    if not isinstance(data, dict) or not isinstance(data.get("playlists"), list):
        return "not a collection"
    SYNC_FOLDER.mkdir(parents=True, exist_ok=True)
    partial = SYNC_FOLDER / f".{device}.json.part"
    partial.write_bytes(body)
    partial.replace(SYNC_FOLDER / f"{device}.json")
    return None


def search(query, source):
    prefix = "ytsearch10:" if source == "youtube" else "scsearch10:"
    result = subprocess.run(
        ["yt-dlp", "--flat-playlist", "--dump-json", "--no-warnings", prefix + query],
        capture_output=True, text=True, timeout=60)
    if result.returncode != 0:
        raise RuntimeError(result.stderr.strip() or "yt-dlp failed")

    tracks = []
    for line in result.stdout.splitlines():
        if not line.strip():
            continue
        info = json.loads(line)
        tracks.append({
            "title": info.get("title") or "Unknown",
            "uploader": info.get("uploader") or info.get("channel") or "Unknown",
            "url": info.get("webpage_url") or info.get("url") or "",
            "duration": info.get("duration") or 0,
        })
    return tracks


def download(url):
    """Downloads one song as MP3 (with cover + tags) and returns its bytes."""
    with tempfile.TemporaryDirectory() as folder:
        result = subprocess.run(
            ["yt-dlp", "-x", "--audio-format", "mp3", "--embed-thumbnail", "--embed-metadata",
             "--no-playlist", "--no-warnings", "-P", folder, "-o", "song.%(ext)s", "--", url],
            capture_output=True, text=True, timeout=600)
        if result.returncode != 0:
            raise RuntimeError(result.stderr.strip() or "yt-dlp failed")
        return (Path(folder) / "song.mp3").read_bytes()


class Handler(BaseHTTPRequestHandler):
    def send(self, status, body, content_type):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def send_error_text(self, status, message):
        self.send(status, message.encode(), "text/plain; charset=utf-8")

    def do_GET(self):
        address = urlparse(self.path)
        params = {key: values[0] for key, values in parse_qs(address.query).items()}
        try:
            if address.path == "/search":
                query = params.get("q", "").strip()
                if not query:
                    return self.send_error_text(400, "missing q")
                tracks = search(query, params.get("source", "soundcloud"))
                self.send(200, json.dumps(tracks).encode(), "application/json")
            elif address.path == "/download":
                url = params.get("url", "")
                if not url.startswith(("https://", "http://")):
                    return self.send_error_text(400, "bad url")
                self.send(200, download(url), "audio/mpeg")
            elif address.path == "/stats":
                self.send(200, json.dumps(all_stats()).encode(), "application/json")
            elif address.path == "/collection":
                body = COLLECTION.read_bytes() if COLLECTION.is_file() else b"{}"
                self.send(200, body, "application/json")
            elif address.path == "/library":
                self.send(200, json.dumps(library()).encode(), "application/json")
            elif address.path == "/file":
                path = sync_path(params.get("name", ""))
                if path is None or not path.is_file():
                    return self.send_error_text(404, "no such file")
                self.send(200, path.read_bytes(), "application/octet-stream")
            else:
                self.send_error_text(404, "not found")
        except Exception as error:  # report the problem to the phone instead of crashing
            print("error:", error, file=sys.stderr)
            self.send_error_text(500, str(error)[-300:])

    def do_POST(self):
        address = urlparse(self.path)
        params = {key: values[0] for key, values in parse_qs(address.query).items()}
        try:
            if address.path in ("/stats", "/collection"):
                length = int(self.headers.get("Content-Length") or -1)
                if length < 0 or length > MAX_STATS:
                    return self.send_error_text(400, "bad size")
                data = self.rfile.read(length)
                save = save_stats if address.path == "/stats" else save_collection
                problem = save(params.get("device", ""), data)
                if problem:
                    return self.send_error_text(400, problem)
                print(address.path[1:], "from:", params.get("device"))
                return self.send(200, b"ok", "text/plain")
            if address.path != "/upload":
                return self.send_error_text(404, "not found")
            path = sync_path(params.get("name", ""))
            length = int(self.headers.get("Content-Length") or -1)
            if path is None:
                return self.send_error_text(400, "bad name")
            if length < 0 or length > MAX_UPLOAD:
                return self.send_error_text(400, "bad size")
            data = self.rfile.read(length)
            if len(data) != length:
                return self.send_error_text(400, "upload was cut off")
            if path.exists():
                return self.send_error_text(409, "already there")
            # Write to a hidden temporary file first and rename it when it's
            # complete, so crimmusic never sees half a song.
            partial = path.with_name("." + path.name + ".part")
            partial.write_bytes(data)
            partial.rename(path)
            print("synced:", path.name)
            self.send(200, b"ok", "text/plain")
        except Exception as error:
            print("error:", error, file=sys.stderr)
            self.send_error_text(500, str(error)[-300:])


if __name__ == "__main__":
    server = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    print(f"crimserver listening on port {PORT} (Ctrl+C to stop)")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
