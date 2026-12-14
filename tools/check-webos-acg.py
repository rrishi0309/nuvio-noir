#!/usr/bin/env python3
"""Offline manifest roundtrip through the CLI and local Homebrew Channel feed.

Nothing is installed. Both fixtures and feeds are discarded. The optional
engine and audio libraries have no bearing on the CLI's manifest validation.
"""
from hashlib import sha256
from pathlib import Path
import io
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / "packaging/webos"
GROUPS = ["settings.query", "systemconfig.query"]


def check(folder, groups):
    app = folder / "app"
    app.mkdir(parents=True)
    meta = json.loads((PACK / "appinfo.json").read_text())
    if groups is not None:
        meta["requiredACG"] = groups
    (app / "appinfo.json").write_text(json.dumps(meta))
    for name in ("icon", "largeIcon"):
        shutil.copy(PACK / meta[name], app)
    splash = Path(meta["splashBackground"])
    (app / splash).parent.mkdir(parents=True)
    shutil.copy(ROOT / splash, app / splash)
    shutil.copy(ROOT / "build/webos" / meta["main"], app)
    env = dict(os.environ, KEYS="/dev/null", HOME=str(folder), NO_UPDATE_NOTIFIER="1")
    subprocess.run(["ares-package", "-n", "-o", str(folder), str(app)], check=True, env=env, cwd=folder)
    ipk, = folder.glob("*.ipk")
    subprocess.run([sys.executable, ROOT / "tools/scrub_ipk.py", ipk], check=True, env=env)
    data = subprocess.check_output(["ar", "p", ipk, "data.tar.gz"], env=env)
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as tree:
        info, = (m for m in tree.getmembers() if m.name.endswith("/appinfo.json"))
        stored = json.load(tree.extractfile(info))
        for key in ("id", "version", "title", "appDescription", "main", "requiredPermissions", "requiredACG"):
            if stored.get(key) != meta.get(key):
                raise RuntimeError("IPK changed " + key)
    site = folder / "feed"
    subprocess.run(["bash", ROOT / "tools/webos-feed.sh", ipk, site], check=True, env=env)
    feed = json.loads((site / "apps.json").read_text())["packages"][0]["manifest"]
    latest = json.loads((site / "api/apps" / meta["id"] / "releases/latest.json").read_text())
    if (feed != latest or not feed["ipkUrl"].endswith("/" + ipk.name)
            or feed["ipkHash"]["sha256"] != sha256(ipk.read_bytes()).hexdigest()):
        raise RuntimeError("The feed references another IPK")
    print(folder.name, "CLI archive and Homebrew Channel feed passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp, "current"), None)
        check(Path(tmp, "candidate"), GROUPS)
