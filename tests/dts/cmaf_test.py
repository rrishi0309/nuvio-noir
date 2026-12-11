import contextlib
from concurrent.futures import ThreadPoolExecutor
from http.client import HTTPConnection
import json
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
from urllib.error import HTTPError
from urllib.parse import urljoin, urlsplit
from urllib.request import urlopen


def ffmpeg(*args):
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", *args], check=True)


def fetch(url):
    with urlopen(url, timeout=10) as response:
        return response.read()


@contextlib.contextmanager
def proxy(root, source, convert=False, variant=None, log=None):
    args = [root / "cmaf_proxy", source] + (["dv81"] if convert else []) + ([variant] if variant else [])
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


def add_dovi(data, profile):
    # FFmpeg demuxes dvcC/dvvC as DOVI side data and writes it to Matroska's BlockAdditionMapping.
    # No RPU is generated. This exercises configuration signalling only.
    _, path, end = next(x for x in samples(data) if x[0] == b"hev1")
    flags = (profile << 9) | (6 << 3) | 5 | (2 if profile == 7 else 0)
    tag = b"dvvC" if profile >= 8 else b"dvcC"
    box = struct.pack(">I4sBBHB", 32, tag, 1, 0, flags, 16 if profile >= 7 else 0) + bytes(19)
    for at in path:
        struct.pack_into(">I", data, at, struct.unpack_from(">I", data, at)[0] + len(box))
    data[end:end] = box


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


def init_check(data, profile, complexity, video_tag):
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
            assert data[a + 12] >> 4 == 1
    return data[hvc + 8:hvc_end]


def packet_hashes(path):
    result = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "a", "-show_packets", "-show_data_hash", "md5",
        "-show_entries", "packet=data_hash", "-of", "json", path
    ], text=True)
    return [p["data_hash"] for p in json.loads(result)["packets"]]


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


def check(root, source, profile, complexity, seek=False, convert=False, variant=None):
    with proxy(root, source, convert, variant) as url:
        master = fetch(url).decode()
        assert "#EXT-X-STREAM-INF:" in master and ',ec-3"' in master and (not profile or "VIDEO-RANGE=PQ" in master), master
        tag = b"hev1" if not profile else b"dvh1" if variant == "dvh1" else b"hvc1" if variant == "supplemental" else b"dvhe"
        init = fetch(urljoin(url, "init.mp4"))
        hvcc = init_check(init, profile, complexity, tag)
        if variant == "supplemental":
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
        expected = packet_hashes(source)
        actual = packet_hashes(out)
        mismatch = next(((i, a, b) for i, (a, b) in enumerate(zip(expected, actual)) if a != b), None)
        assert expected == actual, (len(expected), len(actual), mismatch)
        ffmpeg("-i", out, "-i", video_out, "-f", "null", "-")
        if seek:
            ffmpeg("-i", url, "-f", "null", "-")


root = Path(sys.argv[1])
check_audio_first(root, root / "input.mkv")
check_audio_ahead(root)
check_audio_ends_early(root, root / "input.mkv")
check_audio_starts_late(root, root / "input.mkv")
check(root, root / "input.mkv", 0, 0, seek=True)
ffmpeg("-i", root / "input.mkv", "-map", "0:v", "-c", "copy", root / "video.mp4")
ffmpeg("-i", root / "input.mkv", "-map", "0:a", "-c", "copy", "-f", "eac3", root / "audio.eac3")
for profile, complexity in [(5, 16), (8, 12), (7, 16)]:
    video = bytearray((root / "video.mp4").read_bytes())
    add_dovi(video, profile)
    (root / "dovi.mp4").write_bytes(video)
    (root / "joc.eac3").write_bytes(add_joc((root / "audio.eac3").read_bytes(), complexity))
    ffmpeg("-i", root / "dovi.mp4", "-i", root / "joc.eac3", "-map", "0:v", "-map", "1:a",
           "-c", "copy", "-strict", "unofficial", "-y", root / "dovi.mkv")
    check(root, root / "dovi.mkv", 8 if profile == 7 else profile, complexity, convert=profile == 7)
    if profile == 8:
        for variant in ("dvh1", "muxed", "supplemental"):
            check(root, root / "dovi.mkv", 8, complexity, seek=True, variant=variant)
    if profile == 7:
        check(root, root / "dovi.mkv", 8, complexity, convert=True, variant="supplemental")
print("fMP4 playlists and init segments passed for all variants, with JOC, seek timing and copied audio")
