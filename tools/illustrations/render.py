#!/usr/bin/env python3
"""Rasterize Nuvio Noir's TV artwork from reproducible SVG sources.

Usage:
    python3 tools/illustrations/render.py
    python3 tools/illustrations/render.py --preview /tmp/art-preview.png

Outputs (matching exact dimensions, formats, and alpha channels expected by src/screens/splash.h):
    assets/art/login-backdrop.jpg     1280x720 RGB baseline JPEG
    assets/art/fallback-backdrop.jpg  1280x720 RGB baseline JPEG
    assets/art/empty-list.png         480x360 RGBA PNG
    assets/art/empty-results.png      480x360 RGBA PNG
    assets/art/empty-offline.png      480x360 RGBA PNG
"""

from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import xml.etree.ElementTree as ET

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont


ROOT = Path(__file__).resolve().parents[2]
TOOLS = Path(__file__).resolve().parent
SOURCES = TOOLS / "src"
ART_OUT = ROOT / "assets/art"

SVG_NS = "http://www.w3.org/2000/svg"
ET.register_namespace("", SVG_NS)

ASSETS = (
    ("login-backdrop.svg", "login-backdrop.jpg", (1280, 720), "JPEG", 2),
    ("fallback-backdrop.svg", "fallback-backdrop.jpg", (1280, 720), "JPEG", 2),
    ("empty-list.svg", "empty-list.png", (480, 360), "PNG", 3),
    ("empty-results.svg", "empty-results.png", (480, 360), "PNG", 3),
    ("empty-offline.svg", "empty-offline.png", (480, 360), "PNG", 3),
)


def rasterize_svg(scratch: Path, source: Path, width: int, height: int) -> Image.Image:
    """Rasterize an SVG at the requested pixel dimensions using macOS sips."""
    tree = ET.parse(source)
    root = tree.getroot()
    root.set("width", str(width))
    root.set("height", str(height))
    staged = scratch / f"{source.stem}-{width}x{height}.svg"
    png_out = scratch / f"{source.stem}-{width}x{height}.png"
    tree.write(staged, encoding="utf-8")
    subprocess.run(
        ["sips", "-s", "format", "png", str(staged), "--out", str(png_out)],
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    with Image.open(png_out) as img:
        return img.convert("RGBA")


def dither_backdrop(img: Image.Image, target_size: tuple[int, int], seed_key: str) -> Image.Image:
    """Smooth 8-bit SVG gradient steps and apply deterministic TPDF micro-dither."""
    # Gentle pre-blur on the 2x atmospheric wash eliminates 8-bit rasterizer stair-stepping.
    rgb = img.convert("RGB").filter(ImageFilter.GaussianBlur(radius=2.0))
    down = rgb.resize(target_size, Image.Resampling.LANCZOS)
    arr = np.asarray(down, dtype=np.float32)

    # Deterministic triangular-PDF micro-dither (+/- 0.70 LSB) prevents dark-gradient banding.
    seed = int.from_bytes(hashlib.sha256(seed_key.encode("utf-8")).digest()[:4], "little")
    rng = np.random.default_rng(seed)
    noise = (rng.random(arr.shape, dtype=np.float32) - rng.random(arr.shape, dtype=np.float32)) * 0.70
    quantized = np.clip(np.rint(arr + noise), 0, 255).astype(np.uint8)
    return Image.fromarray(quantized, mode="RGB")


def render_all() -> None:
    ART_OUT.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="nuvio-art-") as tmp:
        scratch = Path(tmp)
        for src_name, out_name, (w, h), fmt, scale in ASSETS:
            source = SOURCES / src_name
            raw = rasterize_svg(scratch, source, w * scale, h * scale)
            target = ART_OUT / out_name
            if fmt == "JPEG":
                final = dither_backdrop(raw, (w, h), out_name)
                final.save(
                    target,
                    format="JPEG",
                    quality=92,
                    subsampling=0,
                    optimize=True,
                    progressive=False,
                )
            else:
                final = raw.resize((w, h), Image.Resampling.LANCZOS)
                final.save(target, format="PNG", optimize=True)
            print(f"rendered {target.relative_to(ROOT)} ({final.mode} {final.size[0]}x{final.size[1]})")


def render_preview(preview_path: Path) -> None:
    """Build a dark-TV inspection contact sheet covering raw, tinted, safe-area, and sofa scale."""
    page_bg = (18, 18, 20)  # PAGE = RGB(18, 18, 20) from src/core/app.h
    canvas = Image.new("RGB", (1440, 1280), page_bg)
    draw = ImageDraw.Draw(canvas)

    font_path = ROOT / "assets/fonts/OnestVariable.ttf"

    def text(pos: tuple[int, int], label: str, size: int = 18, color=(215, 224, 240)):
        if font_path.exists():
            font = ImageFont.truetype(str(font_path), size)
        else:
            font = ImageFont.load_default()
        draw.text(pos, label, fill=color, font=font)

    text((36, 22), "Nuvio Noir TV Artwork Review (on #121214 app ground)", 24, (240, 244, 252))

    # Row 1: Login backdrop (raw vs login.c RGB(202,210,227) tint + safe typography overlay)
    login = Image.open(ART_OUT / "login-backdrop.jpg").convert("RGB")
    login_sm = login.resize((660, 371), Image.Resampling.LANCZOS)
    canvas.paste(login_sm, (36, 78))
    text((36, 56), "login-backdrop.jpg (raw 1280x720)", 15, (170, 182, 204))

    arr = np.asarray(login, dtype=np.float32)
    tinted = np.clip(arr * np.array([202.0 / 255.0, 210.0 / 255.0, 227.0 / 255.0]), 0, 255).astype(np.uint8)
    login_tint = Image.fromarray(tinted, mode="RGB").resize((660, 371), Image.Resampling.LANCZOS)
    canvas.paste(login_tint, (744, 78))
    # Draw faint safe-zone guides matching login.c wordmark + centered QR/form box
    draw.rectangle((744 + 33, 78 + 25, 744 + 140, 78 + 52), outline=(180, 200, 235), width=1)
    draw.rectangle((744 + 115, 78 + 64, 744 + 545, 78 + 324), outline=(180, 200, 235), width=1)
    draw.line((744 + 310, 78 + 78, 744 + 310, 78 + 310), fill=(150, 170, 205), width=1)
    text((744, 56), "login-backdrop.jpg (with login.c tint + safe zones)", 15, (170, 182, 204))

    # Row 2: Fallback backdrop (raw vs hero left+bottom vignette + safe text area)
    fb = Image.open(ART_OUT / "fallback-backdrop.jpg").convert("RGB")
    fb_sm = fb.resize((660, 371), Image.Resampling.LANCZOS)
    canvas.paste(fb_sm, (36, 488))
    text((36, 466), "fallback-backdrop.jpg (raw 1280x720)", 15, (170, 182, 204))

    # Simulate hero page shading (darker left + bottom fade to #121214)
    fb_arr = np.asarray(fb_sm, dtype=np.float32)
    h, w, _ = fb_arr.shape
    xs = np.linspace(0.0, 1.0, w, dtype=np.float32)[None, :, None]
    ys = np.linspace(0.0, 1.0, h, dtype=np.float32)[:, None, None]
    left_a = np.clip((0.52 - xs) / 0.52, 0.0, 1.0) ** 1.6 * 0.72
    bot_a = np.clip((ys - 0.52) / 0.34, 0.0, 1.0) ** 1.5
    vig_a = 1.0 - (1.0 - left_a) * (1.0 - bot_a)
    bg_vec = np.array(page_bg, dtype=np.float32)[None, None, :]
    comp = np.clip(fb_arr * (1.0 - vig_a) + bg_vec * vig_a, 0, 255).astype(np.uint8)
    canvas.paste(Image.fromarray(comp, mode="RGB"), (744, 488))
    draw.rectangle((744 + 32, 488 + 90, 744 + 300, 488 + 250), outline=(180, 200, 235), width=1)
    text((744, 466), "fallback-backdrop.jpg (with hero vignette + title safe zone)", 15, (170, 182, 204))

    # Row 3: Empty states on #121214 (TV display scale + sofa-distance scale)
    empties = (
        ("empty-list.png", "Your library is empty."),
        ("empty-results.png", "Nothing found."),
        ("empty-offline.png", "No connection"),
    )
    for idx, (fname, caption) in enumerate(empties):
        x0 = 36 + idx * 468
        y0 = 905
        # Subtle card boundary to confirm no clipped glow at 480x360 edges
        draw.rounded_rectangle((x0, y0, x0 + 432, y0 + 340), radius=14, fill=(18, 18, 20), outline=(42, 46, 56))
        im = Image.open(ART_OUT / fname).convert("RGBA")
        tv_im = im.resize((320, 240), Image.Resampling.LANCZOS)
        canvas.paste(tv_im, (x0 + 56, y0 + 18), tv_im)
        # Sofa-distance mini preview in corner
        mini = im.resize((96, 72), Image.Resampling.LANCZOS)
        canvas.paste(mini, (x0 + 326, y0 + 12), mini)
        text((x0 + 18, y0 - 22), f"{fname} (480x360 RGBA)", 15, (170, 182, 204))
        text((x0 + 132, y0 + 272), caption, 20, (238, 242, 248))

    preview_path.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(preview_path, format="PNG", optimize=True)
    print(f"wrote preview sheet to {preview_path}")


def main() -> None:
    parser = argparse.ArgumentParser(description="Render Nuvio Noir TV artwork from SVG sources.")
    parser.add_argument("--preview", type=Path, help="Optional path to write a dark-TV visual review sheet.")
    args = parser.parse_args()
    render_all()
    if args.preview:
        render_preview(args.preview)


if __name__ == "__main__":
    main()
