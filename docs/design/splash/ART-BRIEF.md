# Remaining Artwork Brief (For Codex / GPT Image or Post-Reset Nano Banana 3 Pass)

## Context & Status

The core brand and splash suite was generated cleanly with Antigravity's built-in **Nano Banana 3** (`image-generator` / `default_api:generate_image`):

- **Completed with Nano Banana 3 (no replacement needed):**
  - Master optical-crystal **N** icon (`packaging/webos/icon.png`, `packaging/webos/largeIcon.png`, `assets/icon.png`, `assets/logo.png`, `assets/splashicon.png`, `docs/logo-pill.png`)
  - All in-app splash layers (`assets/splash/backdrop.jpg`, `assets/splash/caustics.jpg`, `assets/splash/mark.png`, `assets/splash/sweep.jpg`)
  - Exact pixel-matched webOS system splash (`assets/splash/webos-splash.png`)
  - Search empty-state illustration (`assets/art/empty-results.png`)

- **Hit Nano Banana 3 capacity quota (`HTTP 429 RESOURCE_EXHAUSTED`, ~5-hour reset) during parallel batch 2:**
  - The 4 secondary `assets/art/` assets listed below were wired at their final paths and API enum entries (`src/screens/splash.h` `SbArtKind`), with lightweight working placeholders/composites committed so builds, tests, and Astra's UI integration work immediately.
  - Per owner instructions, **no other image model was silently substituted**. Codex (with GPT Image) or a subsequent Nano Banana 3 pass can replace these files in place with zero C code changes.

**Visual Reference Files (pass as style reference to keep exact material cohesion):**
- Primary material & lighting reference: `docs/design/splash/sources/icon-master-v2.jpg` (smoked obsidian crystal glass, precision beveled facets, deep cobalt-sapphire internal refraction `#2B59FF`–`#6EA4FF`, crisp icy-white specular rim `#EDF5FF`)
- Empty-state companion reference: `docs/design/splash/sources/empty-results.jpg` (4:3 sculpted optical-glass object matching the exact same material)

**Remaining Runtime Asset Byte Headroom:**
- Current total runtime assets (all 15 files): **1.31 MB**
- Project budget cap: **~2.50 MB**
- Budget for the 4 assets below combined: **≤ 320 KB** (keeps grand total ≤ 1.45 MB)

---

## Asset 1 — Empty My List Illustration (Priority: High — currently a vector placeholder)

- **File path:** `assets/art/empty-list.png`
- **Pixel size & format:** `480×360` PNG (generate at 4:3 high-res, downscale with Lanczos + PNG optimize)
- **Transparency:** Full RGBA alpha transparency (`alpha = 0` outside the sculpted glass object; subtle translucent smoked-glass interior ~80–95% alpha, 100% opaque bright beveled edges)
- **Layer role:** Empty-state illustration
- **Where it appears:** My List screen (`src/screens/lib.c`) via `splash_art_uri(SB_ART_EMPTY_LIST, ...)` when the user's watchlist/library is empty
- **Byte budget:** ≤ 90 KB
- **Generation prompt:**
  > Refined minimalist 3D optical-glass empty-state illustration representing "Nothing in My List" (empty watchlist) for "Nuvio Noir", a dark luxury OLED LG TV cinema app. Match the exact physical glass material of `docs/design/splash/sources/icon-master-v2.jpg` and `docs/design/splash/sources/empty-results.jpg`: dark smoked obsidian crystal glass with precision beveled facets, translucent deep cobalt-sapphire internal glow (#2B59FF to #6EA4FF), and razor-crisp icy-white specular rim highlights (#EDF5FF). Do NOT include any letter N, text, or UI chrome. Subject: two sleek translucent beveled obsidian-glass cinema frame cards layered softly behind a sculpted vertical optical-crystal bookmark ribbon floating gracefully at a slight 3/4 architectural angle — poetic, calm, and inviting. Centered cleanly with generous padding (~55% of canvas) on a fully transparent RGBA background (or flat pure #000000 black void with zero outer glow and zero floor reflection if extracting alpha).

---

## Asset 2 — Offline / No Connection Illustration (Priority: High — currently a vector placeholder)

- **File path:** `assets/art/empty-offline.png`
- **Pixel size & format:** `480×360` PNG (generate at 4:3 high-res, downscale with Lanczos + PNG optimize)
- **Transparency:** Full RGBA alpha transparency (`alpha = 0` outside the sculpted glass arcs and node; subtle translucent smoked-glass body ~82–95% alpha, 100% opaque bright beveled edges)
- **Layer role:** Empty-state illustration
- **Where it appears:** Offline / network-unavailable empty states (`board.c`, `search.c`, `detail.c`) via `splash_art_uri(SB_ART_EMPTY_OFFLINE, ...)`
- **Byte budget:** ≤ 90 KB
- **Generation prompt:**
  > Refined minimalist 3D optical-glass empty-state illustration representing "Offline / No Connection" for "Nuvio Noir", a dark luxury OLED LG TV cinema app. Match the exact physical glass material of `docs/design/splash/sources/icon-master-v2.jpg` and `docs/design/splash/sources/empty-results.jpg`: dark smoked obsidian crystal glass with precision beveled facets, translucent muted cobalt-sapphire internal glow (#2850D8 to #5C8FFF), and crisp icy-white specular rim highlights (#E6F1FF). Do NOT include any letter N, text, red warning icons, or UI chrome. Subject: three minimalist concentric curved optical-crystal signal arcs suspended in clean architectural 3/4 perspective above a small faceted crystal node, with a clean diagonal refractive glass split interrupting the arcs to quietly suggest a paused connection — calm and refined, never alarming. Centered cleanly with generous padding (~55% of canvas) on a fully transparent RGBA background (or flat pure #000000 black void with zero outer glow and zero floor reflection if extracting alpha).

---

## Asset 3 — Sign-In / QR Screen Backdrop (Priority: Optional Upgrade — currently composed from Nano Banana 3 splash backdrop + soft corner caustics)

- **File path:** `assets/art/login-backdrop.jpg`
- **Pixel size & format:** `1280×720` JPEG (quality 88, 4:4:4 subsampling `subsampling=0` to prevent cobalt chroma blocking on OLED)
- **Transparency:** Opaque RGB (no alpha)
- **Layer role:** Full-screen atmospheric backdrop
- **Where it appears:** Sign-in / QR screen (`src/screens/login.c` `login_backdrop_draw`) via `splash_art_uri(SB_ART_LOGIN_BACKDROP, ...)`
- **Byte budget:** ≤ 70 KB
- **Generation prompt:**
  > Moody, luxury dark atmospheric 16:9 backdrop for the Sign-In / QR screen of "Nuvio Noir", a native OLED LG TV cinema app. Match the dark smoked-sapphire optical glass and obsidian aesthetic of `docs/design/splash/sources/icon-master-v2.jpg` (do NOT include the letter N or any text). Ultra-restrained modern architectural dark cinema space (#08090F to #121214 base) designed as a calm backdrop behind a bright white QR code and email sign-in form. Along the far outer top-left and bottom-right corners only: sleek translucent architectural dark-glass fins catching whisper-soft cobalt-sapphire rim light (#2C58E8 to #7CAEFF) and recessed soft-focus optical caustics. Keep the entire central 70% of the canvas very dark, quiet, smooth obsidian (#0C0E16) so foreground white typography, inputs, and QR codes have effortless contrast and zero visual noise. Zero text, zero logos, zero UI mockups, zero people.

---

## Asset 4 — Fallback Title Backdrop (Priority: Optional Upgrade — currently composed from Nano Banana 3 splash backdrop + upper-right caustics & anamorphic prism beam)

- **File path:** `assets/art/fallback-backdrop.jpg`
- **Pixel size & format:** `1280×720` JPEG (quality 88, 4:4:4 subsampling `subsampling=0`)
- **Transparency:** Opaque RGB (no alpha)
- **Layer role:** Full-screen fallback hero backdrop
- **Where it appears:** Home spotlight & Title Detail screen (`src/core/app.c` `bg_draw`, `src/screens/detail.c`) via `splash_art_uri(SB_ART_FALLBACK_BACKDROP, ...)` when a title lacks TMDB/metadata fanart
- **Byte budget:** ≤ 70 KB
- **Generation prompt:**
  > Cinematic 16:9 fallback hero backdrop for movies and shows that lack metadata artwork in "Nuvio Noir", a dark luxury OLED LG TV cinema app. Match the dark smoked-sapphire optical crystal glass and obsidian aesthetic of `docs/design/splash/sources/icon-master-v2.jpg` (do NOT include any letter N, text, or logos). Left half and lower third: deep, quiet OLED noir shadow (#0A0B10 to #121214) so white title typography, metadata ratings, and Play buttons on the left remain razor-legible. Upper-right half: a dramatic, poetic cinema projector beam diffusing softly through monumental vertical fluted obsidian glass ribs, scattering velvety midnight cobalt light (#1F45C4), soft misty silver-blue haze, and subtle crisp specular glass edges (#B9D6FF). Criterion / Apple TV+ architectural cinema mood, zero literal film-reel clichés, zero people.
