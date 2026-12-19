from contextlib import ExitStack
from pathlib import Path
import socket
import subprocess
import sys
from time import monotonic, sleep
from urllib.parse import urlsplit


class Client:
    def __init__(self, port, receive_buffer=None):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            self.sock.settimeout(6)
            if receive_buffer is not None:
                self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, receive_buffer)
            self.sock.connect(("127.0.0.1", port))
        except OSError:
            self.sock.close()
            raise
        self.wire = self.sock.makefile("rb")

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.wire.close()
        self.sock.close()

    def send(self, request):
        self.sock.sendall(request)

    def headers(self, status=200, version=b"HTTP/1.1"):
        line = self.wire.readline()
        assert line.startswith(version + b" " + str(status).encode() + b" "), line
        fields = {}
        while (line := self.wire.readline()) != b"\r\n":
            assert line.endswith(b"\r\n"), line
            name, value = line.rstrip(b"\r\n").split(b":", 1)
            name = name.lower()
            assert name not in fields, name
            fields[name] = value.strip()
        assert not {b"content-length", b"transfer-encoding"} <= fields.keys(), fields
        if version == b"HTTP/1.0":
            assert b"transfer-encoding" not in fields, fields
        return fields

    def chunks(self):
        body = bytearray()
        while True:
            line = self.wire.readline()
            assert line and line.endswith(b"\r\n"), line
            size = int(line, 16)
            body.extend(self.wire.read(size))
            assert self.wire.read(2) == b"\r\n"
            if size == 0:
                return bytes(body)

    def get(self, request, connection=b"keep-alive", status=200, version=b"HTTP/1.1"):
        self.send(request)
        return self.response(connection, status, version)

    def response(self, connection=b"keep-alive", status=200, version=b"HTTP/1.1"):
        fields = self.headers(status, version)
        assert fields[b"connection"] == connection, fields
        if b"content-length" in fields:
            length = int(fields[b"content-length"])
            body = self.wire.read(length)
            assert len(body) == length
            return body
        if b"transfer-encoding" in fields:
            assert fields[b"transfer-encoding"] == b"chunked"
            return self.chunks()
        assert connection == b"close"
        return self.wire.read()

    def eof(self):
        try:
            assert self.wire.read(1) == b""
        except ConnectionResetError:
            pass


def request(path, headers="", method="GET", version="1.1"):
    return f"{method} {path} HTTP/{version}\r\nHost: localhost\r\n{headers}\r\n".encode()


def count_reuse(port, prefix, reuse):
    start = monotonic()
    sequence = ["master.m3u8", "index.m3u8", "audio.m3u8", "video-init.mp4", "audio-init.mp4",
                "0.m4s", "a0.m4s", "3.m4s", "a3.m4s", "4.m4s", "a4.m4s", "5.m4s"]
    connections = 0
    replies = []
    with ExitStack() as stack:
        for i, name in enumerate(sequence):
            if i == 0 or not reuse:
                client = stack.enter_context(Client(port))
                connections += 1
            keep = reuse and i + 1 < len(sequence)
            headers = "" if keep else "Connection: close\r\n"
            replies.append(client.get(request(prefix + name, headers), b"keep-alive" if keep else b"close"))
            if not keep:
                client.eof()
    return replies, connections, monotonic() - start


def check(proxy):
    def command(cmd):
        proxy.stdin.write(cmd + "\n")
        proxy.stdin.flush()
        reply = proxy.stdout.readline().strip()
        assert reply, cmd
        return reply

    def counts(clients, keep):
        until = monotonic() + 2
        while True:
            result = tuple(map(int, command("counts").split()))
            if result == (clients, keep):
                return
            assert monotonic() < until, result
            sleep(0.01)

    port, source = proxy.stdout.readline().split()
    port = int(port)
    source = urlsplit(source).path
    prefix = f"/h/{command('split')}/"
    master, segment, audio = [request(prefix + name) for name in ("master.m3u8", "0.m4s", "a0.m4s")]
    baseline, before, closed_time = count_reuse(port, prefix, False)
    reused, after, reuse_time = count_reuse(port, prefix, True)
    assert baseline == reused and (before, after) == (12, 1)
    print(f"12 identical HLS replies over {before} sockets with close ({closed_time:.3f}s), "
          f"{after} socket with keep-alive ({reuse_time:.3f}s)")

    # A split request followed by a pipeline spanning HEAD, chunked, fixed-size and close.
    with Client(port) as c:
        head = request(prefix + "0.m4s", method="HEAD")
        c.send(head[:-2])
        c.send(head[-2:] + segment + audio + request(prefix + "audio-init.mp4", method="HEAD")
               + request(prefix + "audio-init.mp4", "Content-Length: 0\r\n")
               + request(prefix + "master.m3u8", "Connection: keep-alive\r\ncOnNeCtIoN: upgrade, ClOsE \t\r\n"))
        h = c.headers()
        assert h[b"transfer-encoding"] == b"chunked" and h[b"connection"] == b"keep-alive"
        assert c.response() == b"video"
        assert c.response() == b"audio"
        assert c.headers()[b"content-length"] == b"4"
        assert c.response() == b"init"
        assert c.response(b"close").startswith(b"#EXTM3U")
        c.eof()

    for name in ("master.m3u8", "0.m4s", "a0.m4s"):
        with Client(port) as c:
            body = c.get(request(prefix + name, "Connection: keep-alive\r\n", version="1.0"),
                         b"close", version=b"HTTP/1.0")
            if name.endswith(".m3u8"):
                assert body.startswith(b"#EXTM3U")
            else:
                assert body == (b"audio" if name.startswith("a") else b"video")
            c.eof()

    for bad in ("Content-Length: 1\r\n", "Content-Length: 0\r\nContent-Length: 0\r\n",
                "Content-Length: +0\r\n", "Content-Length : 0\r\n", "Transfer-Encoding: chunked\r\n",
                "Expect: 100-continue\r\n", "Connection: close\x00\r\n", "X-Header: one\r\n two\r\n"):
        with Client(port) as c:
            assert c.get(request(prefix + "master.m3u8", bad) + segment, b"close", status=400) == b""
            c.eof()
    with Client(port) as c:
        c.send(request(prefix + "master.m3u8", "X-Large: " + "x" * 8192 + "\r\n"))
        c.eof()
    with Client(port) as c:
        c.send(master + request(source, "Range: bytes=2-4\r\n"))
        assert c.response().startswith(b"#EXTM3U")
        h = c.headers(206)
        assert h[b"connection"] == b"close" and h[b"x-proxy"] == b"fixture"
        assert c.wire.read() == b"cde"

    # A failed run must neither terminate its chunks successfully nor serve the pipelined request.
    with Client(port) as c:
        c.send(request(prefix + "1.m4s") + master)
        h = c.headers()
        assert h[b"transfer-encoding"] == b"chunked"
        assert c.wire.read() == b"5\r\nvideo\r\n"

    # Wait for actual conversion output before seeking. The incomplete socket cannot be reused.
    with Client(port, receive_buffer=4096) as old, Client(port) as new:
        old.send(request(prefix + "2.m4s") + master)
        assert old.headers()[b"connection"] == b"keep-alive"
        assert old.wire.read(10) == b"5\r\nvideo\r\n"
        start = monotonic()
        assert new.get(request(prefix + "5.m4s")) == b"video"
        assert monotonic() - start < 2
        # Check reuse before draining the old socket, which can outlast the new socket's idle deadline.
        assert new.get(master).startswith(b"#EXTM3U")
        tail = old.wire.read()
        assert b"HTTP/1.1" not in tail and not tail.endswith(b"0\r\n\r\n")

    with Client(port) as abandoned:
        abandoned.send(request(prefix + "2.m4s"))
        abandoned.headers()
        assert abandoned.wire.read(10) == b"5\r\nvideo\r\n"
    counts(0, 0)
    with Client(port) as c:
        assert c.get(segment) == b"video"

    with Client(port) as c:
        c.get(master)
        start = monotonic()
        c.send(segment[:-1])  # an unfinished follow-up must share the idle deadline
        c.eof()
        assert 2.0 < monotonic() - start < 4.5
    counts(0, 0)

    with Client(port) as c:
        c.send(master * 64)
        for _ in range(63):
            c.response()
        c.response(b"close")
        c.eof()

    with ExitStack() as stack:
        for _ in range(8):
            stack.enter_context(Client(port)).get(master)
        counts(8, 8)
        with Client(port) as c:
            assert c.get(segment, b"close") == b"video"
            c.eof()
    counts(0, 0)
    with ExitStack() as stack:
        for i in range(32):
            stack.enter_context(Client(port))
            counts(i + 1, 0)
        with Client(port) as c:
            c.eof()
    counts(0, 0)

    with Client(port) as idle, Client(port) as active:
        idle.get(master)
        active.send(request(prefix + "2.m4s"))
        active.headers()
        assert active.wire.read(10) == b"5\r\nvideo\r\n"
        start = monotonic()
        assert command("stop") == "ok"
        idle.eof()
        counts(0, 0)
        assert monotonic() - start < 2
    with Client(port) as c:
        assert c.get(master, b"close", status=404) == b""

    prefix = f"/h/{command('ts')}/"
    with Client(port) as c:
        assert b"0.ts" in c.get(request(prefix + "index.m3u8"))
        assert c.get(request(prefix + "0.ts")) == b"video"
        assert c.get(request(prefix + "all.ts?t=2"), b"close") == b"video"
        c.eof()
    with Client(port) as c:
        assert c.get(request(prefix + "all.ts", version="1.0"), b"close", version=b"HTTP/1.0") == b"video"
        c.eof()
    counts(0, 0)


with subprocess.Popen([Path(sys.argv[1]).resolve()], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as proxy:
    try:
        check(proxy)
    finally:
        proxy.stdin.close()
        assert proxy.wait(timeout=10) == 0
print("Loopback framing, reuse, bounds, timeouts, cancellation, seek and Stop passed")
