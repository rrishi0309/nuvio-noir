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
    "nowPlaying": {"route": "Direct", "atmosDeclaration": "atmos", "immersive": "DolbyAtmos",
                   "seekCount": 4, "rebufferCount": 0, "lastSeekConfirmMs": 123, "proxyInputAheadSeconds": 4.25},
}
summary = "[dv] summary route=Direct"
calls = []
overrides = {}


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
        data = overrides.get(endpoint, routes[endpoint]).encode()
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
        def run_watch(home=temp):
            return subprocess.run([sys.executable, str(watch), "--url-file", str(url_file), "--once"],
                                  env={**os.environ, "HOME": str(home)}, check=False,
                                  capture_output=True, text=True, timeout=10)

        proc = run_watch()
        assert proc.returncode == 0, proc.stderr
        assert addr not in proc.stdout and "Playback started" in proc.stdout
        assert sorted(calls) == ["log?since=0", "status.json", "summary", "tvreport.txt"]
        run, = (Path(temp) / "nuvio-noir-diag").iterdir()
        assert set(p.name for p in run.iterdir()) == {"app.log", "status.jsonl", "summary.md", "tvreport.txt"}
        assert json.loads((run / "status.jsonl").read_text()) == status
        assert (run / "app.log").read_text() == f"1 {summary}\n"
        assert (run / "summary.md").read_text().count(summary) == 1
        assert "TV immersive — DolbyAtmos" in (run / "summary.md").read_text()
        report = (run / "summary.md").read_text()
        assert "Rebuffers — 0" in report and "Last confirmed seek (ms) — 123" in report
        assert "Converter input ahead (s) — 4.25" in report and "Starfish ready events" not in report
        assert (run / "tvreport.txt").read_text() == "Nuvio Noir - This TV\n"
        base = Path(temp) / "nuvio-noir-diag"

        def new_run(route, content, ok):
            before = set(base.iterdir())
            overrides[route] = content
            try:
                result = run_watch()
            finally:
                del overrides[route]
            assert (result.returncode == 0) == ok, result.stderr
            assert "Traceback" not in result.stderr
            session, = set(base.iterdir()) - before
            return result, session

        for malformed in ({"nowPlaying": [{"route": "Direct"}]}, {"caps": [1]},
                          {"nowPlaying": {"fps": "fast"}}, {"uptimeSeconds": True}):
            _, session = new_run("status.json", json.dumps(malformed), False)
            assert not (session / "status.jsonl").exists()
        _, session = new_run("status.json", '{"nowPlaying":' + '[' * 5000 + '0' + ']' * 5000 + '}', False)
        assert not (session / "status.jsonl").exists()
        for last in ({"seq": 2, "text": [summary]}, {"seq": True, "text": summary},
                     {"seq": 1, "text": summary}, {"seq": 2, "text": "line\nbreak"}):
            malformed = {"lines": [{"seq": 1, "text": summary}, last], "next": 2}
            _, session = new_run("log?since=0", json.dumps(malformed), False)
            assert not (session / "app.log").exists()

        with_controls = {"nowPlaying": {"route": "Di\x1brect", "fallback": "Re\u202eload"}}
        proc, session = new_run("status.json", json.dumps(with_controls), True)
        assert "Route — Direct" in proc.stdout and "Fallback — Reload" in proc.stdout
        assert "\x1b" not in proc.stdout and "\u202e" not in proc.stdout
        assert "\x1b" not in (session / "summary.md").read_text()
        _, session = new_run("summary", "\n".join(f"[dv] summary fixture {i:03d}" for i in range(100)), True)
        kept = (session / "summary.md").read_text()
        assert kept.count("[dv] summary fixture") == 64
        assert "fixture 035" not in kept and "fixture 036" in kept and "fixture 099" in kept

        symlink_home = Path(temp) / "symlink-home"
        symlink_home.mkdir()
        outside = Path(temp) / "outside"
        outside.mkdir()
        (symlink_home / base.name).symlink_to(outside, target_is_directory=True)
        proc = run_watch(symlink_home)
        assert proc.returncode == 1 and not list(outside.iterdir())
    finally:
        server.shutdown()
        thread.join()

print("watch.py snapshot, malformed pages, controls, summary limits and symlink checks passed")
