#!/usr/bin/env python3
"""Capture the TV layout on macOS. Requires numpy and Pillow. No account or external network."""
import argparse
import colorsys
import datetime
import io
import json
import os
from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import subprocess
import tempfile
import threading
import time
from urllib.parse import unquote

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
    # titles with a place kept; -rtl and -de repeat a scene in Arabic and German
    "resume": ("", 330),
    "resume-film": ("", 330),
    "resume-next": ("215:down,232:down,250:right,275:up,292:up", 370),
    "resume-soon": ("", 330),
    "resume-anime": ("", 330),
    "resume-plain": ("", 330),
    "resume-seasons": ("215:down,232:down", 330),
    "resume-season-far": ("215:down," + ",".join(f"{f}:right" for f in range(232, 412, 12)), 470),
    "resume-sources-back": ("215:down,232:down,250:right,275:ok,355:back", 440),
    "resume-menu": ("170:hold", 290),
    "resume-menu-next": ("150:right,175:right,200:right,230:hold", 350),
    # My List with titles that were played but never saved
    "history": (MY_LIST + ",325:down,340:right,352:right,364:right,376:down,392:down", 460),
    "history-seen": (MY_LIST + ",325:down,340:right,352:right,364:right,376:right,388:down,404:down", 470),
    "history-menu": (MY_LIST + ",325:down,340:right,352:right,364:right,376:down,392:down,430:hold", 550),
    "history-removed": (MY_LIST + ",325:down,340:right,352:right,364:right,376:down,392:down,430:hold,"
                        + ",".join(f"{f}:down" for f in range(530, 635, 15)) + ",650:ok", 730),
    "streams-groups": ("170:ok,335:up,360:right,385:right,410:right,435:right,460:right,485:right,510:ok,550:ok", 620),
    "calendar": (MY_LIST + ",325:down,350:up,385:ok", 500),
    "calendar-rtl": (MY_LIST.replace("right", "left") + ",325:down,350:yellow", 470),
    "calendar-pointer": (MY_LIST + ",325:move 1690 143,345:click 1690 143", 470),
    "calendar-detail": (MY_LIST + ",325:down,350:yellow,455:ok", 580),
    "recent": ("150:green", 240),
    "search-titles": ("150:green,210:text Meridian", 405),
    "search-next": ("150:green,210:text Meridian,375:move 793 418,410:down", 493),
    "search-names": ("150:green,210:text Merid,375:move 793 418", 410),
    "search-names-rtl": ("150:green,210:text Merid,375:move 1127 418", 410),
    "search-none": ("150:green,210:text Lost sgnal", 405),
    "search-failed": ("150:green,210:text Offline,330:ok", 405),
    "search-failed-rtl": ("150:green,210:text Offline,330:ok", 405),
    "search-live": ("150:green,210:text meridian,375:move 939 359", 410),
    "search-live-rtl": ("150:green,210:text meridian,375:move 981 359", 410),
    "search-live-de": ("150:green,210:text meridian,375:move 939 359", 410),
    "search-live-below": ("150:green,210:text meridian,375:move 939 359,390:down,405:down,420:down", 480),
    "search-closest-de": ("150:green,210:text Meridain Rising", 405),
    "search-long-rtl": ("150:green,210:text البحث عن الزمن المفقود في المدينة", 405),
    "search-none-de": ("150:green,210:text Lost sgnal", 405),
    "search-failed-de": ("150:green,210:text Offline,330:ok", 405),
    "recent-de": ("150:green", 240),
    "recent-rtl": ("150:green", 240),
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
    "streams-filters": ("170:ok,335:blue,370:blue,400:up,410:right,420:right,430:right,440:right,450:right", 490),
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
    "settings-reset": ("150:red,220:right," + ",".join(f"{240 + 8 * i}:down" for i in range(14)) + ",375:ok", 415),
    "pointer-settings": ("150:red,205:down,222:down,239:down,256:down,273:down,290:down,325:right,"
                         + ",".join(f"{340 + 8 * i}:down" for i in range(9)) + ",436:ok", 520),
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
    "live-reconnect": ("", 262),
    "live-reconnect-rtl": ("", 262),
    "live-held": ("262:play", 330),
    "live-held-rtl": ("262:play", 330),
    "live-failed": ("", 2700),
    "live-failed-rtl": ("", 2700),
}
# The player over a picture: film-<what>-<snow, credits or busy>[-rtl]. Input, frame, first second played, settings.
FILM = {
    "next": ("", 420, 2588, {}),
    "skip": ("", 330, 10, {}),
    "skip-auto": ("", 330, 10, dict(autoSkipIntro="true")),
    "controls": ("300:down", 345, 700, {}),
    "lines": ("", 330, 700, {}),
    "paused": ("300:play", 380, 700, {}),
    "seek": ("300:right", 345, 700, {}),
    "audio": ("250:down,262:right,274:right,286:right,298:right,310:right,322:right,340:ok", 400, 700, {}),
    "subtitles": ("250:down,262:right,274:right,286:right,298:right,310:right,328:ok", 390, 700, {}),
    "sub-fails": ("250:down,262:right,274:right,286:right,298:right,310:right,328:ok,360:down,375:right,390:down,405:ok", 450, 700, {}),
    "reconnect": ("", 362, 0, {}),
}
LIVE_TAB = "150:up,175:right,195:right,215:right,235:right,255:down"
SPORT = LIVE_TAB + ",275:ok"
SCENES.update({
    "live": (LIVE_TAB, 330),
    "live-recent": (LIVE_TAB + ",275:down,300:right", 380),
    "live-options": (LIVE_TAB + ",275:yellow,300:up", 350),
    "live-sport": (SPORT, 430),
    "live-sport-list": (SPORT + ",380:down,395:down", 450),
    "live-sport-card": (SPORT + ",380:down,390:down,400:down,410:down,425:ok", 470),
    "live-sport-race": (SPORT + ",380:down,395:right,410:down", 450),
    "live-sport-session": (SPORT + ",380:down,395:right,410:down,425:ok", 470),
    "live-sport-football": (SPORT + ",380:right,395:down", 450),
    "live-sport-break": (SPORT, 520),
    "live-sport-offline": (SPORT, 430),
    "live-sport-reminders": (SPORT + ",380:up,390:down" + "".join(f",{395 + 8 * i}:right" for i in range(12)) + ",500:down", 540),
    "live-sport-none": (SPORT, 430),
    "live-sport-plain": (SPORT + ",380:down", 430),
    "live-sport-failed": (SPORT + ",400:down", 460),
    "live-sport-loading": (SPORT, 400),
    "live-sport-many": (SPORT + ",600:right,620:down,640:chup", 700),
    "live-reminder": ("999:down", 330),
    "live-watched": (SPORT + ",380:down,400:ok,480:ok,760:back,800:back,860:back,900:down", 960),
})
# Also by name, not in the full run: the same scenes in Arabic (mirrored) and German (long words).
LIVE_WORDS = {k + "-de": v for k, v in SCENES.items() if k.startswith("live")}
LIVE_WORDS.update({k + "-rtl": (v[0].replace("right", "_").replace("left", "right").replace("_", "left"), v[1])
                   for k, v in SCENES.items() if k.startswith("live")})
SCENES.update({k: LIVE_WORDS[k] for k in ("live-rtl", "live-sport-rtl", "live-sport-card-rtl", "live-reminder-rtl")})
# Invented channels: id, name, category and the programmes that follow each other from 45 minutes ago (minutes, title).
CHANNELS = [
    ("apex", "Apex F1", "Formula 1", [(150, "Formula 1: Australian Grand Prix, Practice 3"), (60, "Paddock Pass"),
                                      (120, "F1: Australian Grand Prix, Qualifying"), (45, "Grand Prix Legends")]),
    ("arena1", "Arena Sport 1", "Sports", [(125, "Football: Harbour City v Northgate"), (30, "Full Time"),
                                           (130, "Basketball: Lakeside v Union"), (60, "Sports Tonight")]),
    ("arena2", "Arena Sport 2", "Sports", [(90, "Tennis: Winter Open, Second Round"), (150, "Rugby Union: Vale v Kestrels"),
                                           (60, "Formula 2: Sprint Race"), (90, "Cycling: Coastal Classic")]),
    ("terrace", "Terrace Football", "Football", [(105, "Match Replay"), (120, "Premier League: Ashford v Riverside"),
                                                  (60, "The Dugout")]),
    ("news", "Metro News", "News", [(60, "The Hour"), (30, "Business Today"), (60, "World Report"), (30, "Weather")]),
    ("film", "Cinema One", "Film", [(118, "The Last Meridian"), (131, "Glass Tides"), (97, "Low Orbit")]),
    ("city", "City 24", "News", [(180, "City Live"), (60, "Late Edition")]),
]
PLAIN = [("nova", "Nova Sport HD"), ("harbour", "Harbour Local"), ("vista", "Vista Sports F1 Extra")]
NOW = datetime.datetime.now(datetime.timezone.utc).replace(second=0, microsecond=0)
NOW -= datetime.timedelta(minutes=NOW.minute % 5)


def minutes_on(n):
    return NOW + datetime.timedelta(minutes=n)


def channel_metas(path, url):
    """The live addon's reply: channels of a category, with the programmes of one UTC day when it is asked for."""
    extra = dict(p.split("=", 1) for p in path.rsplit("/", 1)[1].removesuffix(".json").split("&") if "=" in p)
    if "/many/" in path:
        at = int(extra.get("skip", 0))
        return {"metasDetailed": [dict(id=f"many:{i}", type="tv", name=f"{'Goal Football' if i % 3 else 'World News'} {i + 1}", videos=[
            dict(id=f"{i}:0", title=f"Football: Town {i} v City {i + 1}" if i % 3 else "Headlines", startTime=minutes_on(-30).isoformat(),
                 endTime=minutes_on(75).isoformat())]) for i in range(at, min(at + 200, 3000))]}
    if int(extra.get("skip", 0)) or "/none/" in path:
        return {"metas": []}
    if "/antenna/" in path:
        return {"metas": [dict(id="antenna:" + i, type="tv", name=n, poster=f"{url}/tvp-{i}.png") for i, n in PLAIN]}
    genre = extra.get("genre", "").replace("%20", " ")
    metas = []
    for i, name, group, shows in CHANNELS:
        if genre and genre != group and (genre != "Sports" or group in ("News", "Film")):
            continue
        meta = dict(id="sofa:" + i, type="tv", name=name, poster=f"{url}/tvp-{i}.png", logo=f"{url}/tv-{i}.png")
        if "date" in extra:
            at = -45
            meta["videos"] = []
            for k, (length, title) in enumerate(shows + [(120, "Grand Prix Archive" if i == "apex" else "Overnight")] * 20):
                start, end = minutes_on(at), minutes_on(at + length)
                if extra["date"] in (start.date().isoformat(), end.date().isoformat()):
                    meta["videos"].append(dict(id=f"{i}:{k}", title=title, startTime=start.isoformat(), endTime=end.isoformat()))
                at += length
        metas.append(meta)
    return {"metasDetailed" if "date" in extra else "metas": metas}


def race_calendar(path):
    """The season's calendar as the public API sends it: a weekend that is on now, or one that is over."""
    def day(minutes):
        at = minutes_on(minutes)
        return dict(date=at.date().isoformat(), time=at.strftime("%H:%M:%SZ"))
    races = []
    if "/current/" in path:
        off = -40 * 1440 if path.startswith("/f1-break/") else 0
        races = [dict(season=str(NOW.year), round="1", raceName="Australian Grand Prix", **day(off + 1440 + 200),
                      Circuit=dict(circuitName="Albert Park Grand Prix Circuit", Location=dict(locality="Melbourne", country="Australia")),
                      FirstPractice=day(off - 1440 - 60), SecondPractice=day(off - 1440 + 150), ThirdPractice=day(off - 30),
                      Qualifying=day(off + 180))]
    return {"MRData": {"total": str(len(races)), "RaceTable": {"season": str(NOW.year + (not races)), "Races": races}}}


def channel_art(i, name, poster):
    """A channel's wide logo, or its upright card."""
    size = (400, 600) if poster else (400, 240)
    img = Image.new("RGBA", size)
    if poster:
        hue = colorsys.hsv_to_rgb((i * .17 + .58) % 1, .55, .34)
        ramp = np.linspace(1.25, .5, size[1])[:, None, None] * np.array(hue) * 255
        img = Image.fromarray(np.broadcast_to(ramp, (size[1], size[0], 3)).astype("uint8")).convert("RGBA")
    font = ImageFont.truetype(str(ROOT / "assets/fonts/OnestVariable.ttf"), 62)
    font.set_variation_by_axes([800])
    ImageDraw.Draw(img).multiline_text((200, size[1] // 2), name.replace(" ", "\n"), fill="white", font=font, anchor="mm",
                                       align="center")
    buf = io.BytesIO()
    img.save(buf, "PNG")
    return buf.getvalue()


# Optional, since it needs a host decoder and ffmpeg.
SEEK_SCENE = ("192:right", 211)
PLAYER_SCENES = {"player", "sources", "sources-back", "sources-switch", "subtitles", "audio", "seek-preview"}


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


def episodes(show, seasons, count, today, still, words=True):
    """count episodes in each season, a week apart; the last season runs three weeks past today."""
    total = seasons * count
    return [dict(id=f"{show}:{s}:{e}" if ":" not in show else f"{show}:{e}", season=s, episode=e,
                 name=["Crossing", "The Visitors", "Signal Fire", "Long Way Home"][(s + e) % 4], runtime="48 min",
                 thumbnail=still.format((s + e) % len(TITLES)),
                 overview=("The crew follows a signal nobody sent, and finds the harbour lights already on."
                           + (" Somebody has been keeping them lit, and has left a map of the way they came." if e % 2 else ""))
                 if words else "",
                 released=(today + datetime.timedelta(weeks=3 - total + (s - 1) * count + e)).isoformat())
            for s in range(1, seasons + 1) for e in range(1, count + 1)]


def resume_state(scene, state, env, server):
    """A library with places kept: a film, a show in its second season, an anime, a show waiting for its next one."""
    base = scene.removesuffix("-rtl").removesuffix("-de")
    now = datetime.datetime.now(datetime.timezone.utc)

    def kept(item, vid, at, minutes, ago, **more):
        when = (now - datetime.timedelta(hours=ago)).strftime("%Y-%m-%dT%H:%M:%S.000Z")
        slim = {k: item[k] for k in ("name", "type", "poster", "background") if k in item}
        return dict(slim, _id=item["id"], removed=False, temp=False, _mtime=when, _ctime=when, state=dict(
            dict(video_id=vid, timeOffset=at * 60000, duration=minutes * 60000, lastWatched=when), **more))
    m = server.metas
    if base.startswith("history"):
        films = list(server.saved_movies.values())
        played = dict(removed=True, temp=True)
        lib = [kept(films[0], "", 0, 0, 200), kept(films[1], "sky1", 40, 118, 50), kept(m["epic"], "epic:2:4", 25, 48, 9),
               dict(kept(films[2], "sky2", 71, 104, 1), **played), dict(kept(m["long"], "long:1:3", 0, 0, 3,
                    watchedEpisodes=["long:1:1", "long:1:2"]), **played),
               dict(kept(films[3], "", 0, 0, 5, timesWatched=1), **played),
               dict(kept(films[5], "", 0, 0, 30, timesWatched=1), **played), kept(films[6], "", 0, 0, 20, timesWatched=1)]
    else:
        lib = [kept(m["epic"], "epic:2:4", 25, 48, 1), kept(m["sky4"], "sky4", 56, 128, 2),
               kept(m["kitsu:7442"], "kitsu:7442:996", 9, 24, 3),
               kept(m["waiting"], "waiting:3:5", 47.9, 48, 30, watchedEpisodes=[f"waiting:3:{e}" for e in range(1, 6)]),
               kept(m["ended"], "ended:1:3", 47.5, 48, 5), kept(m["plain"], "plain:1:2", 0, 0, 90)]
    state.update(authKey="offline-test", lib={i["_id"]: i for i in lib})
    for addon in state["addons"]:
        addon["manifest"]["types"].append("series")
    title = {"resume": "series/epic", "resume-next": "series/epic", "resume-film": "movie/sky4",
             "resume-soon": "series/waiting", "resume-anime": "series/kitsu:7442", "resume-plain": "series/plain",
             "resume-seasons": "series/long",
             "resume-season-far": "series/long", "resume-sources-back": "series/epic"}.get(base)
    if title:
        env["SB_OPEN"] = "stremio:///detail/" + title
    state["uiLang"] = "ar" if scene.endswith("-rtl") else "de" if scene.endswith("-de") else "en"


def film(kind):
    """A frame to stand behind the player: bright snow, a dark end card or a busy scene."""
    rng = np.random.default_rng(80)
    w, h = 1920, 1080
    y, x = np.mgrid[0:h, 0:w] / np.array([h, w]).reshape(2, 1, 1)
    if kind == "snow":
        img = np.array([214, 228, 244]) + np.array([34, 24, 11]) * y[..., None] ** .6
        for i in range(4):
            ridge = .34 + .13 * i + .05 * np.sin(x[0] * (5 + 2 * i) + i)
            mask = y > ridge
            img[mask] = np.array([236, 242, 250]) + (3 * i - 4) + 10 * np.sin(x * 40 + y * 90)[mask][:, None]
    elif kind == "credits":
        img = np.zeros((h, w, 3)) + 5
    else:
        img = np.array([120, 96, 70]) + 50 * np.sin(x * 9 + 2 * np.sin(y * 7))[..., None]
        for _ in range(420):
            cx, cy, r = rng.random() * w, rng.random() * h, rng.integers(12, 70)
            x0, x1, y0, y1 = int(max(cx - r, 0)), int(cx + r), int(max(cy - r, 0)), int(cy + r)
            img[y0:y1, x0:x1] = img[y0:y1, x0:x1] * .25 + rng.integers(20, 255, 3) * .75
    img += rng.normal(0, 3, (h, w))[..., None]
    out = Image.fromarray(img.clip(0, 255).astype("uint8"))
    if kind == "credits":
        draw = ImageDraw.Draw(out)
        font = ImageFont.truetype(str(ROOT / "assets/fonts/OnestVariable.ttf"), 34)
        for i in range(14):
            draw.text((w / 2 - 24, 60 + i * 74), "Camera assistant", fill=(196, 196, 196), font=font, anchor="ra")
            draw.text((w / 2 + 24, 60 + i * 74), TITLES[i % 10], fill="white", font=font)
    buf = io.BytesIO()
    out.save(buf, "JPEG", quality=90)
    return buf.getvalue()


def serve():
    pictures = {f"/{kind}{i}.jpg": scenery(i, kind == "p") for i in range(len(TITLES)) for kind in ("p", "b")}
    pictures.update({f"/tv{kind}-{c[0]}.png": channel_art(i, c[1], kind == "p") for i, c in enumerate(CHANNELS + PLAIN)
                     for kind in ("p", "")})
    films = {f"/{kind}.jpg": kind for kind in ("snow", "credits", "busy")}
    srt = "\n".join(f"{i+1}\n{i//720:02}:{i//12%60:02}:{i*5%60:02},000 --> {i//720:02}:{i//12%60:02}:{i*5%60+4:02},900\n"
                    "We follow the signal.\nIt has to come from somewhere.\n" for i in range(700)).encode()

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_HEAD(self):
            self.do_GET()

        def do_GET(self):
            path = self.path.split("?")[0]
            if path.startswith(("/failed/", "/loading/")):
                time.sleep(20 * path.startswith("/loading/"))
                self.send_error(503)
                return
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
            if path in films and path not in pictures:
                pictures[path] = film(films[path])
            data = srt if path == "/lines.srt" else pictures.get(path)
            typ = "application/x-subrip" if path == "/lines.srt" else "image/png" if path.endswith(".png") else "image/jpeg"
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
                elif "search=Offline" in path:
                    self.send_error(503)
                    return
                elif "search=Lost" in path or "/suggestion/l/" in path:
                    result = {"metas": [], "d": []}
                elif "/suggestion/" in path: # IMDb's names
                    result = {"d": [dict(id=f"tt000{i}", qid="movie", l=name, y=2026 - i, rank=40 * (i + 1),
                                         i=dict(imageUrl=f"{self.server.url}/p{i}.jpg"))
                                    for i, name in enumerate(["Meridian Rising", "The Last Meridian",
                                                              "Meridian Hotel: The Long Winter"])]}
                elif "/catalog/movie/search/" in path:
                    result = {"metas": [dict(m, name=f"Meridian {i + 1} · {m['name']}") for i, m in enumerate(movies)]}
                elif path.startswith("/f1"):
                    result = race_calendar(path)
                elif "/meta/tv/" in path:
                    channel = next((c for c in CHANNELS if path.endswith(f":{c[0]}.json")), CHANNELS[0])
                    result = {"meta": dict(id="sofa:" + channel[0], type="tv", name=channel[1], poster=f"{url}/tvp-{channel[0]}.png",
                                           logo=f"{url}/tv-{channel[0]}.png")}
                elif "/catalog/tv/" in path and "/north/" not in path:
                    result = channel_metas(path, url)
                elif "/catalog/tv/" in path: # what is on now and next, for search-live
                    now = datetime.datetime.now(datetime.timezone.utc).replace(minute=0, second=0, microsecond=0)
                    result = {"metas": [
                        dict(id=f"channel{i}", type="tv", name=name, logo=f"{self.server.url}/b{i}.jpg", videos=[
                            dict(id=f"channel{i}:{h}", title=title,
                                 startTime=(now + datetime.timedelta(hours=h)).isoformat().replace("+00:00", "Z"),
                                 endTime=(now + datetime.timedelta(hours=h + 2)).isoformat().replace("+00:00", "Z"))])
                        for i, (name, h, title) in enumerate([
                            ("Sky Sports F1", 0, "Formula 1: Meridian Grand Prix, Qualifying"),
                            ("Arena Sport Premium HD", 2, "Meridian Grand Prix: Race"),
                            ("Meridian TV", 0, "Evening News"), ("Channel Nine", 0, "Cooking")])]}
                elif "/catalog/" in path:
                    result = {"metas": movies if "origin" in path else movies[4:] + movies[:4]}
                elif "/meta/series/" in path and unquote(path).split("/")[-1][:-5] in self.server.metas:
                    result = {"meta": self.server.metas[unquote(path).split("/")[-1][:-5]]}
                elif "/meta/series/" in path:
                    series = next((s for s in [*shows, film_show] if s["id"] in path), shows[0])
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
    server.url = url = f"http://127.0.0.1:{server.server_port}"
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
    film_show = dict(shows[0], id="filmshow", videos=[
        dict(v, id=f"filmshow:2:{e}", overview="The crew finds the first beacon. Someone has been here before them.",
             thumbnail=f"{url}/b{e}.jpg", released="2026-01-01") for e, v in enumerate(shows[0]["videos"], 1)])
    server.library = {s["id"]: dict(s, _id=s["id"], removed=False, temp=False, state={}) for s in shows}
    server.saved_movies = {m["id"]: dict(m, _id=m["id"], removed=False, temp=False, state={}, runtime="85 min")
                           for m in movies[3:]}
    still = url + "/b{}.jpg"
    tall = dict(epic=(4, "The Far Harbour", 3, 8), waiting=(5, "Winter Station", 3, 8), ended=(6, "Lacuna", 1, 8),
                long=(8, "A Second Sun: The Complete Expeditions", 30, 12))
    server.metas = {k: dict(movies[i], id=k, type="series", name=name, releaseInfo="2019–", runtime="48 min",
                            videos=episodes(k, seasons, count, today, still))
                    for k, (i, name, seasons, count) in tall.items()}
    server.metas["long"].update(awards="Won 3 Oscars. 45 wins total", country="United States of America, United Kingdom")
    server.metas["kitsu:7442"] = dict(movies[7], id="kitsu:7442", type="series", name="Northern Tide",
                                      videos=episodes("kitsu:7442", 1, 1000, today, still))
    server.metas["plain"] = dict(id="plain", type="series", name="Untitled Harbour Project",
                                 videos=episodes("plain", 1, 6, today, "", words=False))
    server.metas["sky4"] = movies[4]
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
    server.live = [
        dict(transportUrl=f"{url}/sofa/manifest.json", flags={}, manifest=dict(
            id="example.sofa", name="Sofa TV", version="1.0.0", resources=["catalog", "meta", "stream"], types=["tv"],
            behaviorHints=dict(epgProvider=True), catalogs=[dict(type="tv", id="live", name="Live", extra=[
                dict(name="genre", options=["Film", "News", "Sports", "Football", "Formula 1"]), dict(name="skip"),
                dict(name="date")])])),
        dict(transportUrl=f"{url}/antenna/manifest.json", flags={}, manifest=dict(
            id="example.antenna", name="Antenna", version="1.0.0", resources=["catalog", "stream"], types=["tv"],
            catalogs=[dict(type="tv", id="local", name="Local")]))]
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, addons


def mirrored(keys):
    """The same journey in a right-to-left layout: arrows and pointer positions swap sides."""
    swap = {"left": "right", "right": "left"}
    out = []
    for step in filter(None, keys.split(",")):
        at, action = step.split(":", 1)
        word, *rest = action.split(" ")
        if word in ("move", "click", "press", "release") and rest:
            rest[0] = str(1920 - int(rest[0]))
        out.append(f"{at}:{' '.join([swap.get(word, word), *rest])}")
    return ",".join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scenes", nargs="*")
    parser.add_argument("--out", type=Path, default=ROOT / "docs/design/0.4.0")
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--lang", help="interface language for every scene, for example ar or de; saves <scene>-<lang>.png")
    parser.add_argument("--version", default=(ROOT / "VERSION").read_text().strip())
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    server, addons = serve()
    # Permit only the ephemeral loopback fixture. Start with an empty environment
    # so the app cannot inherit any account settings, proxy or development flags.
    policy = ('(version 1)(allow default)(deny network-outbound)'
              f'(allow network-outbound (remote ip "localhost:{server.server_port}"))')
    for scene in args.scenes or SCENES:
        film_what, still = scene.removesuffix("-rtl").removeprefix("film-").rsplit("-", 1) if scene.startswith("film-") else ("", "")
        choices = {**LIVE_WORDS, **SCENES}
        keys, frame = SEEK_SCENE if scene == "seek-preview" else FILM[film_what][:2] if still else choices.get(scene) or choices[scene.rsplit("-", 1)[0]]
        if scene.endswith("-rtl") and scene not in choices and not still:
            keys = keys.replace("right", "<").replace("left", "right").replace("<", "left")
        # the player keeps its layout in every language
        if args.lang == "ar" and not scene.endswith("-rtl") and scene not in PLAYER_SCENES and not still:
            keys = mirrored(keys)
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
                state["uiLang"] = "ar" if scene.endswith("-rtl") else "de" if scene.endswith("-de") else "en"
            if scene.startswith(("resume", "history")):
                resume_state(scene, state, env, server)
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
            if scene.startswith("recent"):
                state["searchHistory"] = ["Arclight Bay", "The Violet Reach", "Vela Station"]
            if scene.startswith(("recent", "search-")) and scene.endswith(("-rtl", "-de")):
                state["uiLang"] = "ar" if scene.endswith("-rtl") else "de"
            if scene.startswith("search-"):
                if scene.startswith("search-live"):
                    north = state["addons"][0]["manifest"]
                    north["behaviorHints"] = {"epgProvider": True}
                    north["types"].append("tv")
                    north["catalogs"].append(dict(type="tv", id="live", name="Channels", extra=[{"name": "date"}]))
                if scene != "search-titles" and not scene.startswith("search-failed"):
                    env["SB_IMDB"] = server.url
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
            live_drop = scene.startswith(("live-reconnect", "live-held", "live-failed"))
            if scene.startswith("live") and not live_drop:
                live = json.loads(json.dumps(server.live))
                kind = scene.split("-")[2] if scene.startswith("live-sport-") else ""
                if kind in ("many", "failed", "loading", "none"):
                    live = live[:1]
                    live[0]["transportUrl"] = live[0]["transportUrl"].replace("/sofa/", f"/{kind}/")
                    live[0]["manifest"]["catalogs"][0]["extra"].pop(0)
                state["addons"] += live[1:] if kind == "plain" else live
                state["recsOn"] = "false"
                state["uiLang"] = {"rtl": "ar", "de": "de"}.get(scene.rsplit("-", 1)[1] if "-" in scene else "", "en")
                if "offline" not in scene:
                    env["SB_F1CAL"] = server.live[0]["transportUrl"].rsplit("/", 2)[0] + ("/f1-break" if "break" in scene else "/f1")
                if "recent" in scene or "options" in scene:
                    logo = server.live[0]["transportUrl"].rsplit("/", 2)[0]
                    state["recentChannels"] = [dict(id="sofa:" + c[0], name=c[1], logo=f"{logo}/tv-{c[0]}.png", poster=f"{logo}/tvp-{c[0]}.png")
                                               for c in CHANNELS[:4]]
                if "reminder" in scene:
                    ahead = (4, 180) if "reminders" not in scene else (180, 80)
                    state["tvReminders"] = [dict(channel="sofa:" + c, name=n, title=t, start=int(minutes_on(m).timestamp()),
                                                 end=int(minutes_on(m + 120).timestamp()), at=int(minutes_on(m - 5).timestamp()))
                                            for m, c, n, t in sorted(zip(ahead, ("apex", "arena1"), ("Apex F1", "Arena Sport 1"),
                                                                        ("F1: Australian Grand Prix, Qualifying", "Basketball: Lakeside v Union")))]
            if still:
                url = f"http://127.0.0.1:{server.server_port}"
                for addon in state["addons"]:
                    addon["manifest"]["types"] += ["series", "tv"]
                state.update(FILM[film_what][3])
                env.update(SB_PLAY_TYPE="series", SB_PLAY_ID="filmshow", SB_PLAY_VID="filmshow:2:1", SB_PLAY_FROM="North",
                           SB_VID_DUR="2600", SB_VID_START=str(FILM[film_what][2]), SB_PLAY_SKIPS="intro:5-60",
                           SB_VID_STILL=f"{url}/{still}.jpg", SB_PLAY_SUBS=f"{url}/lines.srt,{url}/missing.srt")
                del env["SB_VID_SUBS"]
                if film_what == "reconnect":
                    env.update(SB_PLAY_TYPE="tv", SB_PLAY_ID="sky7", SB_PLAY_VID="sky7", SB_VID_DUR="0", SB_VID_DROP="3:error")
                if scene.endswith("-rtl"):
                    state["uiLang"] = "ar"
            if live_drop:
                for addon in state["addons"]:
                    addon["manifest"]["types"].append("tv")
                env.update(SB_PLAY_TYPE="tv", SB_PLAY_ID="sky7", SB_PLAY_FROM="North", SB_VID_DUR="0", SB_VID_START="0",
                           SB_VID_DROP="0.4:error")
                if scene.endswith("-rtl"):
                    state["uiLang"] = "ar"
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
            if args.lang:
                state["uiLang"] = args.lang
            Path(tmp, "state.json").write_text(json.dumps(state))
            target = Path(tmp, scene + (f"-{args.lang}" if args.lang else "") + ".png")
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
