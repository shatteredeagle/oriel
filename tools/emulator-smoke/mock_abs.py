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
  POST /api/items/<id>/play        fixtures/play-session.json (no audio is served); session sync/close and progress writes answer 200

Test control (not part of ABS):
  GET  /__mock/log                 JSON list of every request seen: {t, method, path, status, auth}
  POST /__mock/expire              forget all access tokens: the next authorised call is a 401 (refresh tokens stay valid)
  POST /__mock/revoke              forget every token, access and refresh
  POST /__mock/reset-log           clear the request log only
  POST /__mock/reset               clear the request log and restore the seed token

The seed token (default SEED.access.token) is what dev-seed.json carries.
Usage: mock_abs.py [--port 8099] [--seed-token T] [--fixtures DIR]
"""
import argparse, base64, json, os, sys, threading, time, uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

PNG = base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kgAAAABJRU5ErkJggg==")

class State:
    def __init__(self, seed, fixtures):
        self.lock = threading.Lock()
        self.fx = fixtures
        self.seed = seed
        self.reset()

    def reset(self):
        with self.lock:
            self.access = {self.seed}
            self.refresh = set()
            self.log = []

    def load(self, name):
        with open(os.path.join(self.fx, name), "rb") as f:
            return json.load(f)

S = None
ABP_AUDIO = None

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

    def _audio(self):
        """Serve --audio FILE as every session track, with Range support (AVPlayer needs it)."""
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

    def _route(self, method):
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
        if p.startswith("/public/session/") and "/track/" in p and ABP_AUDIO:
            return self._audio()
        if not p.startswith("/api/"):
            return self._send(404, "Not Found", "text/plain")
        if not self._authed():
            return self._send(401, "Unauthorized", "text/plain")
        if p == "/api/me":
            return self._send(200, S.load("me.json"))
        if p == "/api/libraries":
            return self._send(200, S.load("libraries.json"))
        parts = p.strip("/").split("/")
        if len(parts) == 4 and parts[1] == "libraries" and parts[3] == "items":
            if parts[2] == "850bfee2-177f-57f1-a7aa-2a41c8bc833c":
                return self._send(200, S.load("library-items.json"))
            return self._send(200, {"results": [], "total": 0, "limit": 0, "page": 0})
        if len(parts) == 4 and parts[1] == "items" and parts[3] == "cover":
            return self._send(200, PNG, "image/png")
        if len(parts) == 4 and parts[1] == "items" and parts[3] == "play" and method == "POST":
            return self._send(200, S.load("play-session.json"))
        if len(parts) >= 3 and parts[1] in ("session", "me") and method in ("POST", "PATCH", "DELETE"):
            return self._send(200, {"success": True})
        if len(parts) == 5 and parts[1] == "items" and parts[3] == "file" and method == "GET":
            # an audio file for the download scenario: 256 KB of silence-ish bytes (the downloader does not decode it)
            return self._send(200, bytes(262144), "audio/mpeg")
        if len(parts) == 3 and parts[1] == "items":
            # no "tracks" here: the download planner prefers them but they carry no file id (only audioFiles do)
            item = S.load("item-expanded.json")
            item.get("media", {}).pop("tracks", None)
            return self._send(200, item)
        if len(parts) >= 3 and parts[1] == "me" and parts[2] == "progress":
            return self._send(404, {"error": "no progress"})
        return self._send(404, {"error": "not mocked"})

    def _handle(self, method):
        self._code = 0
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
        if not self.path.startswith("/__mock/"):
            self._record(method, urlparse(self.path).path)

    def do_GET(self): self._handle("GET")
    def do_POST(self): self._handle("POST")
    def do_PATCH(self): self._handle("PATCH")
    def do_DELETE(self): self._handle("DELETE")


def main():
    global S
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8099)
    ap.add_argument("--seed-token", default="SEED.access.token")
    ap.add_argument("--fixtures", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "fixtures"))
    ap.add_argument("--audio", default=None, help="serve this audio file for /public/session/*/track/*")
    a = ap.parse_args()
    global ABP_AUDIO
    ABP_AUDIO = a.audio
    S = State(a.seed_token, a.fixtures)
    srv = ThreadingHTTPServer(("0.0.0.0", a.port), H)
    srv.daemon_threads = True
    print("mock ABS on :%d" % a.port, flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
