"""Local transport failures and TMDB traffic counts through the production HTTP paths."""

import gzip
import json
import os
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
from collections import Counter
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

seen = Counter()
kept = set()
lock = threading.Lock()
validating = threading.Event()
release = threading.Event()
busy_catalogues = threading.Event()
release_catalogues = threading.Event()

class FixtureServer(ThreadingHTTPServer):
    def shutdown_request(self, request):
        # Leave the reset fixture's SO_LINGER in charge of closing the socket.
        self.close_request(request)

class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def reply(self, status, body, size=None):
        self.send_response(status)
        self.send_header("Content-Length", str(len(body) if size is None else size))
        self.end_headers()
        self.wfile.write(body)
        self.wfile.flush()

    def do_POST(self):
        self.rfile.read(int(self.headers["Content-Length"]))
        self.do_GET()

    def do_GET(self):
        route = urlsplit(self.path)
        query = parse_qs(route.query)
        name = (route.path, query.get("language", [""])[0], query.get("api_key", [""])[0])
        with lock:
            seen[name] += 1
            count = seen[name]
            if route.path == "/addon/keep-alive":
                kept.add(self)
        path = route.path
        whole = b'{"whole":true}'
        if path in ("/addon/reset", "/addon/short", "/addon/short-always", "/account") and (
            count == 1 or path.endswith(("always", "account"))
        ):
            self.reply(200, b'{"partial":', 80)
            if path == "/addon/reset":
                time.sleep(0.45)
                self.connection.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            self.close_connection = True
        elif path == "/addon/stall" and count == 1:
            time.sleep(7)
            self.close_connection = True
        elif path == "/addon/partial-stall":
            self.reply(200, b'{"partial":', 80)
            time.sleep(2)
            self.close_connection = True
        elif path == "/addon/rate-limit":
            self.reply(429, b"{}")
        elif path == "/addon/oversize":
            # The limit applies after content decoding, regardless of wire length.
            payload = gzip.compress(b"x" * (32 * 1024 * 1024 + 1), compresslevel=1)
            self.send_response(200)
            self.send_header("Content-Encoding", "gzip")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)
        elif path.startswith("/addon/"):
            self.reply(200, whole)
        elif path == "/find/tt10001":
            time.sleep(0.18)
            self.reply(200, b'{"movie_results":[{"id":42}],"tv_results":[]}')
        elif path == "/find/tt10002":
            self.reply(200, b'{"movie_results":[],"tv_results":[{"id":43}]}')
        elif path == "/movie/42":
            self.reply(200, json.dumps({
                "id": 42,
                "translations": {"translations": [
                    {"iso_639_1": "fr", "data": {"title": "Titre fixture"}}
                ]},
            }).encode())
        elif path == "/tv/43":
            self.reply(200, b'{"id":43,"seasons":[{"season_number":1,"episode_count":1}]}')
        elif path == "/tv/43/season/1":
            self.reply(200, b'{"episodes":[{"episode_number":1,"name":"Pilote fixture"}]}')
        elif path == "/errors":
            self.reply(503, b"{}")
        elif path == "/malformed":
            self.reply(200, b'{"looks":true}garbage')
        elif path == "/large":
            self.reply(200, b'{"large":"' + b'x' * (512 * 1024) + b'"}')
        elif path == "/catalog/hold":
            if count == 5:
                busy_catalogues.set()
            self.reply(200 if release_catalogues.wait(6) else 503, b"{}")
        elif path == "/catalog/busy":
            self.reply(200 if busy_catalogues.wait(2) else 503, b"{}")
        elif path == "/catalog/release":
            release_catalogues.set()
            self.reply(200, b"{}")
        elif path == "/listing":
            self.reply(200, whole)
        elif path == "/wait-for-validation":
            self.reply(200 if validating.wait(2) else 503, b"{}")
        elif path == "/release-validation":
            release.set()
            self.reply(200, b"{}")
        elif path == "/configuration":
            if name[2] == "fixture_late_key_12345":
                validating.set()
                assert release.wait(8)
            self.reply(200, b"{}")
        else:
            self.reply(404, b"{}")

server = FixtureServer(("127.0.0.1", 0), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
base = f"http://127.0.0.1:{server.server_port}"
first_key = "fixture_initial_key_12345"
next_key = "fixture_alternate_key_12345"
env = {**os.environ, "NO_PROXY": "*", "no_proxy": "*", "SB_TMDB": base}
with tempfile.TemporaryDirectory() as folder:
    Path(folder, "tmdb.key").write_text(first_key)
    Path(folder, "cache").mkdir()
    with Path(folder, "cache/sample").open("wb") as f:
        f.truncate(32 * 1024 * 1024 + 1)
    subprocess.run([sys.argv[1], base, folder], env=env, check=True, timeout=20)
with tempfile.TemporaryDirectory() as folder:
    Path(folder, "tmdb.key").write_text("fixture_legacy_key_12345")
    Path(folder, "tmdb.key.src").write_text("nuvio")
    subprocess.run([sys.argv[1], base, folder, "nuvio"], env=env, check=True, timeout=20)
    assert Path(folder, "tmdb.key").read_text() == "fixture_phone_key_12345"
    assert not Path(folder, "tmdb.key.src").exists()

assert seen == {
    ("/addon/reset", "", ""): 2,
    ("/addon/short", "", ""): 2,
    ("/addon/short-always", "", ""): 2,
    ("/addon/stall", "", ""): 2,
    ("/addon/partial-stall", "", ""): 1,
    ("/addon/rate-limit", "", ""): 1,
    ("/addon/large", "", ""): 1,
    ("/addon/oversize", "", ""): 1,
    ("/addon/keep-alive", "", ""): 8,
    ("/account", "", ""): 1,
    ("/find/tt10001", "", first_key): 1,
    ("/find/tt10001", "fr", first_key): 1,
    ("/movie/42", "fr", first_key): 1,
    ("/find/tt10002", "", first_key): 1,
    ("/tv/43", "fr", first_key): 1,
    ("/tv/43/season/1", "fr", first_key): 1,
    ("/errors", "", first_key): 2,
    ("/malformed", "", first_key): 2,
    ("/large", "", first_key): 2,
    ("/configuration", "", next_key): 1,
    ("/catalog/hold", "", ""): 5,
    ("/catalog/busy", "", ""): 1,
    ("/catalog/release", "", ""): 1,
    ("/listing", "", ""): 1,
    ("/wait-for-validation", "", ""): 1,
    ("/release-validation", "", ""): 1,
    ("/configuration", "", "fixture_late_key_12345"): 1,
    ("/configuration", "", "fixture_nuvio_key_12345"): 3,
    ("/configuration", "", "fixture_racing_key_12345"): 1,
    ("/configuration", "", "fixture_phone_key_12345"): 1,
    ("/find/tt10001", "", next_key): 1,
}, seen
assert len(kept) < seen["/addon/keep-alive", "", ""]
print("Addon retry budgets, TMDB response sharing and Nuvio key lifecycle passed")
