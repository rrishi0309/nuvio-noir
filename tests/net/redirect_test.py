"""Two loopback origins with routes for same-origin, cross-origin and return redirects."""
import os
import subprocess
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

seen = []
servers = []

class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_POST(self):
        self.do_GET()

    def do_GET(self):
        origin = servers.index(self.server)
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        present = tuple(self.headers.get(k) is not None for k in ("Authorization", "Cookie", "X-Addon"))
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
print("Account redirects refused and addon headers stayed on their origin")
