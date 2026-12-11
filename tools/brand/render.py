"""Build Nuvio Noir's optical-crystal brand icons, splash layers, and app artwork.

Reproducibly derives all runtime PNG/JPEG assets under packaging/webos/,
assets/, assets/splash/, and assets/art/ from the saved Nano Banana 3 source
renders in docs/design/splash/sources/.
"""

from collections import deque
import math
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter, ImageFont


ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "docs/design/splash/sources"
DOCS_SPLASH = ROOT / "docs/design/splash"

# Shared Frame-0 layout constants mirrored verbatim in src/screens/splash.c
SPLASH_W, SPLASH_H = 1920, 1080
MARK_CX, MARK_CY = 960, 430
MARK_SIZE = 356
CAUSTIC_W, CAUSTIC_H = 1280, 720
FRAME0_CAUSTIC_ALPHA = 0.14
FRAME0_MARK_ALPHA = 0.92


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def exterior_flood_mask(im, bg_thresh=14, extra_seeds=()):
    """Return a boolean-like L mask (255 = inside object, 0 = outside void).

    Flood-fills from image borders (and any extra_seeds) across pixels whose
    max RGB channel is <= bg_thresh so dark smoked-glass interiors remain
    completely intact inside a closed specular rim.
    """
    rgb = im.convert("RGB")
    w, h = rgb.size
    px = rgb.load()
    visited = bytearray(w * h)
    q = deque()

    def seed(x, y):
        if 0 <= x < w and 0 <= y < h:
            idx = y * w + x
            if not visited[idx]:
                r, g, b = px[x, y]
                if max(r, g, b) <= bg_thresh:
                    visited[idx] = 1
                    q.append((x, y))

    for x in range(w):
        seed(x, 0)
        seed(x, h - 1)
    for y in range(h):
        seed(0, y)
        seed(w - 1, y)
    for sx, sy in extra_seeds:
        seed(sx, sy)

    while q:
        x, y = q.popleft()
        for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
            if 0 <= nx < w and 0 <= ny < h:
                idx = ny * w + nx
                if not visited[idx]:
                    r, g, b = px[nx, ny]
                    if max(r, g, b) <= bg_thresh:
                        visited[idx] = 1
                        q.append((nx, ny))

    mask = Image.new("L", (w, h), 255)
    mpx = mask.load()
    for y in range(h):
        row = y * w
        for x in range(w):
            if visited[row + x]:
                mpx[x, y] = 0
    return mask


def extract_crystal_n():
    """Extract the translucent smoked-sapphire optical crystal N at 1024x1024 RGBA."""
    cutout = Image.open(SOURCES / "mark-cutout.jpg").convert("RGB")
    master = Image.open(SOURCES / "icon-master-v2.jpg").convert("RGB")
    w, h = cutout.size

    # Step 1: exact exterior silhouette from pure-black studio cutout
    hard = exterior_flood_mask(cutout, bg_thresh=13)
    # Remove any isolated 1px JPEG specks in the void via min/max closing
    hard = hard.filter(ImageFilter.MinFilter(3)).filter(ImageFilter.MaxFilter(3))
    # Silky sub-pixel edge feather (radius ~1.1 px at 1024 -> ~0.55 px at 512)
    soft_edge = hard.filter(ImageFilter.GaussianBlur(1.15))

    cpx = cutout.load()
    mpx = master.load()
    hpx = hard.load()
    spx = soft_edge.load()

    rgba = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    opx = rgba.load()

    for y in range(h):
        for x in range(w):
            edge_a = spx[x, y]
            if edge_a == 0:
                continue
            cr, cg, cb = cpx[x, y]
            mr, mg, mb = mpx[x, y]
            # Blend master's vibrant internal cobalt refraction strictly inside the glass body
            if hpx[x, y] > 128:
                r = int(cr * 0.30 + mr * 0.70 + 0.5)
                g = int(cg * 0.30 + mg * 0.70 + 0.5)
                b = int(cb * 0.25 + mb * 0.75 + 0.5)
            else:
                # Perimeter pixels come straight from the pure-black cutout so zero blue halo leaks
                r, g, b = cr, cg, cb

            # Physical optical-glass translucency:
            # Bright specular rims & rich cobalt prism are fully opaque; dark smoked-glass
            # facets stay ~86-94% opaque so animated caustics refract softly through the body.
            lum = max(r, g, b) / 255.0
            body_a = 0.86 + 0.14 * min(1.0, lum * 1.8)
            a = int(clamp(edge_a * body_a, 0, 255) + 0.5)

            # Un-premultiply very dark perimeter pixels gently so dark edges never fringe
            if 0 < edge_a < 230 and lum > 0.02:
                boost = min(1.35, 255.0 / max(edge_a, 90))
                r = int(clamp(r * boost, 0, 255))
                g = int(clamp(g * boost, 0, 255))
                b = int(clamp(b * boost, 0, 255))

            opx[x, y] = (r, g, b, a)

    return rgba, soft_edge


def extract_empty_results():
    """Extract the 4:3 sculpted cobalt-glass magnifying lens onto a clean RGBA canvas."""
    src = Image.open(SOURCES / "empty-results.jpg").convert("RGB")
    w, h = src.size

    # Exterior flood-fill from borders only (keeps lens interior enclosed)
    outer = exterior_flood_mask(src, bg_thresh=14)
    outer = outer.filter(ImageFilter.MinFilter(3)).filter(ImageFilter.MaxFilter(3))
    outer_soft = outer.filter(ImageFilter.GaussianBlur(1.2))

    # Detect the dark inner circular lens opening (seeded at lens center ~44%, 44%)
    # so the empty glass lens pane becomes delicately translucent instead of solid black!
    px = src.load()
    inner_seed = (int(w * 0.44), int(h * 0.44))
    inner_hole = exterior_flood_mask(src, bg_thresh=18, extra_seeds=(inner_seed,))
    # Pixels that are inside `outer` AND outside `inner_hole` are the empty circular pane!
    opx_m = outer.load()
    hpx_m = inner_hole.load()
    pane_mask = Image.new("L", (w, h), 0)
    ppx = pane_mask.load()
    for y in range(h):
        for x in range(w):
            if opx_m[x, y] > 128 and hpx_m[x, y] == 0:
                ppx[x, y] = 255
    # Close tiny dark shadow notches along the inner ring bezel for a spotless glass pane
    pane_mask = pane_mask.filter(ImageFilter.MaxFilter(11)).filter(ImageFilter.MinFilter(11))
    pane_soft = pane_mask.filter(ImageFilter.GaussianBlur(2.5))
    pspx = pane_soft.load()
    ospx = outer_soft.load()

    rgba = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    out = rgba.load()
    for y in range(h):
        for x in range(w):
            ea = ospx[x, y]
            if ea == 0:
                continue
            r, g, b = px[x, y]
            in_pane = pspx[x, y] / 255.0
            if in_pane > 0.01:
                # Sheer smoked-cobalt glass pane inside the lens ring
                glass_r = int(r * (1 - in_pane) + 28 * in_pane)
                glass_g = int(g * (1 - in_pane) + 52 * in_pane)
                glass_b = int(b * (1 - in_pane) + 115 * in_pane)
                glass_a = int(ea * (1.0 - 0.80 * in_pane))
                out[x, y] = (glass_r, glass_g, glass_b, glass_a)
            else:
                lum = max(r, g, b) / 255.0
                body_a = 0.88 + 0.12 * min(1.0, lum * 2.0)
                out[x, y] = (r, g, b, int(clamp(ea * body_a, 0, 255)))

    return rgba.resize((480, 360), Image.LANCZOS)


def clamp_additive_edges(im, margin_frac=0.05):
    """Ensure pure-black additive textures taper cleanly to (0,0,0) on all 4 edges."""
    rgb = im.convert("RGB")
    w, h = rgb.size
    mx = max(8, int(w * margin_frac))
    my = max(8, int(h * margin_frac))
    px = rgb.load()
    for y in range(h):
        ky = 1.0
        if y < my:
            t = y / float(my)
            ky = t * t * (3.0 - 2.0 * t)
        elif y >= h - my:
            t = (h - 1 - y) / float(my)
            ky = t * t * (3.0 - 2.0 * t)
        for x in range(w):
            kx = 1.0
            if x < mx:
                t = x / float(mx)
                kx = t * t * (3.0 - 2.0 * t)
            elif x >= w - mx:
                t = (w - 1 - x) / float(mx)
                kx = t * t * (3.0 - 2.0 * t)
            k = kx * ky
            r, g, b = px[x, y]
            # Crush tiny 1-3 JPEG black-floor noise to strict 0 so additive blend never lifts OLED black
            r = 0 if r <= 3 else int(r * k)
            g = 0 if g <= 3 else int(g * k)
            b = 0 if b <= 3 else int(b * k)
            px[x, y] = (r, g, b)
    return rgb


def additive_blend(dst_rgb, src_rgb, x, y, alpha):
    """Exact software equivalent of glBlendFunc(GL_SRC_ALPHA, GL_ONE) for pixel-matched webOS splash."""
    dw, dh = dst_rgb.size
    sw, sh = src_rgb.size
    dpx = dst_rgb.load()
    spx = src_rgb.load()
    x0 = max(0, x)
    y0 = max(0, y)
    x1 = min(dw, x + sw)
    y1 = min(dh, y + sh)
    for py in range(y0, y1):
        sy = py - y
        for px in range(x0, x1):
            sx = px - x
            sr, sg, sb = spx[sx, sy]
            if sr or sg or sb:
                dr, dg, db = dpx[px, py]
                dpx[px, py] = (
                    min(255, int(dr + sr * alpha + 0.5)),
                    min(255, int(dg + sg * alpha + 0.5)),
                    min(255, int(db + sb * alpha + 0.5)),
                )


def rounded_icon(master_rgb, size, radius_ratio=33.0 / 160.0):
    """Create a crisp squircle/rounded icon with subtle sapphire glass inner rim."""
    scale = 2
    hi = size * scale
    r = int(round(hi * radius_ratio))
    im = master_rgb.resize((hi, hi), Image.LANCZOS).convert("RGBA")

    mask = Image.new("L", (hi, hi), 0)
    md = ImageDraw.Draw(mask)
    md.rounded_rectangle((0, 0, hi - 1, hi - 1), radius=r, fill=255)

    # Subtle icy-sapphire optical glass edge bevel inside the tile perimeter
    rim = Image.new("RGBA", (hi, hi), (0, 0, 0, 0))
    rd = ImageDraw.Draw(rim)
    stroke = max(2, hi // 160)
    rd.rounded_rectangle(
        (stroke, stroke, hi - 1 - stroke, hi - 1 - stroke),
        radius=max(1, r - stroke),
        outline=(150, 185, 255, 58),
        width=stroke,
    )
    im = Image.alpha_composite(im, rim)
    im.putalpha(mask)
    return im.resize((size, size), Image.LANCZOS)


def build_icons(mark_rgba, mono_mask):
    """Write modernized launcher & brand icons (preserving legacy SVGs as reference)."""
    master = Image.open(SOURCES / "icon-master-v2.jpg").convert("RGB")

    # 80x80 webOS launcher icon: crisp slight contrast + clarity boost for 10ft readability
    i80 = master.resize((80, 80), Image.LANCZOS)
    i80 = ImageEnhance.Contrast(i80).enhance(1.08)
    i80 = ImageEnhance.Sharpness(i80).enhance(1.22)
    i80.save(ROOT / "packaging/webos/icon.png", optimize=True)

    # 130x130 webOS largeIcon
    i130 = master.resize((130, 130), Image.LANCZOS)
    i130 = ImageEnhance.Contrast(i130).enhance(1.05)
    i130 = ImageEnhance.Sharpness(i130).enhance(1.15)
    i130.save(ROOT / "packaging/webos/largeIcon.png", optimize=True)

    # 256x256 rounded in-app/settings icon
    i256 = rounded_icon(master, 256)
    i256.save(ROOT / "assets/icon.png", optimize=True)

    # 512x512 transparent crystal mark (logo.png)
    mark512 = mark_rgba.resize((512, 512), Image.LANCZOS)
    mark512.save(ROOT / "assets/logo.png", optimize=True)

    # 400x400 clean monochrome white silhouette (splashicon.png)
    mono = Image.new("RGBA", mono_mask.size, (248, 247, 242, 0))
    mono.putalpha(mono_mask)
    mono400 = mono.resize((400, 400), Image.LANCZOS)
    mono400.save(ROOT / "assets/splashicon.png", optimize=True)

    # 1024x1024 showcase rounded pill icon
    pill = rounded_icon(master, 1024, radius_ratio=35.0 / 160.0)
    pill.save(ROOT / "docs/logo-pill.png", optimize=True)

    return mark512


def build_splash_assets(mark512):
    """Build runtime splash layers and exact pixel-matched 1920x1080 webOS system splash."""
    out_dir = ROOT / "assets/splash"
    out_dir.mkdir(parents=True, exist_ok=True)

    backdrop_src = Image.open(SOURCES / "splash-backdrop.jpg").convert("RGB")
    backdrop = backdrop_src.resize((1280, 720), Image.LANCZOS)
    backdrop.save(out_dir / "backdrop.jpg", "JPEG", quality=90, optimize=True, subsampling=0)

    caustics_src = Image.open(SOURCES / "splash-caustics.jpg").convert("RGB")
    caustics = clamp_additive_edges(caustics_src.resize((1024, 576), Image.LANCZOS), margin_frac=0.06)
    caustics.save(out_dir / "caustics.jpg", "JPEG", quality=86, optimize=True, subsampling=0)

    sweep_src = Image.open(SOURCES / "splash-sweep.jpg").convert("RGB")
    sweep = clamp_additive_edges(sweep_src.resize((512, 512), Image.LANCZOS), margin_frac=0.06)
    sweep.save(out_dir / "sweep.jpg", "JPEG", quality=88, optimize=True, subsampling=0)

    mark512.save(out_dir / "mark.png", optimize=True)

    # Exact Frame-0 webOS system splash (1920x1080 PNG) for zero-flash, zero-jump handoff!
    # Re-open the saved runtime JPEGs so even JPEG compression tone matches splash.c 100%!
    sys_bg = Image.open(out_dir / "backdrop.jpg").convert("RGB").resize((SPLASH_W, SPLASH_H), Image.BILINEAR)
    sys_caustics = Image.open(out_dir / "caustics.jpg").convert("RGB").resize((CAUSTIC_W, CAUSTIC_H), Image.BILINEAR)
    additive_blend(
        sys_bg,
        sys_caustics,
        MARK_CX - CAUSTIC_W // 2,
        MARK_CY - CAUSTIC_H // 2,
        FRAME0_CAUSTIC_ALPHA,
    )

    sys_mark = Image.open(out_dir / "mark.png").convert("RGBA").resize((MARK_SIZE, MARK_SIZE), Image.LANCZOS)
    # Apply FRAME0_MARK_ALPHA
    r, g, b, a = sys_mark.split()
    a = a.point(lambda v: int(v * FRAME0_MARK_ALPHA + 0.5))
    sys_mark = Image.merge("RGBA", (r, g, b, a))

    sys_rgba = sys_bg.convert("RGBA")
    sys_rgba.alpha_composite(sys_mark, (MARK_CX - MARK_SIZE // 2, MARK_CY - MARK_SIZE // 2))
    sys_final = sys_rgba.convert("RGB")
    sys_final.save(out_dir / "webos-splash.png", "PNG", optimize=True)


def make_placeholder_empty_list():
    """Minimalist supersampled dark-cobalt glass bookmark placeholder (until Codex upgrade)."""
    W, H = 960, 720
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)

    # Soft cobalt ambient core
    glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse((280, 150, 680, 560), fill=(44, 92, 235, 62))
    glow = glow.filter(ImageFilter.GaussianBlur(72))
    im = Image.alpha_composite(im, glow)

    # Back translucent glass card
    card = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    cd = ImageDraw.Draw(card)
    cd.rounded_rectangle((310, 185, 635, 555), radius=34, fill=(18, 28, 58, 175), outline=(140, 180, 255, 115), width=4)
    card = card.rotate(-7, resample=Image.BICUBIC, center=(480, 360))
    im = Image.alpha_composite(im, card)

    # Sculpted front glass bookmark ribbon
    bm = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    bd = ImageDraw.Draw(bm)
    poly = [(375, 165), (585, 165), (585, 555), (480, 472), (375, 555)]
    bd.polygon(poly, fill=(24, 42, 92, 215))
    # Inner bevel facet
    inner = [(392, 182), (568, 182), (568, 520), (480, 450), (392, 520)]
    bd.polygon(inner, fill=(44, 82, 185, 120), outline=(215, 234, 255, 175))
    bd.line(poly + [poly[0]], fill=(232, 244, 255, 225), width=5, joint="curve")
    im = Image.alpha_composite(im, bm)

    return im.resize((480, 360), Image.LANCZOS)


def make_placeholder_empty_offline():
    """Minimalist supersampled dark-cobalt glass signal arcs placeholder (until Codex upgrade)."""
    W, H = 960, 720
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))

    glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse((280, 170, 680, 560), fill=(40, 82, 220, 56))
    glow = glow.filter(ImageFilter.GaussianBlur(70))
    im = Image.alpha_composite(im, glow)

    arcs = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ad = ImageDraw.Draw(arcs)
    cx, cy = 480, 485
    for rad, width, col in (
        (250, 26, (38, 72, 168, 175)),
        (170, 24, (58, 102, 215, 200)),
        (95, 22, (112, 160, 255, 215)),
    ):
        bbox = (cx - rad, cy - rad, cx + rad, cy + rad)
        ad.arc(bbox, start=218, end=322, fill=col, width=width)
        ad.arc((cx - rad + 2, cy - rad + 2, cx + rad - 2, cy + rad - 2), start=220, end=320, fill=(228, 242, 255, 185), width=4)
    ad.ellipse((cx - 26, cy - 26, cx + 26, cy + 26), fill=(72, 122, 245, 225), outline=(232, 244, 255, 235), width=4)

    # Clean diagonal refractive slash across the arcs
    slash = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sd = ImageDraw.Draw(slash)
    sd.line((320, 520, 640, 210), fill=(235, 246, 255, 225), width=10)
    sd.line((320, 520, 640, 210), fill=(90, 148, 255, 160), width=18)

    # Erase a crisp gap under the slash so it reads as an optical break
    mask = arcs.split()[3]
    md = ImageDraw.Draw(mask)
    md.line((320, 520, 640, 210), fill=0, width=32)
    arcs.putalpha(mask)

    im = Image.alpha_composite(im, arcs)
    im = Image.alpha_composite(im, slash)
    return im.resize((480, 360), Image.LANCZOS)


def build_app_artwork():
    """Build cohesive art suite under assets/art/."""
    art_dir = ROOT / "assets/art"
    art_dir.mkdir(parents=True, exist_ok=True)

    # 1. Search empty-state: extracted from Nano Banana 3 sculpted glass lens
    empty_results = extract_empty_results()
    empty_results.save(art_dir / "empty-results.png", "PNG", optimize=True)

    # 2. Sign-in / QR screen atmospheric backdrop:
    # Derived from Nano Banana 3 backdrop + soft corner caustics with calm dark center for QR contrast
    base_bg = Image.open(SOURCES / "splash-backdrop.jpg").convert("RGB").resize((1280, 720), Image.LANCZOS)
    caust = clamp_additive_edges(
        Image.open(SOURCES / "splash-caustics.jpg").convert("RGB").resize((840, 472), Image.LANCZOS), 0.08
    ).filter(ImageFilter.GaussianBlur(4.5))
    login_bg = ImageEnhance.Brightness(base_bg).enhance(0.84)
    additive_blend(login_bg, caust, -280, -160, 0.28)
    additive_blend(login_bg, caust.transpose(Image.FLIP_LEFT_RIGHT), 720, 380, 0.25)
    # Quiet central veil so white QR code & form typography have high OLED contrast
    veil = Image.new("RGBA", (1280, 720), (0, 0, 0, 0))
    vd = ImageDraw.Draw(veil)
    vd.ellipse((180, 70, 1100, 650), fill=(8, 10, 16, 150))
    veil = veil.filter(ImageFilter.GaussianBlur(95))
    login_bg = Image.alpha_composite(login_bg.convert("RGBA"), veil).convert("RGB")
    login_bg.save(art_dir / "login-backdrop.jpg", "JPEG", quality=88, optimize=True, subsampling=0)

    # 3. Fallback title backdrop:
    # Quiet OLED shadow on the left half for metadata legibility; luminous cobalt caustics + prism beam upper-right
    fb_bg = ImageEnhance.Brightness(base_bg).enhance(0.86)
    caust_big = clamp_additive_edges(Image.open(SOURCES / "splash-caustics.jpg").convert("RGB").resize((1120, 630), Image.LANCZOS), 0.08)
    sweep_big = clamp_additive_edges(Image.open(SOURCES / "splash-sweep.jpg").convert("RGB").resize((760, 760), Image.LANCZOS), 0.08)
    additive_blend(fb_bg, caust_big, 390, -110, 0.42)
    additive_blend(fb_bg, sweep_big, 520, -140, 0.34)
    # Left-side cinema gradient fade to deep obsidian (#0b0c10) for title typography
    grad = Image.new("RGBA", (1280, 720), (0, 0, 0, 0))
    gpx = grad.load()
    for x in range(1280):
        # 82% shadow on far left, tapering smoothly to 0% by x=780
        t = clamp(1.0 - x / 780.0, 0.0, 1.0)
        a = int(218 * (t * t * (3.0 - 2.0 * t)))
        for y in range(720):
            gpx[x, y] = (10, 11, 15, a)
    fb_bg = Image.alpha_composite(fb_bg.convert("RGBA"), grad).convert("RGB")
    fb_bg.save(art_dir / "fallback-backdrop.jpg", "JPEG", quality=88, optimize=True, subsampling=0)

    # 4 & 5. Empty My List & Offline placeholders (ready for Codex / GPT Image upgrade per ART-BRIEF.md)
    make_placeholder_empty_list().save(art_dir / "empty-list.png", "PNG", optimize=True)
    make_placeholder_empty_offline().save(art_dir / "empty-offline.png", "PNG", optimize=True)


def build_icon_showcase():
    """Render side-by-side launcher showcase sheet in docs/design/splash/icon-showcase.png."""
    W, H = 1440, 820
    sheet = Image.new("RGB", (W, H), "#121216")
    draw = ImageDraw.Draw(sheet)

    def label(pos, text, size, tone="#f5f7ff", weight="Regular"):
        font = ImageFont.truetype(str(ROOT / "assets/fonts/OnestVariable.ttf"), size)
        font.set_variation_by_name(weight)
        draw.text(pos, text, fill=tone, font=font, anchor="lt")

    label((48, 36), "Nuvio Noir · Optical Refraction Identity", 44, weight="SemiBold")
    label((50, 92), "Redesigned obsidian-sapphire crystal N evaluated on dark (#121214) and mid-grey (#77777B) TV launchers", 20, tone="#9fa6bd")

    master512 = Image.open(SOURCES / "icon-master-v2.jpg").convert("RGBA").resize((420, 420), Image.LANCZOS)
    i130 = Image.open(ROOT / "packaging/webos/largeIcon.png").convert("RGBA")
    i80 = Image.open(ROOT / "packaging/webos/icon.png").convert("RGBA")
    i256 = Image.open(ROOT / "assets/icon.png").convert("RGBA").resize((160, 160), Image.LANCZOS)

    panels = (
        ("Dark webOS launcher / #121214", "#121214"),
        ("Mid-grey launcher / #77777B", "#77777b"),
    )
    pw, ph, gap = 660, 580, 24
    for col, (cap, bg) in enumerate(panels):
        x = 48 + col * (pw + gap)
        y = 152
        label((x, y - 30), cap, 18, tone="#b6bed6", weight="Medium")
        draw.rounded_rectangle((x, y, x + pw, y + ph), radius=16, fill=bg)
        sheet.paste(master512, (x + 28, y + 32), master512)
        sheet.paste(i256, (x + 474, y + 32), i256)
        sheet.paste(i130, (x + 489, y + 230), i130)
        sheet.paste(i80, (x + 514, y + 398), i80)
        label((x + 28, y + 478), "Master 512", 16, tone="#d0d6e8")
        label((x + 474, y + 198), "App 256", 15, tone="#d0d6e8")
        label((x + 489, y + 366), "webOS 130", 15, tone="#d0d6e8")
        label((x + 514, y + 486), "webOS 80", 15, tone="#d0d6e8")

    label((48, 756), "Master source: docs/design/splash/sources/icon-master-v2.jpg  ·  Generated with Nano Banana 3", 17, tone="#8891aa")
    DOCS_SPLASH.mkdir(parents=True, exist_ok=True)
    sheet.save(DOCS_SPLASH / "icon-showcase.png", optimize=True)


if __name__ == "__main__":
    mark_rgba, mono_mask = extract_crystal_n()
    mark512 = build_icons(mark_rgba, mono_mask)
    build_splash_assets(mark512)
    build_app_artwork()
    build_icon_showcase()

    # Print exact asset inventory and byte total
    runtime_files = [
        "packaging/webos/icon.png",
        "packaging/webos/largeIcon.png",
        "assets/icon.png",
        "assets/logo.png",
        "assets/splashicon.png",
        "assets/splash/backdrop.jpg",
        "assets/splash/caustics.jpg",
        "assets/splash/mark.png",
        "assets/splash/sweep.jpg",
        "assets/splash/webos-splash.png",
        "assets/art/login-backdrop.jpg",
        "assets/art/fallback-backdrop.jpg",
        "assets/art/empty-results.png",
        "assets/art/empty-list.png",
        "assets/art/empty-offline.png",
    ]
    total = 0
    for rel in runtime_files:
        p = ROOT / rel
        sz = p.stat().st_size
        total += sz
        im = Image.open(p)
        print(f"{rel:36s}  {im.size[0]:4d}x{im.size[1]:<4d}  {im.mode:4s}  {sz:9,d} B")
    print(f"TOTAL RUNTIME ASSETS: {total:,d} B ({total / (1024 * 1024):.2f} MB)")
