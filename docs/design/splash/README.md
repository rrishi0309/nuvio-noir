# Nuvio Noir artwork

The TV tile, launch image and startup animation share the same silver and blue N. The small launcher icon has slightly wider strokes so the mark stays legible at 80 pixels. The app draws the name, credit and installed version as text.

![Startup screen in the desktop preview](frame-03-built-by.png)

## Rebuild the artwork

On macOS, install Pillow and NumPy in a Python 3 environment. Both scripts use the system SVG renderer through `sips`. Run these commands from the repository root.

```bash
bash tools/brand/render-icons.sh --with-docs
python3 tools/illustrations/render.py --preview /tmp/noir-art.png
```

The first command reads [the icon masters](../../../assets/brand) and generates the two webOS icons, app marks and [startup layers](../../../assets/splash). With `--with-docs` it also updates the [large icon](../../logo-pill.png) and [launcher comparisons](../icon-concepts.png).

The second command reads [the illustration sources](../../../tools/illustrations/src) and writes [the sign-in and fallback backgrounds and three empty states](../../../assets/art). Leave off `--preview` if you don't need a contact sheet.

## Check the transition

Compare the [system launch image](webos-system-splash.png) with the [first app frame](frame-01-start.png). The N should stay in place while the TV hands over to the app. If you move it, update the coordinates in both [the generator](../../../tools/brand/render.py) and [the renderer](../../../src/screens/splash.c).

The [highlight](frame-02-sweep.png) passes once. The [name and credit](frame-03-built-by.png) appear, then [Home comes into view](frame-04-exit.png). The version sits in the bottom corner and follows the interface direction. The app releases all four startup textures after the transition.

To capture those frames with a [Mac preview build](../../building.md#mac-preview), run the following command. The capture tool uses sample titles and a local server.

```bash
python3 tools/shot-noir.py --out build/art-check startup-start startup-sweep startup startup-exit
```

## Earlier artwork

The [original brief](ART-BRIEF.md), [prompts](PROMPTS.md), [concept image](icon-showcase.png) and [source renders](sources) document designs from before 0.4.5.
