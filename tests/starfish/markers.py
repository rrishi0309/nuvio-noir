"""Synthetic in-band signalling, with no filename, container or track hint."""
import json
from pathlib import Path
import subprocess
import sys


root = Path(sys.argv[1])
source = root / "libx265-eac3.mkv"


def packet(stream):
    result = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", stream, "-show_packets",
        "-show_entries", "packet=pos,size", "-of", "json", source,
    ])
    first = json.loads(result)["packets"][0]
    return int(first["pos"]) + 4  # SimpleBlock's track, relative time and flags


# Match the independently generated stereo six-block frame. Set addbsie,
# one extra byte beyond the extension flags, extension_type_a and complexity.
# These fixtures test the header reader only, never the audio or video decoder.
joc = bytearray(source.read_bytes())
a = packet("a:0")
assert joc[a:a+2] == b"\x0bw"
bits = "".join(f"{b:08b}" for b in joc[a:a+10])
assert bits[32:40] == "00110100" and bits[50:54] == "0000"
bits = bits[:53] + "10000010000000100001100" + bits[76:]
joc[a:a+10] = int(bits, 2).to_bytes(10, "big")
(root / "joc.mkv").write_bytes(joc)

rpu = bytearray(source.read_bytes())
v = packet("v:0")
assert int.from_bytes(rpu[v:v+4], "big") > 2
rpu[v+4] = 62 << 1
(root / "rpu.mkv").write_bytes(rpu)
