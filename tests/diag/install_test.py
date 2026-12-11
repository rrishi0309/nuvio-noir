"""Verify installer decisions with synthetic release metadata and package bytes."""

import hashlib
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

installer = Path(__file__).resolve().parents[2] / "tools/diag/install.sh"
app = "io.github.rrishi0309.nuvionoir"
tag = "v9.8.7"
asset = f"{app}_{tag[1:]}_arm.ipk"
url = f"https://github.com/rrishi0309/nuvio-noir/releases/download/{tag}/{asset}"
package = b"fixture package"
digest = "sha256:" + hashlib.sha256(package).hexdigest()


with TemporaryDirectory() as tmp:
    fixtures = Path(tmp)
    env = {**os.environ, "HOME": tmp, "PATH": f"{tmp}:{os.environ['PATH']}", "NOIR_INSTALL_FIXTURE": tmp}
    for name, script in {
        "curl": """#!/bin/bash
set -eu
while [ "$1" != -o ]; do url="$1"; shift; done
printf '%s\n' "$url" >> "$NOIR_INSTALL_FIXTURE/fetched"
case "$url" in
  https://api.github.com/repos/rrishi0309/nuvio-noir/releases/*)
    cp "$NOIR_INSTALL_FIXTURE/release.json" "$2";;
  https://github.com/rrishi0309/nuvio-noir/releases/download/*)
    cp "$NOIR_INSTALL_FIXTURE/package" "$2";;
  *) exit 9;;
esac
""",
        "ares-install": '#!/bin/bash\ntest -f "$3" && echo install >> "$NOIR_INSTALL_FIXTURE/actions"\n',
        "ares-launch": '#!/bin/bash\necho launch >> "$NOIR_INSTALL_FIXTURE/actions"\n',
    }.items():
        executable = fixtures / name
        executable.write_text(script)
        executable.chmod(0o700)

    actions = fixtures / "actions"
    fetched = fixtures / "fetched"

    def run(args, metadata, payload, expected, downloads):
        (fixtures / "release.json").write_text(json.dumps(metadata))
        (fixtures / "package").write_bytes(payload)
        actions.write_text("")
        fetched.write_text("")
        process = subprocess.run(["bash", str(installer), *args], env=env, capture_output=True, timeout=10)
        assert (process.returncode == 0) == expected, process.stderr
        assert actions.read_text().splitlines() == (["install", "launch"] if expected else [])
        assert len(fetched.read_text().splitlines()) == downloads

    exact = {"name": asset, "browser_download_url": url, "digest": digest}
    release = {"tag_name": tag, "assets": [exact]}
    run([], release, package, True, 2)
    run(["--tag", tag], release, package, True, 2)
    assert fetched.read_text().splitlines()[0].endswith(f"/tags/{tag}")
    run(["--tag", "v9.8.8"], release, package, False, 1)
    run([], {**release, "assets": [{**exact, "name": asset.replace("9.8.7", "9.8.6")}]}, package, False, 1)
    run([], {**release, "assets": [{**exact, "browser_download_url": url.replace(tag, "v9.8.6")}]}, package, False, 1)
    run([], {**release, "assets": [{**exact, "digest": None}]}, package, False, 1)
    run([], release, b"damaged", False, 2)
    run([str(fixtures / "package")], {}, package, True, 0)

print("Installer verification passed (8 cases)")
