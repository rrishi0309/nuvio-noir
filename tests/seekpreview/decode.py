"""Load the actual optional decoder with a bounded in-memory Range source."""
import ctypes as c
from pathlib import Path
import sys

reader = c.CFUNCTYPE(c.c_int, c.c_void_p, c.c_int64, c.c_void_p, c.c_int, c.POINTER(c.c_int64))
decode = c.CDLL(sys.argv[1]).sp_decode_v1
decode.argtypes = [reader, c.c_void_p, c.c_double, c.c_void_p]
decode.restype = c.c_int

def frame(data, seconds, fail=False):
    reads = []
    @reader
    def read(_, at, dst, n, size):
        if fail or at < 0:
            return -1
        size[0] = len(data)
        part = data[at:at+n]
        reads.append(len(part))
        c.memmove(dst, part, len(part))
        return len(part)
    pixels = c.create_string_buffer(192 * 108 * 3)
    ok = decode(read, None, seconds, pixels)
    assert len(reads) <= 16 and sum(reads) <= 3 * 1024 * 1024
    return pixels.raw if ok else None

for name in sys.argv[2:]:
    data = Path(name).read_bytes()
    if name.endswith("test.mkv"):
        assert len(data) > 3 * 1024 * 1024
    red = frame(data, 1)
    blue = frame(data, 4)
    assert red and red[0] > 180 and red[2] < 60, name
    assert blue and blue[2] > 180 and blue[0] < 60, name
    assert frame(data, 4, True) is None
    assert frame(data[:32], 1) is None
    for invalid in (float("nan"), float("inf"), -1, 86401, 30):
        assert frame(data, invalid) is None, (name, invalid)
    print(name, 'two distinct keyframes, read failures and invalid or distant timestamps OK')
