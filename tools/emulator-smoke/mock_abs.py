#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Tiny mock Audiobookshelf server for the emulator smoke test (Python stdlib only).

Serves the repo's fixtures/ so the app can sign in and load a library without a real server:
  GET  /ping                       {"success": true}
  POST /login                      user + accessToken/refreshToken (x-return-tokens) from fixtures/login-ok.json
  POST /auth/refresh               new token pair when x-refresh-token is a known refresh token
  GET  /api/me                     fixtures/me.json (needs a valid bearer token)
  GET  /api/libraries              fixtures/libraries.json
  GET  /api/libraries/<id>/items   fixtures/library-items.json (book library), empty for the others
  GET  /api/items/<id>/cover       a 1x1 PNG
  GET  /api/items/<id>?expanded=1  fixtures/item-expanded.json
  POST /api/items/<id>/play        fixtures/play-session.json; session sync/close and progress writes answer 200
  GET  /public/session/<id>/track/<n>   audio, only with --audio FILE (real file) or --synth (a silent 16-bit mono WAV as long as the
                                        track in play-session.json); Range supported. With --audio-auth it needs a valid bearer token.
  GET  /__audio/<n>                the same audio (target of the redirect modes below)
  GET  /api/items/<id>/ebook       (--ebooks) fixtures/tiny.epub for the ebook items EB_COOK / EB_PAIR, 404 "File not found" for any other id
  GET  /api/items/<id>/file/<ino>  256 KB of bytes, dripped in 16 KB chunks when a file delay is set

Test control (not part of ABS):
  GET  /__mock/log                 JSON list of every request seen: {t, method, path, status, auth}
  POST /__mock/expire              forget all access tokens: the next authorised call is a 401 (refresh tokens stay valid)
  POST /__mock/revoke              forget every token, access and refresh
  POST /__mock/reset-log           clear the request log only
  POST /__mock/reset               clear the request log and restore the seed token (and the seed refresh token)
  POST /__mock/audio-mode?mode=direct|redirect-same|redirect-cross[&target=URL]
                                   what a track url does: serve (default), 302 to /__audio/<n> on this server, or 302 to
                                   <target>/__audio/<n> (another origin: the player must refuse it and send no credentials)
  POST /__mock/ebooks?on=1|0       list the ebook items (EB_COOK, AU_PAIR + EB_PAIR) in the book library, or not (default off; --ebooks starts it on)
  POST /__mock/file-delay?ms=N     pause N ms between the 16 KB chunks of a download file (0: none)
  GET  /__mock/info                {"tracks": {...}} for the harness

The seed token (default SEED.access.token) is what dev-seed.json carries.
Usage: mock_abs.py [--port 8099] [--seed-token T] [--fixtures DIR]
"""
import argparse, base64, json, os, sys, threading, time, uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

PNG = base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kgAAAABJRU5ErkJggg==")

class State:
    def __init__(self, seed, fixtures, seed_refresh=None):
        self.lock = threading.Lock()
        self.fx = fixtures
        self.seed = seed
        self.seed_refresh = seed_refresh
        self.audio_mode = "direct"
        self.audio_target = ""
        self.file_delay_ms = 0
        self.progress = {}      # item id -> {"sec": ..., "at": ms}: another device's listening position (POST /__mock/progress)
        self.reset()

    def reset(self):
        with self.lock:
            self.access = {self.seed}
            self.refresh = {self.seed_refresh} if self.seed_refresh else set()
            self.log = []
            self.audio_mode = "direct"
            self.audio_target = ""
            self.file_delay_ms = 0
            self.progress = {}

    def load(self, name):
        with open(os.path.join(self.fx, name), "rb") as f:
            return json.load(f)

S = None
ABP_AUDIO = None
SYNTH = False
AUDIO_AUTH = False
WAV_RATE = 8000   # 16-bit mono: 16 KB per second of audio

def wav_header(seconds):
    n = int(seconds * WAV_RATE) * 2
    import struct
    return (b"RIFF" + struct.pack("<I", 36 + n) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, WAV_RATE, WAV_RATE * 2, 2, 16)
            + b"data" + struct.pack("<I", n)), n

class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "express-mock"

    def log_message(self, *a):
        pass

    def _send(self, code, body=b"", ctype="application/json"):
        if not isinstance(body, (bytes, bytearray)):
            body = json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("X-Powered-By", "Express")   # the app tells real ABS from a proxy by this header
        self.end_headers()
        self.wfile.write(body)
        self._code = code

    def _record(self, method, path):
        auth = self.headers.get("Authorization", "")
        tok = auth[7:] if auth.startswith("Bearer ") else ""
        with S.lock:
            S.log.append({"t": round(time.time(), 3), "method": method, "path": path,
                          "status": getattr(self, "_code", 0), "auth": tok[:12] + ("..." if len(tok) > 12 else "")})

    def _authed(self):
        auth = self.headers.get("Authorization", "")
        tok = auth[7:] if auth.startswith("Bearer ") else ""
        if not tok:   # covers are fetched with ?token=
            tok = (parse_qs(urlparse(self.path).query).get("token") or [""])[0]
        with S.lock:
            return tok in S.access

    def _body(self):
        raw = self._raw
        try:
            return json.loads(raw) if raw else {}
        except ValueError:
            return {}

    def _issue(self):
        a, r = "acc-" + uuid.uuid4().hex, "ref-" + uuid.uuid4().hex
        with S.lock:
            S.access.add(a)
            S.refresh.add(r)
        return a, r

    def _track_seconds(self, n):
        for t in S.load("play-session.json").get("audioTracks", []):
            if t.get("index") == n:
                return float(t.get("duration", 60))
        return 60.0

    def _audio(self, track=1):
        """Serve --audio FILE, or a synthetic silent WAV as long as the track, as a session track, with Range support."""
        if SYNTH and not ABP_AUDIO:
            return self._audio_synth(track)
        with open(ABP_AUDIO, "rb") as f:
            data = f.read()
        rng = self.headers.get("Range", "")
        total = len(data)
        if rng.startswith("bytes="):
            a, _, b = rng[6:].partition("-")
            start = int(a) if a else 0
            end = min(int(b), total - 1) if b else total - 1
            body = data[start:end + 1]
            self.send_response(206)
            self.send_header("Content-Range", "bytes %d-%d/%d" % (start, end, total))
        else:
            body = data
            self.send_response(200)
        self.send_header("Content-Type", "audio/mpeg")
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
        self._code = 206 if rng else 200

    def _audio_synth(self, track):
        head, n = wav_header(self._track_seconds(track))
        total = len(head) + n
        rng = self.headers.get("Range", "")
        start, end = 0, total - 1
        if rng.startswith("bytes="):
            a, _, b = rng[6:].partition("-")
            start = int(a) if a else 0
            end = min(int(b), total - 1) if b else total - 1
        if start >= total:
            return self._send(416, b"", "text/plain")
        self.send_response(206 if rng else 200)
        if rng:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (start, end, total))
        self.send_header("Content-Type", "audio/wav")
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(end - start + 1))
        self.end_headers()
        self._code = 206 if rng else 200
        self._record(self.command, urlparse(self.path).path)   # a long stream: logged when it starts, not when it ends
        self._recorded = True
        pos = start
        while pos <= end:
            m = min(end + 1, pos + 65536)
            chunk = bytearray(m - pos)
            if pos < len(head):
                k = min(len(head), m) - pos
                chunk[:k] = head[pos:pos + k]
            self.wfile.write(bytes(chunk))
            pos = m

    def _audio_route(self, track):
        """A track url: honours the audio mode (direct, same-origin redirect, cross-origin redirect) and --audio-auth."""
        if AUDIO_AUTH and not self._authed():
            return self._send(401, "Unauthorized", "text/plain")
        with S.lock:
            mode, target = S.audio_mode, S.audio_target
        if mode in ("redirect-same", "redirect-cross"):
            loc = ("" if mode == "redirect-same" else target.rstrip("/")) + "/__audio/%d" % track
            self.send_response(302)
            self.send_header("Location", loc)
            self.send_header("Content-Length", "0")
            self.end_headers()
            self._code = 302
            return
        return self._audio(track)

    def _route(self, method):
        global EBOOKS
        u = urlparse(self.path)
        p = u.path
        if p == "/ping":
            return self._send(200, {"success": True})
        if p.startswith("/__mock/"):
            if p == "/__mock/log":
                with S.lock:
                    return self._send(200, S.log)
            if p == "/__mock/expire":
                with S.lock:
                    S.access.clear()
                return self._send(200, {"ok": True})
            if p == "/__mock/revoke":
                with S.lock:
                    S.access.clear()
                    S.refresh.clear()
                return self._send(200, {"ok": True})
            if p == "/__mock/reset-log":
                with S.lock:
                    S.log.clear()
                return self._send(200, {"ok": True})
            if p == "/__mock/reset":
                S.reset()
                return self._send(200, {"ok": True})
            if p == "/__mock/audio-mode":
                q = parse_qs(u.query)
                with S.lock:
                    S.audio_mode = (q.get("mode") or ["direct"])[0]
                    S.audio_target = (q.get("target") or [""])[0]
                return self._send(200, {"ok": True, "mode": S.audio_mode})
            if p == "/__mock/ebooks":
                EBOOKS = (parse_qs(u.query).get("on") or ["1"])[0] == "1"
                return self._send(200, {"ok": True, "ebooks": EBOOKS})
            if p == "/__mock/progress":     # another device moved: /api/me now reports `sec` for item `id` (no id: forget them all)
                q = parse_qs(u.query)
                with S.lock:
                    if q.get("id"):
                        S.progress[q["id"][0]] = {"sec": float((q.get("sec") or ["0"])[0]), "at": int(time.time() * 1000)}
                    else:
                        S.progress = {}
                return self._send(200, {"ok": True})
            if p == "/__mock/file-delay":
                with S.lock:
                    S.file_delay_ms = int((parse_qs(u.query).get("ms") or ["0"])[0])
                return self._send(200, {"ok": True})
            if p == "/__mock/info":
                return self._send(200, {"tracks": {str(t.get("index")): t.get("duration") for t in S.load("play-session.json").get("audioTracks", [])}})
            return self._send(404, {"error": "unknown control"})
        if p == "/login" and method == "POST":
            b = self._body()
            if b.get("password") != "smoke-password":
                return self._send(401, "Unauthorized", "text/plain")
            user = S.load("login-ok.json")["user"]
            a, r = self._issue()
            user.update({"accessToken": a, "refreshToken": r})
            user.pop("token", None)
            return self._send(200, {"user": user, "userDefaultLibraryId": "850bfee2-177f-57f1-a7aa-2a41c8bc833c",
                                    "serverSettings": {"version": "2.19.0"}, "Source": "docker"})
        if p == "/auth/refresh" and method == "POST":
            rt = self.headers.get("x-refresh-token", "")
            with S.lock:
                ok = rt in S.refresh
            if not ok:
                return self._send(401, "Unauthorized", "text/plain")
            a, r = self._issue()
            user = S.load("login-ok.json")["user"]
            user.update({"accessToken": a, "refreshToken": r})
            user.pop("token", None)
            return self._send(200, {"user": user})
        if p.startswith("/public/session/") and "/track/" in p and (ABP_AUDIO or SYNTH):
            return self._audio_route(int(p.rsplit("/", 1)[1] or 1))
        if p.startswith("/__audio/") and (ABP_AUDIO or SYNTH):   # redirect target: carries no credentials of its own to check
            return self._audio(int(p.rsplit("/", 1)[1] or 1))
        if not p.startswith("/api/"):
            return self._send(404, "Not Found", "text/plain")
        if not self._authed():
            return self._send(401, "Unauthorized", "text/plain")
        if p == "/api/me":
            me = S.load("me.json")
            with S.lock:
                moved = dict(S.progress)
            for item, v in moved.items():
                rows = [r for r in me.setdefault("mediaProgress", []) if r.get("libraryItemId") == item]
                row = rows[0] if rows else {"id": "mp-" + item[:8], "libraryItemId": item, "episodeId": None, "duration": 10000.0, "isFinished": False}
                if not rows: me["mediaProgress"].append(row)
                row["currentTime"] = v["sec"]; row["progress"] = min(1.0, v["sec"] / row["duration"]); row["lastUpdate"] = v["at"]
            return self._send(200, me)
        if p == "/api/libraries":
            return self._send(200, S.load("libraries.json"))
        parts = p.strip("/").split("/")
        if len(parts) == 4 and parts[1] == "libraries" and parts[3] == "items":
            if parts[2] == "850bfee2-177f-57f1-a7aa-2a41c8bc833c":
                d = S.load("library-items.json")
                if EBOOKS:
                    d["results"] = [ebook_item(EB_COOK, "Dungeon Anachrist Cookbook", "Test Cook"),
                                    ebook_item(AU_PAIR, "Paired Tale", "Pat Author", 1),
                                    ebook_item(EB_PAIR, "Paired Tale", "Pat Author")] + d["results"]
                    d["total"] = len(d["results"])
                return self._send(200, d)
            return self._send(200, {"results": [], "total": 0, "limit": 0, "page": 0})
        if len(parts) == 4 and parts[1] == "items" and parts[3] == "cover":
            return self._send(200, PNG, "image/png")
        if len(parts) == 4 and parts[1] == "items" and parts[3] == "play" and method == "POST":
            sess = S.load("play-session.json")
            sess["libraryItemId"] = parts[2]   # the core ignores a session that answers for another item
            return self._send(200, sess)
        if len(parts) >= 3 and parts[1] in ("session", "me") and method in ("POST", "PATCH", "DELETE"):
            return self._send(200, {"success": True})
        if len(parts) == 4 and parts[1] == "items" and parts[3] == "ebook" and method == "GET":
            if EBOOKS and parts[2] in (EB_COOK, EB_PAIR):
                with open(os.path.join(S.fx, "tiny.epub"), "rb") as f:
                    return self._send(200, f.read(), "application/epub+zip")
            return self._send(404, b"File not found", "text/plain")
        if len(parts) == 5 and parts[1] == "items" and parts[3] == "file" and method == "GET":
            # an audio file for the download scenario: 256 KB of silence-ish bytes (the downloader does not decode it)
            with S.lock:
                delay = S.file_delay_ms
            if delay <= 0:
                return self._send(200, bytes(262144), "audio/mpeg")
            self.send_response(200)
            self.send_header("Content-Type", "audio/mpeg")
            self.send_header("Content-Length", "262144")
            self.send_header("X-Powered-By", "Express")
            self.end_headers()
            self._code = 200
            for _ in range(16):
                self.wfile.write(bytes(16384))
                self.wfile.flush()
                time.sleep(delay / 1000.0)
            return
        if len(parts) == 3 and parts[1] == "items":
            # no "tracks" here: the download planner prefers them but they carry no file id (only audioFiles do)
            item = S.load("item-expanded.json")
            item["id"] = parts[2]   # the download plan is filed under the id the item answers with
            item.get("media", {}).pop("tracks", None)
            return self._send(200, item)
        if len(parts) >= 3 and parts[1] == "me" and parts[2] == "progress":
            return self._send(404, {"error": "no progress"})
        return self._send(404, {"error": "not mocked"})

    def _handle(self, method):
        self._code = 0
        self._recorded = False
        # Always consume the request body, routed or not: HTTP/1.1 keep-alive reuses the connection, and unread bytes (the JSON
        # of a POST /play) would be parsed as the start of the next request on it (501, and that request is lost).
        n = int(self.headers.get("Content-Length") or 0)
        self._raw = self.rfile.read(n) if n else b""
        try:
            self._route(method)
        except Exception as e:   # keep the mock alive, make the failure visible
            sys.stderr.write("mock error: %r\n" % (e,))
            try:
                self._send(500, {"error": str(e)})
            except Exception:
                pass
        if not self.path.startswith("/__mock/") and not self._recorded:
            self._record(method, urlparse(self.path).path)

    def do_GET(self): self._handle("GET")
    def do_POST(self): self._handle("POST")
    def do_PATCH(self): self._handle("PATCH")
    def do_DELETE(self): self._handle("DELETE")


EBOOKS = False
EB_COOK = "eb-cookbook-0001"      # an ebook-only item ("Dungeon Anachrist Cookbook")
EB_PAIR = "eb-paired-0001"        # the ebook edition of "Paired Tale", whose audio edition is AU_PAIR: the client merges the two into one entry
AU_PAIR = "au-paired-0001"


def ebook_item(iid, title, author, num_audio=0):
    """A minified library item as ABS lists it: an ebook only (no audio) unless num_audio > 0 (then audio only)."""
    media = {"id": "m-" + iid, "metadata": {"title": title, "titleIgnorePrefix": title, "subtitle": None, "authorName": author,
                                            "authorNameLF": author, "narratorName": "", "seriesName": "", "genres": [], "language": "English"},
             "coverPath": None, "tags": [], "numTracks": num_audio, "numAudioFiles": num_audio, "numChapters": 0,
             "duration": 120.0 * num_audio, "size": 4096}
    if not num_audio:
        media["ebookFormat"] = "epub"
    return {"id": iid, "ino": "ino-" + iid, "libraryId": "850bfee2-177f-57f1-a7aa-2a41c8bc833c", "isFile": False, "addedAt": 1767641668000,
            "updatedAt": 1767641668000, "isMissing": False, "isInvalid": False, "mediaType": "book", "media": media, "numFiles": 1, "size": 4096}


def main():
    global S, EBOOKS
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8099)
    ap.add_argument("--seed-token", default="SEED.access.token")
    ap.add_argument("--fixtures", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "fixtures"))
    ap.add_argument("--audio", default=None, help="serve this audio file for /public/session/*/track/*")
    ap.add_argument("--synth", action="store_true", help="serve a silent WAV as long as each track instead (no file needed)")
    ap.add_argument("--audio-auth", action="store_true", help="track urls need a valid bearer token (else 401)")
    ap.add_argument("--ebooks", action="store_true", help="list an ebook-only item and an audio+ebook pair, and serve their /ebook")
    ap.add_argument("--seed-refresh", default=None, help="a refresh token that is valid from the start (dev-seed.json 'refresh')")
    a = ap.parse_args()
    global ABP_AUDIO, SYNTH, AUDIO_AUTH
    ABP_AUDIO = a.audio
    EBOOKS = a.ebooks
    SYNTH = a.synth
    AUDIO_AUTH = a.audio_auth
    S = State(a.seed_token, a.fixtures, a.seed_refresh)
    srv = ThreadingHTTPServer(("0.0.0.0", a.port), H)
    srv.daemon_threads = True
    print("mock ABS on :%d" % a.port, flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
