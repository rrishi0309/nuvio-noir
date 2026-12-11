# Nuvio Noir · Optical Refraction Splash & Brand Artwork

Cinematic launch experience built around an obsidian-sapphire optical crystal **N** (splash only), seamless LG webOS system splash handoff, and cohesive dark-cinema artwork for **Nuvio Noir** (native C11 / SDL2 / GLES2 for LG OLED65C6 on webOS 26).

## Seamless webOS → In-App Handoff

1. **webOS System Launch Splash** (`packaging/webos/appinfo.json` → `"splashBackground": "assets/splash/webos-splash.png"`):
   - 1920×1080 RGB PNG composited directly from the same runtime textures (`backdrop.jpg`, 14% additive `caustics.jpg`, 92% alpha `mark.png`) at exact layout coordinates `(960, 430)`, mark size `356×356`, caustics `1280×720`.
   - `bgColor` (`#07080d`) matches the obsidian edge tone so there is zero flash before the image loads. `iconColor` stays `#0d0f17` for the Refraction launcher icon.
   - No text on the system splash (per LG webOS guidelines), preventing localization or scaling jumps.
2. **In-App Frame 0 (`t = 0.00 s`)** — [frame-01-start.png](frame-01-start.png):
   - Renders the exact same backdrop, 14% additive caustics, and 92% alpha crystal **N** at `(960, 430)` (`356×356`). Zero jump on handoff.
3. **Ignition & Optical Sweep (`t = 0.05..0.60 s`)** — [frame-02-sweep.png](frame-02-sweep.png):
   - An additive anamorphic prism light sweep (`sweep.jpg`) glides diagonally across the crystal **N** bevels while twin counter-drifting caustic layers (`caustics.jpg`) bloom behind the translucent glass and 18 deterministic optical bokeh motes drift upward in a single `P_ALPHA` batch.
4. **Wordmark & Credit Reveal (`t = 0.24..0.88 s`)** — [frame-03-built-by.png](frame-03-built-by.png):
   - **"Nuvio Noir"** glides in cleanly beneath the crystal **N**, anchored by an expanding icy-cobalt prism hairline rule and **"Built by Rishi Ramesh"** in understated editorial tracking.
   - All entrance choreography finishes inside `MIN_UP = 0.9 s` so startup is never slower than before; if Home is still loading (up to `cap = 2.5 s`), the caustics, motes, and a gentle bevel glint keep breathing smoothly.
5. **Live-Home Exit (`EXIT = 0.55 s`)** — [frame-04-exit.png](frame-04-exit.png):
   - Keeps Home live underneath (`app_draw()` draws first; `app_reveal_start()` lifts Home's rows). Text fades cleanly first, the crystal **N** dollies forward (`1.04× → 1.37×`) and dissolves with a soft cobalt shimmer, and the dark obsidian veil fades smoothly into live Home.
   - The frame the exit finishes, `splash_unload_textures()` calls `gfx_tex_free()` on all four splash textures, releasing **100% of splash VRAM (~6.37 MB peak → 0 MB retained)**.

## Performance & Memory Profile (LG OLED65C6 Budget)

- **Draw cost:** 12–16 GL draw calls, 161–185 quads per frame, `< 2 ms` flush time on desktop preview, zero per-frame heap allocations, no video decoding, GLES2-compatible `glBlendFuncSeparate` additive blending only.
- **Transient VRAM during splash:** ~6.37 MB (`backdrop.jpg` 1280×720 RGB = 2.76 MB, `caustics.jpg` 1024×576 RGB = 1.77 MB, `mark.png` 512×512 RGBA = 1.05 MB, `sweep.jpg` 512×512 RGB = 0.79 MB) — immediately freed via `gfx_tex_free()` when `splash_up()` transitions to `0`.
- **On-disk runtime asset footprint:** ~1.31 MB total across all 15 runtime files in `packaging/webos/`, `assets/`, `assets/splash/`, and `assets/art/` (well below the 2.5 MB budget).
- **Remote keys:** Back and OK remain unblocked during the splash, preserving existing input behavior. No UI sounds.

## Artwork Integration API (for Parallel UI Screens)

Other screens remain untouched by this branch; use the small C API in `src/screens/splash.h` to resolve bundled artwork paths or `file://` URIs ready for `img_get()` / `img_get_shaped()`:

```c
#include "screens/splash.h"

char uri[1200];
if (splash_art_uri(SB_ART_LOGIN_BACKDROP, uri, sizeof uri)) {
  GLuint tex = img_get(uri, 1920, 1080, NULL);
  ...
}
```

| Enum (`SbArtKind`) | Relative Path | Size & Format | Transparency | Intended Screen Placement | Status |
|---|---|---|---|---|---|
| `SB_ART_LOGIN_BACKDROP` | `art/login-backdrop.jpg` | 1280×720 JPEG | Opaque | Sign-in / QR screen (`login.c` `login_backdrop_draw`) behind QR code & form | Composed from Nano Banana 3 splash backdrop + soft corner caustics; optional bespoke upgrade in [ART-BRIEF.md](ART-BRIEF.md) |
| `SB_ART_FALLBACK_BACKDROP` | `art/fallback-backdrop.jpg` | 1280×720 JPEG | Opaque | Hero / Detail backdrop (`app.c` `bg_draw`, `detail.c`, `board.c`) when a title has no fanart or poster backdrop | Composed from Nano Banana 3 backdrop + upper-right caustics & prism beam with dark left title zone; optional bespoke upgrade in [ART-BRIEF.md](ART-BRIEF.md) |
| `SB_ART_EMPTY_RESULTS` | `art/empty-results.png` | 480×360 PNG | RGBA alpha | Search (`search.c`) when a query returns zero titles | Final Nano Banana 3 sculpted obsidian-sapphire crystal magnifying lens |
| `SB_ART_EMPTY_LIST` | `art/empty-list.png` | 480×360 PNG | RGBA alpha | My List (`lib.c`) when watchlist/library is empty | Supersampled glass-bookmark placeholder; ready for 3D render per [ART-BRIEF.md](ART-BRIEF.md) |
| `SB_ART_EMPTY_OFFLINE` | `art/empty-offline.png` | 480×360 PNG | RGBA alpha | Offline / unreachable network empty state on Home, Discover, Search, or Detail | Supersampled glass-signal-arcs placeholder; ready for 3D render per [ART-BRIEF.md](ART-BRIEF.md) |

## Regenerating Assets

Source renders from Nano Banana 3 live in `docs/design/splash/sources/` (not bundled into the webOS IPK). All generation prompts are recorded in [PROMPTS.md](PROMPTS.md), and the brief for the remaining quota-blocked secondary `assets/art/` renders is in [ART-BRIEF.md](ART-BRIEF.md).

**The launcher icon stays Refraction.** The owner chose it, and `tools/brand/render-icons.sh` still renders it from
`assets/brand/nuvio-noir-icon.svg`. The crystal N appears only in the splash (`assets/splash/mark.png`).

The splash layers, `webos-splash.png` and the `assets/art/` files are committed as finished assets. The script that
derived them from the source renders also re-rendered the launcher icon, so it was not kept. It is in git history at
commit `afaef96d` (`tools/brand/render.py`) if the layers need rebuilding. Don't let it overwrite the launcher icons.

## Captures & Visual Index

- System launch splash: [webos-system-splash.png](webos-system-splash.png)
- Frame 1 (start / Frame-0 handoff): [frame-01-start.png](frame-01-start.png)
- Frame 2 (mid light sweep & caustics ignition): [frame-02-sweep.png](frame-02-sweep.png)
- Frame 3 ("Built by Rishi Ramesh" hero reveal): [frame-03-built-by.png](frame-03-built-by.png)
- Frame 4 (dissolve exit into live Home): [frame-04-exit.png](frame-04-exit.png)
- Crystal N study (not adopted as the launcher icon): [icon-showcase.png](icon-showcase.png)
