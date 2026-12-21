#!/usr/bin/env python3
"""stubs.py out.c a.o b.o ... : an empty function for every app function the objects call and none of them defines.

player.c reaches most of the app. The tests here drive its real key, frame and drawing code with a simulated video,
clock and add-ons, and everything else answers 0. Only names the app's own headers declare are made: anything the
system lacks still fails to link."""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
out, objects = sys.argv[1], sys.argv[2:]


def names(*flags):
    text = subprocess.run(["nm", *flags, *objects], capture_output=True, text=True, check=True).stdout
    found = {line.split()[-1] for line in text.splitlines() if line.strip() and not line.rstrip().endswith(":")}
    return {n[1:] if sys.platform == "darwin" and n.startswith("_") else n for n in found}


declared, kind = set(), {}
for header in (ROOT / "src").rglob("*.h"):
    text = header.read_text(errors="replace")
    declared |= set(re.findall(r"^[A-Za-z_][\w *]*[ *]([A-Za-z_]\w*)\s*\(", text, re.M))
    kind.update((name, t) for t, name in re.findall(r"\b(float|double)\s+([A-Za-z_]\w*)\s*\(", text))
missing = sorted((names("-u") & declared) - names("-g", "--defined-only"))
Path(out).write_text("".join(f"{t} {name}(void);\n{t} {name}(void) {{ return 0; }}\n"
                             for name in missing for t in [kind.get(name, "long")]))
