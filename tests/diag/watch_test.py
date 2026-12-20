from collections import deque
from contextlib import redirect_stdout
from http.server import BaseHTTPRequestHandler, HTTPServer
import importlib.util
from io import StringIO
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
from unittest.mock import patch


token_path = f"/d/{secrets.token_hex(16)}/"
status = {
    "appVersion": "test", "screen": "player",
    "nowPlaying": {"route": "Direct", "atmosDeclaration": "atmos", "immersive": "DolbyAtmos",
                   "audioCodec": "EAC3", "proxyInputHttp": 302, "proxyInputError": 5,
                   "seekCount": 4, "rebufferCount": 0, "lastSeekConfirmMs": 123, "proxyInputAheadSeconds": 4.25},
}
summary = "[dv] summary route=Direct"
calls = []
overrides = {}


def log_page(first, last):
    return json.dumps({"lines": [{"seq": i, "text": f"[fixture] line {i}"} for i in range(first, last + 1)],
                       "next": last})


class Stub(BaseHTTPRequestHandler):
    def do_GET(self):
        routes = {
            "status.json": json.dumps(status),
            "log?since=0": json.dumps({"lines": [{"seq": 1, "text": summary}], "next": 1}),
            "summary": summary + "\n",
            "tvreport.txt": "Nuvio Noir - This TV\n",
        }
        endpoint = self.path.removeprefix(token_path)
        if endpoint not in routes and endpoint not in overrides:
            self.send_error(404)
            return
        calls.append(endpoint)
        data = overrides.get(endpoint, routes.get(endpoint))
        if isinstance(data, deque):
            data = data.popleft()
        if isinstance(data, int):
            self.send_error(data)
            return
        data = data.encode()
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
        secret = token_path.split("/")[2]
        url_file = Path(temp) / "url"
        url_file.write_text(addr + "\n", encoding="utf-8")
        url_file.chmod(0o600)
        watch = Path(__file__).resolve().parents[2] / "tools/diag/watch.py"

        def run_watch(home=temp, live=True, extra=()):
            args = [sys.executable, str(watch), "--url-file", str(url_file), "--once"]
            if live:
                args.append("--live")
            return subprocess.run([*args, *extra],
                                  env={**os.environ, "HOME": str(home)}, check=False,
                                  capture_output=True, text=True, timeout=10)

        proc = run_watch()
        assert proc.returncode == 0, proc.stderr
        assert addr not in proc.stdout and "Playback started" in proc.stdout
        assert "Last input HTTP status — 302" in proc.stdout and "Audio codec — EAC3" in proc.stdout
        assert f"1 {summary}" in proc.stdout
        assert sorted(calls) == ["log?since=0", "status.json", "summary", "tvreport.txt"]
        run, = (Path(temp) / "nuvio-noir-diag").iterdir()
        assert set(p.name for p in run.iterdir()) == {"app.log", "status.jsonl", "summary.md", "tvreport.txt"}
        assert json.loads((run / "status.jsonl").read_text()) == status
        assert (run / "app.log").read_text() == f"1 {summary}\n"
        assert (run / "summary.md").read_text().count(summary) == 1
        assert "TV immersive — DolbyAtmos" in (run / "summary.md").read_text()
        report = (run / "summary.md").read_text()
        assert "Last input HTTP status — 302" in report and "Audio codec — EAC3" in report
        assert "Rebuffers — 0" in report and "Last confirmed seek (ms) — 123" in report
        assert "Converter input ahead (s) — 4.25" in report and "Starfish ready events" not in report
        assert (run / "tvreport.txt").read_text() == "Nuvio Noir - This TV\n"
        base = Path(temp) / "nuvio-noir-diag"
        proc = run_watch(live=False)
        assert proc.returncode == 0 and "Playback started" in proc.stdout
        assert summary not in proc.stdout
        for extra in ([addr, addr], [f"--once={addr}"], [addr, secret]):
            proc = run_watch(extra=extra)
            assert proc.returncode == 2 and secret not in proc.stdout + proc.stderr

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

        second_page = json.dumps({"lines": [{"seq": 501, "text": f"[fixture] line\x1b 501 {addr} {secret}"},
                                            {"seq": 502, "text": "[fixture] line 502"}],
                                  "next": 502})
        overrides.update({"status.json": 503, "tvreport.txt": 503, "log?since=500": second_page})
        proc, session = new_run("log?since=0", log_page(1, 500), True)
        overrides.clear()
        assert "Playback status is unavailable." in proc.stdout
        assert "Device report is unavailable." in proc.stdout
        assert "Playback status unavailable." in (session / "summary.md").read_text()
        assert not (session / "status.jsonl").exists() and not (session / "tvreport.txt").exists()
        log = (session / "app.log").read_text()
        expected = [f"{i} [fixture] line {i}" for i in range(1, 503)]
        expected[500] += " [redacted] [redacted]"
        assert log.splitlines() == expected
        assert proc.stdout.splitlines()[2:-1] == expected
        assert addr not in proc.stderr and secret not in proc.stderr

        # Run the polling loop against loopback fixtures without waiting for the real clock.
        class Clock:
            now = 0.0

            def monotonic(self):
                return self.now

            def sleep(self, seconds):
                self.now += seconds
                if self.now >= 6:
                    raise KeyboardInterrupt

        spec = importlib.util.spec_from_file_location("diag_watch", watch)
        watcher = importlib.util.module_from_spec(spec)
        with patch.object(sys, "dont_write_bytecode", True):
            spec.loader.exec_module(watcher)

        overrides.update({
            "status.json": deque([503, 503, json.dumps(status)]),
            "log?since=0": deque([404, log_page(1, 500)]),
            "log?since=500": log_page(501, 502),
            "log?since=502": deque([503, log_page(503, 503)]),
            "log?since=503": log_page(1, 2),
            "log?since=2": log_page(3, 2),
        })
        calls.clear()
        terminal = StringIO()
        with patch.object(watcher, "time", Clock()), patch.dict(os.environ, HOME=temp), redirect_stdout(terminal):
            with watcher.output_directory() as (session, fd):
                try:
                    watcher.Session(fd, watcher.Feed(addr), live=True).watch()
                except KeyboardInterrupt:
                    pass
        assert all(not value for value in overrides.values() if isinstance(value, deque))
        overrides.clear()
        assert [c for c in calls if c.startswith("log?")] == [
            "log?since=0", "log?since=0", "log?since=500", "log?since=502",
            "log?since=502", "log?since=503", "log?since=2",
        ]
        expected = [f"{i} [fixture] line {i}" for i in [*range(1, 504), 1, 2]]
        assert (session / "app.log").read_text().splitlines() == expected
        assert json.loads((session / "status.jsonl").read_text()) == status
        output = terminal.getvalue()
        assert output.count("Diagnostics feed is unavailable.") == 2
        assert output.count("Diagnostics feed is reachable again.") == 2
        assert output.count("Playback status is unavailable.") == 1
        assert output.count("Playback status is available again.") == 1
        assert output.count("App log sequence restarted.") == 1
        assert [line for line in output.splitlines() if "[fixture]" in line] == expected
        assert addr not in output and secret not in output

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

print("watch.py snapshots, live paging, restart recovery, unavailable status, scrubbing and safe output passed")
