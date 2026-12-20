#!/usr/bin/env python3
"""Record a Nuvio Noir Remote diagnostics session from the TV or Mac preview."""

import argparse
from contextlib import contextmanager
from datetime import datetime
import http.client
from ipaddress import IPv4Address
import json
import math
import os
from pathlib import Path
import re
import socket
import stat
import sys
import time
import unicodedata
from urllib.parse import urlsplit


# Match the TV's peer allowlist. ipaddress.is_private includes other ranges.
LAN = (
    (0x7f000000, 8), (0x0a000000, 8), (0xac100000, 12),
    (0xc0a80000, 16), (0xa9fe0000, 16),
)
MAX_BODY = 4 * 1024 * 1024
MAX_LOG_LINES = 500
BACKLOG_INTERVAL = 0.25  # Stay below the server's request limit while catching up.
MAX_LINE = 4096
MAX_SUMMARIES = 64
MAX_SEQ = (1 << 53) - 1
DIRECTORY_FLAGS = os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC
NETWORK_ERRORS = (OSError, http.client.HTTPException, ValueError, RecursionError)


class FeedStatus(OSError):
    def __init__(self, status):
        super().__init__(f"Diagnostics returned HTTP {status}")
        self.status = status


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
        # The app scrubs its feed. Also discard this session's link or token if it is echoed.
        token = self.path.split("/")[2]
        self.link_or_token = re.compile(r'(?:http://[^/\s"]+/d/)?' + token + r"/?")

    def read(self, route):
        # Connect to the checked address directly. This also bypasses proxies and redirects.
        peers = socket.getaddrinfo(self.host, self.port, socket.AF_INET, socket.SOCK_STREAM)
        for _, _, _, _, (ip, _) in peers:
            value = int(IPv4Address(ip))
            if any(value >> (32 - bits) == net >> (32 - bits) for net, bits in LAN):
                break
        else:
            raise OSError("Diagnostics address is outside the LAN")
        conn = http.client.HTTPConnection(ip, self.port, timeout=0.85)
        try:
            conn.request("GET", self.path + route)
            response = conn.getresponse()
            if response.status != 200:
                raise FeedStatus(response.status)
            data = response.read(MAX_BODY + 1)
            if len(data) > MAX_BODY:
                raise ValueError("diagnostics response is too large")
            return self.link_or_token.sub("[redacted]", data.decode("utf-8"))
        finally:
            conn.close()

    def json(self, route):
        data = json.loads(self.read(route))
        if not isinstance(data, dict):
            raise ValueError("expected an object")
        return data


@contextmanager
def output_directory():
    home = Path.home().resolve()
    base = home / "nuvio-noir-diag"
    repo = Path(__file__).resolve().parents[2]
    if base == repo or repo in base.parents:
        raise ValueError("diagnostics output must be outside the repository")
    home_fd = os.open(home, DIRECTORY_FLAGS)
    try:
        try:
            os.mkdir(base.name, 0o700, dir_fd=home_fd)
        except FileExistsError:
            pass
        base_fd = os.open(base.name, DIRECTORY_FLAGS, dir_fd=home_fd)
        try:
            root = os.fstat(base_fd)
            if root.st_uid != os.getuid() or stat.S_IMODE(root.st_mode) & 0o022:
                raise ValueError("diagnostics output root must be owned by the user and protected from writes")
            minute = datetime.now().strftime("%Y-%m-%d_%H%M")
            for attempt in range(1, 10000):
                name = minute if attempt == 1 else f"{minute}-{attempt:02d}"
                try:
                    os.mkdir(name, 0o700, dir_fd=base_fd)
                    break
                except FileExistsError:
                    continue
            else:
                raise ValueError("could not allocate a diagnostics session directory")
            session_fd = os.open(name, DIRECTORY_FLAGS, dir_fd=base_fd)
            try:
                yield base / name, session_fd
            finally:
                os.close(session_fd)
        finally:
            os.close(base_fd)
    finally:
        os.close(home_fd)


def clean(value):
    return "".join(c for c in value if unicodedata.category(c) not in ("Cc", "Cf", "Cs"))


def shown(value):
    if value is None or value == "":
        return "unreported"
    if isinstance(value, bool):
        return "yes" if value else "no"
    return " ".join(clean(str(value)).split()) or "unreported"


WATCH_FIELDS = {
    "audioCodec": "Audio codec", "proxyInputHttp": "Last input HTTP status",
    "route": "Route",
    "soundOutput": "TV sound output",
    "rebufferCount": "Rebuffers",
    "atmosDeclaration": "Atmos declaration",
    "immersive": "TV immersive",
    "fallback": "Fallback",
    "lastError": "Error",
    "videoErrorCode": "Video service error code",
}
PLAYBACK_FIELDS = {
    "playbackState": "Playback state", "route": "Playback route", "dolbyVisionProfile": "Dolby Vision profile",
    "videoCodec": "Video codec", "hdrType": "HDR type", "fps": "Frames per second",
    "audioCodec": "Audio codec", "audioChannels": "Audio channels", "audioTrackIndex": "Selected audio track",
    "audioLanguage": "Audio language", "atmosDeclaration": "Atmos declaration", "atmosEvidence": "Atmos evidence",
    "immersive": "TV immersive", "soundOutput": "TV sound output", "positionSeconds": "Position (s)",
    "durationSeconds": "Duration (s)", "buffering": "Buffering", "proxyRequests": "Proxy requests",
    "proxyCuts": "Proxy cuts", "fallback": "Fallback", "lastError": "Last error",
    "videoErrorCode": "Video service error code",
}
MEASUREMENTS = {
    "sourceSequence": "Source number", "width": "Video width", "height": "Video height",
    "timeToFirstPictureMs": "First picture including selection (ms)", "seekCount": "Seeks",
    "lastSeekConfirmMs": "Last confirmed seek (ms)", "seekTimeouts": "Seek timeouts",
    "rebufferCount": "Rebuffers", "rebufferSeconds": "Time rebuffering (s)",
    "playerBufferAheadSeconds": "Player buffer ahead (s)",
    "videoFramesReady": "Starfish ready events", "videoFramesDropped": "Starfish dropped frames",
    "proxyRingMiB": "Converter input capacity (MiB)", "proxyConnections": "Range connections",
    "proxyReadWaits": "Converter input waits", "proxyNetworkMbps": "Measured input (Mb/s)",
    "proxyDemandMbps": "Estimated demand (Mb/s)", "proxyInputAheadSeconds": "Converter input ahead (s)",
    "proxyTargetSeconds": "Converter input target (s)",
    "proxyInputHttp": "Last input HTTP status", "proxyInputError": "Converter input error",
}
STATUS_OBJECTS = {"nowPlaying", "soundPath", "caps", "settings", "dolbyVisionLessons"}
PLAYBACK_NUMBERS = {"fps", "audioChannels", "audioTrackIndex", "positionSeconds", "durationSeconds",
                    "proxyRequests", "proxyCuts", "videoErrorCode"} | MEASUREMENTS.keys()


def number(value):
    return (type(value) is int and -MAX_SEQ <= value <= MAX_SEQ
            or type(value) is float and math.isfinite(value))


def scalar(value):
    return (value is None or isinstance(value, bool) or number(value)
            or isinstance(value, str) and len(value) <= MAX_LINE)


def validate_status(status):
    if len(status) > 100:
        raise ValueError("too many status fields")
    for key, value in status.items():
        if len(key) > 128:
            raise ValueError("invalid status field")
        if key in STATUS_OBJECTS and value is not None:
            if (not isinstance(value, dict) or len(value) > 100
                    or any(len(name) > 128 or not scalar(item) for name, item in value.items())):
                raise ValueError("invalid nested status")
        elif not scalar(value):
            raise ValueError("invalid status")
    uptime = status.get("uptimeSeconds")
    if uptime is not None and (not number(uptime) or uptime < 0):
        raise ValueError("invalid uptime")
    for key, value in (status.get("nowPlaying") or {}).items():
        if value is None or (key not in PLAYBACK_FIELDS and key not in MEASUREMENTS):
            continue
        if key == "buffering":
            valid = isinstance(value, bool)
        elif key in PLAYBACK_NUMBERS:
            valid = number(value)
        else:
            valid = isinstance(value, str)
        if not valid:
            raise ValueError("invalid playback field")


def sequence(value):
    return type(value) is int and 0 <= value <= MAX_SEQ


def validate_log(page, since):
    lines, next_seq = page.get("lines"), page.get("next")
    if not isinstance(lines, list) or len(lines) > MAX_LOG_LINES or not sequence(next_seq):
        raise ValueError("invalid log page")
    previous = 0 if next_seq < since else since
    for item in lines:
        if not isinstance(item, dict):
            raise ValueError("invalid log entry")
        seq, line = item.get("seq"), item.get("text")
        if (not sequence(seq) or seq <= previous or not isinstance(line, str)
                or len(line) > MAX_LINE or "\n" in line or "\r" in line):
            raise ValueError("invalid log entry")
        previous = seq
    if next_seq != previous:
        raise ValueError("inconsistent log cursor")
    return lines, next_seq


class Session:
    def __init__(self, directory_fd, feed, live=False):
        self.live = live
        self.directory_fd = directory_fd
        self.feed = feed
        self.status = None
        self.since = 0
        self.report_saved = False
        self.summaries = {}

    def open(self, name, mode):
        flags = os.O_WRONLY | os.O_CREAT | os.O_NOFOLLOW | os.O_CLOEXEC
        flags |= os.O_APPEND if mode == "a" else os.O_TRUNC
        fd = os.open(name, flags, 0o600, dir_fd=self.directory_fd)
        return os.fdopen(fd, mode, encoding="utf-8")

    def retain_summary(self, line):
        if "[dv] summary " in line and len(line) <= MAX_LINE:
            line = clean(line)
            self.summaries.pop(line, None)
            self.summaries[line] = None
            if len(self.summaries) > MAX_SUMMARIES:
                del self.summaries[next(iter(self.summaries))]

    def record_status(self):
        status = self.feed.json("status.json")
        validate_status(status)
        previous = self.status or {}
        now = status.get("nowPlaying")
        before = previous.get("nowPlaying")
        if bool(now) != bool(before):
            print("Playback started" if now else "Playback stopped", flush=True)
        if now:
            for key, label in WATCH_FIELDS.items():
                value = now.get(key)
                if value != (before or {}).get(key):
                    print(f"{label} — {shown(value)}", flush=True)
        # Save uptime on playback or settings changes and restarts.
        stable = {k: v for k, v in status.items() if k != "uptimeSeconds"}
        old_stable = {k: v for k, v in previous.items() if k != "uptimeSeconds"}
        restarted = (status.get("uptimeSeconds") or 0) < (previous.get("uptimeSeconds") or 0)
        if not previous or stable != old_stable or restarted:
            with self.open("status.jsonl", "a") as file:
                file.write(json.dumps(status, separators=(",", ":")) + "\n")
        self.status = status

    def record_log(self):
        page = self.feed.json(f"log?since={self.since}")
        lines, next_seq = validate_log(page, self.since)
        if next_seq < self.since:
            print("App log sequence restarted.", flush=True)
        with self.open("app.log", "a") as file:
            for item in lines:
                line = clean(item["text"])
                file.write(f"{item['seq']} {line}\n")
                if self.live:
                    print(f"{item['seq']} {line}", flush=True)
                self.retain_summary(line)
        self.since = next_seq
        return len(lines) == MAX_LOG_LINES

    def record_report(self):
        if not self.report_saved:
            report = self.feed.read("tvreport.txt")
            with self.open("tvreport.txt", "w") as file:
                file.write("\n".join(clean(line) for line in report.split("\n")))
            self.report_saved = True

    def record_summaries(self):
        for line in self.feed.read("summary").splitlines():
            self.retain_summary(line)

    def write_summary(self):
        status = self.status or {}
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
            lines += [f"- {shown(name)} — {shown(value)}" for name, value in values.items()] or ["Unreported."]
            lines.append("")
        lines += ["## Now playing", ""]
        lines += ([f"- {label} — {shown(now.get(key))}" for key, label in PLAYBACK_FIELDS.items()]
                  if now else ["Playback status unavailable." if self.status is None else "Playback is idle."])
        if now:
            lines += [f"- {label} — {shown(now[key])}" for key, label in MEASUREMENTS.items()
                      if now.get(key) is not None]
        lines += ["", "## Dolby Vision summaries", ""]
        lines += [f"    {line}" for line in sorted(self.summaries)] or ["No playback summaries received yet."]
        with self.open("summary.tmp", "w") as file:
            file.write("\n".join(lines) + "\n")
        os.replace("summary.tmp", "summary.md", src_dir_fd=self.directory_fd, dst_dir_fd=self.directory_fd)

    def once(self):
        if not available(self.record_status):
            print("Playback status is unavailable.", flush=True)
        while self.record_log():
            time.sleep(BACKLOG_INTERVAL)
        available(self.record_summaries)
        self.write_summary()
        if not available(self.record_report):
            print("Device report is unavailable.", flush=True)

    def watch(self):
        log_at = status_at = 0.0
        log_available = None
        status_unavailable = False
        need_summaries = True
        while True:
            now = time.monotonic()
            if now >= log_at:
                try:
                    backlog = self.record_log()
                except NETWORK_ERRORS:
                    backlog, connected = False, False
                else:
                    connected = True
                if connected != log_available:
                    if not connected:
                        print("Diagnostics feed is unavailable. Retrying…", flush=True)
                        need_summaries = True
                    elif log_available is False:
                        print("Diagnostics feed is reachable again.", flush=True)
                    log_available = connected
                log_at = time.monotonic() + (BACKLOG_INTERVAL if backlog else 1)
            if now >= status_at:
                status_at = now + 2
                status_ready = attempt(self.record_status)
                if status_ready:
                    if status_unavailable:
                        print("Playback status is available again.", flush=True)
                        status_unavailable = False
                    attempt(self.record_report)
                    if need_summaries:
                        need_summaries = not attempt(self.record_summaries)
                elif log_available and not status_unavailable:
                    print("Playback status is unavailable. Retrying…", flush=True)
                    status_unavailable = True
                if status_ready or log_available:
                    self.write_summary()
            time.sleep(max(0, min(log_at, status_at) - time.monotonic()))


def attempt(action):
    try:
        action()
        return True
    except NETWORK_ERRORS:
        return False


def available(action):
    try:
        action()
        return True
    except FeedStatus as exc:
        # The app can serve logs before the status or device report has been published.
        if exc.status == 503:
            return False
        raise


class Arguments(argparse.ArgumentParser):
    def error(self, message):
        # argparse can echo an address or token passed as an extra argument.
        super().error(re.sub(r'https?://[^\s\'"]+|[0-9a-f]{32}', "[redacted]", message, flags=re.IGNORECASE))


def main():
    parser = Arguments(description=__doc__)
    parser.add_argument("url", nargs="?", help="Remote diagnostics URL shown in the app")
    parser.add_argument("--url-file", type=Path, help="read the URL from this private file")
    parser.add_argument("--once", action="store_true", help="write one snapshot and exit")
    parser.add_argument("--live", action="store_true", help="print the sanitized app log as it arrives")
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
        with output_directory() as (directory, directory_fd):
            print(f"Saving diagnostics to {clean(str(directory))}", flush=True)
            session = Session(directory_fd, feed, live=args.live)
            if args.once:
                session.once()
            else:
                session.watch()
    except KeyboardInterrupt:
        return 0
    except NETWORK_ERRORS:
        print("Could not complete diagnostics recording. Check Remote diagnostics in the app and the output directory.",
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
