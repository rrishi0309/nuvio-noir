# Nuvio Noir — UI & Experience Design Proposal

> **Target Platform:** LG C6 OLED (2026, webOS 26, α11 Gen 3, Magic Remote)  
> **Engine:** Native C on SDL2 + GLES2 (forked from Stremio Origin 1.2.1)  
> **UI Plane:** 1920×1080 RGBA8 composited over native 4K hardware video plane (`gfx_hole`) at 60 fps  
> **Core Preference:** Dolby Vision + Dolby Atmos first (TrueHD Atmos via eARC passthrough, DD+ Atmos fallback)  
> **Design Thesis:** Nuvio TV Modern's editorial minimalism, refined to true OLED black, fused with Netflix's intelligent browsing and recommendation loop, Infuse's scannable technical clarity, and Origin's zero-lag native GLES2 rendering.

---

## 1. Base Choice: Nuvio-First Architectural Hybrid

Three architectural bases were evaluated against the real rendering cost in Origin's C/GLES2 engine (`src/ui/gfx.c`, `src/ui/glass.c`, `src/ui/widgets.c`, `src/screens/board.c`, `src/screens/streams.c`):

| Option | What It Looks Like | What Already Exists in Origin | Build Cost in C/GLES2 | Verdict |
|---|---|---|---|---|
| **A. Pure Origin Layouts** (`Classic` / `Cinema` / `Unfold`) | Floating liquid-glass top bar, `#0C0B11` purple-tinted canvas, `300×450` giant posters (Classic), 960px right-side sheet for Streams, raw addon text lines | 100% built (`board.c`, `streams.c`, `app.c`) | Low (theme tweaks only) | **Reject.** Fails the user's primary goal ("official Nuvio TV UI looks amazing and should be the base"). Classic crowds the hero; raw-text stream sheet is slow to scan for DV/Atmos/cached debrid hits; persistent top bar wastes vertical space and risks OLED wear. |
| **B. Pure 1:1 Nuvio TV Port** | Exact DOM/CSS clone of Nuvio TV Smart (`tvsmart/src`): `#0D0D0D` canvas, `backdrop-filter: blur(26px)` glass sidebar, full-screen route swaps, web-style card transitions | Needs full rewrite of `board.c`, `detail.c`, `streams.c`, `search.c`, `lib.c`, `settings.c`, `whos.c` | High (~8–10 weeks) + discards Origin's best native assets | **Reject.** Nuvio TV's CSS uses `#0D0D0D` (elevated grey on an OLED, not true black), lacks a native Taste/recommendation engine, omits focus-lift depth cues, and relies on per-frame CSS blur (`backdrop-filter`) that would wreck GLES2 frame times if ported naively. |
| **C. Nuvio-First Hybrid (Recommended)** | **Nuvio TV Modern** spatial architecture (asymmetric top-right hero, floating pill → glass drawer, 40/60 split Sources screen, sleek pause overlay) tuned to `#000000` OLED Noir, powered by **Origin's native primitives** (`sglass_bake`, `btrailer.c`, `tastegraph.c`, `best.c`, `whos.c`, `seekprev.c`) | ~70% of heavy C machinery already exists (baked glass, hardware poster-trailer cropping, FreeType/HarfBuzz text cache, Taste graph, `best.c` parser, `whos.c` faces, `httpd.c` phone typing) | **Medium (~3–4 weeks incremental)** — mostly layout geometry, badge rendering, and row orchestration | **Adopt.** Maximum visual leap per line of C, preserves upstream mergeability with Origin's core/player, and ships natively at locked 60 fps. |

### Why Option C Is Cheapest & Strongest in Origin's GLES2 Engine

1. **Nuvio's Modern Home maps cleanly onto `board.c` + `gfx.c`:**
   - Origin's `board.c` already supports multiple Home styles via `homeStyle` (`LY_CLASSIC`, `LY_CINEMA`, `LY_UNFOLD`) and already implements **inline 16:9 poster expansion + hardware video-plane trailer playback** (`btrailer.c` + `board_trailer_rect()` + `video_set_crop()`). Adding `LY_NOIR` (made the new default `homeStyle`) reuses the entire row virtualizer, image prefetcher (`img_prefetch`), TMDB localization wait (`TmdbWait`), and trailer decoder handover without rewriting data plumbing.
   - Nuvio's signature asymmetric hero gradient (`72%` width top-right backdrop bleeding smoothly into the left and bottom canvas via multi-stop linear gradients) costs **4 batched quads** using `gfx_rrect_h()` and `gfx_rrect_v()` in `P_PLAIN` shader mode — zero custom shaders, ~0.15 ms GPU time.
2. **Nuvio's Modern Sidebar Pill → Glass Drawer maps directly onto `sglass_bake()`:**
   - In `tvsmart/src/css/components-08.css`, Nuvio explicitly notes that animating `backdrop-filter: blur(26px)` stalled smart TV compositors. Origin solved this natively in `src/ui/glass.c`: `sglass_bake()` downsamples the region behind the drawer to 1/4 resolution, runs 4 widening separable 9-tap Gaussian passes (`FS_BLUR`), adds subtle anti-banding noise grain (`grain_tex`), and draws the result as **one textured quad per frame**. Baking a `416×1024` floating drawer takes `< 4 ms` once on open and `0.08 ms/frame` while open.
3. **Replacing `streams.c`'s 960px side sheet with Nuvio's 40/60 Full-Screen Sources Picker is high-ROI and low-risk:**
   - Origin's `streams.c` already collects, deduplicates, caches (600 s), and scores streams via `best.c` (`best_res_of`, `best_hdr_of`, `best_audio_of`, `best_facts`, `best_pick`). Changing `streams.c` from a narrow right-side overlay reading raw addon paragraphs to a **full-screen 40/60 Nuvio-inspired split view with structured color-coded spec pills** touches only layout/draw code while transforming the screen debrid users spend the most time on.
4. **Origin's existing screens we preserve & elevate (rather than throw away):**
   - `whos.c` (animated vector faces, PIN lock, per-profile storage) → keep the engine, restyle onto true-black OLED canvas with Nuvio's concentric focus rings (`228→244px`, `6px` border).
   - `core/taste.c` + `core/tastegraph.c` + `core/tastectx.c` → Origin *already* has a Personalized PageRank TMDB graph walker + Naive Bayes contextual moment ranker, plus `Because 1`, `Because 2`, `Hidden gems`, and `New for you` outputs (`TgOut.lst[4][40]`) that are currently hidden from Home (`homeslots.c:27` defaults `For you` to hidden!). Extending this C core into a full Netflix-like multi-row recommender costs a fraction of building one from scratch.
   - `player.c` + `seekprev.c` + `asssubs.c` → keep Origin's battle-tested webOS video pipeline, subtitle renderer, and seek thumbnails; upgrade the OSD chrome, Pause overlay, and Signal Chain HUD.

### GLES2 Frame Budget on LG C6 (1920×1080 UI over 4K Video Plane, 60 fps = 16.67 ms)

| Rendering Layer (Typical Busy Home Frame) | Shader Program (`gfx.c`) | Quads / Calls | Est. GPU + CPU Cost | Constraint Compliance |
|---|---|---|---|---|
| Canvas clear (`#000000`, or `RGBA(0,0,0,0)` when video live) | `glClear` | 1 | `0.1 ms` | True OLED black; video plane shows cleanly through alpha hole |
| Top-right hero backdrop (`1382×640`) + 4 gradient scrim bands | `P_PLAINIMG` + `P_PLAIN` | 5 quads / 2 calls | `0.4 ms` | Zero per-pixel SDF cost on full-bleed layers |
| 2 visible card rows (~14 posters/CW cards, corners pre-baked in `img.c`) | `P_PLAINIMG` (unfocused) + `P_IMAGE` (expanding card) | ~18 quads / ~15 calls | `1.1 ms` | `gfx_live_shapes(1)` used **only** on the single focused expanding card |
| Focused card ring + lift shadow + 1-shot glare | `P_SHAPE` + `P_GLARE` | 3 quads / 2 calls | `0.3 ms` | Zero shadows drawn on unfocused cards |
| Cached FreeType/HarfBuzz text lines (`text.c` alpha atlas) | `P_ALPHA` | ~32 quads / 2–3 calls | `0.3 ms` | Batched on shared alpha atlas; capped raster budget per frame |
| Floating Sidebar Pill (rest) or Baked-Glass Drawer (open) | `P_IMAGE` (`sglass_draw`) | 1 quad (bake once `< 4 ms`) | `0.1 ms` | **Zero per-frame full-screen blur** |
| **Total Typical Frame** | — | **~60 quads / < 35 calls** | **~2.3 ms (~14% of 16.67 ms)** | **Locked 60 fps** with massive headroom for α11 Gen 3 & future 120 Hz / 4K UI |

---

## 2. Design Tokens (Exact Values)

All measurements are in the **1920×1080 logical layout space** (`SB_W = 1920.0f`, `SB_H = 1080.0f`). Nuvio TV's Android-TV-derived tokens (`1dp = 2px` on 1080p) were extracted directly from `tvsmart/src/css/base.css`, `js/ui/theme/themeColors.js`, and `components-*.css`, then calibrated for an **LG C6 OLED in a dark viewing room**.

### 2.1 Color System — "Noir OLED" Palette

Why deviate from Nuvio's `#0D0D0D` and Origin's `#0C0B11`? On an OLED panel, `#0D0D0D` lights every pixel at ~5% drive, producing a faintly glowing grey rectangle in a dark theater room. Setting the base canvas to **true `#000000`** turns inactive pixels completely off (infinite contrast, zero panel wear), while capping bulk UI white at **`#EAECEF`** (~88% luminance) avoids searing dark-adapted eyes.

| Token | Hex / RGBA (0xAARRGGBB) | Reference Origin / Nuvio | Role |
|---|---|---|---|
| `--noir-canvas` | `#000000` (`RGB(0, 0, 0)`) | Nuvio `#0D0D0D` / Origin `#0C0B11` | Primary screen background (pixels OFF on C6 OLED) |
| `--noir-surface-1` | `#0E0F12` (`RGB(14, 15, 18)`) | Nuvio `#17191D` | Recessed containers, search bar, inactive pills |
| `--noir-surface-2` | `#16181D` (`RGB(22, 24, 29)`) | Nuvio `#1A1A1A` | Settings workspace, stream cards, episode cards |
| `--noir-surface-3` | `#20232A` (`RGB(32, 35, 42)`) | Nuvio `#222222` | Focused card surface, hover fill, active chip base |
| `--noir-glass-tint` | `rgba(14, 15, 20, 0.78)` | Origin `RGBA(18,16,24,112)` | Tint layered over `sglass_bake` blurred drawers/sheets |
| `--noir-hairline` | `rgba(255, 255, 255, 0.08)` | Nuvio `#333333` (50%) | 1px card & panel borders (separates surfaces from `#000`) |
| `--noir-hairline-hi` | `rgba(255, 255, 255, 0.18)` | Origin `WHITE_A(38)` | Top specular glass rim (`sglass_draw`) |
| `--noir-text-primary` | `#EAECEF` (`RGB(234, 236, 239)`) | Nuvio `#FFFFFF` | Body, row titles, card titles (OLED eye-comfort cap) |
| `--noir-text-peak` | `#FFFFFF` (`RGB(255, 255, 255)`) | Nuvio `#FFFFFF` | Active focused label, primary white CTA fill only |
| `--noir-text-secondary` | `#A8ADB8` (`RGB(168, 173, 184)`) | Nuvio `#B3B3B3` | Metadata lines, years, runtimes, episode descriptions |
| `--noir-text-tertiary` | `#6E7480` (`RGB(110, 116, 128)`) | Nuvio `#808080` | Disabled items, addon names, subtle key hints |
| `--noir-accent` | `#F5F7FA` (Noir Silver) *default* | Nuvio `WHITE` `#F5F5F5` | Focus ring, active pill fill, progress bar fill |
| `--noir-accent-fg` | `#08090B` (`RGB(8, 9, 11)`) | Nuvio `--on-secondary #111` | Text/icon color inside solid focused CTA pills |
| `--noir-adaptive` | `palette_of(backdrop)` @ 14% alpha | Origin `palette.c` | Subtle dynamic ambient glow behind Detail / Hero only |

#### Semantic Technical Badge Tokens (Sources Picker & Player Signal Chain)
Directly evolved from Nuvio TV's `components-51.css` badge colors for 10-foot instant recognition on `#000000`/`#16181D`:

| Badge Category | Fill (RGBA) | Border (RGBA) | Text Hex | Example Labels |
|---|---|---|---|---|
| **Cached / Instant** | `rgba(16, 185, 129, 0.16)` | `rgba(52, 211, 153, 0.45)` | `#34D399` | `⚡ RD+`, `⚡ AD+`, `⚡ TB+`, `CACHED` |
| **Resolution (4K / UHD)** | `rgba(34, 197, 94, 0.14)` | `rgba(74, 222, 128, 0.42)` | `#4ADE80` | `4K`, `2160p`, `1080p` |
| **Dolby Vision (DV)** | `rgba(139, 92, 246, 0.18)` | `rgba(167, 139, 250, 0.50)` | `#C4B5FD` | `DV P8.1`, `DV P5`, `DV P7→8.1`, `DV · HDR10` |
| **HDR10+ / HDR10** | `rgba(250, 204, 21, 0.13)` | `rgba(250, 204, 21, 0.40)` | `#FACC15` | `HDR10+`, `HDR10`, `HLG` |
| **Dolby Atmos (TrueHD / DD+)** | `rgba(6, 182, 212, 0.16)` | `rgba(34, 211, 238, 0.48)` | `#22D3EE` | `TrueHD Atmos 7.1`, `DD+ Atmos 5.1` |
| **Other Lossless / Surround** | `rgba(236, 72, 153, 0.12)` | `rgba(244, 114, 182, 0.36)` | `#F472B6` | `DTS-HD MA`, `DTS:X`, `AC3 5.1` |
| **Video Codec / Remux** | `rgba(59, 130, 246, 0.13)` | `rgba(96, 165, 250, 0.38)` | `#60A5FA` | `REMUX`, `HEVC`, `AV1` |
| **File Size & Bitrate** | `rgba(255, 255, 255, 0.06)` | `rgba(255, 255, 255, 0.14)` | `#EAECEF` | `62.4 GB`, `68 Mbps` |
| **Warning / Unplayable** | `rgba(239, 68, 68, 0.16)` | `rgba(248, 113, 113, 0.45)` | `#FCA5A5` | `UNCACHED`, `NO eARC → AC3`, `LOW SEEDS` |
| **Rating (IMDb / Match)** | `rgba(245, 197, 24, 0.14)` | `rgba(245, 197, 24, 0.40)` | `#F5C518` | `IMDb 8.6`, `96% Match` (match uses `#34D399`) |

Optional user-selectable Noir accent presets (preserving Nuvio's favorites, all anchored to `#000000` OLED canvas): `Noir Silver` (`#F5F7FA`, default), `Adaptive Artwork` (`palette.c`), `Cinema Gold` (`#E8A91C`), `Arctic Cyan` (`#38BDF8`), `Crimson` (`#E50914`), `Obsidian Violet` (`#A78BFA`).

#### Multi-Stop Gradient Scrims (GLES2 Batched Quads via `gfx_rrect_h` / `gfx_rrect_v`)
Because GLES2 renders 2-color linear ramps per quad (`gfx_rrect_h`/`gfx_rrect_v`), Nuvio Modern's smooth multi-stop hero feathers (`components-16.css:120-144`) are decomposed into **adjacent seamless quad bands** (zero custom gradient shader needed):

| Scrim Surface | Geometry (`x, y, w, h`) | Band Decomposition (Stops in `BLACK_A(...)`) |
|---|---|---|
| **Home Hero Left Feather** | `x=538, y=0, w=622, h=640` (left 45% of `1382px` hero) | Band 1 (`0→22%`, `137px`): `255 → 219`; Band 2 (`22→46%`, `149px`): `219 → 143`; Band 3 (`46→76%`, `187px`): `143 → 41`; Band 4 (`76→100%`, `149px`): `41 → 0`. |
| **Home Hero Bottom Feather** | `x=538, y=480, w=1382, h=160` (bottom 25% of hero) | Band 1 (`0→45%`, `72px`): `0 → 64`; Band 2 (`45→78%`, `53px`): `64 → 172`; Band 3 (`78→100%`, `35px`): `172 → 255`. |
| **Detail Full-Bleed Backdrop** | `0, 0, 1920, 1080` | Left horizontal (`x=0→1100`): `224 → 112 → 0`; Bottom vertical (`y=440→780`): `0 → 148 → 255`, then solid `#000000` from `y=780→1080` (allows `app_occluder` skip!). |
| **Sources Left/Right Split** | `0, 0, 1920, 1080` | Backdrop at 38% alpha; left column vignette (`x=0→744`): `255 → 184 → 230`; right list backing (`x=744→1920`): `235` solid `#000000` for razor-sharp badge legibility. |

### 2.2 Typography Scale

**Primary Font:** `InterVariable.ttf` (already shipped in `assets/fonts/InterVariable.ttf` and rendered via FreeType + HarfBuzz in `src/ui/text.c`).  
**Fallback Stack:** `Cairo.ttf` / `NotoSansArabic.ttf` (Arabic), system `/usr/share/fonts` (CJK, Cyrillic, Indic, symbols).  
**Rule:** Minimum readable body/metadata size on 1080p TV at 8–10 ft viewing distance is **20 px** (strictly avoiding Nuvio's legacy 12–14 px CSS leftovers in `components-13.css`).

| Token | Size (px) | Weight | Line Height (px) | Tracking (px) | Usage |
|---|---|---|---|---|---|
| `--type-display` | `64` | `700` | `72` | `-1.5` | Pause overlay clock, Top 10 backdrop fallback, splash |
| `--type-hero` | `52` | `700` | `62` | `-1.0` | Hero title fallback (when no clearlogo PNG), Detail title fallback |
| `--type-screen-title` | `40` | `600` | `48` | `-0.6` | Screen headers (Library, Search, Settings, Profile picker) |
| `--type-section` | `28` | `600` | `36` | `-0.3` | Home row titles ("Because you watched…"), Settings group headings |
| `--type-card-lg` | `26` | `600` | `34` | `0.0` | Stream card primary title, Episode card title, primary CTA label |
| `--type-body` | `24` | `400` | `35` | `0.2` | Hero synopsis (max 3–4 lines), Detail synopsis, Settings labels |
| `--type-meta` | `22` | `500` | `30` | `0.2` | Hero/Detail metadata (`2024 · 2h 46m · PG-13 · IMDb 8.5 · 97% Match`) |
| `--type-badge` | `20` | `600` | `26` | `0.4` | Spec badges (`4K`, `DV P8.1`, `TrueHD Atmos`, `⚡ RD+`), filter chips |
| `--type-caption` | `18` | `500` | `24` | `0.6` | Key hints bar, secondary captions, timestamps, addon sub-labels |

*Note on Top 10 Rank Numerals:* Rendered at `220 px` (`weight 800`) using a cached outlined alpha-glyph pass (hollow `#000000` interior, `4 px` `#A8ADB8` stroke, brightened to `#FFFFFF` when that card is focused) so it adds zero extra image assets.

### 2.3 Spacing, Grid & Safe Margins

| Token | Value (px) | Notes |
|---|---|---|
| `--safe-x` | `80` (Home/Detail rows start at `104` to clear collapsed pill) | Generous TV overscan + visual breathing room (Nuvio uses `104px` on Modern Home) |
| `--safe-y` | `44` top, `48` bottom | Leaves clean headroom for floating pill (`top: 32px`) and key hints (`bottom: 24px`) |
| `--space-xs` | `8` | Badge-to-badge gap, icon-to-label tight gap |
| `--space-sm` | `12` | Metadata separators, inline control gaps |
| `--space-md` | `16` | CTA button gaps, filter chip gaps |
| `--space-lg` | `24` | Horizontal card gap (`RGAP`), drawer internal padding |
| `--space-xl` | `36` | Vertical gap between Home rows (`rowTitle` to previous row bottom) |
| `--space-2xl` | `48` | Major section separation (Detail hero → Episodes, Sources left/right gutter) |

### 2.4 Card Dimensions & Aspect Ratios

| Card Type | Dimensions (px) | Aspect | Radius (px) | Visible Across 1920px | Reference |
|---|---|---|---|---|---|
| **Portrait Poster (Default)** | `216 × 324` | `2:3` | `18` | 7 + peek (`104` start, `24` gap) | Nuvio Modern `212×318` (refined radius `18px` for sharper cinema framing) |
| **Portrait Poster (Focus-Expanded 16:9)** | `576 × 324` | `16:9` | `18` | Morphs inline (`2.67×` width) | Nuvio Modern `2.66×` + Origin `Unfold` / `btrailer.c` |
| **Continue Watching Card** | `424 × 238` | `16:9` | `18` | 4 + peek | Nuvio Modern `419×236` + Netflix progress bar |
| **Top 10 Ranked Card** | `300 × 324` (`100` numeral + `216` poster, `16px` overlap) | Composite | `18` | 5 + peek | Netflix Top 10 row |
| **Episode Card (Detail)** | `448 × 252` thumb (`448 × 356` total) | `16:9` | `18` | 3 + peek | Nuvio Detail + Apple TV+ episode cards |
| **Cast / Crew Face Card** | `140 × 140` circle (`140 × 198` tile) | `1:1` | `999` | 10 across | Origin `detail.c` `PP_STEP 154` |
| **Stream Source Row Card** | `1024 × 132` (Pinned Best: `1024 × 168`) | Wide list | `20` | 5–6 visible vertically | Nuvio `stream-route-card` + Infuse clarity |
| **Profile Avatar Ring** | `220` rest / `242` focused | `1:1` | `999` | Up to 5 + Add | Origin `whos.c` (`220px`) + Nuvio concentric ring (`228→244px`) |

### 2.5 Radii, Elevation & Focus Treatment

- **Radii:** `--r-badge: 8px`, `--r-chip: 999px` (full pill), `--r-card: 18px`, `--r-panel: 28px`, `--r-drawer: 40px` (floating glass sidebar).
- **Elevation (OLED-safe, no muddy grey boxes):**
  - Level 0 (Canvas): `#000000` (no shadow).
  - Level 1 (Card rest): `#16181D` + `1px` `--noir-hairline` (no drop shadow on unfocused cards to save fill-rate).
  - Level 2 (Card focused): `scale(1.045)` (or inline `2.67×` expand on dwell), `gfx_shadow(0, 14, blur=36, BLACK_A(160))`, subtle 1-shot `gfx_glare` sweep (`0.55s`, 18% white peak).
  - Level 3 (Baked-glass Drawer / Modal): `sglass_bake()` + `1.2px` top specular rim (`WHITE_A(42)`) + `gfx_shadow(0, 24, blur=64, BLACK_A(210))`.
- **Focus Treatment (Unified across every screen):**
  - **Cards (Posters, CW, Episodes):** `3.5 px` crisp outer ring (`gfx_ring_out`, `1px` overlap to prevent subpixel seam) in `--noir-accent` (`#F5F7FA`) + `scale(1.045)` lift + subtle top-edge sheen. Unfocused siblings dim gently (`alpha 0.82`) on the focused row so the eye locks onto the active card instantly.
  - **Buttons / Pills / Sidebar / Settings Rows:** Solid high-contrast inversion (`#FFFFFF` fill + `#08090B` text/icon) with `scale(1.03)` — borrowed from Apple TV+ and Nuvio's `series-primary-btn.focused` (`#fff` on `#000`), which reads far cleaner at 10 feet than thin outlines on small targets.
  - **Hold-OK Progress Ring:** Reuses Origin's `hold_trace_draw()` (`widgets.c`) — a crisp `3px` animated perimeter trace over `650 ms` when holding OK for context menus or stream details.

---

## 3. Screen-by-Screen Specification (1920×1080)

### 3.1 Profile Picker ("Who's Watching?")

Built on Origin's `src/screens/whos.c` animated vector faces + PIN lock, refined onto a pure `#000000` OLED canvas with Nuvio TV's concentric avatar focus rings (`components-03.css`) and a subtle profile-tinted ambient radial glow behind the focused avatar (`gfx_radial_tex`, max 12% opacity so outer edges stay pure black).

```text
+--------------------------------------------------------------------------------------------------+ (0,0)
|                                                                                  [21:42]         | y=44
|                                                                                                  |
|                                      Who's watching?                                             | y=228 (40px 600)
|                                                                                                  |
|           (---)                 /=========\                 (---)                 (---)          |
|         (  o o  )             ((    o o    ))             (  o o  )             (   +   )        | y=500 (center)
|         (   ^   )             ((     v     ))             (   -   )             (       )        |
|           (---)                 \=========/                 (---)                 (---)          |
|          220x220                242x242 (+6px)             220x220               220x220         |
|                                 + soft glow                                                      |
|           Rishi                    Alex                    Guests                 Add            | y=656 (28px 600)
|         ★ Primary                🔒 Locked                                                       | y=694 (20px)
|         4K DV · Atmos            Kids Safe                                                       | y=724 (18px dim)
|                                                                                                  |
|                                     [ Manage Profiles ]                                          | y=840 (56px pill)
|                                                                                                  |
|        (1)-(5) Instant pick   (OK) Select   (Hold OK) Edit profile   (Back) Exit                 | y=1024 (18px)
+--------------------------------------------------------------------------------------------------+ (1920,1080)
```

- **Dimensions:** Horizontal centered strip at `y = 500px`, avatar gap `68px`, focused ring `242px` outer diameter (`6px` `#FFFFFF` ring, `12px` gap to `204px` face circle).
- **Enhancements over Origin & Nuvio:**
  - Shows a quiet 1-line profile summary under the focused profile (`Primary · 14 in progress` or `Kids · PG-13 cap`).
  - Pressing **`1`–`5`** on the Magic Remote selects profile 1–5 immediately (or feeds digits straight into the 4-digit PIN pad when locked!).
  - Choosing a profile runs Origin's signature avatar-fly transition into the top-left Floating Pill (`28, 32`) as Home fades up behind it.

---

### 3.2 Home Screen (Hero / Billboard + Dynamic Rows)

**Layout Architecture:** Nuvio TV Modern's signature asymmetric stage (`components-16.css`) + floating collapsible top-left glass pill (`components-08.css`) + Netflix's dynamic personalized rows, Top 10 numerals, and inline 16:9 focus-expand trailer previews.

```text
+--------------------------------------------------------------------------------------------------+ (0,0)
| (28,32)                                            (538,0)                                       |
| [ ◉ Home ▾ ]                                       +===========================================+ |
|  (pill 72h,                                        |░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░| |
|   fades to 36%                                     |░░  16:9 FULL-BLEED BACKDROP / TRAILER   ░░| |
|   when idle)                                       |░░  1382 x 640 px  (72% W, right-aligned)░░| |
|                                                    |░░  Left 45% gradient -> #000000         ░░| |
|   (104, 152)                                       |░░  Bottom 22% gradient -> #000000       ░░| |
|   +-------------------------------+                |░░  (gfx_hole when hero trailer active)  ░░| |
|   |   CLEARLOGO PNG (max 440x150) |                |░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░| |
|   +-------------------------------+                |                                [🔊 Muted] | |
|   97% Match · 2024 · 2h 46m · PG-13 · [IMDb 8.5]   |   <-- meta line y=318 (22px)              | |
|   [4K] [DV] [ATMOS]  Sci-Fi · Adventure · Drama    |   <-- capability + genre strip y=354      | |
|   Paul Atreides unites with Chani and the Fremen   |   <-- 3-line synopsis y=394 (24px, max    | |
|   while seeking revenge against the conspirators   |       780px wide, clean fade/ellipsis)    | |
|   who destroyed his family...                      +===========================================+ |
|                                                                                                  |
|  y=518  Continue Watching                                                   (28px 600, x=104)    |
|  y=564  +---------------------+ +---------------------+ +---------------------+ +--------------+ |
|         | [S2 E4]     24m left| | [Movie]     48m left| | [Next Up]    S1 E9  | | [S3 E2]      | |
|         |  424 x 238 (16:9)   | |  424 x 238 (16:9)   | |  424 x 238 (16:9)   | |  peek ->     | |
|         |  Severance          | |  Dune: Part Two     | |  Shōgun             | |              | |
|         | ██████████░░░░░░░░  | | █████████████░░░░░  | | (New Episode badge) | |              | |
|         +---------------------+ +---------------------+ +---------------------+ +--------------+ |
|                                                                                                  |
|  y=842  Top Picks for Rishi                                                 (28px 600, x=104)    |
|  y=888  +-----------+ +-----------+ +-----------+ +-----------+ +-----------+ +-----------+ +--+ |
|         | 216 x 324 | | 216 x 324 | | 216 x 324 | | 216 x 324 | | 216 x 324 | | 216 x 324 | |  | |
|         |  (2:3)    | | [FOCUSED] | |  (2:3)    | |  (2:3)    | |  (2:3)    | |  (2:3)    | |  | |
|         +-----------+ +-----------+ +-----------+ +-----------+ +-----------+ +-----------+ +--+ |
+--------------------------------------------------------------------------------------------------+ (1920,1080)
```

#### Expanded Floating Sidebar Drawer (Left key from column 0, or Back/Hover left edge)
```text
+-----------------------------------+
|  (28, 32)  416 x 1016, r=40       |  Baked frosted glass (`sglass_bake`)
|  +-----------------------------+  |  over dimmed Home (scrim BLACK_A(128))
|  | (◉)  Rishi             [⇄]  |  |  Profile switcher row (92px tall)
|  +-----------------------------+  |
|                                   |
|  +-----------------------------+  |
|  |  🔍   Search                |  |  76px tall pill rows, r=999
|  +-----------------------------+  |
|  [  ⌂    Home                  ]  |  Focused: solid #FFFFFF fill, #08090B text
|     🧭   Discover                 |  Selected (unfocused): 14% accent pill
|     📚   Library                  |
|     📺   Live TV  (if enabled)    |
|                                   |
|  -------------------------------  |  1px --noir-hairline
|     ⚙    Settings                 |
+-----------------------------------+
```

#### Key Home Screen Design Details
- **Hero–Row Sync:** Focusing *any* card in any row updates the top Hero billboard after `180 ms` rest debounce (`400 ms` backdrop crossfade + `320 ms` logo/copy crossfade, zero layout jumps).
- **Focused Card 16:9 Expansion + Muted Preview (Netflix + Nuvio Modern):**
  - Resting `1200 ms` on a portrait poster (`216×324`) smoothly widens it inline to `576×324` (`16:9`, `260 ms EASE_ROW`, neighboring cards slide right seamlessly), fades from poster to clean 16:9 backdrop + bottom title logo, and after `1600 ms` total dwell opens a muted hardware-decoded trailer preview inside the card via Origin's `btrailer.c` + `gfx_hole` (or behind the Hero if user prefers "Trailer in Hero" in Appearance settings).
  - Unmuting preview: press `Play/Pause` or `Info` while preview plays; pressing `OK` opens Detail (with seamless trailer handover if already playing!).
- **Top 10 Row Treatment:** `300×324` composite slot = monumental outlined `220px` numeral (`1`–`10`) tucked `16px` behind the left edge of a `216×324` poster. Zero clutter, instant Netflix recognition.
- **No Persistent Top Bar Chrome:** The floating pill (`[ ◉ Home ▾ ]`, `72px` tall at `28, 32`) dims to `36%` opacity after `3.5 s` of row browsing and hides when scrolled past Row 1 (instantly reappearing on `Left` from column 0, `Back` to top, or pointer hover `x < 48px`). Clock only appears inside the expanded sidebar or when paused — eliminating static OLED burn-in hotspots.
- **Optional Mood Bar inside "Top Picks for [Profile]":** Origin's `taste_moment()` mood pills (`For you`, `Thrilling`, `Mind-bending`, `Feel-good`, `Dark`, `More…`) appear cleanly as a subtle secondary pill strip right above the *Top Picks* row *only when that row is focused*, letting the viewer pivot recommendations in 1 click without cluttering the whole screen.

---

### 3.3 Title Detail Screen

Full-bleed 16:9 backdrop (right-weighted, subtle adaptive artwork tint in the lower vignette via `palette.c`), crisp left-aligned identity stack, Apple TV+ / Nuvio pill actions, and vertical scroll sections (Episodes → Cast & Crew → More Like This → Reviews / Ratings).

```text
+--------------------------------------------------------------------------------------------------+ (0,0)
|  (← Back hint fades after 2s)                                    [ 4K · DV · ATMOS AVAILABLE ]   | y=44
|                                                                                                  |
|                                         FULL-BLEED 16:9 BACKDROP (or auto-trailer after 3s)      |
|                                         Vertical scrim: 0% -> 55% @ y=460 -> 100% #000 @ y=760   |
|                                         Left scrim: 88% #000 @ x=0 -> 0% @ x=1100                |
|                                                                                                  |
|   x=88, y=280                                                                                    |
|   +------------------------------------+                                                         |
|   |    CLEARLOGO PNG (max 560 x 168)   |                                                         |
|   +------------------------------------+                                                         |
|   2024 · 2h 46m · PG-13 · Sci-Fi, Adventure · [IMDb 8.5]  [RT 92%]  [97% Match]   <-- y=468      |
|   Directed by Denis Villeneuve                                                     <-- y=506      |
|                                                                                                  |
|   Paul Atreides unites with Chani and the Fremen while on a warpath of revenge     <-- y=544      |
|   against the conspirators who destroyed his family. Facing a choice between       (24px, max     |
|   the love of his life and the fate of the universe...                             3 lines, 920w) |
|                                                                                                  |
|   y=668  Action Row (height 68px, gap 16px):                                                     |
|   [ ▶ Play  ·  4K DV TrueHD Atmos ]  [ ☰ Sources (42) ]  (▷)  (+)  (♡)  (👁)                     |
|    (Primary solid #FFF pill,           (Glass pill        Trl  Lib  Taste Watched                 |
|     sub-line shows Best auto-pick)      68h, r=999)      68x68 circle buttons, expand label      |
|                                                           on focus like Origin's detail.c!)      |
|                                                                                                  |
|   y=776  [ Season 1 ]  [ Season 2 ]   (or for Movies:  Cast & Crew  |  More Like This  | Reviews)|
|   y=836  +-------------------------+ +-------------------------+ +-------------------------+     |
|          | E1 · A Princess of...   | | E2 · Muad'Dib           | | E3 · ...                |     |
|          | (Episode cards / Cast)  | |                         | |                         |     |
|          +-------------------------+ +-------------------------+ +-------------------------+     |
+--------------------------------------------------------------------------------------------------+ (1920,1080)
```

- **Signature Upgrade — Dual Play + Sources First-Class Controls:**
  - Unlike Origin (where you have to *hold* Play for streams when Auto-Best is on), Nuvio Noir places **`[ ▶ Play / Resume ]`** AND **`[ ☰ Sources ]`** side by side as the first two primary controls.
  - Even better: while Detail loads, `best_choose()` silently prefetches stream headers in the background (optional setting, default ON for cached debrid) and displays a quiet subtitle inside/under the Play pill: **`Best: 4K · DV P8.1 · TrueHD Atmos · 64.2 GB ⚡`**. One tap on Play launches your DV+Atmos pick instantly; one tap Right → OK opens the full Sources Picker with zero extra loading wait!
- **Taste Micro-Interaction:** Focusing the `(♡)` circle button smoothly unfolds Origin's 3-way Taste pill (`Love` / `Like` / `Not for me`) inline, immediately feeding the on-TV recommendation graph.
- **Spoiler Protection:** Honors Origin's `spoil.c` setting (`Blur pictures` / `Blur pictures and text` on unwatched episodes).

---

### 3.4 Episodes View (Expanded Series Shelf + Full-Screen Episode Drawer)

When navigating `Down` on a Series Detail page, the hero smoothly compresses upward (`360 ms EASE_ROW`, synopsis fades out, logo shrinks to `220×66` compact header at top-left) so Seasons and Episodes own 75% of the 1920×1080 viewport.

```text
+--------------------------------------------------------------------------------------------------+ (0,0)
|  x=88, y=48                                                                                      |
|  [ COMPACT SERIES LOGO 220x66 ]   Season 2 · 10 Episodes · 4 Watched               [Yellow: All] |
|                                                                                                  |
|  y=138  Season Selector Strip (height 56px, gap 14px, r=999):                                    |
|  [ Season 1 ✓ ]  [[ Season 2 ]]  [ Season 3 ]  [ Specials ]                                      |
|   (unfocused)      (focused #FFF)                                                                |
|                                                                                                  |
|  y=226  Focused Episode Preview Banner (width 1744px, height 230px, #0E0F12 + 1px hairline):     |
|  +---------------------------+                                                                   |
|  |  16:9 STILL (408 x 230)   |   S2 · E05  —  Trojan's Horse                       [IMDb 8.9]    |
|  |  [ ▶ 18m left ]           |   54 min · Aired Feb 14, 2025 · Best: 4K DV · DD+ Atmos ⚡         |
|  |  ██████████████░░░░░░     |   Mark and the MDR team face the fallout of the ORTBO as Cobel    |
|  +---------------------------+   makes a drastic move outside Lumon...                           |
|                                  [ ▶ Resume E5 ]  [ ☰ Sources ]  [ 👁 Mark Watched ]  [ ⤮ Shuffle]|
|                                                                                                  |
|  y=496  Episode Carousel (horizontal cards, 448 x 316, gap 24px, x=88):                          |
|  +----------------------+  +========================+  +----------------------+  +-------------+ |
|  | 448 x 252 (16:9)     |  || 448 x 252 (16:9)     ||  | 448 x 252 (16:9)     |  | 448 x 252   | |
|  | [E4]          [✓]    |  || [E5]     [18m left]  ||  | [E6]    [Unwatched]  |  | [E7]        | |
|  |                      |  || ██████████████░░░░░  ||  |  (blurred if spoiler |  |             | |
|  +----------------------+  +========================+  |   guard is active)   |  +-------------+ |
|  4. Woe's Hollow            5. Trojan's Horse           6. Attila                7. Chikhai...   |
|  51m · IMDb 9.3             54m · IMDb 8.9              49m · IMDb 8.6           50m             |
|                                                                                                  |
|  y=882  Below carousel (scroll down):  Cast & Crew  ·  More Like This  ·  Season Reviews         |
|  y=1028  (OK) Play/Resume  (Hold OK) Episode menu  (Yellow) Sources  (CH+/CH-) Switch Season     |
+--------------------------------------------------------------------------------------------------+ (1920,1080)
```

- **Why the Focused Episode Preview Banner works better than cramped card text:** Nuvio's episode cards try to squeeze 3 lines of description, runtime, date, and IMDb rating beneath every 560px card. Separating the **full synopsis + direct Resume/Sources/Watched actions** into a calm `230px` top preview stage while keeping the carousel cards clean (`448×252` thumbnail + 1-line title + runtime/IMDb) makes browsing 24-episode seasons effortless and scannable at 10 feet.
- **Channel Rocker (`CH+ / CH-`)** jumps directly to Next/Previous Season without moving focus back up to the season strip!

---

### 3.5 Sources Picker (Debrid-First, Dolby Vision + Atmos Optimized)

**This is the crown jewel of Nuvio Noir.** Debrid users visit this screen constantly; raw Torrentio/Comet text walls with emojis are unreadable at 10 feet. We adopt **Nuvio TV's 40/60 full-screen split layout** (`components-44.css`), supercharged with **Infuse-grade structured pill badges**, **Origin's `best.c` scoring engine** (updated for M1 DV+Atmos/eARC passthrough), and **one-press filtering & number-key launch**.

```text
+--------------------------------------------------------------------------------------------------+ (0,0)
|  (x=0..720: Left Context Column 37.5%)         |  (x=744..1848: Right Stream Picker 1104px wide) |
|                                                |                                                 |
|  Dimmed 16:9 backdrop (38% opacity)            |  y=48  Quick Filter Bar (height 52px, gap 12px):|
|  with radial vignette -> #000000               |  [ All (42) ] [ ⚡ Cached (34) ] [ DV+Atmos (11)]|
|                                                |  [ 4K (24) ] [ 1080p (14) ] [ Addon: All ▾ ]    |
|                                                |                                                 |
|  x=80, y=240                                   |  y=124  PINNED BEST PICK (1104 x 168, r=20):    |
|  +---------------------------------+           |  +===========================================+  |
|  |   TITLE CLEARLOGO (max 480x140) |           |  || ★ BEST FOR LG C6 OLED · eARC ATMOS  [1] ||  |
|  +---------------------------------+           |  || [⚡ RD+] [4K] [DV P8.1] [TrueHD Atmos]  ||  |
|                                                |  || [REMUX] [62.4 GB] [68 Mbps] [EN · MULTI]||  |
|  Dune: Part Two (2024)                         |  || Dune.Part.Two.2024.2160p.UHD.BluRay...  ||  |
|  2h 46m · Action, Sci-Fi                       |  || Why: DV + TrueHD Atmos passthrough,     ||  |
|  (or: S2 · E05 — Trojan's Horse)               |  ||      fits 410 Mbps line, RD cached      ||  |
|                                                |  +===========================================+  |
|                                                |                                                 |
|  y=540  Detected Output Path Card              |  y=316  Stream List (each row 1104 x 124, r=18):|
|  (560 x 156, #0E0F12, 1px hairline, r=18)      |  +-------------------------------------------+  |
|  +---------------------------------+           |  | [2] [⚡ RD+] [4K] [DV·HDR10] [TrueHD Atmos]|  |
|  | PANEL   LG C6 OLED · 4K DV      |           |  |     [58.1 GB] [63 Mbps] [HEVC]  Torrentio |  |
|  | AUDIO   eARC Passthrough (ON)   |           |  |     Dune.Part.Two.2024.2160p.REMUX.DV...  |  |
|  |         TrueHD Atmos ✓  DD+ ✓   |           |  +-------------------------------------------+  |
|  | LINE    410 Mbps (measured)     |           |  +-------------------------------------------+  |
|  +---------------------------------+           |  | [3] [⚡ RD+] [4K] [DV P5] [DD+ Atmos 5.1]  |  |
|                                                |  |     [24.8 GB] [21 Mbps] [WEB-DL]   Comet  |  |
|  y=724  Addon Status (while loading):          |  |     Dune.Part.Two.2024.2160p.MA.WEB-DL... |  |
|  ● Torrentio (22)  ● Comet (14)  ◌ MediaF...   |  +-------------------------------------------+  |
|                                                |  +-------------------------------------------+  |
|                                                |  | [4] [⚡ TB+] [4K] [HDR10+] [DD+ 5.1]       |  |
|                                                |  |     [18.2 GB] [15 Mbps] [WEB-DL]   TorBox |  |
|                                                |  +-------------------------------------------+  |
|  y=1028  (OK) Play  (Hold OK) Full raw info  (1-9) Instant Play  (Yellow) Sort  (Back) Close     |
+--------------------------------------------------------------------------------------------------+ (1920,1080)
```

#### Default "Best" Pick Scoring & Transparent "Why" Line (`src/core/best.c` upgrade)
The pinned card at index 0 is automatically selected by an upgraded `best_rate()` tuned for the LG C6 + eARC Atmos workflow:
1. **Hard Exclusions:** Cams/telesyncs, Hi10P H.264, AV1 on non-AV1 hardware, resolution above panel, uncached debrid (`⏳` / `[Download]`) when cached sources exist, streams exceeding `0.85 × measured_netMbps` (prevents buffering).
2. **Tiered Preference Order (DV + Atmos First):**
   - **Dynamic Range:** `Dolby Vision` (`+45`, with hybrid `DV + HDR10` bonus `+8` and `P8.1`/`P5` native bonus over `P7 FEL` when no remux needed) > `HDR10+` (`+24`) > `HDR10` (`+18`) > `HLG` (`+10`) > `SDR` (`0`).
   - **Audio (eARC-Aware):**
     - When `soundSystem == eARC Passthrough` (auto-detected via `com.webos.settingsservice` `soundOutput` + `digitalSoundOutput`): `TrueHD Atmos` (`+40`) > `DD+ Atmos (E-AC-3 JOC)` (`+32`) > `DTS:X` (`+24` if supported) > `TrueHD 7.1` (`+22`) > `EAC3 5.1` (`+14`) > `AC3` (`+10`).
     - When `soundSystem == TV Speakers`: `DD+ Atmos (E-AC-3 JOC)` (`+40`) > `EAC3 5.1` (`+20`) > `AC3` (`+14`) > `TrueHD` (`-35` unless companion DD+/AC3 track exists, since TV speakers cannot pass TrueHD natively without conversion).
   - **Delivery & Source:** `Cached Debrid` (`+50`) >> `Healthy P2P` (log-scaled seeds, capped `+20`); `REMUX` (`+26`) > `BluRay` (`+20`) > `WEB-DL` (`+18`).
   - **Language:** User's preferred audio language (`+60`), multi-audio (`0`), foreign-dub-only (`-160`).
3. **Human-Readable "Why" Line:** The pinned Best card explicitly prints a 1-line rationale (e.g., *"Why: 4K DV P8.1 + TrueHD Atmos via eARC · 68 Mbps fits 410 Mbps line · Cached on RD"*) so the user immediately trusts the pick — or holds `OK` to inspect the full unmodified addon text via Origin's existing `info_open()` glass modal.
4. **Speed Shortcuts:** Press **`1`–`9`** to launch any visible top-9 source immediately without scrolling.

---

### 3.6 Player OSD & Signal Chain HUD

During normal playback, **0 UI pixels are drawn** (full transparent alpha hole, pure 4K DV/HDR video untouched by the UI plane). Pressing `OK`, `Up`, `Down`, or moving the Magic Remote pointer reveals a crisp Apple TV+ / Infuse floating OSD over subtle top/bottom edge scrims (`rgba(0,0,0,0.72) → 0`).

#### A. Active Transport OSD (auto-hides after 4.0 s idle)
```text
+--------------------------------------------------------------------------------------------------+ (0,0)
|  x=64, y=42                                                                        x=1856, y=42  |
|  Dune: Part Two  (2024)                                                              21:42       |
|  (or: Severance · S2 E05 — Trojan's Horse)                                     Ends at 00:08     |
|                                                                                                  |
|  [ 4K 23.976 ] [ DV P8.1 ] [ TrueHD Atmos 7.1 · eARC PASSTHROUGH ] [ 64.2 Mbps ]  <-- y=108      |
|   (Signal Chain Strip: compact 36px translucent pills, actual live TV output!)                   |
|                                                                                                  |
|                                                                                                  |
|                                      [ 4K VIDEO PLANE ]                                          |
|                                    (transparent alpha 0)                                         |
|                                                                                                  |
|                                                                            [ Skip Intro ▶ ]      | y=754
|                                                                            (auto-countdown pill) |
|                                                                                                  |
|  y=828  (When scrubbing: 320x180 seek thumbnail from seekprev.c + chapter title above thumb)     |
|         +--------------------+                                                                   |
|         |  01:14:22 · Arrakis|                                                                   |
|         +--------------------+                                                                   |
|  y=918  01:14:22  ======================●------------------------  -01:31:38   (bar 8px -> 14px) |
|         (Chapter notch ticks along bar; buffered ahead shown in 35% white)                       |
|                                                                                                  |
|  y=968  Floating Control Row (60px circle/pill buttons, focused = solid #FFF / #000):            |
|  ( ⏮ ) ( ⏪ ) (( ⏸ )) ( ⏩ ) ( ⏭ )   |   [ 💬 Subtitles ] [ 🔊 Audio ] [ ☰ Sources ] [ ℹ Info ] |
|                                          [ 🎞 Episodes ] [ 1.0× ] [ ⚙ Style ]                     |
+--------------------------------------------------------------------------------------------------+ (1920,1080)
```

#### B. Live Signal Chain & Output Verification Drawer (Press `Blue` or `Info` or `[ℹ Info]`)
Directly satisfies M1's requirement (*"shows what's actually output: DV profile, audio codec, Atmos, passthrough"*), rendered as a compact `680×360` baked-glass card at top-right (`x=1176, y=112`):
```text
+---------------------------------------------------------------+
|  SIGNAL CHAIN · LIVE OUTPUT                         LG C6 OLED|
|  ------------------------------------------------------------ |
|  VIDEO INPUT    HEVC 10-bit · 3840×2160 · 23.976 fps (Match ✓)|
|  HDR / DV       Dolby Vision Profile 8.1 (RPU active)         |
|                 (if P7 remux: "Source P7 MEL → Output DV 8.1")|
|  AUDIO TRACK    English · Dolby TrueHD 7.1 + Atmos (JOC/MLP)  |
|  AUDIO OUTPUT   eARC HDMI-2 · Bitstream Passthrough (Untouched|
|                 — Zero transcode, zero downmix)               |
|  STREAM         Real-Debrid Direct · 64.8 Mbps avg · Buf 42s  |
|  UI PLANE       1920×1080 @ 60 fps · Video plane 4K native    |
+---------------------------------------------------------------+
```
*(If a fallback happens — e.g. eARC is disabled and audio fell back to DD+ or AC3 conversion — the `AUDIO OUTPUT` row explicitly warns in amber `#FACC15`: `TV Speakers · TrueHD → AC3 5.1 (Atmos lost — enable eARC Passthrough)`.)*

#### C. In-Player Track Selector Trays (Audio / Subtitles / Sources)
Triggered via OSD buttons or `Red` (Audio) / `Green` (Subtitles) / `Yellow` (Sources). Slides in from the right edge (`x=1220, y=44, w=656, h=992, r=28`, dark translucent `rgba(12,13,17,0.92)` — never `sglass_bake` over live video since the hardware video plane sits beneath the GLES2 window):
```text
+------------------------------------------------------------+ (x=1220, y=44)
|  Audio Tracks                             [ eARC Atmos ✓ ] |
|  --------------------------------------------------------- |
|  [[ ● English · Dolby TrueHD 7.1 + Atmos                ]] |  Focused (#FFF / #08090B)
|     Bitstream Passthrough · 4.8 Mbps · Untouched           |
|  --------------------------------------------------------- |
|     ○ English · Dolby Digital Plus 5.1 + Atmos (E-AC-3 JOC)|
|       Passthrough · 768 kbps                               |
|  --------------------------------------------------------- |
|     ○ English · AC-3 5.1 (Compatibility Track)             |
|       640 kbps                                             |
|  --------------------------------------------------------- |
|     ○ Commentary · AAC 2.0 (Director & Cinematographer)    |
|  --------------------------------------------------------- |
|  Output Mode: eARC Bitstream  ·  Delay: 0 ms  [←/→ Adjust] |
+------------------------------------------------------------+
```
- Subtitle tray uses the same `656px` right-side glass layout, separating **Embedded Tracks** (`ASS`, `PGS`, `VobSub`, `SRT` badges) from **Online Addon Subtitles**, with quick `+ / - 50 ms` sync offset and Origin's live `pstudio.c` style shortcut.

#### D. Cinematic Pause Overlay (Nuvio TV inspired, OLED-safe)
If the user stays paused for **8 seconds** without touching the remote:
- Transport controls gently fade out, leaving Nuvio's atmospheric left-scrim Pause screen: top-right clock (`64px`, subtle `1–2px` pixel shift every 90 s) + `Ends at HH:MM`, bottom-left Clearlogo (`160px` max height), episode title, 2-line synopsis, and current cast pills (`rgba(255,255,255,0.10)`).
- After **120 seconds paused**, the OLED Care screensaver (`saver.c`) smoothly dims the screen to near-black (`< 10%` APL) with a slow-drifting minimal timestamp to prevent burn-in on static paused scenes.

---

### 3.7 Search Screen (Instant + LG Magic Remote Voice + Phone QR)

Combines Nuvio TV's clean full-width search bar (`components-09.css`) with Origin's blazing-fast multi-source staged result merge (`search.c`: IMDb suggestions + TMDB collections + installed addon search catalogs) and dedicated **Magic Remote Mic Voice Search**.

```text
+--------------------------------------------------------------------------------------------------+ (0,0)
|  (28,32)       x=148, y=36 (Top Search Strip, height 80px, total width 1684px):                  |
|  [ ◉ Search ]  +---------------------------------------------------+  +--------+  +-----------+  |
|                |  🔍  dune|                                    [×] |  |  🎤    |  | 📱 Phone  |  |
|                +---------------------------------------------------+  | Voice  |  |   QR      |  |
|                  (1320 x 80, r=20, #16181D, focused 3px #FFF ring)    +--------+  +-----------+  |
|                                                                        (148x80)    (184x80)      |
|  x=148, y=136  Instant Suggestions Strip (pills, height 48px, gap 12px):                         |
|  [ dune: part two ]  [ dune (2021) ]  [ dune: prophecy ]  [ denis villeneuve ]                   |
|                                                                                                  |
|  x=148, y=208  Split Workspace:                                                                  |
|  +----------------------------------+   +-----------------------------------------------------+  |
|  |  LEFT: Compact 6×6 OSK (512px W) |   |  RIGHT: Live Results Grid (1140px W, 4 cols)        |  |
|  |  (hidden automatically when      |   |  Collections (if matched) + Movies + Series + People|  |
|  |   user moves Right into grid or  |   |                                                     |  |
|  |   uses Voice / Phone QR!)        |   |  +---------+ +---------+ +---------+ +---------+    |  |
|  |                                  |   |  | 256×384 | | 256×384 | | 256×384 | | 256×384 |    |  |
|  |  [ a ] [ b ] [ c ] [ d ] [ e ] f |   |  |  Dune   | |  Dune   | |  Dune:  | |  Dune   |    |  |
|  |  [ g ] [ h ] [ i ] [ j ] [ k ] l |   |  | Collect.| | Part 2  | | Prophec | | (2021)  |    |  |
|  |  [ m ] [ n ] [ o ] [ p ] [ q ] r |   |  | [3 films| |  2024   | |  Series | |  2021   |    |  |
|  |  [ s ] [ t ] [ u ] [ v ] [ w ] x |   |  +---------+ +---------+ +---------+ +---------+    |  |
|  |  [ y ] [ z ] [ 1 ] [ 2 ] [ 3 ] 4 |   |                                                     |  |
|  |  [ 5 ] [ 6 ] [ 7 ] [ 8 ] [ 9 ] 0 |   |  +---------+ +---------+ +---------+ +---------+    |  |
|  |  [   Space   ] [ ⌫ ] [ Clear ]   |   |  |  Row 2  | |  Row 2  | |  Row 2  | |  Row 2  |    |  |
|  |                                  |   |  +---------+ +---------+ +---------+ +---------+    |  |
|  |  y=740  Recent Searches (chips)  |   |                                                     |  |
|  |  • "Severance"  • "Interstellar" |   |  (Empty query state: Trending Today + Top Genres    |  |
|  |  • "Blade Runner 2049"           |   |   chips so Search is useful before typing 1 letter) |  |
|  +----------------------------------+   +-----------------------------------------------------+  |
|  y=1028  (Mic) Voice search  (OK) Select  (0-9) Direct digits  (Red) Clear  (Back) Home          |
+--------------------------------------------------------------------------------------------------+ (1920,1080)
```

- **Voice Search Flow (LG C6 Magic Remote):**
  - Pressing the **Mic button** on the Magic Remote (or focusing `[🎤 Voice]` and pressing OK) triggers webOS's native voice-to-text IME (`SDL_StartTextInput()` / `com.webos.service.ai.voice` speech callback) with a live listening waveform pill at top-center (`Listening… say a title, actor, or genre`).
  - Spoken text streams straight into `S.q` and fires `live()` automatically — moving focus directly to Result #1 on utterance completion (matching Origin's `S.phone` auto-focus behavior!).
  - Supports **Person Search** (speaking *"Christopher Nolan"* or *"Denis Villeneuve"* surfaces their filmography via TMDB `/search/person` alongside title hits) and **Direct URL/Magnet paste** from the Phone QR page (preserving Origin's `play_link()`).

---

### 3.8 Library Screen

Combines Origin's couch-friendly top-focused hero (`src/screens/lib.c`) with Nuvio Noir's clean `#000000` canvas, expanding pill filter rail, Trakt/Debrid Cloud tabs, and dense `216×324` 7-column poster grid.

```text
+--------------------------------------------------------------------------------------------------+ (0,0)
|  (28,32)                                          (x=600..1920: Right-aligned 16:9 backdrop of   |
|  [ ◉ Library ]                                     focused library title, 400px tall, left &     |
|                                                    bottom feathered to #000000)                  |
|   x=104, y=116                                                                                   |
|   [ FOCUSED TITLE LOGO (max 380x110) ]                                                           |
|   2024 · 2h 46m · IMDb 8.5 · Sci-Fi, Adventure · [42m left ████░░]                               |
|   Paul Atreides unites with Chani and the Fremen while on a warpath of revenge... (2 lines max)  |
|                                                                                                  |
|   y=344  Filter & Sort Rail (height 56px, x=104..1832):                                          |
|   [ All · 148 ] [ Movies · 84 ] [ Series · 41 ] [ Collections · 12 ] [ In Progress · 9 ]         |
|   [ Watched ] [ Debrid Cloud ]                                      [ Sort: Recently Added ▾ ]   |
|   (Focused/Active filter expands to pill with count; inactive collapse to icon+short label)      |
|                                                                                                  |
|   y=432  Poster Grid (7 columns × 216x324, gap 24px, x=132, total width 1656px — centered):      |
|   +--------+ +--------+ +--------+ +--------+ +--------+ +--------+ +--------+                   |
|   |216×324 | |216×324 | |216×324 | |216×324 | |216×324 | |216×324 | |216×324 |   Row 1 (y=432)   |
|   | [✓]    | | [██░░] | | [NewEp]| |        | | [Coll] | |        | |        |                   |
|   +--------+ +--------+ +--------+ +--------+ +--------+ +--------+ +--------+                   |
|   +--------+ +--------+ +--------+ +--------+ +--------+ +--------+ +--------+                   |
|   |216×324 | |216×324 | |216×324 | |216×324 | |216×324 | |216×324 | |216×324 |   Row 2 (y=780)   |
|   +--------+ +--------+ +--------+ +--------+ +--------+ +--------+ +--------+                   |
|  y=1028  (OK) Open  (Play) Instant Play  (Hold OK) Options  (Green) Remove  (Yellow) Cycle Sort  |
+--------------------------------------------------------------------------------------------------+ (1920,1080)
```

- **7-Column Math Check:** `7 × 216px + 6 × 24px = 1512 + 144 = 1656px`, leaving `104px` left margin and `160px` right margin (or centered at `x = 132px`). Every card stays at the exact same `216×324` size as Home, so `img.c` texture cache hits are **100% shared between Home and Library** (zero duplicate decoding!).
- **Debrid Cloud Tab (M4-ready):** Clean slot in the filter rail for Real-Debrid / TorBox / AllDebrid cloud downloads alongside Stremio Library and Collections.

---

### 3.9 Settings Screen

Adopts **Nuvio TV's rounded elevated workspace container** (`components-18.css`: `#0E0F12` card floating inside pure `#000000` OLED margin, `r=36px`, `1px` hairline border) paired with **Origin's gliding pill highlight & live-preview Studios** (`settings.c`, `pstudio.c`, `homeedit.h`).

```text
+--------------------------------------------------------------------------------------------------+ (0,0)
|  (28,32)  [ ◉ Settings ]                                            Nuvio Noir v0.2 · LG C6 OLED |
|                                                                                                  |
|  x=104, y=112  Workspace Container (1712 x 888, r=36, #0E0F12, 1px --noir-hairline):             |
|  +--------------------------------------------------------------------------------------------+  |
|  |  LEFT NAV (440px W, pad 32px)       |  RIGHT PANEL (1208px W, pad 36px)                    |  |
|  |                                     |                                                      |  |
|  |  PROFILE                            |  Audio & Dolby Vision                                |  |
|  |  [ 👤  Profiles & Taste         ]   |  Tune passthrough and dynamic range for your C6.     |  |
|  |                                     |                                                      |  |
|  |  EXPERIENCE                         |  +------------------------------------------------+  |  |
|  |  [ ✨  Appearance & OLED Care   ]   |  | Sound system         eARC Receiver (Auto)   ▸  |  |  |
|  |  [ 🏠  Home & Recommendations   ]   |  | Detected: HDMI-2 eARC · Bitstream Passthrough  |  |  |
|  |  [[ 🔊  Audio & Dolby Vision   ]]   |  |------------------------------------------------|  |  |
|  |  [ ▶   Playback & Subtitles     ]   |  | Default preference   Dolby Vision + Atmos   ▸  |  |  |
|  |  [ 🎛  Remote & Shortcuts       ]   |  | Prefer DV > HDR10+, TrueHD Atmos > DD+ Atmos   |  |  |
|  |                                     |  |------------------------------------------------|  |  |
|  |  SOURCES & SYNC                     |  | Dolby Vision P7      Convert to P8.1 (Auto) ▸  |  |  |
|  |  [ 🧩  Addons & Debrid          ]   |  | Keeps RPU dynamic metadata on LG OLED          |  |  |
|  |  [ 🔄  Trakt & Simkl            ]   |  |------------------------------------------------|  |  |
|  |  [ 🔑  API Keys (TMDB / Trakt)  ]   |  | DD+ Atmos passthrough          [ ●━━━ ON ]     |  |  |
|  |                                     |  | Never remux E-AC-3 JOC tracks                  |  |  |
|  |  SYSTEM                             |  |------------------------------------------------|  |  |
|  |  [ 🌐  Language                 ]   |  | Frame-rate matching            [ ●━━━ ON ]     |  |  |
|  |  [ ℹ   About & Diagnostics      ]   |  | Hand off 23.976 / 24 / 25 fps to webOS         |  |  |
|  |  [ ⏻   Sign Out                 ]   |  +------------------------------------------------+  |  |
|  +--------------------------------------------------------------------------------------------+  |
|  y=1028  (OK) Change  (Left/Right) Switch pane  (Back) Return                                    |
+--------------------------------------------------------------------------------------------------+ (1920,1080)
```

- **Dedicated New Settings Categories for Nuvio Noir:**
  - **Audio & Dolby Vision (M1):** Sound system (`Auto / TV Speakers / eARC Receiver`), Default source preference (`DV + Atmos / 4K Highest Bitrate / Balanced / Bandwidth Saver`), DV Profile 7→8.1 toggle, Line speed test (`best_speed_run`).
  - **Appearance & OLED Care:** Layout style (`Noir Modern` default, `Cinema`, `Unfold`), Accent preset (`Noir Silver`, `Adaptive Artwork`, `Gold`, `Cyan`, `Crimson`, `Violet`), OLED Peak White (`Cinema 88%` default / `Bright 100%`), Screensaver delay (`2 min` / `3 min` / `5 min` / `Off`), Pause pixel-shift (`On`).
  - **Home & Recommendations:** Personalized row ordering (`On`), Show Top 10 (`On`), Show "Because you watched" (`On`), Focus-expand poster trailers (`On` / `Muted` / `With sound` / `Off`), Arrange/Pin rows (Origin's `homeedit.h`), Reset Taste profile.

---

## 4. Focus & Motion Choreography

All timings use Origin's `src/core/anim.h` cubic-bezier engine (`ANIM_SPEED = 0.83f` normalized so curves feel brisk on a 60 Hz TV, never floaty).

| Interaction | Scale / Transform | Duration | Easing (`anim.h`) | Visual & Audio Detail |
|---|---|---|---|---|
| **Poster / CW Card Focus** | `1.00 → 1.045` (`lift_begin_z`) | `160 ms` in / `210 ms` out | `EASE_ROW` `(.25, 1, .5, 1)` | `3.5px` outer ring fades in (`120ms`); unfocused cards in same row dim to `0.82`; soft `gfx_glare` sweeps once (`550ms`, 16% peak); subtle click (`sound.c`). |
| **Pill / Button / Sidebar Focus** | `1.00 → 1.03` | `150 ms` | `EASE_SNAP` `(.23, 1, .32, 1)` | Gliding background pill (`FPill` / `Pill`) morphs position + width in `220 ms` `EASE_ROW`; instant color invert to `#FFF` / `#08090B`. |
| **Horizontal Row Scroll** | Left-anchored anchor slot (`x = 104px`) | `220 ms` (single press) / `140 ms` (held key) | `EASE_ROW` (or `EASE_OUT` while held) | Netflix/Nuvio style: columns 0–1 move focus ring; column 2+ locks card at `x = 104px` and glides track underneath so eye gaze stays fixed! |
| **Vertical Row Scroll** | Focused row snaps to `y = 518px` | `260 ms` | `EASE_ROW` | Previous row fades cleanly into top hero gradient (`alpha 1 → 0` over 120px travel) — never overlaps hero text. |
| **Hero Metadata Update** | Crossfade in place | `180 ms` rest debounce → `400 ms` backdrop / `280 ms` copy | `EASE_CSS_EASEOUT` | Rapid D-pad scrolling cancels pending hero swaps — zero flashing or wasted image decodes. |
| **Preview-on-Focus (Poster → 16:9)** | Width `216 → 576px` (`2.67×`), height fixed `324px` | Dwell `1200 ms` → `280 ms` expand; Trailer starts at `1600 ms` | `EASE_EMPH` `(.2, 0, 0, 1)` | Neighbors smoothly push right (`gfx_live_shapes(1)` during tween); fades poster → 16:9 backdrop → muted hardware trailer via `btrailer.c` + `gfx_hole`. Any arrow key collapses smoothly in `220 ms` (video pauses after cover). |
| **Sidebar Pill → Drawer** | `scale(0.88) + translate(-16, -10)` → `1.0` | `280 ms` open / `220 ms` close | `EASE_STD` `(.4, 0, .2, 1)` | `sglass_bake()` runs once on open (`< 4 ms`); backdrop scrim fades `0 → 0.55`. |
| **Screen Push (Home → Detail)** | Hero/poster origin zoom (`0.96 → 1.0`) + crossfade | `260 ms` | `EASE_CSS_EASEOUT` | Keeps shared backdrop texture alive (`bg_current()`) with zero black flash between Home and Detail! |
| **Screen Push (Detail → Sources)** | Right column slides `x +48 → 0` + opacity `0 → 1` | `220 ms` | `EASE_ROW` | Left context column crossfades from Detail backdrop seamlessly. |
| **Screen Pop (Back)** | Reverse shrink (`1.0 → 0.96`) + fade out | `190 ms` | `EASE_IN_OUT` | Uses Origin's `Screen.out(k)` callback so previous screen is already visible underneath. |
| **Edge Nudge (Boundary hit)** | `12px` bounce + `-2px` settle | `300 ms` | Origin `nudge_k()` | Gentle tactile push when pressing Left/Right/Up/Down at list boundary. |
| **Hold-OK Progress** | Perimeter line trace (`hold_trace_draw`) | `150 ms` deadzone + `500 ms` fill = `650 ms` | Linear fill, `EASE_OUT` menu pop | Prevents accidental long-press while giving unmistakable visual confirmation. |

#### Held-Key Rapid Scroll & 60 fps Protection Rules
1. **Zero Pop-on-Repeat:** When `app_key_held()` is true (user holds `Right` or `Down`), focus ring pop animations, card glare sweeps, hero metadata fetches, and trailer preview timers are suspended until key-up; row scroll duration tightens from `220 ms` to `130 ms` `EASE_OUT` so scrolling 30 items feels instantaneous without overshoot.
2. **Texture Decode Throttling:** While scrolling rapidly, `img_prefetch()` limits decode uploads to rows within `±1` vertical viewport and `±3` horizontal cards of focus, keeping main-thread `img_pump()` under `1.5 ms/frame`.
3. **Graceful Pace Shedding:** If `pace_period() > 21.5 ms` (e.g., on older fallback webOS models), `btrailer.c` automatically suppresses inline card trailers and `lift_begin()` skips drop shadows while retaining crisp focus rings and 100% responsive D-pad navigation.

---

## 5. On-TV Recommendation Engine ("Netflix-Like")

Origin *already* ships an impressive on-device recommender in `src/core/taste.c`, `src/core/tastegraph.c` (Personalized PageRank over TMDB's recommendation graph), and `src/core/tastectx.c` (Naive Bayes time/session context model). However, Origin currently hides `For you` from Home by default (`homeslots.c:27`), doesn't surface `Because you watched` / `Top 10` / `Genre` rows on Home, ignores cast/crew affinity, and doesn't dynamically reorder Home rows per profile.

**Nuvio Noir upgrades Origin's Taste core into a full Netflix-style 2-stage on-TV personalization engine** (zero external backend required; 100% local per profile).

### 5.1 Signals & Feature Inputs

| Signal Source | Raw Data Location | Weight / Transform | Notes |
|---|---|---|---|
| **Explicit Taste Marks** | `store_node("tasteMarks")` | `Love: +6.0`, `Like: +3.0`, `Not for me: -4.0` (+ hard hide from all rows) | Synced per profile (`profsync.c`). Half-life `180 days`. |
| **Watch Completion %** | `store_node("lib")` (`timeOffset / duration`, `overallTimeWatched`, `timesWatched`) | `<10%` (after 3d idle): `-1.5` (bounce); `10–35%`: `-0.6`; `35–84%`: `+0.4` (active); `>=85%`: `+2.5` (completed); `timesWatched >= 2`: `+4.5` (rewatch) | Replaces Origin's coarse binary threshold (`lib_signal`) with a smooth Netflix completion curve. |
| **Binge Velocity (Series)** | `tasteStarts` timestamps per `seriesId` | `>= 3 episodes in 48h`: `+2.0` binge multiplier on show seed | Strongly predicts "obsession" seeds for *Because you watched* rows. |
| **Trakt History & Ratings** | `core/trakt.c`, `core/traktwatch.c`, `core/traktrows.c` | Trakt 10-point rating `9–10 → +5.0`, `7–8 → +2.5`, `1–4 → -3.0`; Trakt watched history fills cold-start gaps automatically! | Merged on worker snapshot; Trakt related titles expand `TgInput.xcode`. |
| **Quiet Behavioral Signals** | `store_node("tasteQuiet")` | Trailer watched `>75%`: `+0.45`; trailer skipped `<2s`: `-0.15`; Detail opened without play `>=2×`: `+0.25`; stopped `<8 min`: `-0.70` | Clamped to `[-1.2, +1.2]`; never overrides explicit marks. |
| **Genre, Keyword, Cast & Director Affinity** | Extended `TgNode` (`gen[6]`, `kw[12]`, **NEW: `cast[5]`, `dir[2]`** from TMDB `append_to_response=...,credits`) | TF-IDF-style profile vector: `affinity(f) = Σ(seed_w · decay) / log2(2 + global_freq(f))` | Captures *"loves Denis Villeneuve & Roger Deakins"* or *"loves neo-noir sci-fi"* even across disconnected TMDB recommendation neighborhoods. |
| **Recency Decay** | Event timestamp `t` | `decay(age_days) = 0.5 ^ (age_days / τ)` where `τ = 45d` (watches), `180d` (Love marks) | Keeps Home evolving with current tastes without forgetting all-time favorites. |
| **Temporal & Session Context** | `TcCtx` (`tastectx.c`) | Hour-of-day bucket (`Morning 6–11`, `Afternoon 12–16`, `Prime 17–21`, `Late Night 22–05`), weekday vs weekend, `sitting` count, `filmTonight`, `prevEnd` | Naive Bayes predicts `P(moment | ctx)` (e.g., short comedies late at night, 2.5h 4K epics on Friday/Saturday prime time). |

### 5.2 Candidate Generation & Row Synthesis

Running on the background worker thread (`taste.c`), the graph walk + reranker produces **9 structured dynamic row families** per profile:

1. **Continue Watching** *(Pinned Row 0 when non-empty)*: In-progress movies + next unwatched episodes of active series (from `lib_cw_items` + Trakt), sorted by `lastWatched` recency with new-episode air-date boost.
2. **Top Picks for [Profile]** *(from `TgOut.p[120]`)*: Personalized PageRank walk (`α = 0.30` restart probability to positive seeds, negative repulsion from `Not for me` & bounced titles) + rerank combining `0.50 × GraphWalk + 0.25 × CastDirGenreAffinity + 0.15 × QualityPrior(bayesian_vote, awards.json) + 0.10 × MomentFit(TcCtx)`.
   - Exposes an optional inline **Match %** (`82%–99% Match`) derived from the percentile rank of the candidate's score within this profile's distribution (only shown when `score >= 75th percentile`).
3. **Because you watched [Seed A] / Because you loved [Seed B]** *(2–3 dynamic rows)*:
   - Seed selection: picks top 2–3 distinct recently completed or Loved titles (`>= 85%` completion or `Love` mark, different primary genres so the two rows don't feel redundant).
   - Populated via `tg_similar()` (TMDB `recommendations` + `similar` + collection siblings + shared director/lead-cast bonus), filtered through `taste_hidden()` and watch exclusions.
4. **Top 10 Movies Today** & **Top 10 Series Today** *(Trending + Addon Catalogs)*:
   - Synthesized from TMDB `/trending/movie/day` & `/trending/tv/day` (fallback: Cinemeta `top` / Trakt `trending` catalog), rendered with Netflix-style monumental `1`–`10` numerals.
   - Items already marked `Not for me` are replaced by rank #11 to keep 10 clean cards.
5. **Personalized Genre / Micro-Mood Rows** *(2–3 dynamic rows)*:
   - Generated from the profile's top 3 affinity clusters (e.g., *"Gritty Sci-Fi Thrillers"*, *"Acclaimed Auteur Dramas"*, *"Dark Mysteries"*, *"Late-Night Comedies"*).
   - Titles drawn from the expanded `TgGraph` pool + TMDB `/discover` filtered by the top `(genre_a, genre_b)` or `mood` bitmask (`taste.c`).
6. **Because you like [Director / Actor]** *(1 dynamic row, when person affinity ≥ threshold)*:
   - Triggered when `>= 2` Loved/completed titles share a director or top-billed actor (e.g., *"More from Denis Villeneuve"* or *"Starring Rebecca Ferguson"*).
7. **New & Upcoming for You** *(from `TgOut.lst[3]` + `tg_recent()`)*:
   - Films released in the last 150 days and series currently airing, scored by this profile's affinity vector and weighted by `TgInput.appetite` (how eagerly this profile watches new releases).
8. **Hidden Gems for You** *(from `TgOut.lst[2]`)*:
   - High-scoring graph matches with `vote >= 7.3` and `votes` in `[120, 2500]` — surfaces festival/international/cult picks that never appear in mainstream Trending rows.
9. **OLED Reference: 4K Visual Spectacles** *(optional C6-tuned row)*:
   - Recent (`>= 2018`) visually acclaimed Sci-Fi, Fantasy, Nature Documentary, and Animation titles (`vote >= 7.2`) tailored to showcase Dolby Vision + Atmos on the C6.
10. **Installed Addon & Trakt Catalogs:** Any remaining user addon catalogs (`sb_home_defs`) and Trakt lists (`traktrows.c`), seamlessly ranked beneath or interleaved per user pins.

### 5.3 Per-Profile Row Ordering (Netflix Page-Level Ranker)

Netflix's biggest UX insight isn't just *what* is inside each row — it's **which rows sit at the top of the screen right now**.

```text
RowScore(R, profile, ctx) =
    0.40 * MeanScore(top_5_items_in_R)
  + 0.25 * MomentFit(R, ctx)              // e.g., Short/Comedy +0.25 at 23:00; Epics +0.25 Fri 20:00
  + 0.15 * RowCTR(R, profile)             // Laplace-smoothed clicks / impressions for this row family
  + 0.10 * Freshness(R)                   // fraction of top-5 items unseen in last 7 days
  + 0.10 * DiversityBonus(R, placed_rows) // penalizes 2 adjacent rows with same primary genre/type
  - FatiguePenalty(R)                     // -0.20 if same row sat in slots 1-3 for 3+ sessions untouched
```

- **Slot Locks:**
  - Slot 0 is always **Continue Watching** (if non-empty).
  - Slot 1 is always **Top Picks for [Profile]** (or *Top 10* during Cold Start Stage 0).
  - Slots 2–12 are sorted dynamically by `RowScore`, interleaving Movies, Series, *Because you watched*, *Top 10*, *Genre*, and user Addon catalogs.
  - **User Pins Always Win:** Any row explicitly pinned or reordered in `Home & Recommendations → Arrange Rows` (`homeLayout`) keeps its exact user-chosen slot; unpinned rows dynamically fill around it.

### 5.4 Cross-Row De-duplication & Artwork Personalization

- **Greedy Top-Down De-duplication:**
  - Every `imdbId` placed in **Continue Watching** is excluded from all recommendation rows (`Top Picks`, `Because you watched`, `Genre`, `Hidden Gems`, `New for You`).
  - Across the first **8 vertical rows**, an `imdbId` may appear **at most once** across generated rows (first/highest-ranked row claims it; lower rows pull from their remaining ranked reserve of 40 items to stay at 15–20 cards).
  - **Sole Exception:** **Top 10 Today** preserves authentic ranks `1`–`10` (if an item is also in Continue Watching, it shows a tiny `▶ Resume` corner indicator instead of breaking the chart).
- **Lightweight On-TV Artwork Selection (Netflix-inspired):**
  - During TMDB details expansion for top `30` pool items, request `/images?include_image_language=en,null` (bundled in `append_to_response=...,images` — **zero extra HTTP calls!**).
  - Store up to 2 alternate backdrops/posters (`altBack[2]`): pick the variant with highest vote score and clean 16:9 composition; if a title has a genre-specific alternate still (or if the user has already seen poster #1 on 3+ days without clicking it via `TcRest`), rotate to alternate artwork #2 to refresh visual curiosity!

### 5.5 Cold Start Ladder

| Profile State | Signals | Home Experience |
|---|---|---|
| **Stage 0 (Zero History)** | 0 watches, 0 marks, no Trakt | Displays a clean, skippable 15-second **"Pick 3 titles you love"** onboarding strip (12 iconic, diverse films/series across genres) OR if skipped: **Top 10 Movies Today**, **Top 10 Series Today**, **OLED 4K Showcases**, **Award Winners** (`awards.json`), and diverse addon catalogs. |
| **Stage 1 (Sparse)** | 1–2 watched/marked titles (or fresh Trakt import) | Immediately runs fast 1-hop TMDB expansion (`< 3 s`, 4–6 requests) on those 1–2 seeds to unlock **Top Picks** + **Because you watched [Seed 1]** on the very first session. |
| **Stage 2 (Warm)** | `>= 3` positive seeds | Full Personalized PageRank walk + Cast/Director/Genre affinity + Naive Bayes `TcCtx` moment ordering + dynamic row ranking. |

### 5.6 Refresh Cadence, Caching & C6 Resource Budget

| Resource / Parameter | Budget / Policy | Engineering Basis |
|---|---|---|
| **Cold Boot Render** | **< 15 ms** main-thread load, **0 network calls** | Reads cached `taste:pool:v3:<profileId>` + `taste:rows:v3:<profileId>` directly from `store_data_dir()` on startup. |
| **Context Re-rank (Time of Day)** | Every **2 hours** or on session return (`gapH > 1.5h`) | Pure in-memory `tc_predict()` + `RowScore` pass over cached 120-item pool: **< 4 ms CPU, 0 network**. |
| **Full Graph Rebuild** | At most **once per 24 h**, OR **15 s** after 3+ new Taste marks / finished film | Runs on background `pthread` at `plat_thread_background(10)` (low nice priority). **Hard-paused (`running == 2`) whenever video playback is active.** |
| **TMDB Network Cap** | Max **35 requests / rebuild** (`atOnce = 3` on C6 tier 2), 30-day node TTL | Reuses shared `taste:graph:v3` across all profiles on the TV; second profile often needs `< 8` new fetches. |
| **RAM & Disk Footprint** | **≤ 2,000 expanded nodes** + stubs → **~3.2 MB JSON on disk**, **~9 MB peak worker heap** | Well within LG C6 (≥ 4 GB RAM, 192 MB `img_budget_mb`) and safely scales down via `tier()` (`{500, 1000, 2000}`) on older webOS TVs (`mem_guard()`). |
| **Resting / Anti-Fatigue** | Shown on **5 distinct days in 14** without click → **sleeps 90 days** | Reuses `TcRest` (`tastectx.h:47`), preventing stale recommendations from haunting Slot 1 forever. |

### 5.7 Minimal C Struct Extensions (Building Directly on `tastegraph.h`)
To keep memory flat and disk serialization compact, the upgraded engine extends Origin's existing structs rather than introducing a parallel store:
```c
/* Extension to TgNode (src/core/tastegraph.h): +36 bytes/node (~72 KB for 2,000 nodes) */
int cast[5];              /* top 5 billed TMDB person IDs (from append_to_response=credits) */
int dir[2];               /* up to 2 director / show-creator TMDB person IDs */
unsigned char ncast, ndir;
char *altBack[2];         /* up to 2 alternate TMDB backdrop paths (from append_to_response=images) */

/* New per-profile ranked Home shelf descriptor (persisted as taste:rows:v3:<profileId>) */
typedef struct {
  char key[80];           /* e.g. "fy", "byw:693134", "top10:movie", "genre:878+53", "person:137427" */
  char title[96];         /* Localized shelf heading ("Because you loved Dune: Part Two") */
  unsigned char kind;     /* RK_CW, RK_FORYOU, RK_BECAUSE, RK_TOP10, RK_GENRE, RK_PERSON, RK_NEW, RK_GEM, RK_OLED, RK_CATALOG */
  float score;            /* Dynamic RowScore from Page-Level Ranker */
  int codes[40];          /* Ranked TMDB codes (deduplicated at Home build time) */
  unsigned char ncodes;
  unsigned char pinned;   /* 1 if user explicitly positioned this row in homeLayout */
} NoirRowPlan;
```

---

## 6. Remote & LG C6 Hardware Interaction Map

### 6.1 Global & Screen-by-Screen Key Matrix

| Input / Button | Home / Discover | Title Detail / Episodes | Sources Picker | Player (Video Live) | Search | Library | Settings |
|---|---|---|---|---|---|---|---|
| **D-Pad (`↑↓←→`)** | Navigate rows/cards; `←` from col 0 opens Sidebar Drawer | Navigate actions, seasons, episodes, cast, similar | `↑↓` stream list; `←→` filter chips (top row) or `←` back to Detail | `←→` seek `±10s` (held: scrub preview); `↑` reveal OSD/info; `↓` open quick trays | Navigate OSK / suggestions / 4-col results grid | Navigate filter rail & 7-col grid | `←→` switch category / option column; `↑↓` rows |
| **OK (Short Press)** | Open Detail (CW card: direct Resume if enabled, else Detail) | Activate focused button / Play episode | Play focused stream | Toggle OSD (when hidden) or activate focused OSD control | Type key / apply suggestion / open result | Open Detail | Toggle switch / open picker / run action |
| **OK (Hold 650 ms)** | Card quick menu (`cwmenu.c`: Play from start, Sources, Library, Taste, Mark watched) | On Play/Episode: open Sources directly (or Episode menu) | Open full raw addon metadata modal (`info_open`) | On Seek bar: jump to Chapter picker | Preview card quick menu | Card quick menu (`cwmenu.c`) | Reset setting to default |
| **Back** | Close drawer → jump to Row 0 Col 0 → double-Back exit prompt | Close sub-sheet → return to Home/previous screen | Close Sources → return to Detail | Hide OSD / close tray → if hidden, stop playback & return cleanly | Dismiss OSK / clear query → return to Home | Jump to rail → return to Home | Exit sub-picker → return to Home |
| **Home (TV button)** | webOS system launcher; triggers `away.c` suspend | Suspend cleanly | Suspend cleanly | Auto-pause, save exact `timeOffset` + Trakt pause scrobble | Suspend cleanly | Suspend cleanly | Flush settings (`store_flush`) |
| **Magic Remote Pointer** | Hover focuses card without vertical scroll jump (`ptrHold`); hover `x < 48px` peeks sidebar pill; click activates | Hover buttons/episodes; click activates | Hover stream row; click plays; click left margin closes | Move pointer reveals OSD; hover scrub bar shows live `seekprev.c` thumbnail; click seeks | Point-and-click OSK keys & results directly! | Hover & click filter pills / posters | Point-and-click rows & toggles |
| **Magic Remote Wheel** | `Wheel ↑↓`: scroll rows vertically (or horizontal track scroll if cursor rests inside a row and `Shift`/edge-hold) | `Wheel ↑↓`: scroll page sections (or scrub episodes when cursor over carousel) | `Wheel ↑↓`: smooth list scroll through 40+ streams | OSD hidden: **do not hijack TV volume**; OSD open over scrub bar: `±10s` fine scrub; over tray: scroll tracks | `Wheel ↑↓`: scroll results grid | `Wheel ↑↓`: scroll poster grid | `Wheel ↑↓`: scroll category/options list |
| **Play (`▶`)** | **Instant Auto-Best Play** on focused card (DV+Atmos straight to video!) | Instant Play / Resume | Play focused stream | Play / Resume | Instant Play focused result | Instant Play focused title | No-op |
| **Pause (`⏸`) / Play-Pause** | Toggle mute/unmute on active preview trailer | Toggle Detail trailer pause | No-op | Pause / Resume (triggers Pause Overlay after 8 s) | No-op | Toggle trailer pause | No-op |
| **FF (`⏩`) / RW (`⏪`)** | Jump +5 / -5 cards in current row | Jump +3 / -3 episodes | Jump +5 / -5 streams | Progressive seek `±10s` → `±30s` → `2×/4×/8×` scrub with thumbnail strip | Move text cursor | Jump +1 / -1 page | No-op |
| **Stop (`■`)** | Stop active preview trailer | Stop Detail trailer | Cancel addon loading | Immediate stop, save progress, return to Detail/Home | Clear search | Stop preview | No-op |
| **`CH+ / CH-`** | Page Up / Page Down (jump 3 rows) | **Next / Previous Season** (on Series) | Page Up / Page Down (5 streams) | **Next / Previous Episode** (Series), **Next / Prev Chapter** (Movie), **Zap** (Live TV) | Page Up / Down results | Page Up / Down grid | Next / Prev Settings category |
| **Red Key (`🔴`)** | Cycle Taste mark (`Love → Like → Not for me`) on focused card | Cycle Taste mark | Filter toggle: **DV + Atmos only** | Cycle **Audio Track** (toast shows codec & eARC status) | Clear search field | Cycle Taste mark | Reset current section |
| **Green Key (`🟢`)** | Toggle **Add / Remove Library** on focused card | Toggle Library | Filter toggle: **⚡ Cached only** | Cycle **Subtitles** (or open Subtitle tray) | Switch Search scope (All / Movies / Series) | Toggle Watched mark | Run speed test (`best_speed_run`) |
| **Yellow Key (`🟡`)** | Open **Sources Picker** directly for focused card | Open **Sources Picker** | Cycle sort (`Best / Size / Bitrate / Addon`) | Open **In-Player Sources / Live Hub** | Focus Recent Searches | Cycle **Library Sort** | Toggle **OLED Care Preview** |
| **Blue Key (`🔵`)** | Jump to **Search (Voice-ready)** from anywhere | Jump to **Search** | Filter by **4K only** | Toggle **Signal Chain & DV/Atmos Output HUD** | Trigger **Voice Mic** | Jump to **Search** | Toggle **Diagnostics / Share Logs** |
| **Number Keys (`0`–`9`)** | `1` CW, `2` Top Picks, `3` Movies, `4` Series, `5` Top 10, `0` Jump to Top | `1`–`9` Jump directly to Season 1–9 | **`1`–`9` Instant-play stream #1–#9!** | **`0`–`9` Seek to 0%–90%** of video duration | Type digits directly | `1`–`7` Jump to Filter tab 1–7 | No-op (PIN entry on Profile Lock) |
| **Mic Button (Voice)** | Opens Search & starts webOS voice dictation immediately | Opens Search in voice mode | Opens Search in voice mode | Voice commands (future stretch) or Search | Starts/stops webOS Speech-to-Text (`com.webos.service.ai.voice` / IME) | Opens Search in voice mode | No-op |
| **Info Key (`ℹ`)** | Toggle `nerds.c` FPS/RAM HUD | Toggle `nerds.c` | Open raw stream metadata modal | Toggle **Signal Chain HUD** (2nd press: full `nerds.c`) | Toggle `nerds.c` | Toggle `nerds.c` | Toggle `nerds.c` |

### 6.2 LG C6 (2026, webOS 26, α11 Gen 3) Hardware Utilization

1. **Zero-Fight Dolby Vision & Frame-Rate Pipeline:**
   - Never inject custom software tone-mapping or force UI SDR luminance boosts over DV video. Video plays through `video_webos.c` (Starfish/webOS media pipeline) so the C6's α11 Gen 3 triggers native Dolby Vision picture modes (Cinema Home / Filmmaker Mode) and native 23.976/24/25/50/60 Hz cadence automatically.
   - `player.c` reads actual active HDR state (`video_hdr()`) and webOS sound settings (`luna://com.webos.settingsservice/getSystemSettings` for `soundOutput`, `digitalSoundOutput`, `eArcSupport`) to verify true bitstream passthrough rather than guessing from filenames.
2. **True OLED Black & Burn-In Engineering:**
   - Pure `#000000` canvas across every browse, detail, library, search, and profile screen.
   - Peak static UI white capped at `#EAECEF` (88% SDR luminance) by default; `100% #FFFFFF` restricted to transient focus indicators.
   - Zero permanently fixed bright chrome (top-left pill dims to `36%` and hides on scroll; Pause overlay applies `±2px` micro pixel-shift every 90 s and drops to OLED dim screensaver at 120 s).
3. **120 Hz & 4K UI Plane Readiness (M3 Path):**
   - `gfx.c` is already resolution-independent (`SB_W = 1920`, `SB_H = 1080` scaled via `gfx_scale()`). Because text (`text.c`) rasterizes at `surfaceScale` and shapes use analytical SDFs, upgrading the C6 to a **3840×2160 UI surface** (`plat_window_size` when `plat_panel_lines() == 2160 && plat_mem_total_mb() >= 3072`) or **120 Hz pacing** (`pace.c` adding `120` alongside `48/50/60` on webOS 26) requires no layout rework — only verifying compositor swap timing and bumping `img_budget_mb` to `256 MB` on 4 GB+ sets.

---

## 7. Implementation Plan (Ordered, Shippable Steps)

Every step leaves the app buildable, runnable on both Mac preview (`tools/build.sh mac --run`) and LG C6 (`tools/package.sh`), and keeps upstream Origin merges clean.

| Step | Shippable Milestone | Files Touched | Concrete Changes |
|---|---|---|---|
| **1** | **Noir OLED Design Tokens & Theme Foundation** | `src/core/app.h`, `src/core/app.c`, `src/ui/glass.c`, `src/ui/widgets.c`, `pkg/appinfo.json` | Change `PAGE` to `RGB(0, 0, 0)` and `SHEET` to `RGB(14, 15, 18)`; add Noir Silver (`#F5F7FA`) + Noir presets to `ACCENTS[]`; cap default body text to `#EAECEF`; add semantic badge color helpers (`ui_badge_draw()`) to `widgets.c`; update `appinfo.json` `bgColor` to `#000000`. |
| **2** | **Floating Modern Sidebar Pill → Baked-Glass Drawer** | `src/core/app.h`, `src/core/app.c`, `src/ui/glass.c`, `src/core/hit.c` | Replace/gate Origin's persistent top bar (`topNav`) with a new collapsible left-edge floating pill (`28, 32`, `72px` tall) that opens a `416×1016` `sglass_bake()` drawer (`r=40`) on `Left` from col 0 or pointer edge hover; auto-dim pill to 36% when idle; retain `topNav` behind a fallback flag during transition. |
| **3** | **Nuvio Noir Home Layout (`LY_NOIR`) + Focus-Expand Previews** | `src/screens/board.c`, `src/screens/board.h`, `src/screens/btrailer.c`, `src/ui/widgets.c` | Add `LY_NOIR` as the default `homeStyle`: `1382×640` top-right hero with 2-quad multi-stop scrims to `#000000`, left editorial stack at `x=104`, `216×324` portrait posters, `424×238` CW cards, left-anchored row glide, `1200 ms` dwell → `576×324` inline 16:9 expand wired into `btrailer.c` `card_mode()`, and Top 10 outlined `220px` numeral rendering (`SH_TOP`). |
| **4** | **Full-Screen 40/60 Sources Picker + DV/Atmos Scoring** | `src/screens/streams.c`, `src/core/best.h`, `src/core/best.c`, `src/platform/webos/plat_webos.c` | Upgrade `best.c` scoring for DV+Atmos default & eARC passthrough awareness (M1 integration); rebuild `streams.c` into the 40/60 full-screen split view with left context + output-path card, quick filter chips (`Cached`, `DV+Atmos`, `4K`, `Addon`), pinned "Best for LG C6" card with "Why" line, color-coded spec pills, and `1`–`9` instant-play shortcuts. |
| **5** | **Title Detail & Focused Episodes Stage** | `src/screens/detail.c`, `src/screens/detail.h` | Restyle Detail onto `#000000` with full-bleed backdrop + dual `[▶ Play]` + `[☰ Sources]` primary pills (with background `best_choose` preview line); add focused Episode Preview Banner (`230px`) above the `448×252` episode carousel; bind `CH+/CH-` to Season switching. |
| **6** | **Player OSD, Signal Chain HUD & OLED Pause Care** | `src/screens/player.c`, `src/screens/saver.c`, `src/core/video.h`, `src/platform/webos/video_webos.c` | Add live Signal Chain pill strip (`4K · DV P8.1 · TrueHD Atmos · eARC Passthrough`) and `Blue`/`Info` detailed Signal Chain glass card; refine Pause Overlay to Nuvio's atmospheric clock + "Ends at" + cast chips with `±2px` 90 s OLED pixel-shift; shorten paused screensaver handoff to 120 s. |
| **7** | **Netflix-Grade On-TV Recommender & Dynamic Home Rows** | `src/core/taste.h`, `src/core/taste.c`, `src/core/tastegraph.h`, `src/core/tastegraph.c`, `src/core/tastectx.c`, `src/core/homeslots.c`, `src/screens/board.c` | Unhide `For you` by default; surface `Because 1/2`, `Top 10 Movies/Series`, `Hidden Gems`, `New for You`, and personalized Genre/Person rows on Home; extend `TgNode` with `cast[5]`, `dir[2]`, and `altBack[2]` (via TMDB `credits,images`); add completion-% curve, binge velocity, per-profile `RowScore` ranker, greedy top-8-row deduplication, and Stage 0 cold-start onboarding strip. |
| **8** | **Search (Voice + Grid), Library & Settings Polish** | `src/screens/search.c`, `src/screens/lib.c`, `src/screens/settings.c`, `src/screens/whos.c` | Restyle Search with top full-width bar + webOS Voice Mic button (`SDL_StartTextInput` / Luna voice hook) + auto-hiding compact OSK + person search; align Library to `216×324` 7-column grid sharing Home's texture cache; restyle Settings into the `#0E0F12` rounded workspace with Audio/DV & OLED Care sections; restyle `whos.c` with concentric rings & `1`–`5` quick pick. |
| **9** | **Full C6 Remote & Pointer Interaction Pass** | `src/core/keys.h`, `src/platform/webos/plat_webos.c`, `src/main.c`, `src/core/app.c` | Map remaining C6 Magic Remote scancodes (Mic, number keys `0`–`9` as structured `K_NUM_0..9` when not typing), wire consistent Red/Green/Yellow/Blue colour shortcuts across all screens, verify pointer hover (`ptrHold`) + wheel behavior, and profile 60 fps + memory on real LG C6 hardware. |

---

## 8. Cross-App Inspiration Matrix (Patterns Only)

| Design Idea / Pattern | Source App(s) | How Nuvio Noir Adapts It |
|---|---|---|
| **Asymmetric top-right hero (`72% W`) fading cleanly into dark left copy stack** | **Nuvio TV** (Modern Home) | Adopted directly as `LY_NOIR` default Home stage, deepened from `#0D0D0D` to `#000000` OLED black. |
| **Floating top-left pill expanding into rounded frosted-glass nav drawer** | **Nuvio TV** (Modern Sidebar) + **Apple TV** | Rendered via Origin's 1-bake `sglass_bake()` (zero per-frame blur cost); auto-dims when idle for OLED safety. |
| **Full-screen 40/60 split Sources screen with color-coded technical pills** | **Nuvio TV** (`stream-route`) + **Infuse** | Left title + C6 output-path verification card; right structured badges (`⚡ RD+`, `4K`, `DV P8.1`, `TrueHD Atmos`, `62 GB`, `68 Mbps`). |
| **Personalized row ordering, "Because you watched X", Top 10 outlined numerals, Match %** | **Netflix** | Computed 100% locally on-TV by extending Origin's `tastegraph.c` + `tastectx.c` + `homeslots.c` with cast/director affinity & page-level `RowScore`. |
| **Focused portrait poster widening inline to 16:9 + muted trailer preview on dwell** | **Netflix** + **Nuvio TV** + **Origin (`Unfold`)** | Reuses Origin's `btrailer.c` + `video_set_crop()` hardware video plane inside `216×324 → 576×324` smooth inline morph. |
| **Minimal floating pill transport OSD, solid white focused CTAs, clean episode hero** | **Apple TV app** | Solid `#FFFFFF` fill / `#08090B` text on focused pills/controls; clean unobtrusive scrub bar with chapter ticks and "Ends at HH:MM". |
| **Live technical playback telemetry & audio/HDR verification card** | **Infuse** + **Plex** | `Blue`/`Info` Signal Chain HUD proving real DV profile (P5 / P7→8.1 / P8.1) and real audio output (`TrueHD Atmos · eARC Passthrough`). |
| **Atmospheric Pause Overlay (large clock, clearlogo, synopsis, cast chips)** | **Nuvio TV** + **Prime Video** (X-Ray) | Triggers after 8 s paused; adds `±2px` 90 s OLED pixel-shift and 120 s dim-to-black screensaver. |
| **Instant number-key seek (`0`–`9` → 0%–90%) & effortless voice-first search** | **YouTube** + **Google TV** | `0`–`9` timeline scrub in Player, `1`–`9` instant stream launch in Sources, Magic Remote Mic instant voice dictation in Search. |
| **Brand/Genre hub collections & unified Continue Watching with progress + Next Up** | **Disney+** + **Max** | Collections integrated into Library & Search; Continue Watching pinned at Slot 0 with Next Up auto-resolution & episode badges. |
| **Baked frosted glass, Taste Love/Like/Not-for-me, animated profile faces, Phone QR typing, Hold-OK trace** | **Stremio / Origin** | Preserved intact as the native C foundation — zero wasted re-engineering. |

---

## 9. The 3 Biggest Risks of This Proposal

### Risk 1: Hardware Video-Plane Cropping Jitter During Inline 16:9 Poster Expansion
- **Why it's risky:** Unlike a web `<video>` element that scales smoothly inside CSS `transform`, webOS places the hardware video plane via Luna/display-window commands (`video_set_crop()` / `video_set_window()` in `src/platform/webos/video_webos.c`), which can lag 1–3 frames behind the GLES2 alpha hole (`gfx_hole`) while a card is actively animating its width from `216px` to `576px` (`video_plane_caps().stepped`). If the video plane starts moving before the card settles, the user sees an ugly black border or clipped frame during expansion.
- **Mitigation:** Never animate the hardware video plane's rectangle during the `280 ms` card expansion! Expand from `216×324` → `576×324` using the **GPU-composited 16:9 backdrop image texture** (`1200–1480 ms`), place the hardware video plane **once** at the final settled `576×324` coordinates (`1500 ms`), and only fade open `gfx_hole()` once `video_live()` has held steady for `250 ms` (the exact proven stabilization guard in `btrailer.c:118`). On exit, fade the backdrop texture back to `100%` opacity *before* shrinking the card or unloading the decoder.

### Risk 2: On-TV Recommendation Cold-Start & TMDB Rate-Limit / Missing-Key Degradation
- **Why it's risky:** The Netflix-like multi-row recommender (cast/director affinity, *Because you watched*, *Top 10*, alternate artwork) depends heavily on TMDB API responses (`tmdb_call_any`). If a user hasn't configured a TMDB key (and the build has no built-in key), or if a large Trakt import triggers a burst of > 40 requests hitting HTTP `429`, the Home screen could stall, show sparse rows, or drop back to generic addon order.
- **Mitigation:** Enforce a strict 3-layer fallback: (1) Always render immediately from disk-cached `taste:pool:v3` + addon catalogs (`0 ms` network block); (2) Bundle `credits,images,recommendations,keywords,external_ids` into a single `append_to_response` TMDB call per node (1 HTTP request instead of 4, hard-capped at `35 req/rebuild` with 30-day cache TTL); (3) When no TMDB key is available, seamlessly degrade *Because you watched* and *Top 10* to **Trakt `/related` + Cinemeta `top`/genre catalogs** (`traktrows.c` + `stremio.c`) so Home still feels rich and curated out of the box.

### Risk 3: Upstream Merge Drift Against Stremio Origin
- **Why it's risky:** `docs/ROADMAP.md` explicitly requires keeping Stremio Origin tracked as `upstream` so bug fixes (webOS playback quirks, subtitle fixes, memory guards, crash fixes) can be merged cleanly rather than rewritten. Heavily modifying `board.c` (2,924 lines), `detail.c` (908 lines), `player.c` (476 KB), and `streams.c` in place can create painful three-way merge conflicts whenever Origin releases a point update.
- **Mitigation:** Isolate Nuvio Noir's new UI as cleanly as possible:
  - Keep `LY_NOIR` drawing helpers in a dedicated `src/screens/board_noir.c` included/dispatched from minimal hooks in `board.c` (instead of rewriting Classic/Cinema/Unfold inline).
  - Keep the new 40/60 Sources picker layout and Signal Chain HUD in modular helper files (`src/screens/streams_noir.c`, `src/ui/signalhud.c`, `src/core/rowrank.c`) invoked through small, well-commented integration seams in `streams.c`, `player.c`, and `taste.c`.
  - Never alter Origin's core `stremio.c`, `net.c`, `img.c`, `asssubs.c`, or `p2p.c` contracts unless required for M1 Atmos passthrough.
