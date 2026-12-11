from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import os
from pathlib import Path
import secrets
import socket
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from threading import Thread


token_path = f"/d/{secrets.token_hex(16)}/"
status = {
    "appVersion": "test", "screen": "player",
    "nowPlaying": {"route": "Direct", "atmosDeclaration": "atmos", "immersive": "DolbyAtmos"},
}
summary = "[dv] summary route=Direct"
calls = []


class Stub(BaseHTTPRequestHandler):
    def do_GET(self):
        routes = {
            "status.json": json.dumps(status),
            "log?since=0": json.dumps({"lines": [{"seq": 1, "text": summary}], "next": 1}),
            "summary": summary + "\n",
            "tvreport.txt": "Nuvio Noir - This TV\n",
        }
        endpoint = self.path.removeprefix(token_path)
        if endpoint not in routes:
            self.send_error(404)
            return
        calls.append(endpoint)
        data = routes[endpoint].encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *_):
        pass


loopback = socket.inet_ntoa(struct.pack("!I", socket.INADDR_LOOPBACK))
with TemporaryDirectory() as temp, HTTPServer((loopback, 0), Stub) as server:
    thread = Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        addr = f"http://{loopback}:{server.server_port}{token_path}"
        url_file = Path(temp) / "url"
        url_file.write_text(addr + "\n", encoding="utf-8")
        url_file.chmod(0o600)
        watch = Path(__file__).resolve().parents[2] / "tools/diag/watch.py"
        proc = subprocess.run([sys.executable, str(watch), "--url-file", str(url_file), "--once"],
                              env={**os.environ, "HOME": temp}, check=True, capture_output=True, text=True, timeout=10)
        assert addr not in proc.stdout and "Playback started" in proc.stdout
        assert sorted(calls) == ["log?since=0", "status.json", "summary", "tvreport.txt"]
        run, = (Path(temp) / "nuvio-noir-diag").iterdir()
        assert set(p.name for p in run.iterdir()) == {"app.log", "status.jsonl", "summary.md", "tvreport.txt"}
        assert json.loads((run / "status.jsonl").read_text()) == status
        assert (run / "app.log").read_text() == f"1 {summary}\n"
        assert (run / "summary.md").read_text().count(summary) == 1
        assert "TV immersive — DolbyAtmos" in (run / "summary.md").read_text()
        assert (run / "tvreport.txt").read_text() == "Nuvio Noir - This TV\n"
    finally:
        server.shutdown()
        thread.join()

print("watch.py --once passed")
