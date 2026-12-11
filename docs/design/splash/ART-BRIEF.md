# Secondary Artwork Brief

## Context & Status

Antigravity's built-in **Nano Banana 3** generated the optical crystal N studies, splash layers, and Search empty-state illustration used as visual references. The first pass reached its image quota before these four secondary assets could be rendered.

All four secondary assets are now complete. The built-in **OpenAI GPT Image** tool generated the full-size renders in `sources/`. See [PROMPTS.md](PROMPTS.md) for the exact prompts and reference inputs. The `SbArtKind` API maps the filenames. Screen integration is pending in this checkout.

**Visual references**

- Primary material & lighting reference: `docs/design/splash/sources/icon-master-v2.jpg` (smoked obsidian crystal glass, precision beveled facets, deep cobalt-sapphire internal refraction `#2B59FF`–`#6EA4FF`, crisp icy-white specular rim `#EDF5FF`)
- Empty-state companion reference: `docs/design/splash/sources/empty-results.jpg` (4:3 sculpted optical-glass object matching the exact same material)

The four runtime files total **276,191 bytes** against a combined budget of **320 KB**. The PNGs use Lanczos resampling and optimized RGBA encoding. Both JPEGs use quality 88 and 4:4:4 chroma, with fine neutral grain to reduce near-black banding.

---

## Asset 1 — Empty My List Illustration

- **File path:** `assets/art/empty-list.png`
- **Status:** Complete with OpenAI GPT Image, 84,981 bytes. [Full-size render](sources/empty-list-gpt-image.png)
- **Pixel size & format:** `480×360` PNG (generate at 4:3 high-res, downscale with Lanczos + PNG optimize)
- **Transparency:** Full RGBA alpha transparency (`alpha = 0` outside the sculpted glass object; subtle translucent smoked-glass interior ~80–95% alpha, 100% opaque bright beveled edges)
- **Layer role:** Empty-state illustration
- **Intended placement:** My List screen (`src/screens/lib.c`) via `splash_art_uri(SB_ART_EMPTY_LIST, ...)` when the user's watchlist/library is empty
- **Byte budget:** ≤ 90 KB
- **Generation prompt:**
  > Refined minimalist 3D optical-glass empty-state illustration representing "Nothing in My List" (empty watchlist) for "Nuvio Noir", a dark luxury OLED LG TV cinema app. Match the exact physical glass material of `docs/design/splash/sources/icon-master-v2.jpg` and `docs/design/splash/sources/empty-results.jpg`: dark smoked obsidian crystal glass with precision beveled facets, translucent deep cobalt-sapphire internal glow (#2B59FF to #6EA4FF), and razor-crisp icy-white specular rim highlights (#EDF5FF). Do NOT include any letter N, text, or UI chrome. Subject: two sleek translucent beveled obsidian-glass cinema frame cards layered softly behind a sculpted vertical optical-crystal bookmark ribbon floating gracefully at a slight 3/4 architectural angle — poetic, calm, and inviting. Centered cleanly with generous padding (~55% of canvas) on a fully transparent RGBA background (or flat pure #000000 black void with zero outer glow and zero floor reflection if extracting alpha).

---

## Asset 2 — Offline / No Connection Illustration

- **File path:** `assets/art/empty-offline.png`
- **Status:** Complete with OpenAI GPT Image, 62,753 bytes. [Full-size render](sources/empty-offline-gpt-image.png)
- **Pixel size & format:** `480×360` PNG (generate at 4:3 high-res, downscale with Lanczos + PNG optimize)
- **Transparency:** Full RGBA alpha transparency (`alpha = 0` outside the sculpted glass arcs and node; subtle translucent smoked-glass body ~82–95% alpha, 100% opaque bright beveled edges)
- **Layer role:** Empty-state illustration
- **Intended placement:** Offline / network-unavailable empty states (`board.c`, `search.c`, `detail.c`) via `splash_art_uri(SB_ART_EMPTY_OFFLINE, ...)`
- **Byte budget:** ≤ 90 KB
- **Generation prompt:**
  > Refined minimalist 3D optical-glass empty-state illustration representing "Offline / No Connection" for "Nuvio Noir", a dark luxury OLED LG TV cinema app. Match the exact physical glass material of `docs/design/splash/sources/icon-master-v2.jpg` and `docs/design/splash/sources/empty-results.jpg`: dark smoked obsidian crystal glass with precision beveled facets, translucent muted cobalt-sapphire internal glow (#2850D8 to #5C8FFF), and crisp icy-white specular rim highlights (#E6F1FF). Do NOT include any letter N, text, red warning icons, or UI chrome. Subject: three minimalist concentric curved optical-crystal signal arcs suspended in clean architectural 3/4 perspective above a small faceted crystal node, with a clean diagonal refractive glass split interrupting the arcs to quietly suggest a paused connection — calm and refined, never alarming. Centered cleanly with generous padding (~55% of canvas) on a fully transparent RGBA background (or flat pure #000000 black void with zero outer glow and zero floor reflection if extracting alpha).

---

## Asset 3 — Sign-In / QR Screen Backdrop

- **File path:** `assets/art/login-backdrop.jpg`
- **Status:** Complete with OpenAI GPT Image, 58,538 bytes. [Full-size render](sources/login-backdrop-gpt-image.png)
- **Pixel size & format:** `1280×720` JPEG (quality 88, 4:4:4 subsampling `subsampling=0` to prevent cobalt chroma blocking on OLED)
- **Transparency:** Opaque RGB (no alpha)
- **Layer role:** Full-screen atmospheric backdrop
- **Intended placement:** Sign-in / QR screen (`src/screens/login.c` `login_backdrop_draw`) via `splash_art_uri(SB_ART_LOGIN_BACKDROP, ...)`
- **Byte budget:** ≤ 70 KB
- **Generation prompt:**
  > Moody, luxury dark atmospheric 16:9 backdrop for the Sign-In / QR screen of "Nuvio Noir", a native OLED LG TV cinema app. Match the dark smoked-sapphire optical glass and obsidian aesthetic of `docs/design/splash/sources/icon-master-v2.jpg` (do NOT include the letter N or any text). Ultra-restrained modern architectural dark cinema space (#08090F to #121214 base) designed as a calm backdrop behind a bright white QR code and email sign-in form. Along the far outer top-left and bottom-right corners only: sleek translucent architectural dark-glass fins catching whisper-soft cobalt-sapphire rim light (#2C58E8 to #7CAEFF) and recessed soft-focus optical caustics. Keep the entire central 70% of the canvas very dark, quiet, smooth obsidian (#0C0E16) so foreground white typography, inputs, and QR codes have effortless contrast and zero visual noise. Zero text, zero logos, zero UI mockups, zero people.

---

## Asset 4 — Fallback Title Backdrop

- **File path:** `assets/art/fallback-backdrop.jpg`
- **Status:** Complete with OpenAI GPT Image, 69,919 bytes. [Full-size render](sources/fallback-backdrop-gpt-image.png)
- **Pixel size & format:** `1280×720` JPEG (quality 88, 4:4:4 subsampling `subsampling=0`)
- **Transparency:** Opaque RGB (no alpha)
- **Layer role:** Full-screen fallback hero backdrop
- **Intended placement:** Home spotlight & Title Detail screen (`src/core/app.c` `bg_draw`, `src/screens/detail.c`) via `splash_art_uri(SB_ART_FALLBACK_BACKDROP, ...)` when a title lacks TMDB/metadata fanart
- **Byte budget:** ≤ 70 KB
- **Generation prompt:**
  > Cinematic 16:9 fallback hero backdrop for movies and shows that lack metadata artwork in "Nuvio Noir", a dark luxury OLED LG TV cinema app. Match the dark smoked-sapphire optical crystal glass and obsidian aesthetic of `docs/design/splash/sources/icon-master-v2.jpg` (do NOT include any letter N, text, or logos). Left half and lower third: deep, quiet OLED noir shadow (#0A0B10 to #121214) so white title typography, metadata ratings, and Play buttons on the left remain razor-legible. Upper-right half: a dramatic, poetic cinema projector beam diffusing softly through monumental vertical fluted obsidian glass ribs, scattering velvety midnight cobalt light (#1F45C4), soft misty silver-blue haze, and subtle crisp specular glass edges (#B9D6FF). Criterion / Apple TV+ architectural cinema mood, zero literal film-reel clichés, zero people.
