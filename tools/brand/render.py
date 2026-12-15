"""Generate Nuvio Noir's icons, identity marks, and matching startup screen layers.

Single source of truth:
  - Vector marks in assets/brand/*.svg
  - Smooth cinema splash layers and exact Frame-0 webos-splash.png composite
    matching src/screens/splash.c's layout constants verbatim.

By default this script updates only runtime brand/icon/splash assets.
Pass --with-docs to also regenerate docs/logo-pill.png and docs/design/icon-concepts.png.
"""

import argparse
import math
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import xml.etree.ElementTree as ET

from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[2]
TOOLS = Path(__file__).resolve().parent
BRAND = ROOT / "assets/brand"
SPLASH = ROOT / "assets/splash"
MASTER = BRAND / "nuvio-noir-icon.svg"
ICON_130 = BRAND / "nuvio-noir-icon-130.svg"
ICON_80 = BRAND / "nuvio-noir-icon-80.svg"
ICON_MONO = BRAND / "nuvio-noir-icon-mono.svg"
SVG_NS = "http://www.w3.org/2000/svg"
ET.register_namespace("", SVG_NS)

# Frame-0 splash geometry (mirrored verbatim in src/screens/splash.c).
MARK_Y_FRAC = 428.0 / 1080.0
MARK_SIZE = 320.0
AURA_W = 1360.0
AURA_H = 765.0
FRAME0_AURA_A = 0.24
FRAME0_MARK_A = 0.96
BG_EDGE = (7, 8, 13)  # matches packaging/webos/appinfo.json bgColor "#07080d"


def raster_svg(
    scratch,
    source,
    target,
    size,
    *,
    oversample=2,
    squircle=False,
    mark_only=False,
    mark_scale=1.0,
    drop_shadow=True,
):
    """Rasterize an SVG at oversample*size via macOS sips, then Lanczos-downsample."""
    tree = ET.parse(source)
    root = tree.getroot()
    hi = size * oversample
    root.set("width", str(hi))
    root.set("height", str(hi))

    bg = root.find(f"{{{SVG_NS}}}g[@id='background']")
    mark = root.find(f"{{{SVG_NS}}}g[@id='mark']")

    if mark_only and bg is not None:
        root.remove(bg)
    elif squircle and bg is not None:
        bg.set("clip-path", "url(#squircleClip)")
        rim = ET.SubElement(
            bg,
            f"{{{SVG_NS}}}use",
            {
                "href": "#squircleRim",
                "fill": "none",
                "stroke": "url(#rimStroke)",
                "stroke-width": "2.6",
            },
        )
        _ = rim

    if mark is not None:
        if not drop_shadow:
            sh = mark.find(f"{{{SVG_NS}}}path[@id='shadow']")
            if sh is not None:
                mark.remove(sh)
        if abs(mark_scale - 1.0) > 1e-4:
            cx = 256.0
            tx = cx * (1.0 - mark_scale)
            mark.set("transform", f"translate({tx:.3f} {tx:.3f}) scale({mark_scale:.5f})")

    vector = scratch / "render.svg"
    raw_png = scratch / "render_hi.png"
    tree.write(vector, encoding="utf-8")
    subprocess.run(
        ["sips", "-s", "format", "png", str(vector), "--out", str(raw_png)],
        check=True,
        stdout=subprocess.DEVNULL,
    )
    with Image.open(raw_png) as img:
        rgba = img.convert("RGBA")
        if oversample > 1:
            rgba = rgba.resize((size, size), Image.LANCZOS)
        target.parent.mkdir(parents=True, exist_ok=True)
        rgba.save(target, optimize=True)
        return rgba


def _hash_dither(x, y):
    """Deterministic low-discrepancy triangular dither in [-0.75, +0.75] LSB."""
    h1 = ((x * 374761393 + y * 668265263) ^ (x * 1274126177)) & 0xFFFFFFFF
    h1 = ((h1 ^ (h1 >> 13)) * 1274126177) & 0xFFFFFFFF
    u1 = ((h1 ^ (h1 >> 16)) & 0xFFFF) / 65535.0
    h2 = ((x * 668265263 + y * 2147483647) ^ (y * 374761393)) & 0xFFFFFFFF
    h2 = ((h2 ^ (h2 >> 13)) * 1274126177) & 0xFFFFFFFF
    u2 = ((h2 ^ (h2 >> 16)) & 0xFFFF) / 65535.0
    return (u1 - u2) * 0.75


def _clamp_byte(v):
    iv = int(v + 0.5)
    return 0 if iv < 0 else (255 if iv > 255 else iv)


def build_backdrop(width=1280, height=720):
    """Quiet obsidian dark-cinema stage matching #07080d at all edges (zero OLED banding)."""
    # Compute at 1/2 res smoothly then bicubic-upscale? No, direct pixel math at 1280x720 with
    # precomputed row/col curves is fast (~0.4s) and produces true 1:1 dithered precision.
    # Use small-grid smooth field + bicubic upscale + 1-LSB dither for instant runtime.
    gw, gh = 320, 180
    base = Image.new("RGB", (gw, gh))
    px = base.load()
    er, eg, eb = BG_EDGE
    for y in range(gh):
        ny = y / (gh - 1)
        # Edge vignette keeps outer perimeter strictly at BG_EDGE (#07080d)
        vy = math.sin(math.pi * ny) ** 0.78
        for x in range(gw):
            nx = x / (gw - 1)
            vx = math.sin(math.pi * nx) ** 0.72
            env = vx * vy

            # Soft overhead studio dome centered subtly above screen center
            dx = (nx - 0.50) / 0.44
            dy = (ny - 0.39) / 0.40
            dome = math.exp(-(dx * dx + dy * dy) * 1.45)

            # Broad subtle anamorphic horizontal theater shelf
            hx = (nx - 0.50) / 0.58
            hy = (ny - 0.44) / 0.24
            shelf = math.exp(-(hx * hx + hy * hy) * 1.65)

            r = er + env * (2.6 + 8.5 * dome + 3.2 * shelf)
            g = eg + env * (3.2 + 12.0 * dome + 5.0 * shelf)
            b = eb + env * (6.2 + 25.5 * dome + 11.5 * shelf)
            px[x, y] = (_clamp_byte(r), _clamp_byte(g), _clamp_byte(b))

    up = base.resize((width, height), Image.BICUBIC)
    # Apply subtle deterministic dither to interior while keeping exact #07080d on borders
    out = Image.new("RGB", (width, height))
    src_px = up.load()
    dst_px = out.load()
    for y in range(height):
        border_y = y < 8 or y >= height - 8
        for x in range(width):
            if border_y or x < 8 or x >= width - 8:
                dst_px[x, y] = BG_EDGE
            else:
                r, g, b = src_px[x, y]
                d = _hash_dither(x, y)
                dst_px[x, y] = (
                    max(er, _clamp_byte(r + d)),
                    max(eg, _clamp_byte(g + d)),
                    max(eb, _clamp_byte(b + d)),
                )
    return out


def build_aura(width=1024, height=576):
    """Restrained, silky sapphire-indigo optical bloom on pure black (additive layer)."""
    gw, gh = 256, 144
    base = Image.new("RGB", (gw, gh))
    px = base.load()

    for y in range(gh):
        ny = (y / (gh - 1)) * 2.0 - 1.0
        for x in range(gw):
            nx = (x / (gw - 1)) * 2.0 - 1.0
            rad = math.hypot(nx, ny)
            if rad >= 0.96:
                px[x, y] = (0, 0, 0)
                continue
            win = max(0.0, 1.0 - (rad / 0.96) ** 2) ** 2.4

            # Smooth concentric elliptical cinema bloom (zero plateau, zero banding)
            outer = math.exp(-((nx / 0.62) ** 2 + (ny / 0.56) ** 2) * 1.65)
            horiz = math.exp(-((nx / 0.78) ** 2 + (ny / 0.30) ** 2) * 2.05)
            core = math.exp(-((nx / 0.28) ** 2 + (ny / 0.34) ** 2) * 2.25)

            lum_outer = win * (0.58 * outer + 0.32 * horiz)
            lum_core = win * core
            # Natural unclipped sapphire-indigo radiance (peak blue ~212 -> pure Gaussian peak!)
            r = 44.0 * lum_outer + 64.0 * lum_core
            g = 72.0 * lum_outer + 94.0 * lum_core
            b = 148.0 * lum_outer + 84.0 * lum_core
            px[x, y] = (_clamp_byte(r), _clamp_byte(g), _clamp_byte(b))

    up = base.resize((width, height), Image.BICUBIC)
    draw = ImageDraw.Draw(up)
    for inset in range(4):
        draw.rectangle((inset, inset, width - 1 - inset, height - 1 - inset), outline=(0, 0, 0))
    return up


def build_sweep(size=512):
    """Silky soft-edged diagonal light sheen on pure black (additive, zero harsh flare spikes)."""
    g = 128
    base = Image.new("RGB", (g, g))
    px = base.load()
    ca, sa = math.cos(math.radians(-38.0)), math.sin(math.radians(-38.0))

    for y in range(g):
        ny = (y / (g - 1)) * 2.0 - 1.0
        for x in range(g):
            nx = (x / (g - 1)) * 2.0 - 1.0
            rad = math.hypot(nx, ny)
            if rad >= 0.94:
                px[x, y] = (0, 0, 0)
                continue
            win = max(0.0, 1.0 - (rad / 0.94) ** 2) ** 2.4

            along = nx * ca + ny * sa
            across = -nx * sa + ny * ca

            wide = math.exp(-((across / 0.24) ** 2 + (along / 0.72) ** 2) * 2.1)
            sheen = math.exp(-((across / 0.095) ** 2 + (along / 0.58) ** 2) * 2.5)

            # Natural unclipped cool-alabaster & sapphire sheen (peak ~226, pure Gaussian peak!)
            r = win * (48.0 * wide + 132.0 * sheen)
            g_ch = win * (70.0 * wide + 144.0 * sheen)
            b = win * (112.0 * wide + 120.0 * sheen)
            px[x, y] = (_clamp_byte(r), _clamp_byte(g_ch), _clamp_byte(b))

    up = base.resize((size, size), Image.BICUBIC)
    draw = ImageDraw.Draw(up)
    for inset in range(4):
        draw.rectangle((inset, inset, size - 1 - inset, size - 1 - inset), outline=(0, 0, 0))
    return up


def additive_blend(dst_rgb, src_rgb, pos_x, pos_y, alpha):
    """Exact GL_SRC_ALPHA / GL_ONE additive blend matching src/screens/splash.c."""
    dw, dh = dst_rgb.size
    sw, sh = src_rgb.size
    dpx = dst_rgb.load()
    spx = src_rgb.load()
    x0 = max(0, pos_x)
    y0 = max(0, pos_y)
    x1 = min(dw, pos_x + sw)
    y1 = min(dh, pos_y + sh)
    for y in range(y0, y1):
        sy = y - pos_y
        for x in range(x0, x1):
            sr, sg, sb = spx[x - pos_x, sy]
            if sr == 0 and sg == 0 and sb == 0:
                continue
            dr, dg, db = dpx[x, y]
            dpx[x, y] = (
                min(255, int(dr + sr * alpha + 0.5)),
                min(255, int(dg + sg * alpha + 0.5)),
                min(255, int(db + sb * alpha + 0.5)),
            )


def alpha_blend_rgba(dst_rgb, src_rgba, pos_x, pos_y, alpha_mul):
    """Exact GL_SRC_ALPHA / GL_ONE_MINUS_SRC_ALPHA blend matching src/screens/splash.c."""
    dw, dh = dst_rgb.size
    sw, sh = src_rgba.size
    dpx = dst_rgb.load()
    spx = src_rgba.load()
    x0 = max(0, pos_x)
    y0 = max(0, pos_y)
    x1 = min(dw, pos_x + sw)
    y1 = min(dh, pos_y + sh)
    for y in range(y0, y1):
        sy = y - pos_y
        for x in range(x0, x1):
            sr, sg, sb, sa = spx[x - pos_x, sy]
            if sa == 0:
                continue
            a = (sa / 255.0) * alpha_mul
            ia = 1.0 - a
            dr, dg, db = dpx[x, y]
            dpx[x, y] = (
                _clamp_byte(dr * ia + sr * a),
                _clamp_byte(dg * ia + sg * a),
                _clamp_byte(db * ia + sb * a),
            )


def app_icons(scratch):
    """Render webOS launcher tiles and cross-platform identity PNGs from assets/brand/*.svg."""
    raster_svg(scratch, ICON_80, ROOT / "packaging/webos/icon.png", 80, oversample=4)
    raster_svg(scratch, ICON_130, ROOT / "packaging/webos/largeIcon.png", 130, oversample=4)
    raster_svg(scratch, MASTER, ROOT / "assets/icon.png", 256, oversample=4, squircle=True)
    raster_svg(
        scratch,
        MASTER,
        ROOT / "assets/logo.png",
        512,
        oversample=2,
        mark_only=True,
        mark_scale=1.24,
        drop_shadow=False,
    )
    raster_svg(scratch, ICON_MONO, ROOT / "assets/splashicon.png", 400, oversample=2)


def splash_assets(scratch):
    """Render all 4 runtime splash textures and composite the pixel-matched Frame-0 webos-splash.png."""
    SPLASH.mkdir(parents=True, exist_ok=True)

    # 1. Matching N emblem for the startup screen (subtle elevation shadow, crisp alpha)
    mark_path = SPLASH / "mark.png"
    raster_svg(
        scratch,
        MASTER,
        mark_path,
        512,
        oversample=2,
        mark_only=True,
        mark_scale=1.24,
        drop_shadow=True,
    )

    # 2. Smooth obsidian cinema backdrop (1280x720 RGB)
    backdrop = build_backdrop(1280, 720)
    backdrop_path = SPLASH / "backdrop.jpg"
    backdrop.save(backdrop_path, format="JPEG", quality=94, subsampling=0, optimize=True)

    # 3. Restrained anamorphic indigo-sapphire aura (1024x576 RGB, additive)
    aura = build_aura(1024, 576)
    aura_path = SPLASH / "caustics.jpg"
    aura.save(aura_path, format="JPEG", quality=92, subsampling=0, optimize=True)

    # 4. Silky diagonal specular light sheen (512x512 RGB, additive)
    sweep = build_sweep(512)
    sweep_path = SPLASH / "sweep.jpg"
    sweep.save(sweep_path, format="JPEG", quality=92, subsampling=0, optimize=True)

    # 5. Composite exact Frame-0 webOS system splash (1920x1080 RGB) from the saved JPEG/PNGs
    #    so runtime Frame 0 in src/screens/splash.c matches pixel-for-pixel with zero flash.
    with Image.open(backdrop_path) as bg_saved:
        canvas = bg_saved.convert("RGB").resize((1920, 1080), Image.BICUBIC)
    with Image.open(aura_path) as aura_saved:
        aura_scaled = aura_saved.convert("RGB").resize((int(round(AURA_W)), int(round(AURA_H))), Image.BICUBIC)
    with Image.open(mark_path) as mark_saved:
        mark_scaled = mark_saved.convert("RGBA").resize((int(round(MARK_SIZE)), int(round(MARK_SIZE))), Image.LANCZOS)

    cx = 960
    my = int(round(1080.0 * MARK_Y_FRAC))
    additive_blend(
        canvas,
        aura_scaled,
        cx - aura_scaled.width // 2,
        my - aura_scaled.height // 2,
        FRAME0_AURA_A,
    )
    alpha_blend_rgba(
        canvas,
        mark_scaled,
        cx - mark_scaled.width // 2,
        my - mark_scaled.height // 2,
        FRAME0_MARK_A,
    )
    canvas.save(SPLASH / "webos-splash.png", format="PNG", optimize=True)


def docs_assets(scratch):
    """Optional (--with-docs): regenerate README logo pill and icon comparison sheet."""
    raster_svg(scratch, MASTER, ROOT / "docs/logo-pill.png", 1024, oversample=2, squircle=True)

    concepts = [
        ("Noir Fold · selected", "Architectural brushed-silver and sapphire N on obsidian.", None),
        ("Aperture · archive", "A lens with a tilted widescreen opening.", "aperture.svg"),
        ("Fold · archive", "A continuous N with cut ends.", "fold.svg"),
        ("Frame cut · archive", "A wide film frame cut on the diagonal.", "frame-cut.svg"),
        ("Light leak · archive", "A pool of projection light catches a hard edge.", "light-leak.svg"),
    ]
    width, margin, gap = 1440, 48, 24
    row_top, row_height, panel_height = 198, 630, 548
    panel_width = (width - margin * 2 - gap) // 2
    image = Image.new("RGB", (width, row_top + row_height * len(concepts) + 20), "#19191d")
    draw = ImageDraw.Draw(image)

    def label(position, content, size, tone="#f8f7f2", weight="Regular"):
        font = ImageFont.truetype(str(ROOT / "assets/fonts/OnestVariable.ttf"), size)
        font.set_variation_by_name(weight)
        draw.text(position, content, fill=tone, font=font, anchor="lt")

    label((margin, 40), "Nuvio Noir", 64, weight="SemiBold")
    label((margin + 2, 114), "Launcher icon studies", 24, tone="#b6b5be")
    panels = (
        ("Dark launcher / #121214", "#121214"),
        ("Mid-grey launcher / #77777B", "#77777b"),
    )
    for column, (caption, _) in enumerate(panels):
        x = margin + column * (panel_width + gap)
        label((x, 166), caption, 19, tone="#b6b5be", weight="Medium")
        label((x + 557, 166), "512 / 80 px", 17, tone="#b6b5be")

    for row, (name, description, filename) in enumerate(concepts):
        if filename:
            source = TOOLS / "concepts" / filename
            sources = (source, source)
        else:
            sources = (MASTER, ICON_80)
        samples = []
        for size, source in zip((512, 80), sources):
            output = scratch / f"{row}_{size}.png"
            samples.append(raster_svg(scratch, source, output, size, oversample=2 if size >= 512 else 4))

        y = row_top + row * row_height
        for column, (_, background) in enumerate(panels):
            x = margin + column * (panel_width + gap)
            draw.rectangle((x, y, x + panel_width - 1, y + panel_height - 1), fill=background)
            image.paste(samples[0], (x + 18, y + 18), samples[0])
            image.paste(samples[1], (x + 558, y + (panel_height - 80) // 2), samples[1])
        label((margin, y + 566), name, 27, weight="SemiBold")
        label((margin, y + 598), description, 18, tone="#b6b5be")

    target = ROOT / "docs/design/icon-concepts.png"
    target.parent.mkdir(parents=True, exist_ok=True)
    image.save(target, optimize=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--with-docs",
        action="store_true",
        help="Also regenerate docs/logo-pill.png and docs/design/icon-concepts.png",
    )
    args = parser.parse_args()
    with TemporaryDirectory(prefix="nuvio-noir-brand-") as directory:
        scratch = Path(directory)
        app_icons(scratch)
        splash_assets(scratch)
        if args.with_docs:
            docs_assets(scratch)


if __name__ == "__main__":
    main()
