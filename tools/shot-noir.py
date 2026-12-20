#!/usr/bin/env python3
"""Capture the TV layout on macOS. Requires numpy and Pillow. No account or external network."""
import argparse
import datetime
import io
import json
import os
from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import subprocess
import tempfile
import threading

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
TITLES = ["The Last Meridian", "Arclight Bay", "Low Orbit", "Glass Tides", "Vela Station",
          "The Violet Reach", "Lacuna West", "Far North", "A Second Sun", "Night Transit"]
MY_LIST = "150:up,172:right,185:right,198:right,211:right,224:right,237:right"
LIST_TOOLS = MY_LIST + ",325:down,350:up"
TONIGHT = LIST_TOOLS + ",375:left,400:left,425:ok"
SCENES = {  # remote input, screenshot frame
    "home": ("150:up", 245),
    "home-choose": ("170:hold,254:down,278:ok", 450),
    "home-menu": ("170:hold", 290),
    "rail": ("150:up,210:down", 310),
    "title": ("", 215),
    "fallback": ("", 250),
    "empty-list": (MY_LIST, 345),
    "calendar-button": (LIST_TOOLS, 402),
    "mix": (LIST_TOOLS + ",375:left,400:ok,456:down,480:ok", 546),
    "mix-rtl": (LIST_TOOLS.replace("right", "left") + ",375:right,400:ok,456:down,480:ok", 546),
    "tonight": (TONIGHT + ",450:right,465:right,480:down,505:down,530:down,555:down,580:ok", 695),
    "tonight-guests": (TONIGHT + ",480:down,505:down,530:ok,575:ok", 650),
    "episode-order": ("270:right,305:right,340:ok", 446),
    "streams-groups": ("170:ok,335:up,360:right,385:right,410:right,435:right,460:right,485:right,510:ok,550:ok", 620),
    "calendar": (MY_LIST + ",325:down,350:up,385:ok", 500),
    "calendar-rtl": (MY_LIST.replace("right", "left") + ",325:down,350:yellow", 470),
    "calendar-pointer": (MY_LIST + ",325:move 1690 143,345:click 1690 143", 470),
    "calendar-detail": (MY_LIST + ",325:down,350:yellow,455:ok", 580),
    "recent": ("150:green", 240),
    "search-titles": ("150:green,210:text Meridian", 405),
    "search-next": ("150:green,210:text Meridian,375:move 793 418,410:down", 493),
    "login": ("", 170),
    "discover": ("150:up,175:right,207:ok", 320),
    "empty-results": ("150:up,175:right,207:ok", 330),
    "offline": ("150:up,175:right,207:ok", 330),
    "filters": ("150:up,175:right,207:ok,272:ok,299:down,317:down,335:down,355:right,375:right", 425),
    "catalog": ("150:blue,220:right,245:down,284:blue", 332),
    "catalog-back": ("150:blue,220:right,245:down,284:blue,315:right,337:back", 390),
    "whats-new": ("", 255),
    "whats-new-end": ("215:down,227:wheel -1,239:down,251:down,263:down,275:down,287:down", 345),
    "streams": ("170:ok", 365),
    "streams-info": ("170:ok,335:hold", 448),
    "streams-info-back": ("170:ok,335:hold,421:back", 479),
    "streams-rtl": ("170:ok,335:down", 420),
    "streams-encore": ("170:ok,335:blue,370:blue", 440),
    "streams-dolby": ("170:ok,325:red,350:red,375:red", 450),
    "streams-date": ("170:ok,325:yellow,350:yellow,375:yellow", 450),
    "sources-back": ("190:down,210:right,230:right,250:ok,325:back", 398),
    "sources-switch": ("190:down,210:right,230:right,250:ok,325:down,350:ok", 480),
    "streams-empty": ("170:ok", 365),
    "streams-retry": ("170:ok,365:ok", 510),
    # Try again is 80 px below the list origin (350 px clip + 14 px padding).
    "streams-click": ("170:ok,350:move 970 464,365:click 970 464", 510),
    "streams-click-rtl": ("170:ok,350:move 950 464,365:click 950 464", 510),
    "settings": ("150:red", 220),
    "pointer-settings": ("150:red,205:down,222:down,239:down,256:down,273:down,290:down,325:right,354:down,391:ok", 474),
    "streams-pointer": ("170:ok,300:move 1030 544,306:move 1032 542,312:move 1033 543", 395),
    "streams-click-only": ("170:ok,300:move 1030 544,340:click 1030 240", 420),
    "streams-off": ("170:ok,300:move 1030 544,342:wheel -1,375:press 1190 401,429:release 1190 401", 492),
    "streams-jitter": ("170:ok,300:move 1030 475,330:move 1031 481,340:move 1030 479", 415),
    "autoplay": ("150:red,220:down,245:right,275:down,295:down", 362),
    "playback": ("150:red,220:down,245:down,270:right,300:down", 365),
    "editions": ("150:red,220:right,245:down,270:down,290:down,310:down,330:down,350:down,370:down,390:ok,420:down,450:down", 525),
    "tracks": ("150:red,220:right,245:down,270:down,290:down,310:down,330:down", 390),
    "startup": ("", 80),
    "startup-start": ("", 80),
    "startup-sweep": ("", 80),
    "startup-exit": ("", 128),
    "profiles": ("", 220),
    "player": ("190:down", 222),
    "sources": ("190:down,210:right,230:right,250:ok", 320),
    "subtitles": ("190:down,210:right,230:right,250:right,270:ok", 330),
    "audio": ("190:down,210:right,230:right,250:right,270:right,290:ok", 345),
}
# Optional, since it needs a host decoder and ffmpeg.
SEEK_SCENE = ("192:right", 211)


def scenery(n, poster):
    """Procedural landscape to exercise light and dark edges and artwork crops."""
    rng = np.random.default_rng(109 + n)
    w, h = (440, 660) if poster else (1440, 810)
    y, x = np.mgrid[0:h, 0:w]
    x, y = x / w, y / h
    cx, cy = (0.53 if poster else 0.734), 0.335 + 0.045 * (n % 3)
    d = np.hypot((x - cx) * w / h, y - cy)
    sun = np.array([(255, 157, 90), (95, 231, 232), (240, 118, 111), (195, 158, 255),
                    (245, 199, 124), (255, 134, 171), (118, 182, 255)][n % 7])
    sky = np.array([10, 21, 47]) + np.array([32, 61, 85]) * y[..., None]
    sky = sky + np.exp(-d[..., None] * 3.3) * sun * 1.22
    sky += (rng.random(d.shape) > .99945)[..., None] * 120
    r = .19 if poster else .23
    sphere = d < r
    sky[sphere] = sun * (.89 + (cy - y[sphere, None]) * 1.15) + [47, 42, 43]
    for layer in range(6):
        ridge = .46 + .092 * layer + .065 * np.sin(x[0] * (7 + layer) + n + layer)
        for k in (5, 12, 23, 54, 117, 240):
            ridge += np.interp(x[0], np.linspace(0, 1, k), rng.normal(0, .12 / k ** .58, k))
        mask = y > ridge
        fog = np.clip(y - ridge, 0, .2)
        rock = np.array([8, 14, 26]) + (5 - layer) ** 1.45 * np.array([4, 7, 10])
        sky[mask] = rock + (np.exp(-d[mask] * 3) * (5 - layer) / 6 + fog[mask] * .42)[:, None] * sun
    sky += rng.normal(0, 2.4, d.shape)[..., None]
    img = Image.fromarray(sky.clip(0, 255).astype('uint8'))
    if poster:
        draw = ImageDraw.Draw(img)
        font = ImageFont.truetype(str(ROOT / "assets/fonts/OnestVariable.ttf"), 46)
        font.set_variation_by_axes([760])
        text = TITLES[n].upper().replace(" ", "\n")
        draw.multiline_text((w / 2, h * .81), text, fill="white", font=font, anchor="mm", align="center")
    buf = io.BytesIO()
    img.save(buf, "JPEG", quality=88)
    return buf.getvalue()


def serve():
    pictures = {f"/{kind}{i}.jpg": scenery(i, kind == "p") for i in range(len(TITLES)) for kind in ("p", "b")}

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_HEAD(self):
            self.do_GET()

        def do_GET(self):
            path = self.path.split("?")[0]
            if path == "/movie0.mkv" and self.server.clip:
                data = self.server.clip
                header = self.headers.get("Range", "")
                if header.startswith("bytes="):
                    lo, hi = header[6:].split("-", 1)
                    first, last = int(lo or 0), min(int(hi or len(data)), len(data) - 1)
                    if first > last:
                        self.send_error(416)
                        return
                    self.send_response(206)
                    self.send_header("Content-Range", f"bytes {first}-{last}/{len(data)}")
                    data = data[first:last + 1]
                else:
                    self.send_response(200)
                self.send_header("Content-Type", "video/x-matroska")
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                if self.command == "GET":
                    self.wfile.write(data)
                return
            data = pictures.get(path)
            typ = "image/jpeg"
            if not data:
                typ = "application/json"
                if path.startswith("/empty-results/discover/"):
                    result = {"page": 1, "total_pages": 0, "results": []}
                elif path.startswith("/offline/discover/"):
                    self.send_error(503)
                    return
                elif "/discover/" in path:
                    result = {"page": 1, "total_pages": 1, "results": [
                        dict(id=i+1, title=m["name"], name=m["name"], release_date="2026-08-12",
                             first_air_date="2026-08-12", overview=m["description"], vote_count=312+i*240,
                             vote_average=round(8.9 - i*.2, 1), popularity=100-i,
                             poster_path=f"/p{i}.jpg", backdrop_path=f"/b{i}.jpg")
                        for i, m in enumerate(movies)]}
                elif "/catalog/movie/search/" in path:
                    result = {"metas": [dict(m, name=f"Meridian {i + 1} · {m['name']}") for i, m in enumerate(movies)]}
                elif "/catalog/" in path:
                    result = {"metas": movies if "origin" in path else movies[4:] + movies[:4]}
                elif "/meta/series/" in path:
                    series = next((s for s in shows if s["id"] in path), shows[0])
                    result = {"meta": series}
                elif "/meta/" in path and "noart" in path:
                    result = {"meta": dict(movies[0], id="noart", poster="", background="")}
                elif "/meta/" in path:
                    result = {"meta": next((m for m in movies if m["id"] in path), movies[0])}
                elif "/stream/" in path:
                    items = streams if "/north/" in path else streams[1:2] + streams[3:]
                    if self.server.retry_scene:
                        with self.server.count_lock:
                            calls = self.server.stream_calls
                            calls[path] = calls.get(path, 0) + 1
                            if calls[path] == 1:
                                items = []
                    result = {"streams": items}
                else:
                    self.send_error(404)
                    return
                data = json.dumps(result).encode()
            self.send_response(200)
            self.send_header("Content-Type", typ)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            if self.command == "GET":
                self.wfile.write(data)

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.clip = None
    server.retry_scene = False
    server.count_lock = threading.Lock()
    server.stream_calls = {}
    url = f"http://127.0.0.1:{server.server_port}"
    movies = [dict(id=f"sky{i}", type="movie", name=title, releaseInfo="2026", year=2026,
                   genres=["Adventure", "Sci-Fi"], runtime="128 min", imdbRating=f"{(8.3, 7.6, 8.1, 7.8, 8.7, 7.9, 8.2, 7.5, 8.4, 7.7)[i]:.1f}",
                   description="When the last beacon on a frozen moon goes dark, a cartographer follows a signal beyond the edge of every known map.",
                   poster=f"{url}/p{i}.jpg", background=f"{url}/b{i}.jpg") for i, title in enumerate(TITLES)]
    today = datetime.date.today()
    shows = [dict(m, id=f"series{i}", type="series", videos=[
        dict(id=f"series{i}:2:{e}", season=2, episode=e, title=title,
             released=today.replace(day=day+i).isoformat())
        for e, (day, title) in enumerate([(2, "Crossing"), (9, "The Visitors"),
                                          (16, "Signal Fire"), (23, "Long Way Home")], 1)])
        for i, m in enumerate(movies[:3])]
    server.library = {s["id"]: dict(s, _id=s["id"], removed=False, temp=False, state={}) for s in shows}
    server.saved_movies = {m["id"]: dict(m, _id=m["id"], removed=False, temp=False, state={}, runtime="85 min")
                           for m in movies[3:]}
    streams = []
    for i, (facts, size) in enumerate([("IMAX.2160p.WEB-DL.DDP5.1.Atmos.DV.H265-LUMEN", 25.4),
                                      ("2160p.BDRemux.DV.P7.TrueHD.Atmos.7.1-EMBER", 72.6),
                                      ("2160p.HDR10+.DV.WEB-DL.DDP5.1-POLAR", 19.3),
                                      ("Encore.1080p.WEB-DL.AAC2.0-IRIS", 6.9)]):
        file = f"The.Last.Meridian.2026.{facts}.mkv"
        streams.append(dict(name="⚡ [TB⚡] North\n" + ("4K" if i < 3 else "1080p"),
                            description=f"🎬 {file}\n🔊 English\n💾 {size} GB", url=f"{url}/movie{i}.mkv",
                            behaviorHints=dict(filename=file, videoSize=int(size * 1e9), uploadDate=f"2026-10-{i+10}")))
    addons = []
    for i, name in enumerate(["North", "Echo"]):
        catalogs = [dict(type="movie", id="origin", name="Beyond the horizon"),
                    dict(type="movie", id="far", name="Distant worlds")] if not i else []
        addons.append(dict(transportUrl=f"{url}/{name.lower()}/manifest.json", flags={},
                           manifest=dict(id="example." + name.lower(), name=name, version="1.0.0",
                                         resources=["catalog", "meta", "stream"] if not i else ["stream"],
                                         types=["movie"], catalogs=catalogs)))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, addons


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scenes", nargs="*")
    parser.add_argument("--out", type=Path, default=ROOT / "docs/design/0.4.0")
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--version", default=(ROOT / "VERSION").read_text().strip())
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    server, addons = serve()
    # Permit only the ephemeral loopback fixture. Start with an empty environment
    # so the app cannot inherit any account settings, proxy or development flags.
    policy = ('(version 1)(allow default)(deny network-outbound)'
              f'(allow network-outbound (remote ip "localhost:{server.server_port}"))')
    for scene in args.scenes or SCENES:
        keys, frame = SEEK_SCENE if scene == "seek-preview" else SCENES[scene]
        server.retry_scene = scene in ("streams-empty", "streams-retry", "streams-click", "streams-click-rtl")
        server.stream_calls.clear()
        with tempfile.TemporaryDirectory() as tmp:
            state = dict(guideSeen="1", whatsNewSeen=args.version, updAuto="false", addons=json.loads(json.dumps(addons)),
                         autoBest="false", accent="blue", soundSystem="speakers", uiLang="en",
                         prefStreamType="debrid", tvCaps2=dict(maxRes=2160, dv=True, hdr=True, av1=True),
                         spProfiles=[dict(i=i+1, name=n, color=c) for i, (n, c) in enumerate(
                             [("River", 0x386aca), ("Cleo", 0xa06382), ("Sol", 0xb66534)])],
                         spProfile="1", askProfile="false")
            env = dict(PATH="/usr/bin:/bin:/usr/sbin:/sbin", HOME=tmp, KEYS="/dev/null", SB_DATA=tmp,
                       SB_TVCAPS="maxRes=2160,hdr=1,dv=1,av1=1,dts=0,truehd=0", SB_NOBTR="1", SB_CLEAN_SHOT="1", BUILD_ROOT=str(args.build.resolve()),
                       SB_WINDOW="1280x720", SB_VID_HDR="DolbyVision", SB_VID_SUBS="1", SB_VID_IMMERSIVE="ATMOS",
                       SB_VID_SIZE="3840x1604", SB_VID_DUR="7680", SB_VID_START="2182",
                       SB_VID_AUDIO="eac3:eng:6,ac3:fra:6,aac:spa:2")
            if scene == "fallback":
                env["SB_OPEN"] = "stremio:///detail/movie/noart"
            if scene == "login":
                env["SB_LOGIN_FIXTURE"] = "1"
            if scene.startswith("startup"):
                env["SB_SPLASH_T"] = {"startup-start": "0", "startup-sweep": "0.38"}.get(scene, "1.2")
                if scene == "startup-exit":
                    env["SB_SPLASH_X"] = "0.52"
            if scene == "autoplay":
                state.update(autoBest="true", autoBestWaitAll="true", netMbps="80")
            if scene == "tracks":
                state["seriesTrackPrefs"] = [dict(key="series:series1", audio="jpn")]
            if scene.startswith(("calendar", "mix", "tonight", "episode-order")):
                state.update(authKey="offline-test", lib=server.library)
                if scene.startswith("tonight"):
                    state["lib"] = {**server.library, **server.saved_movies}
                    state["spProfiles"][1]["movieGenres"] = ["Adventure"]
                if scene == "episode-order":
                    env["SB_OPEN"] = "stremio:///detail/series/series0"
                for addon in state["addons"]:
                    addon["manifest"]["types"].append("series")
                if scene.endswith("-rtl"):
                    state["uiLang"] = "ar"
            if scene in ("discover", "filters", "empty-results", "offline"):
                env["SB_TMDB"] = f"http://127.0.0.1:{server.server_port}"
                if scene in ("empty-results", "offline"):
                    env["SB_TMDB"] += "/" + scene
                Path(tmp, "tmdb.key").write_text("offline-fixture-only")
                state.update(recsOn="false")
            if scene.startswith("whats-new"):
                state["whatsNewSeen"] = "previous"
            if scene in ("catalog", "catalog-back"):
                state["addons"][0]["manifest"]["catalogs"][0]["extra"] = [
                    {"name": "genre", "options": ["Adventure", "Comedy", "Drama", "Mystery"]}]
            if scene == "recent":
                state["searchHistory"] = ["Arclight Bay", "The Violet Reach", "Vela Station"]
            if scene.startswith("search-"):
                state["addons"][0]["manifest"]["catalogs"].append(
                    dict(type="movie", id="search", name="Movie search", extra=[{"name": "search", "isRequired": True}]))
            if scene == "streams-click-only":
                state["magicPointer"] = "click"
            if scene == "streams-off":
                state["magicPointer"] = "off"
            if scene in ("streams-rtl", "streams-click-rtl"):
                state["uiLang"] = "ar"
            if scene == "title" or scene.startswith("streams"):
                env["SB_OPEN"] = "stremio:///detail/movie/sky0"
            if scene.startswith("sources") or scene in ("player", "audio", "subtitles", "seek-preview"):
                env.update(SB_PLAY_ID="sky0", SB_PLAY_FROM="North")
            server.clip = None
            if scene == "seek-preview":
                if not (args.build / "desktop/libseekpreview.dylib").is_file():
                    raise RuntimeError("Build the desktop seek decoder first")
                state["seekPreviews"] = "true"
                env.update(SB_VID_START="36", SB_VID_DUR="100")
                clip = Path(tmp, "scene.mkv")
                still = Path(tmp, "scene.jpg")
                still.write_bytes(scenery(1, False))
                subprocess.run(["ffmpeg", "-loglevel", "error", "-loop", "1", "-framerate", "2", "-i", str(still),
                                "-t", "100", "-vf", "scale=640:360", "-c:v", "libx264", "-g", "2", "-pix_fmt",
                                "yuv420p", str(clip)], check=True)
                server.clip = clip.read_bytes()
            if scene == "profiles":
                state.update(askProfile="true", authKey="")
            Path(tmp, "state.json").write_text(json.dumps(state))
            target = Path(tmp, scene + ".png")
            subprocess.run(["/usr/bin/sandbox-exec", "-p", policy, "bash", "tools/shot.sh",
                            keys, str(frame), str(target)], env=env, cwd=ROOT, check=True)
            (args.out / target.name).write_bytes(target.read_bytes())
            if scene == "seek-preview":
                # The desktop playback surface is black. Only the decoded frame paints a blue sky here.
                with Image.open(target) as shot:
                    pixels = np.asarray(shot.convert("RGB"))
                h, w = pixels.shape[:2]
                region = pixels[int(.55*h):int(.74*h), int(.35*w):int(.65*w)]
                assert (region[:, :, 2] > 130).sum() > 500, "No seek thumbnail appeared above the timeline"
            if server.retry_scene:
                expected = 1 if scene == "streams-empty" else 2
                assert sorted(server.stream_calls.values()) == [expected, expected], server.stream_calls
            print(scene, flush=True)
    server.shutdown()


if __name__ == "__main__":
    main()
