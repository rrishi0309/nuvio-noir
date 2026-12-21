import contextlib
from concurrent.futures import ThreadPoolExecutor
from http.client import HTTPConnection, IncompleteRead
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
import socket
import struct
import subprocess
import sys
import tempfile
from threading import Event, Lock, Thread
from urllib.error import HTTPError
from urllib.parse import urljoin, urlsplit
from urllib.request import Request, urlopen


def ffmpeg(*args):
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", *args], check=True)


def fetch(url):
    with urlopen(url, timeout=10) as response:
        return response.read()


@contextlib.contextmanager
def proxy(root, source, convert=False, variant=None, log=None, binary="cmaf_proxy"):
    args = [root / binary, source] + (["dv81"] if convert else []) + ([variant] if variant else [])
    p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log, text=True)
    try:
        url = p.stdout.readline().strip()
        assert url, "proxy did not open the fixture"
        yield url
    finally:
        p.stdin.close()
        if p.wait(timeout=10) and sys.exc_info()[0] is None:
            raise AssertionError("proxy failed")


def boxes(data, start=0, end=None):
    end = len(data) if end is None else end
    while start < end:
        size, name = struct.unpack_from(">I4s", data, start)
        assert 8 <= size <= end - start, (name, size)
        yield name, start, start + size
        start += size


def child(data, name, start=0, end=None):
    return next((a, b) for tag, a, b in boxes(data, start, end) if tag == name)


def samples(data):
    moov, end = child(data, b"moov")
    for tag, trak, end in boxes(data, moov + 8, end):
        if tag != b"trak":
            continue
        path = [moov, trak]
        start = trak + 8
        for key in (b"mdia", b"minf", b"stbl", b"stsd"):
            a, end = child(data, key, start, end)
            path.append(a)
            start = a + 8
        for name, a, b in boxes(data, start + 8, end):
            yield name, path + [a], b


def add_dovi(data, profile, compat=1, rpu_present=True):
    # FFmpeg demuxes dvcC/dvvC as DOVI side data and writes it to Matroska's BlockAdditionMapping.
    _, path, end = next(x for x in samples(data) if x[0] == b"hev1")
    flags = (profile << 9) | (6 << 3) | 1 | (4 if rpu_present else 0) | (2 if profile == 7 else 0)
    tag = b"dvvC" if profile >= 8 else b"dvcC"
    box = struct.pack(">I4sBBHB", 32, tag, 1, 0, flags, compat << 4 if profile >= 7 else 0) + bytes(19)
    for at in path:
        struct.pack_into(">I", data, at, struct.unpack_from(">I", data, at)[0] + len(box))
    data[end:end] = box


def add_rpus(data, rpu, first=0, later=None):
    # The fixture is a one-track MP4 with a single chunk, with moov after mdat.
    _, path, _ = next(x for x in samples(data) if x[0] == b"hev1")
    stbl = path[-3]
    end = stbl + struct.unpack_from(">I", data, stbl)[0]
    stsz, _ = child(data, b"stsz", stbl + 8, end)
    stco, _ = child(data, b"stco", stbl + 8, end)
    mdat, tail = child(data, b"mdat")
    assert struct.unpack_from(">II", data, stco + 12) == (1, mdat + 8) and stsz > tail
    fixed, count = struct.unpack_from(">II", data, stsz + 12)
    assert fixed == 0
    pos = mdat + 8
    payload = bytearray()
    for i in range(count):
        off = stsz + 20 + i * 4
        size = struct.unpack_from(">I", data, off)[0]
        payload += data[pos:pos + size]
        pos += size
        if i >= first:
            nal = later if later and i >= count // 2 else rpu
            payload += struct.pack(">I", len(nal)) + nal
            struct.pack_into(">I", data, off, size + 4 + len(nal))
    assert pos == tail
    struct.pack_into(">I", data, mdat, len(payload) + 8)
    data[mdat + 8:tail] = payload


def sps_array(data):
    _, path, end = next(x for x in samples(data) if x[0] == b"hev1")
    hvcc, end = child(data, b"hvcC", path[-1] + 86, end)
    off = hvcc + 8 + 23
    while off < end:
        kind, count = struct.unpack_from(">BH", data, off)
        pos = off + 3
        for _ in range(count):
            length = struct.unpack_from(">H", data, pos)[0]
            pos += 2 + length
        if kind & 63 == 33:
            assert count == 1
            return path + [hvcc], off, pos
        off = pos
    raise AssertionError("missing SPS array")


def add_sps(data, other):
    path, off, pos = sps_array(data)
    _, start, end = sps_array(other)
    entry = other[start + 3:end]
    struct.pack_into(">H", data, off + 1, 2)
    for box in path:
        struct.pack_into(">I", data, box, struct.unpack_from(">I", data, box)[0] + len(entry))
    data[pos:pos] = entry


def ebml_elements(data, start, end):
    def read_vint(pos, mask):
        length = 9 - data[pos].bit_length()
        assert 1 <= length <= 8
        value = int.from_bytes(data[pos:pos + length], "big")
        return value & ((1 << (7 * length)) - 1) if mask else value, pos + length

    while start < end:
        tag, pos = read_vint(start, False)
        size, pos = read_vint(pos, True)
        limit = pos + size
        assert limit <= end
        yield tag, start, pos, limit
        start = limit


def hide_opening_cues(source):
    data = bytearray(source.read_bytes())
    _, _, start, end = next(x for x in ebml_elements(data, 0, len(data)) if x[0] == 0x18538067)
    _, _, start, end = next(x for x in ebml_elements(data, start, end) if x[0] == 0x1C53BB6B)
    points = [off for tag, off, _, _ in ebml_elements(data, start, end) if tag == 0xBB]
    assert len(points) == 8
    for off in points[:6]:
        data[off] = 0xEC  # EBML Void has the same ID width as CuePoint.
    source.write_bytes(data)


def video_units(path):
    data = subprocess.check_output(["ffmpeg", "-nostdin", "-v", "error", "-i", path,
                                    "-map", "0:v:0", "-c", "copy", "-f", "hevc", "-"])
    return [(nal[0] >> 1 & 63, nal.rstrip(b"\x00")) for nal in re.split(rb"\x00\x00\x00?\x01", data) if nal]


def check_video(source, output, expected_rpu=None):
    original = video_units(source)
    result = video_units(output)
    assert [nal for kind, nal in original if kind < 32] == [nal for kind, nal in result if kind < 32]
    if expected_rpu is not None:
        assert [nal for kind, nal in result if kind == 62] == expected_rpu


def check_muted_preview(root, source):
    original, muted = root / "audible.mp4", root / "muted.mp4"
    for flags in (["-movflags", "+faststart"], []):
        ffmpeg("-i", source, "-f", "lavfi", "-i", "sine=frequency=440:duration=6",
               "-map", "0:v:0", "-map", "1:a:0", "-map", "0:a:0",
               "-c:v", "copy", "-c:a:0", "aac", "-c:a:1", "copy", *flags, original)
        data = original.read_bytes()
        moov, end = child(data, b"moov")
        audio = [a + 4 for tag, a, b in boxes(data, moov + 8, end) if tag == b"trak"][1:]
        assert len(audio) == 2 and len(data) > 512 * 1024
        expected = bytearray(data)
        with proxy(root, original, variant="silent") as url:
            with urlopen(Request(url, method="HEAD"), timeout=10) as head:
                assert int(head.headers["Content-Length"]) == len(data)
            result = fetch(url)
            for at in audio:
                expected[at:at + 4] = b"free"
                assert fetch(Request(url, headers={"Range": f"bytes={at+1}-{at+2}"})) == b"re"
            assert result == expected
            assert fetch(Request(url, headers={"Range": "bytes=-31"})) == result[-31:]
            assert fetch(Request(url, headers={"Range": "bytes=65536-"})) == result[65536:]
            muted.write_bytes(result)
        kinds = subprocess.check_output(["ffprobe", "-v", "error", "-show_entries", "stream=codec_type",
                                         "-of", "csv=p=0", muted], text=True)
        assert kinds.splitlines() == ["video"], kinds
        check_video(original, muted)
    print("muted MP4: two audio tracks hidden, video intact, leading and trailing indexes, split ranges")


def check_ts(root, source, dv_in, dv_out, expected_rpu, noindex=False, reject_index=False, retry=False):
    out = root / "ts"
    out.mkdir(exist_ok=True)
    env = dict(os.environ, COPYAUDIO="1")
    if noindex:
        env["NOINDEX"] = "1"
    if retry:
        env["RETRY"] = "1"
    report = subprocess.check_output([root / "remux_test", root / "libsbdts.dylib", source, out],
                                     env=env, text=True)
    assert f"Dolby Vision {dv_in} -> {dv_out} " in report, report
    continuous = noindex or reject_index
    assert f"indexed {int(not continuous)}" in report, report
    segment = out / ("all.ts" if continuous else "0.ts")
    assert (b"\x05\x04DOVI\xb0\x05" in segment.read_bytes()) == bool(dv_out), report
    media = segment if continuous else out / "index.m3u8"
    check_video(source, media, expected_rpu)
    assert packet_hashes(source) == packet_hashes(media)


def check_dts_proxy(root, picture, rpus):
    # Exercise the actual PMT delivered to the TV, after both audio conversion and the local proxy.
    source = root / "dts.mkv"
    ffmpeg("-i", picture, "-f", "lavfi", "-i", "anullsrc=r=48000:cl=5.1:d=6",
           "-map", "0:v", "-map", "1:a", "-c:v", "copy", "-c:a", "dca", "-strict", "-2",
           "-b:a", "1536k", source)
    for mode in ("ts-dts", "ts-base"):
        with proxy(root, source, variant=mode) as url:
            parts = [p for p in fetch(url).decode().splitlines() if p and not p.startswith("#")]
            assert parts
            media = root / "converted.ts"
            data = b"".join(fetch(urljoin(url, p)) for p in parts)
            assert (b"\x05\x04DOVI\xb0\x05" in data) == (mode == "ts-dts" and bool(rpus)), mode
            media.write_bytes(data)
            check_video(source, media, rpus)
            audio = json.loads(subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "a:0",
                                "-show_entries", "stream=codec_name,channels", "-of", "json", media]))["streams"][0]
            assert audio["codec_name"] == "ac3" and audio["channels"] == 6, audio


def add_joc(data, complexity):
    # Generated 5.1 silence uses independent six-block frames with no mix or info metadata.
    # Replace the addbsie bit and append synthetic addbsi, keeping all audio payload bits.
    # Recompute CRC-16 (0x8005, big endian) so the original 5.1 payload remains decodable.
    frames = bytearray()
    pos = 0
    while pos < len(data):
        assert data[pos:pos + 2] == b"\x0bw"
        size = ((int.from_bytes(data[pos + 2:pos + 4], "big") & 0x7ff) + 1) * 2
        frame = data[pos:pos + size]
        pos += size
        bits = "".join(f"{x:08b}" for x in frame)
        assert bits[32:40] == "00111111" and bits[50:54] == "0000" and size < 4094
        size += 4
        bits = bits[:21] + f"{size // 2 - 1:011b}" + bits[32:53] + f"100000100000001{complexity:08b}" + bits[54:-16] + "0" * 10
        packet = int(bits, 2).to_bytes(size - 2, "big")
        crc = 0
        for value in packet[2:]:
            crc ^= value << 8
            for _ in range(8):
                crc = ((crc << 1) ^ (0x8005 if crc & 0x8000 else 0)) & 0xffff
        frames += packet + crc.to_bytes(2, "big")
    return frames


def init_check(data, profile, complexity, video_tag, compat=1):
    assert [tag for tag, _, _ in boxes(data)] == [b"ftyp", b"moov"]
    tracks = {tag: (path[-1], end) for tag, path, end in samples(data)}
    assert set(tracks) == {b"ec-3", video_tag}, tracks
    a, end = tracks[b"ec-3"]
    a, end = child(data, b"dec3", a + 36, end)
    dec3 = data[a + 8:end]
    assert len(dec3) == (7 if complexity else 5), dec3.hex()
    if complexity:
        assert dec3[-2:] == bytes([1, complexity]), dec3.hex()
    v, end = tracks[video_tag]
    hvc, hvc_end = child(data, b"hvcC", v + 86, end)
    if profile:
        a, _ = child(data, b"dvvC" if profile >= 8 else b"dvcC", v + 86, end)
        flags = int.from_bytes(data[a + 10:a + 12], "big")
        assert flags >> 9 == profile and flags & 7 == 5 and (flags >> 3) & 63 == 6
        if profile == 8:
            assert data[a + 12] >> 4 == compat
    else:
        assert all(tag not in (b"dvcC", b"dvvC") for tag, _, _ in boxes(data, v + 86, end))
    return data[hvc + 8:hvc_end]


def packet_hashes(path, stream="a"):
    result = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", stream, "-show_packets", "-show_data_hash", "md5",
        "-show_entries", "packet=data_hash", "-of", "json", path
    ], text=True)
    return [p["data_hash"] for p in json.loads(result)["packets"]]


def check_dual_audio(root):
    # Exercise both file ordinals with distinguishable, otherwise identical DD+ 5.1 tracks.
    dual = root / "dual.mkv"
    ffmpeg("-i", root / "input.mkv", "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=6",
           "-map", "0:v", "-map", "0:a", "-map", "1:a", "-c", "copy", "-c:a:1", "eac3", "-ac:a:1", "6",
           "-b:a:1", "768k", "-metadata:s:a:0", "language=eng", "-metadata:s:a:1", "language=jpn", dual)
    tracks = [packet_hashes(dual, f"a:{i}") for i in range(2)]
    assert all(tracks) and tracks[0] != tracks[1]
    for i, variant in enumerate(("ts-copy", "ts-second")):
        with proxy(root, dual, variant=variant) as url:
            playlist = fetch(urljoin(url, "index.m3u8")).decode()
            out = root / f"dual-{i}.ts"
            out.write_bytes(b"".join(fetch(urljoin(url, part)) for part in playlist.splitlines()
                                     if part and not part.startswith("#")))
            assert packet_hashes(out) == tracks[i], variant
    print("Both DD+ 5.1 file ordinals copied with matching packets")


def fragment_info(fragment, count=1):
    assert [tag for tag, _, _ in boxes(fragment)] == [b"moof", b"mdat"]
    moof, end = child(fragment, b"moof")
    child(fragment, b"mdat")
    mfhd, _ = child(fragment, b"mfhd", moof + 8, end)
    sequence = struct.unpack_from(">I", fragment, mfhd + 12)[0]
    times = {}
    for key, trak, limit in boxes(fragment, moof + 8, end):
        if key != b"traf":
            continue
        tfhd, _ = child(fragment, b"tfhd", trak + 8, limit)
        track = struct.unpack_from(">I", fragment, tfhd + 12)[0]
        tfdt, _ = child(fragment, b"tfdt", trak + 8, limit)
        times[track] = struct.unpack_from(">Q" if fragment[tfdt + 8] else ">I", fragment, tfdt + 12)[0]
    assert len(times) == count
    return sequence, times


def base_codec(hvcc):
    profile = hvcc[1] & 31
    space = ('', 'A', 'B', 'C')[hvcc[1] >> 6]
    compatibility = int(f'{int.from_bytes(hvcc[2:6], "big"):032b}'[::-1], 2)
    tier = 'H' if hvcc[1] & 32 else 'L'
    constraints = ''.join(f'.{n:02X}' for n in hvcc[6:12].rstrip(b'\0'))
    return f'hvc1.{space}{profile}.{compatibility:X}.{tier}{hvcc[12]}{constraints}'


def segment_names(playlist, init_name):
    assert f'#EXT-X-MAP:URI="{init_name}"' in playlist and playlist.endswith("#EXT-X-ENDLIST\n")
    names = [line for line in playlist.splitlines() if line.endswith(".m4s")]
    assert len(names) == 3, playlist
    return names


def check_audio_first(root, source):
    with tempfile.TemporaryFile(mode='w+') as log:
        with proxy(root, source, log=log) as url:
            with urlopen(urljoin(url, 'a0.m4s'), timeout=10) as early_audio:
                assert fetch(urljoin(url, '0.m4s'))
                assert early_audio.read()
            assert fetch(urljoin(url, '1.m4s'))
        log.seek(0)
        trace = log.read()
        assert trace.count('[dts] segment 0 ') == 1, trace


def check_audio_ahead(root):
    source = root / 'large-fragments.mkv'
    ffmpeg('-f', 'lavfi', '-i', 'nullsrc=s=768x432:r=12:d=8,noise=alls=100:allf=t+u',
           '-f', 'lavfi', '-i', 'anullsrc=r=48000:cl=5.1:d=8',
           '-c:v', 'libx265', '-preset', 'ultrafast', '-x265-params',
           'keyint=24:min-keyint=24:scenecut=0:open-gop=0:pools=1:log-level=error:qp=18',
           '-c:a', 'eac3', '-b:a', '768k', source)
    with tempfile.TemporaryFile(mode='w+') as log:
        with proxy(root, source, log=log) as url, ThreadPoolExecutor() as pool:
            assert fetch(urljoin(url, 'audio.m3u8'))
            assert fetch(urljoin(url, 'audio-init.mp4'))
            assert fetch(urljoin(url, 'a0.m4s'))
            target = urlsplit(urljoin(url, '0.m4s'))
            with contextlib.closing(HTTPConnection(target.netloc, timeout=10)) as conn:
                conn.connect()
                conn.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 64 * 1024)
                conn.request('GET', target.path)
                with conn.getresponse() as video:
                    first = video.read(1)
                    assert first
                    # The client's small receive buffer keeps the video run open while audio jumps ahead.
                    with urlopen(urljoin(url, 'a3.m4s'), timeout=10) as audio:
                        audio_body = pool.submit(audio.read)
                        body = first + video.read()
                        assert len(body) > 1024 * 1024
                        assert fragment_info(body)[0] == 1
                        assert fragment_info(audio_body.result(timeout=10))[0] == 4
        log.seek(0)
        trace = log.read()
        assert 'playlists=1 inits=1 video=1 audio=2 cuts=0 pack=none' in trace, trace


@contextlib.contextmanager
def range_origin(data, cutoff):
    deny, busy = Event(), Event()
    lock = Lock()
    requests = []

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *_):
            pass

        def do_GET(self):
            start, end = map(int, re.fullmatch(r"bytes=(\d+)-(\d+)", self.headers["Range"]).groups())
            end = min(end, len(data) - 1)
            with lock:
                blocked = deny.is_set()
                if blocked and start >= cutoff:
                    status = 403
                elif busy.is_set():
                    busy.clear()
                    status = 503
                else:
                    status = 206
                    if blocked:
                        end = min(end, cutoff - 1)
                requests.append((status, start))
            self.send_response(status)
            self.send_header("Content-Length", str(end - start + 1 if status == 206 else 0))
            if status == 206:
                self.send_header("Content-Range", f"bytes {start}-{end}/{len(data)}")
            self.end_headers()
            if status == 206:
                self.wfile.write(data[start:end + 1])

    with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        thread = Thread(target=server.serve_forever)
        thread.start()
        try:
            yield f"http://127.0.0.1:{server.server_port}/fixture.mkv", deny, busy, requests
        finally:
            server.shutdown()
            thread.join()


def check_range_failure(root, source):
    # Halfway through the third two-second GOP, in byte order.
    positions = subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                                         "packet=pos", "-of", "csv=p=0", source], text=True).splitlines()
    data = source.read_bytes()
    cutoff = int(positions[60])
    for mode, name in (("muxed", "2.m4s"), ("ts-copy", "2.ts")):
        with tempfile.TemporaryFile(mode="w+") as log, range_origin(data, cutoff) as (upstream, deny, busy, requests):
            with proxy(root, upstream, variant=mode, log=log, binary="range_proxy") as url:
                assert name in fetch(urljoin(url, "index.m3u8")).decode().splitlines()
                segment = urlsplit(urljoin(url, name))
                deny.set()
                with contextlib.closing(HTTPConnection(segment.netloc, timeout=10)) as conn:
                    conn.request("GET", segment.path)
                    with conn.getresponse() as failed:
                        assert failed.status == 200 and failed.chunked
                        try:
                            body = failed.read()
                        except IncompleteRead:
                            pass
                        else:
                            raise AssertionError(f"{mode} finalized a failed segment ({len(body)} bytes)")
                assert sum(status == 403 and pos == cutoff for status, pos in requests) >= 2, requests
                deny.clear()
                busy.set()
                recovered = fetch(segment.geturl())
                assert any(status == 503 for status, _ in requests), requests
                with proxy(root, source, variant=mode, log=log) as clean:
                    assert recovered == fetch(urljoin(clean, name))
                init = fetch(urljoin(url, "init.mp4")) if mode == "muxed" else b""
                output = root / ("recovered.mp4" if init else "recovered.ts")
                output.write_bytes(init + recovered)
                count = subprocess.check_output(["ffprobe", "-v", "error", "-count_frames", "-select_streams", "v:0",
                                                 "-show_entries", "stream=nb_read_frames", "-of", "csv=p=0", output],
                                                text=True).split()
                assert count and set(count) == {"24"}, count
            log.seek(0)
            trace = log.read()
            assert "range recovered" in trace and "cuts=1 pack=none" in trace, trace
    print("Range failures cut CMAF and TS responses short. Same-segment retries matched clean responses.")


def check_audio_ends_early(root, source):
    short_audio = root / 'short.eac3'
    fixture = root / 'short-audio.mkv'
    ffmpeg('-i', source, '-map', '0:a', '-t', '3', '-c', 'copy', short_audio)
    ffmpeg('-i', source, '-i', short_audio, '-map', '0:v', '-map', '1:a', '-c', 'copy', fixture)
    with proxy(root, fixture) as url:
        # Open on the gap itself, then fetch the matching cached audio fragment.
        assert fragment_info(fetch(urljoin(url, '2.m4s')))[0] == 3
        empty = check_empty_audio(url, 2)
        audio = [fetch(urljoin(url, f'a{i}.m4s')) for i in (0, 1)]
        output = root / 'short.m4a'
        output.write_bytes(fetch(urljoin(url, 'audio-init.mp4')) + b''.join(audio) + empty)
        assert packet_hashes(fixture) == packet_hashes(output)
    with proxy(root, fixture, variant='muxed') as url:
        for i, tracks in enumerate(({1, 2}, {1, 2}, {1})):
            seq, times = fragment_info(fetch(urljoin(url, f'{i}.m4s')), len(tracks))
            assert seq == i + 1 and times.keys() == tracks


def check_empty_audio(url, i):
    empty = fetch(urljoin(url, f'a{i}.m4s'))
    seq, times = fragment_info(empty)
    assert seq == i + 1 and times.keys() == {2}
    assert abs(times[2] - i * 2 * 48000) < 48000
    moof, end = child(empty, b'moof')
    traf, end = child(empty, b'traf', moof + 8, end)
    trun, _ = child(empty, b'trun', traf + 8, end)
    assert struct.unpack_from('>I', empty, trun + 12)[0] == 0
    return empty


def check_audio_starts_late(root, source):
    fixture = root / 'late-audio.mkv'
    ffmpeg('-i', source, '-itsoffset', '3', '-i', source, '-map', '0:v', '-map', '1:a',
           '-t', '6', '-c', 'copy', fixture)
    with proxy(root, fixture) as url:
        assert fetch(urljoin(url, 'audio-init.mp4'))
        assert fragment_info(fetch(urljoin(url, '0.m4s')))[0] == 1
        check_empty_audio(url, 0)
        assert fragment_info(fetch(urljoin(url, 'a1.m4s')))[0] == 2


def check_muxed(root, url, init, source, master):
    assert '#EXT-X-MEDIA:' not in master and 'AUDIO=' not in master and 'CHANNELS=' not in master and 'audio.m3u8' not in master, master
    assert [line for line in master.splitlines() if line and not line.startswith('#')] == ['index.m3u8'], master
    for name in ('audio.m3u8', 'audio-init.mp4', 'a0.m4s'):
        try:
            fetch(urljoin(url, name))
        except HTTPError as error:
            assert error.code == 404
        else:
            raise AssertionError(f'muxed route served {name}')
    names = segment_names(fetch(urljoin(url, "index.m3u8")).decode(), "init.mp4")
    frags = [fetch(urljoin(url, name)) for name in names]
    times = []
    for seq, fragment in enumerate(frags, 1):
        number, timestamps = fragment_info(fragment, 2)
        assert number == seq and timestamps.keys() == {1, 2}, (number, seq, timestamps)
        times.append(timestamps)
    assert all(times[0][track] < times[1][track] < times[2][track] for track in (1, 2)), times
    fetch(urljoin(url, names[0]))
    number, timestamps = fragment_info(fetch(urljoin(url, names[2])), 2)
    assert number == 3 and all(abs(timestamps[track] - times[2][track]) <= 90 for track in (1, 2))
    output = root / 'muxed.mp4'
    output.write_bytes(init + b''.join(frags))
    assert packet_hashes(source) == packet_hashes(output)
    ffmpeg('-i', url, '-f', 'null', '-')


def check(root, source, profile, complexity, seek=False, convert=False, variant=None,
          video_range=None, compat=1, expected_rpu=None):
    with proxy(root, source, convert, variant) as url:
        master = fetch(url).decode()
        assert "#EXT-X-STREAM-INF:" in master and ',ec-3"' in master, master
        if video_range or profile:
            assert f"VIDEO-RANGE={video_range or 'PQ'}" in master, master
        tag = b"hev1" if not profile else b"dvh1" if variant == "dvh1" else b"hvc1" if variant == "supplemental" else b"dvhe"
        init = fetch(urljoin(url, "init.mp4"))
        hvcc = init_check(init, profile, complexity, tag, compat)
        if variant == "supplemental" and profile:
            assert f'CODECS="{base_codec(hvcc)},ec-3"' in master, master
            assert 'SUPPLEMENTAL-CODECS="dvh1.08.06/db1p"' in master, master
        else:
            assert 'SUPPLEMENTAL-CODECS' not in master, master
            if profile:
                assert f'CODECS="{tag.decode()}.{profile:02}.06,ec-3"' in master, master
        if variant == "muxed":
            check_muxed(root, url, init, source, master)
            return
        assert f'CHANNELS="{str(complexity) + "/JOC" if complexity else "6"}"' in master, master
        assert 'URI="audio.m3u8"' in master
        results = {}
        for kind, media, track in [("video", "index.m3u8", 1), ("audio", "audio.m3u8", 2)]:
            playlist = fetch(urljoin(url, media)).decode()
            init = fetch(urljoin(url, f"{kind}-init.mp4"))
            assert [tag for tag, _, _ in boxes(init)] == [b"ftyp", b"moov"]
            sample = list(samples(init))
            assert len(sample) == 1 and sample[0][0] == (b"ec-3" if track == 2 else tag)
            names = segment_names(playlist, f"{kind}-init.mp4")
            results[track] = (init, names)
        assert fetch(urljoin(url, results[2][1][1]))  # a cache miss with audio requested first
        vinit, video = results[1]
        ainit, audio = results[2]
        out = root / "output.m4a"
        video_out = root / "output.mp4"
        video_frags, audio_frags = [], []
        times = [[], []]
        for seq, (v, a) in enumerate(zip(video, audio), 1):
            for name, track, fragments in [(v, 1, video_frags), (a, 2, audio_frags)]:
                frag = fetch(urljoin(url, name))
                number, timestamps = fragment_info(frag)
                assert number == seq, (number, seq)
                times[track - 1].append(timestamps[track])
                fragments.append(frag)
        assert all(a < b < c for a, b, c in times), times
        if seek:
            fetch(urljoin(url, video[0]))
            for name, track in [(video[2], 1), (audio[2], 2)]:
                seq, timestamp = fragment_info(fetch(urljoin(url, name)))
                assert seq == 3 and abs(timestamp[track] - times[track - 1][2]) <= 90
        out.write_bytes(ainit + b"".join(audio_frags))
        video_out.write_bytes(vinit + b"".join(video_frags))
        if expected_rpu is not None:
            check_video(source, video_out, expected_rpu)
        expected = packet_hashes(source)
        actual = packet_hashes(out)
        mismatch = next(((i, a, b) for i, (a, b) in enumerate(zip(expected, actual)) if a != b), None)
        assert expected == actual, (len(expected), len(actual), mismatch)
        ffmpeg("-i", out, "-i", video_out, "-f", "null", "-")
        if seek:
            ffmpeg("-i", url, "-f", "null", "-")


root = Path(sys.argv[1])
check_dual_audio(root)
check_muted_preview(root, root / "input.mkv")
check_audio_first(root, root / "input.mkv")
check_audio_ahead(root)
check_range_failure(root, root / "large-fragments.mkv")
check_audio_ends_early(root, root / "input.mkv")
check_audio_starts_late(root, root / "input.mkv")
check(root, root / "input.mkv", 0, 0, seek=True, video_range="PQ", expected_rpu=[])
ffmpeg("-y", "-i", root / "input.mkv", "-map", "0:v", "-c", "copy", root / "video.mp4")
ffmpeg("-y", "-i", root / "input.mkv", "-map", "0:a", "-c", "copy", "-f", "eac3", root / "audio.eac3")
fixture = Path(__file__).resolve().parents[1] / "dovi"
rpu81 = (fixture / "mel_p81.bin").read_bytes()
rpu7 = b"\x7c\x01" + (fixture / "mel_orig.bin").read_bytes()[4:]
for profile, complexity in [(5, 16), (8, 12), (7, 16)]:
    video = bytearray((root / "video.mp4").read_bytes())
    if profile in (7, 8):
        add_rpus(video, rpu7 if profile == 7 else rpu81, first=3)
    add_dovi(video, profile)
    (root / "dovi.mp4").write_bytes(video)
    (root / "joc.eac3").write_bytes(add_joc((root / "audio.eac3").read_bytes(), complexity))
    ffmpeg("-i", root / "dovi.mp4", "-i", root / "joc.eac3", "-map", "0:v", "-map", "1:a",
           "-c", "copy", "-strict", "unofficial", "-y", root / "dovi.mkv")
    expected = [rpu81] * (144 - 3) if profile in (7, 8) else None
    check(root, root / "dovi.mkv", 8 if profile == 7 else profile, complexity, convert=profile == 7, expected_rpu=expected)
    if profile == 8:
        check_ts(root, root / "dovi.mkv", 8, 8, expected)
        check_dts_proxy(root, root / "dovi.mp4", expected)
        for variant in ("dvh1", "muxed", "supplemental"):
            check(root, root / "dovi.mkv", 8, complexity, seek=True, variant=variant, expected_rpu=expected)
    if profile == 7:
        check(root, root / "dovi.mkv", 8, complexity, convert=True, variant="supplemental")
for name, depth, trc, rpu, compat, profile, video_range in [
    ("sdr", 10, "bt709", rpu81, 1, 0, "SDR"),
    ("mixed-range-sps", 10, "bt709", rpu81, 1, 0, "SDR"),
    ("hlg81", 10, "arib-std-b67", rpu81, 1, 0, "HLG"),
    ("8bit", 8, "smpte2084", rpu81, 1, 0, "PQ"),
    ("bad-crc", 10, "smpte2084", rpu81[:-2] + bytes([rpu81[-2] ^ 1, rpu81[-1]]), 1, 0, "PQ"),
    ("missing", 10, "smpte2084", None, 1, 0, "PQ"),
    ("missing-flag", 10, "smpte2084", None, 1, 0, "PQ"),
    ("mislabel-p7", 10, "smpte2084", rpu7, 1, 0, "PQ"),
    ("mixed-rpu", 10, "smpte2084", rpu81, 1, 8, "PQ"),
    ("unstated", 10, None, rpu81, 1, 8, "PQ"),
    ("hlg84", 10, "arib-std-b67", rpu81, 4, 8, "HLG"),
]:
    if trc == "smpte2084" and depth == 10:
        video = bytearray((root / "video.mp4").read_bytes())
    else:
        picture = root / (name + "-picture.mp4")
        params = "keyint=48:min-keyint=48:scenecut=0:open-gop=0:pools=1:log-level=error"
        if trc:
            prim, matrix = ("bt709", "bt709") if trc == "bt709" else ("bt2020", "bt2020nc")
            params += f":transfer={trc}:colorprim={prim}:colormatrix={matrix}"
        ffmpeg("-y", "-f", "lavfi", "-i", "testsrc2=s=130x74:r=24:d=6", "-c:v", "libx265",
               "-x265-params", params, "-pix_fmt", "yuv420p10le" if depth == 10 else "yuv420p", picture)
        video = bytearray(picture.read_bytes())
        if name == "mixed-range-sps":
            full = root / "full-range.mp4"
            ffmpeg("-i", picture, "-c", "copy", "-bsf:v", "hevc_metadata=video_full_range_flag=1", full)
            add_sps(video, full.read_bytes())
    if rpu:
        add_rpus(video, rpu, later=rpu7 if name == "mixed-rpu" else None)
    add_dovi(video, 8, compat, rpu_present=name != "missing-flag")
    (root / "dovi.mp4").write_bytes(video)
    source = root / (name + ".mkv")
    # A contradictory container PQ tag must not obscure the SDR transfer in the SPS.
    override = ["-color_trc", "smpte2084"] if name == "sdr" else []
    ffmpeg("-y", "-i", root / "dovi.mp4", "-i", root / "joc.eac3", "-map", "0:v", "-map", "1:a",
           "-c", "copy", "-strict", "unofficial", *override, source)
    wanted = [rpu] * (72 if name == "mixed-rpu" else 144) if profile else []
    check(root, source, profile, 16, seek=True, video_range=video_range, compat=compat, expected_rpu=wanted)
    check_ts(root, source, 8, profile, wanted, noindex=name == "sdr", retry=name == "missing")
    if name == "missing":
        check_dts_proxy(root, root / "dovi.mp4", [])
    if name == "sdr":
        check(root, source, 0, 16, variant="supplemental", video_range=video_range, expected_rpu=[])
    print(f"{name}: Dolby Vision 8 -> {profile}, {video_range}, video and copied audio packets verified")

# The Cues remain seekable but start at 12 s. The converter rejects them as an index
# for segmentation and must probe, play and retry from the first GOP.
long_video = root / "sparse-cues-picture.mp4"
ffmpeg("-f", "lavfi", "-i", "testsrc2=s=128x72:r=24:d=16", "-c:v", "libx265", "-pix_fmt", "yuv420p10le",
       "-x265-params", "keyint=48:min-keyint=48:scenecut=0:open-gop=0:pools=1:log-level=error:transfer=smpte2084",
       long_video)
video = bytearray(long_video.read_bytes())
add_dovi(video, 8)
long_video.write_bytes(video)
sparse = root / "sparse-cues.mkv"
ffmpeg("-i", long_video, "-f", "lavfi", "-i", "anullsrc=r=48000:cl=5.1:d=16",
       "-c:v", "copy", "-strict", "unofficial", "-c:a", "eac3", "-write_crc32", "0", sparse)
hide_opening_cues(sparse)
check_ts(root, sparse, 8, 0, [], reject_index=True, retry=True)
check_ts(root, sparse, 8, 0, [], noindex=True, retry=True)
print("sparse Cues: recovered the first GOP after index rejection and an interrupted run")
print("fMP4 playlists and init segments passed for all variants, with JOC, seek timing and copied audio")
