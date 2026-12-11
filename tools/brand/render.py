"""Rasterize Nuvio Noir's SVG artwork and lay out the launcher comparisons."""

from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import xml.etree.ElementTree as ET

from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[2]
TOOLS = Path(__file__).resolve().parent
BRAND = ROOT / "assets/brand"
MASTER = BRAND / "nuvio-noir-icon.svg"
LAUNCHER_ICON = BRAND / "nuvio-noir-icon-80.svg"
SVG = "http://www.w3.org/2000/svg"
ET.register_namespace("", SVG)
ET.register_namespace("xlink", "http://www.w3.org/1999/xlink")


def raster(scratch, source, target, size, *, corner_radius=0, mark_only=False):
    """Set the SVG viewport to the requested pixel size before rasterization."""
    tree = ET.parse(source)
    root = tree.getroot()
    root.set("width", str(size))
    root.set("height", str(size))
    if mark_only or corner_radius:
        background = root.find(f"{{{SVG}}}g[@id='background']")
        if mark_only:
            root.remove(background)
        else:
            surface = background.find(f"{{{SVG}}}g[@id='surface']")
            for layer in surface:
                layer.set("rx", str(corner_radius))
    vector = scratch / "render.svg"
    tree.write(vector, encoding="utf-8")
    subprocess.run(
        ["sips", "-s", "format", "png", str(vector), "--out", str(target)],
        check=True,
        stdout=subprocess.DEVNULL,
    )


def app_icons(scratch):
    raster(scratch, LAUNCHER_ICON, ROOT / "packaging/webos/icon.png", 80)
    raster(scratch, BRAND / "nuvio-noir-icon-130.svg", ROOT / "packaging/webos/largeIcon.png", 130)
    raster(scratch, MASTER, ROOT / "assets/icon.png", 256, corner_radius=33)
    raster(scratch, MASTER, ROOT / "assets/logo.png", 512, mark_only=True)
    raster(scratch, BRAND / "nuvio-noir-icon-mono.svg", ROOT / "assets/splashicon.png", 400)
    raster(scratch, MASTER, ROOT / "docs/logo-pill.png", 1024, corner_radius=35)


def concept_sheet(scratch):
    concepts = [
        ("Refraction · selected", "A glass N catches the light along its folds.", None),
        ("Aperture · previous", "A lens with a tilted widescreen opening.", "aperture.svg"),
        ("Fold", "A continuous N with cut ends.", "fold.svg"),
        ("Frame cut", "A wide film frame cut on the diagonal.", "frame-cut.svg"),
        ("Light leak", "A pool of projection light catches a hard edge.", "light-leak.svg"),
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
            sources = (MASTER, LAUNCHER_ICON)
        samples = []
        for size, source in zip((512, 80), sources):
            output = scratch / f"{size}.png"
            raster(scratch, source, output, size)
            with Image.open(output) as render:
                samples.append(render.convert("RGBA"))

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


if __name__ == "__main__":
    with TemporaryDirectory(prefix="nuvio-noir-icons-") as directory:
        scratch = Path(directory)
        app_icons(scratch)
        concept_sheet(scratch)
