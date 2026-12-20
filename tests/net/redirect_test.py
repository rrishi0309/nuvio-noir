"""Two loopback origins with routes for same-origin, cross-origin and return redirects."""
import os
import socket
import subprocess
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

seen = []
servers = []
reads = []
replays = []
converter_attempts = []


def box(kind, data):
    return (len(data) + 8).to_bytes(4, "big") + kind + data


def track(kind):
    return box(b"trak", box(b"mdia", box(b"hdlr", bytes(8) + kind)))


header = box(b"ftyp", b"isom")
movie = box(b"moov", track(b"vide") + track(b"soun"))
previews = {
    "/preview": header + movie + box(b"mdat", bytes(150000)),
    "/fragment": header + box(b"moov", track(b"vide") + box(b"mvex", b"")),
    "/damaged": header + movie[:-3],
    "/audio": header + box(b"moov", track(b"soun")),
}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_POST(self):
        self.do_GET()

    def do_GET(self):
        origin = servers.index(self.server)
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        present = tuple(self.headers.get(k) is not None for k in ("Authorization", "Cookie", "X-Addon"))
        if self.path == "/converter-down":
            converter_attempts.append((self.headers.get("Range"), self.headers.get("Cache-Control")))
            self.send_response(302)
            self.send_header("Location", f"http://127.0.0.1:{offline_port}/expired")
            self.end_headers()
            return
        if self.path.startswith("/retry-"):
            fresh = "no-cache" in self.headers.get("Cache-Control", "")
            replays.append((self.path, origin, self.headers.get("Range"), present, fresh))
            if origin == 0:
                up = self.path in ("/retry-denied", "/retry-short") or (fresh and self.path != "/retry-down")
                port = servers[1].server_port if up else offline_port
                self.send_response(302)
                self.send_header("Location", f"http://127.0.0.1:{port}{self.path}")
                self.end_headers()
            elif self.path == "/retry-denied":
                self.send_response(403)
                self.end_headers()
            else:
                self.send_response(206)
                self.send_header("Content-Range", "bytes 73-76/100")
                self.send_header("Content-Length", "4")
                self.end_headers()
                self.wfile.write(b"fi" if self.path == "/retry-short" else b"film")
            return
        if self.path in previews:
            data = previews[self.path]
            span = self.headers["Range"]
            start, end = map(int, span[6:].split("-"))
            end = min(end, len(data) - 1)
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {start}-{end}/{len(data)}")
            self.send_header("Content-Length", str(end - start + 1))
            self.end_headers()
            self.wfile.write(data[start:end + 1])
            return
        if self.path.startswith("/missing"):
            self.send_response(302)
            self.end_headers()
            return
        if self.path.startswith(("/range", "/old", "/new", "/wrong-", "/loop")):
            part = self.headers["Range"]
            refresh = self.headers.get("Cache-Control") == "no-cache"
            reads.append((self.path, part, refresh))
            if self.path.startswith("/loop") or (self.path == "/old" and part != "bytes=0-63") or origin == 0:
                self.send_response(302)
                if self.path.startswith("/loop"):
                    self.send_header("Location", self.path)
                elif self.path == "/old":
                    self.send_header("Location", "/do-not-follow")
                elif part == "bytes=0-63":
                    path = ("/new" if refresh else "/old") if self.path == "/range" else self.path
                    self.send_header("Location", f"http://localhost:{servers[1].server_port}{path}")
                self.end_headers()
                return
            size = 90000000001 if self.path == "/wrong-size" else 90000000000
            data = b"X" if self.path == "/wrong-prefix" else b"H" if part == "bytes=0-63" else b"V"
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {part[6:]}/{size}")
            self.send_header("Content-Length", "64")
            self.end_headers()
            self.wfile.write(data * 64)
            return
        seen.append((origin, self.path, self.command, present, self.headers.get("Range"), bool(body)))
        urls = [f"http://127.0.0.1:{server.server_port}" for server in servers]
        redirect = {
            (0, "/account"): (307, urls[1] + "/leak"),
            (0, "/read"): (308, urls[1] + "/leak"),
            (0, "/addon"): (302, "/same"),
            (0, "/same"): (302, urls[1] + "/other"),
            (1, "/other"): (302, urls[0] + "/return"),
        }.get((origin, self.path))
        if redirect:
            self.send_response(redirect[0])
            self.send_header("Location", redirect[1])
        else:
            self.send_response(200)
        self.end_headers()

for _ in range(2):
    servers.append(ThreadingHTTPServer(("127.0.0.1", 0), Handler))
# Allocate the unreachable destination after binding both real servers.
with socket.socket() as offline:
    offline.bind(("127.0.0.1", 0))
    offline_port = offline.getsockname()[1]
for server in servers:
    threading.Thread(target=server.serve_forever, daemon=True).start()

env = os.environ.copy()
env["NO_PROXY"] = env["no_proxy"] = "*"
subprocess.run([sys.argv[1], f"http://127.0.0.1:{servers[0].server_port}"], env=env, check=True, timeout=25)
custom, stripped = (True, True, True), (False, False, False)
assert seen[:2] == [
    (0, "/account", "POST", custom, None, True),
    (0, "/read", "GET", custom, None, False),
], seen
for offset, byte_range in ((2, None), (6, "bytes=0-1")):
    assert seen[offset:offset + 4] == [
        (0, "/addon", "GET", custom, byte_range, False),
        (0, "/same", "GET", custom, byte_range, False),
        (1, "/other", "GET", stripped, byte_range, False),
        (0, "/return", "GET", stripped, byte_range, False),
    ], seen
assert len(seen) == 10, seen
for path, hops in (("/retry-range", [0, 0, 1]), ("/retry-headers", [0, 0, 1]), ("/retry-down", [0, 0]),
                   ("/retry-denied", [0, 1]), ("/retry-short", [0, 1])):
    calls = [entry for entry in replays if entry[0] == path]
    assert [a[1] for a in calls] == hops, calls
    for _, origin, span, sent, fresh in calls:
        assert span == "bytes=73-76" and sent == (custom if path == "/retry-headers" and not origin else stripped), calls
    if hops[1] == 0:
        assert not calls[0][4] and calls[1][4], calls
print("Proxy renewed failed redirects once, preserving the range and stopping on denial or partial data")
opening, late = "bytes=0-63", "bytes=74368048960-74368049023"
assert converter_attempts == [(opening, None)] + [(opening, "no-cache")] * 3, converter_attempts
assert reads[:7] == [("/range", opening, False), ("/old", opening, False), ("/old", late, False),
                     ("/range", late, True), ("/range", opening, True), ("/new", opening, True),
                     ("/new", late, False)], reads
assert len(reads) == 7 + 2 * 3 + 6, reads
print("Converted video resumed at the original offset. Wrong files and redirect loops rejected")
print("Muted loopback reads across seek offsets, stale links and invalid indexes passed")
print("Account redirects refused and addon headers stayed on their origin")
