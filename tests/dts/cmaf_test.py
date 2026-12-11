import contextlib
import json
from pathlib import Path
import struct
import subprocess
import sys
from urllib.parse import urljoin
from urllib.request import urlopen


def ffmpeg(*args):
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", *args], check=True)


def fetch(url):
    with urlopen(url, timeout=10) as response:
        return response.read()


@contextlib.contextmanager
def proxy(root, source, convert):
    args = [root / "cmaf_proxy", source] + (["dv81"] if convert else [])
    p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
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


def init_check(data, profile, complexity):
    assert [tag for tag, _, _ in boxes(data)] == [b"ftyp", b"moov"]
    tracks = {tag: (path[-1], end) for tag, path, end in samples(data)}
    assert set(tracks) == {b"ec-3", b"dvhe" if profile else b"hev1"}, tracks
    a, end = tracks[b"ec-3"]
    a, end = child(data, b"dec3", a + 36, end)
    dec3 = data[a + 8:end]
    assert len(dec3) == (7 if complexity else 5), dec3.hex()
    if complexity:
        assert dec3[-2:] == bytes([1, complexity]), dec3.hex()
    if profile:
        a, end = tracks[b"dvhe"]
        a, _ = child(data, b"dvvC" if profile >= 8 else b"dvcC", a + 86, end)
        flags = int.from_bytes(data[a + 10:a + 12], "big")
        assert flags >> 9 == profile and flags & 7 == 5 and (flags >> 3) & 63 == 6
        if profile == 8:
            assert data[a + 12] >> 4 == 1


def packet_hashes(path):
    result = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "a", "-show_packets", "-show_data_hash", "md5",
        "-show_entries", "packet=data_hash", "-of", "json", path
    ], text=True)
    return [p["data_hash"] for p in json.loads(result)["packets"]]


def fragment_info(fragment):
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
    assert len(times) == 1
    return sequence, times


def check(root, source, profile, complexity, seek=False, convert=False):
    with proxy(root, source, convert) as url:
        master = fetch(url).decode()
        assert "#EXT-X-STREAM-INF:" in master and ',ec-3"' in master and (not profile or "VIDEO-RANGE=PQ" in master), master
        assert f'CHANNELS="{str(complexity) + "/JOC" if complexity else "6"}"' in master, master
        if profile:
            assert f'CODECS="dvhe.{profile:02}.06,ec-3"' in master, master
        assert 'URI="audio.m3u8"' in master
        init_check(fetch(urljoin(url, "init.mp4")), profile, complexity)
        results = {}
        for kind, media, track in [("video", "index.m3u8", 1), ("audio", "audio.m3u8", 2)]:
            playlist = fetch(urljoin(url, media)).decode()
            assert f'#EXT-X-MAP:URI="{kind}-init.mp4"' in playlist and playlist.endswith("#EXT-X-ENDLIST\n")
            init = fetch(urljoin(url, f"{kind}-init.mp4"))
            assert [tag for tag, _, _ in boxes(init)] == [b"ftyp", b"moov"]
            sample = list(samples(init))
            assert len(sample) == 1 and sample[0][0] == (b"ec-3" if track == 2 else b"dvhe" if profile else b"hev1")
            names = [line for line in playlist.splitlines() if line.endswith(".m4s")]
            assert len(names) == 3, playlist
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
print("fMP4 playlists, Dolby configuration, JOC complexity, seek timing and copied audio passed")
