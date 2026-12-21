#!/usr/bin/env python3
"""List the interface strings that have no translation.

Reads the C sources for the text given to T(), T1() and T2(), and for the labels and descriptions of the settings
tables, then compares it with assets/i18n the way src/core/i18n.c loads it (pt-BR falls back on pt).

  coverage.py            fail when a string used on webOS is missing from a language, or a translation lost or gained
                         a placeholder. Also say where two files translate the same text differently: which one shows
                         depends on the order the folder is read in.
  coverage.py --all      also list the strings of the packages this fork doesn't build
"""
import argparse
import collections
import glob
import json
import re
import sys
from pathlib import Path

PLACEHOLDER = re.compile(r"\{[a-z]\w*\}|%[-+0-9.]*(?:l|ll|z)?[a-zA-Z]\b|%%")
ROOT = Path(__file__).resolve().parents[2]
LANGS = ["ar", "de", "es", "fr", "it", "nl", "pl", "pt", "pt-BR", "ru", "tr"]
STRING = r'"(?:[^"\\\n]|\\.)*"'
LITERAL = re.compile(rf'(?:{STRING})(?:\s*{STRING})*')
# Names, units and formats that read the same in every language.
SAME = {"4K", "1080p", "720p", "2160p", "HDR", "SDR", "Mbps", "OK", "TMDB", "IMDb", "Trakt", "Nuvio", "Stremio", "PIN",
        "OpenSubtitles v3", "P2P", "HDR10", "HDR10+", "HLG", "IMAX", "REMUX", "Blu-ray", "WEB", "HDTV", "Onest", "Atmos",
        "Atkinson Hyperlegible Next", "Auto", "Dolby Vision", "Dolby Vision / HDR10", "SDH", "Debrid", "Encore",
        "Dolby Atmos", "DTS", "Zoom", "Trailer", "Live TV"}
# Icon names and the sample titles of the Keys preview, and text only a phone or a computer shows.
HIDDEN = {"info", "Le Voyage de Chihiro", "Sound system, Dolby, DTS", "Recommendations on Home, region, languages",
          "Une fillette s’égare dans un monde d’esprits et doit travailler dans des bains pour sauver ses parents.", "Northern Drift", "Nuvio Noir",
          "This product uses the TMDB API but is not endorsed or certified by TMDB.", "Loading profiles…",
          "Sign in with your browser", "Code", "Getting a sign-in code…", "or", "Could not open the link", "Paste key",
          "No key yet? Get one free at themoviedb.org", "TMDB did not accept that key. Copy it again, then paste"}
# Tables whose words reach T() through a variable: a file, and what their entries look like.
TABLES = [("src/core/catalog.c", rf'\{{\d+, ({STRING})\}}'), ("src/core/recs.c", rf'\{{ "[A-Z]{{2}}", ({STRING}), '),
          ("src/core/fmtfacts.c", rf'(?:dv|atmos|direct|instant|fits|lang) \? ({STRING}) : NULL'),
          ("src/core/best.c", rf'\{{ EDITION_\w+, "\w+", ({STRING}) \}}'),
          ("src/core/httpd.c", rf'\bpt\(({STRING}(?:\s*{STRING})*)\)'),
          ("src/screens/diagcard.c", rf'\boption\([^;]*?({STRING})\)'),
          ("src/screens/tvreport.c", rf'\bcontrol\([^;]*?({STRING})(?: : ({STRING}))?\)'),
          # Settings keeps its words in rows: any sentence there is shown.
          ("src/screens/settings.c", rf'(?<!Setting \*s = )({STRING}(?:\s*{STRING})*)')]
# Files whose text only the packages this fork doesn't build can show.
ELSEWHERE = re.compile(r"src/(platform/(android|apple|windows|macos|tizen|desktop)/|screens/phone|screens/btrailer)")


def unquote(text):
    body = "".join(part[1:-1] for part in re.findall(STRING, text))
    raw = re.sub(r'\\x([0-9a-fA-F]{2})', lambda m: chr(int(m[1], 16)), body)
    raw = raw.replace('\\"', '"').replace("\\n", "\n").replace("\\\\", "\\")
    try:
        return raw.encode("latin-1").decode("utf-8")
    except (UnicodeEncodeError, UnicodeDecodeError):
        # The source mixes \xNN bytes with characters typed as they are.
        return b"".join(c.encode("latin-1") if ord(c) < 256 and c not in body else c.encode() for c in raw).decode(
            "utf-8", "replace")


def arguments(src, at):
    """The text between the bracket at src[at] and the one that closes it, split at the top-level commas."""
    depth, start, out, i = 0, at + 1, [], at
    while i < len(src):
        c = src[i]
        if c == '"':
            i = re.compile(STRING).match(src, i).end()
            continue
        if c == "'":
            i += 4 if src[i + 1] == "\\" else 3
            continue
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
            if not depth:
                return out + [src[start:i]]
        elif c == "," and depth == 1:
            out.append(src[start:i])
            start = i + 1
        i += 1
    return out


def target():
    """What the webOS package defines, and the names only the other packages do."""
    known = {"SB_WEBOS": 1, "SB_PREVIEW": 0, "SB_PRECISE_POINTER_NAV": 0}
    for path in glob.glob(str(ROOT / "src/platform/*/target.h")):
        here = Path(path).parent.name == "webos"
        for name, value in re.findall(r"^#define (SB_\w+)(?: +(\d+)\b)?", Path(path).read_text(), re.M):
            if here:
                known[name] = int(value or 1)
            else:
                known.setdefault(name, 0)
    known.update(dict.fromkeys(["__ANDROID__", "_WIN32", "__APPLE__", "TARGET_OS_IPHONE"], 0))
    return known


def holds(line, known):
    """Whether an #if line holds on webOS: 1, 0, or None when it asks about something else."""
    text = re.sub(r"^\s*#\s*(ifndef|ifdef|if|elif)\b", lambda m: {"ifndef": "!", "ifdef": ""}.get(m[1], ""), line)
    text = re.sub(r"defined\s*\(?\s*(\w+)\s*\)?", r"\1", text)
    names = re.findall(r"[A-Za-z_]\w*", text)
    if any(n not in known for n in names):
        return None
    text = re.sub(r"[A-Za-z_]\w*", lambda m: str(known[m[0]]), text)
    text = text.replace("&&", " and ").replace("||", " or ").replace("!=", "~").replace("!", " not ").replace("~", "!=")
    return int(bool(eval(text)))  # only digits and operators are left


def on_webos(src, known):
    """The source with the lines webOS doesn't compile left blank."""
    out, stack = [], []  # each level: [this branch is in, an earlier branch certainly was]
    for line in src.split("\n"):
        word = re.match(r"\s*#\s*(ifndef|ifdef|if|elif|else|endif)\b", line)
        if not word:
            out.append(line if all(level[0] for level in stack) else "")
            continue
        out.append("")
        if word[1] in ("if", "ifdef", "ifndef"):
            is_in = holds(line, known)
            stack.append([is_in != 0, is_in == 1])
        elif word[1] == "endif":
            stack.pop()
        else:
            is_in = None if word[1] == "else" else holds(line, known)
            stack[-1][0] = not stack[-1][1] and is_in != 0
            stack[-1][1] = stack[-1][1] or is_in == 1
    return "\n".join(out)


def used(everywhere):
    """Every translated literal: {text: [file:line, ...]}"""
    found, known = collections.defaultdict(list), target()
    call = re.compile(r'\b(T|T1|T2|set_s|set_act)\(')
    for path in sorted(glob.glob(str(ROOT / "src/**/*.[ch]"), recursive=True)):
        name = str(Path(path).relative_to(ROOT))
        src = Path(path).read_text(encoding="utf-8", errors="replace")
        src = re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', " ", m[0]), src, flags=re.S)
        if not everywhere:
            src = on_webos(src, known)
        for m in call.finditer(src):
            args = arguments(src, m.end() - 1)
            wanted = args[2:4] if m[1] in ("set_s", "set_act") else args[:1]
            for arg in wanted:
                if m[1].startswith("set") and re.match(r'\s*(T|T1|T2)\(', arg):
                    continue
                # "a ? x : y" gives every branch; a comparison's text is not shown.
                arg = re.sub(rf'^\s*(SB_\w+) \? {STRING} :', lambda c: c[0] if everywhere or known.get(c[1], 1) else "", arg)
                arg = re.sub(rf'str\w*cmp\([^()]*(?:\([^()]*\)[^()]*)*\)', "0", arg)
                for lit in LITERAL.finditer(arg):
                    text = unquote(lit[0])
                    if re.search(r"[A-Za-z]{2}", text):
                        found[text].append(f"{name}:{src.count(chr(10), 0, m.start()) + 1}")
        # { "value", "Label" } tables of the settings' choices, and the categories.
        if name.endswith("screens/settings.c"):
            for m in re.finditer(rf'\b(G_[A-Z]+)\[\] = ({STRING})', src):  # the headings inside a section
                found[unquote(m[2])].append(f"{name}:{src.count(chr(10), 0, m.start()) + 1}")
            for m in re.finditer(rf'\{{\s*{STRING}\s*,\s*({STRING})\s*(?:,\s*({STRING})\s*)?', src):
                for lit in filter(None, m.groups()):
                    text = unquote(lit)
                    if re.search(r"[A-Za-z]{3}", text) and not re.match(r"[a-z]+_|g_", text):
                        found[text].append(f"{name}:{src.count(chr(10), 0, m.start()) + 1}")
        for file, entry in TABLES:
            for m in re.finditer(entry, src) if file == name else ():
                for lit in filter(None, m.groups()):
                    text = unquote(lit)
                    if name.endswith("settings.c") and not re.match(r"[A-Z][^%]{10,}$", text) or " " not in text and len(text) < 3:
                        continue
                    found[text].append(f"{name}:{src.count(chr(10), 0, m.start()) + 1}")
    return found


def phone_pages():
    """What the phone's pages say in English whatever the language: the server only has the texts in its own list."""
    src = (ROOT / "src/core/httpd.c").read_text(encoding="utf-8")
    listed = {unquote(m[0]) for m in LITERAL.finditer(src[src.index("*PK[]"):src.index("#define NPK")])}
    return sorted({unquote(m[1]) for m in re.finditer(rf'\bpt\(({STRING}(?:\s*{STRING})*)\)', src)} - listed)


def dictionaries():
    out, clashes, broken = {}, [], []
    for lang in LANGS:
        merged, origin = {}, {}
        for path in sorted(glob.glob(str(ROOT / f"assets/i18n/{lang}.json")) + glob.glob(str(ROOT / f"assets/i18n/{lang}.*.json"))):
            for key, value in json.loads(Path(path).read_text()).items():
                feature = Path(path).name
                if sorted(PLACEHOLDER.findall(key)) != sorted(PLACEHOLDER.findall(value)):
                    broken.append(f"{feature}: {key!r} is {value!r}")
                # The base file loads first, so a feature file may correct it. Two feature files load in any order.
                if key in merged and merged[key] != value and origin[key] != f"{lang}.json":
                    clashes.append(f"{lang}: {key!r} in {origin[key]} and {feature}")
                merged[key], origin[key] = value, feature
        out[lang] = merged
    out["pt-BR"] = {**out["pt"], **out["pt-BR"]}
    return out, clashes, broken


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--all", action="store_true")
    args = ap.parse_args()
    found, (langs, clashes, broken) = used(args.all), dictionaries()
    bad = 0
    for text, places in sorted(found.items(), key=lambda kv: kv[1][0]):
        if text in SAME or text in HIDDEN or (not args.all and all(ELSEWHERE.search(p) for p in places)):
            continue
        missing = [lang for lang in LANGS if not langs[lang].get(text)]
        if missing:
            bad += 1
            print(f"{places[0]}: {text!r} missing in {'all' if len(missing) == len(LANGS) else ' '.join(missing)}")
    unlisted = phone_pages()
    for text in unlisted:
        print(f"src/core/httpd.c: {text!r} is not in PK, so the phone shows it in English")
    for line in broken:
        print("placeholders differ: " + line)
    for line in clashes:
        print("two translations: " + line)
    print(f"{len(found)} strings, {bad} without a translation, {len(broken)} with other placeholders, "
          f"{len(clashes)} translated twice")
    return 1 if bad or broken or unlisted else 0


if __name__ == "__main__":
    sys.exit(main())
