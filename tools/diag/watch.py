#!/usr/bin/env python3
"""Record a Nuvio Noir Remote diagnostics session on the same network."""

import argparse
from datetime import datetime
import http.client
from ipaddress import IPv4Address
import json
import os
from pathlib import Path
import re
import socket
import sys
import time
from urllib.parse import urlsplit


# Match the TV's peer allowlist. ipaddress.is_private includes other ranges.
LAN = (
    (0x7f000000, 8), (0x0a000000, 8), (0xac100000, 12),
    (0xc0a80000, 16), (0xa9fe0000, 16),
)
MAX_BODY = 4 * 1024 * 1024
NETWORK_ERRORS = (OSError, http.client.HTTPException, ValueError, KeyError, TypeError)


class Feed:
    def __init__(self, address):
        url = urlsplit(address)
        if (url.scheme != "http" or not url.hostname or url.username is not None
                or url.query or url.fragment
                or not re.fullmatch(r"/d/[0-9a-f]{32}/?", url.path)):
            raise ValueError("invalid diagnostics address")
        self.host = url.hostname
        self.port = url.port if url.port is not None else 80
        self.path = url.path.rstrip("/") + "/"

    def read(self, route):
        # Connect to the checked address directly. This also bypasses proxies and redirects.
        peers = socket.getaddrinfo(self.host, self.port, socket.AF_INET, socket.SOCK_STREAM)
        for _, _, _, _, (ip, _) in peers:
            value = int(IPv4Address(ip))
            if any(value >> (32 - bits) == net >> (32 - bits) for net, bits in LAN):
                break
        else:
            raise OSError("TV address is outside the LAN")
        conn = http.client.HTTPConnection(ip, self.port, timeout=0.85)
        try:
            conn.request("GET", self.path + route)
            response = conn.getresponse()
            if response.status != 200:
                raise OSError(f"TV returned HTTP {response.status}")
            data = response.read(MAX_BODY + 1)
            if len(data) > MAX_BODY:
                raise ValueError("diagnostics response is too large")
            return data.decode("utf-8")
        finally:
            conn.close()

    def json(self, route):
        data = json.loads(self.read(route))
        if not isinstance(data, dict):
            raise ValueError("expected an object")
        return data


def output_directory():
    base = (Path.home() / "nuvio-noir-diag").resolve()
    repo = Path(__file__).resolve().parents[2]
    if base == repo or repo in base.parents:
        raise ValueError("diagnostics output must be outside the repository")
    base.mkdir(mode=0o700, exist_ok=True)
    minute = datetime.now().strftime("%Y-%m-%d_%H%M")
    attempt = 1
    while True:
        path = base / (minute if attempt == 1 else f"{minute}-{attempt:02d}")
        try:
            path.mkdir(mode=0o700)
            return path
        except FileExistsError:
            attempt += 1


def shown(value):
    if value is None or value == "":
        return "unreported"
    if isinstance(value, bool):
        return "yes" if value else "no"
    return " ".join(str(value).split())


WATCH_FIELDS = {
    "route": "Route",
    "atmosDeclaration": "Atmos declaration",
    "immersive": "TV immersive",
    "fallback": "Fallback",
    "lastError": "Error",
}
PLAYBACK_FIELDS = {
    "playbackState": "Playback state", "route": "Playback route", "dolbyVisionProfile": "Dolby Vision profile",
    "videoCodec": "Video codec", "hdrType": "HDR type", "fps": "Frames per second",
    "audioCodec": "Audio codec", "audioChannels": "Audio channels", "audioTrackIndex": "Selected audio track",
    "audioLanguage": "Audio language", "atmosDeclaration": "Atmos declaration", "atmosEvidence": "Atmos evidence",
    "immersive": "TV immersive", "soundOutput": "TV sound output", "positionSeconds": "Position (s)",
    "durationSeconds": "Duration (s)", "buffering": "Buffering", "proxyRequests": "Proxy requests",
    "proxyCuts": "Proxy cuts", "fallback": "Fallback", "lastError": "Last error",
}


class Session:
    def __init__(self, directory, feed):
        self.directory = directory
        self.feed = feed
        self.status = {}
        self.since = 0
        self.report_saved = False
        self.summaries = {}
        (directory / "app.log").touch()

    def record_status(self):
        status = self.feed.json("status.json")
        previous = self.status
        now = status.get("nowPlaying")
        before = previous.get("nowPlaying")
        if bool(now) != bool(before):
            print("Playback started" if now else "Playback stopped", flush=True)
        if now:
            for key, label in WATCH_FIELDS.items():
                value = now.get(key)
                if value != (before or {}).get(key):
                    print(f"{label} — {shown(value)}", flush=True)
        # An idle TV's clock is expected to change every poll. Save it on real changes and restarts.
        stable = {k: v for k, v in status.items() if k != "uptimeSeconds"}
        old_stable = {k: v for k, v in previous.items() if k != "uptimeSeconds"}
        restarted = (status.get("uptimeSeconds") or 0) < (previous.get("uptimeSeconds") or 0)
        if not previous or stable != old_stable or restarted:
            with (self.directory / "status.jsonl").open("a", encoding="utf-8") as file:
                file.write(json.dumps(status, ensure_ascii=False, separators=(",", ":")) + "\n")
        self.status = status

    def record_log(self):
        page = self.feed.json(f"log?since={self.since}")
        lines, next_seq = page["lines"], page["next"]
        if not isinstance(lines, list) or not isinstance(next_seq, int) or next_seq < 0:
            raise ValueError("invalid log page")
        with (self.directory / "app.log").open("a", encoding="utf-8") as file:
            for item in lines:
                line = item["text"]
                file.write(f"{item['seq']} {line}\n")
                if "[dv] summary " in line:
                    self.summaries[line] = None
        self.since = next_seq

    def record_report(self):
        if not self.report_saved:
            report = self.feed.read("tvreport.txt")
            (self.directory / "tvreport.txt").write_text(report, encoding="utf-8")
            self.report_saved = True

    def record_summaries(self):
        for line in self.feed.read("summary").splitlines():
            if "[dv] summary " in line:
                self.summaries[line] = None

    def write_summary(self):
        status = self.status
        now = status.get("nowPlaying")
        lines = [
            "# Nuvio Noir diagnostics", "",
            f"- App {shown(status.get('appVersion'))}, build {shown(status.get('buildCommit'))}",
            f"- TV model {shown(status.get('modelName'))}, webOS {shown(status.get('webOSRelease'))}",
            f"- App uptime {shown(status.get('uptimeSeconds'))} s",
            f"- Screen {shown(status.get('screen'))}",
            "",
        ]
        for key, title in (("soundPath", "Sound path"), ("caps", "TV capabilities"),
                           ("settings", "Playback settings"), ("dolbyVisionLessons", "Dolby Vision lessons")):
            lines += [f"## {title}", ""]
            values = status.get(key) or {}
            lines += [f"- {name} — {shown(value)}" for name, value in values.items()] or ["Unreported."]
            lines.append("")
        lines += ["## Now playing", ""]
        lines += ([f"- {label} — {shown(now.get(key))}" for key, label in PLAYBACK_FIELDS.items()]
                  if now else ["Playback is idle."])
        lines += ["", "## Dolby Vision summaries", ""]
        lines += [f"    {line}" for line in sorted(self.summaries)] or ["No playback summaries received yet."]
        temp = self.directory / "summary.tmp"
        temp.write_text("\n".join(lines) + "\n", encoding="utf-8")
        temp.replace(self.directory / "summary.md")

    def once(self):
        self.record_status()
        self.record_log()
        self.record_summaries()
        self.write_summary()
        self.record_report()

    def watch(self):
        log_at = status_at = 0.0
        up = None
        need_summaries = True
        while True:
            now = time.monotonic()
            reported = []
            if now >= log_at:
                log_at = now + 1
                reported.append(attempt(self.record_log))
            if now >= status_at:
                status_at = now + 2
                if attempt(self.record_status):
                    attempt(self.record_report)
                    if need_summaries:
                        need_summaries = not attempt(self.record_summaries)
                    self.write_summary()
                    reported.append(True)
                else:
                    reported.append(False)
            if reported:
                connected = any(reported)
                if connected != up:
                    if up is not None or not connected:
                        print("TV is reachable again" if connected else "TV is unavailable. Retrying…", flush=True)
                    if not connected:
                        need_summaries = True
                    up = connected
            time.sleep(max(0, min(log_at, status_at) - time.monotonic()))


def attempt(action):
    try:
        action()
        return True
    except NETWORK_ERRORS:
        return False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("url", nargs="?", help="Remote diagnostics URL shown on the TV")
    parser.add_argument("--url-file", type=Path, help="read the URL from this private file")
    parser.add_argument("--once", action="store_true", help="write one snapshot and exit")
    args = parser.parse_args()
    if bool(args.url) == bool(args.url_file):
        parser.error("provide either the URL or --url-file")
    try:
        text = args.url_file.expanduser().read_text(encoding="utf-8").strip() if args.url_file else args.url
        feed = Feed(text)
    except (OSError, ValueError):
        parser.error("could not read a valid Remote diagnostics URL")
    os.umask(0o077)
    try:
        directory = output_directory()
        print(f"Saving diagnostics to {directory}", flush=True)
        session = Session(directory, feed)
        if args.once:
            session.once()
        else:
            session.watch()
    except KeyboardInterrupt:
        return 0
    except NETWORK_ERRORS:
        print("Could not complete the diagnostics snapshot. Check the TV and the output directory.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
