# Nuvio Noir · Source Render Prompts (Nano Banana 3)

All source renders saved in `docs/design/splash/sources/` were generated via Google Antigravity's built-in `image-generator` subagent (`default_api:generate_image`, configured by Antigravity on **Nano Banana 3**). No personal data or likenesses of real people were included in any prompt.

---

## 1. Master App Icon — Pass 1 (`sources/icon-master-v1.jpg`)

- **AspectRatio:** `1:1` (output: 1024×1024 JPEG)
- **Reference:** `assets/icon.png` (legacy 0.3.0 Refraction vector concept)
- **Prompt:**
  > Flagship modern 2026 TV app icon design for "Nuvio Noir" (a dark luxury native OLED cinema app on LG webOS). Elevate the "Refraction" glass N idea into ultra-refined 2026 optical industrial design (like Apple TV+ / VisionOS / Leica optics / dark cinema hardware). Subject: a single bold, sculptural, architectural letter "N" centered on a full-bleed square dark obsidian-midnight canvas (no rounded-corner frame, no white margins, edge-to-edge full-bleed background). Form of the "N": taut, precision-machined oblique optical crystal / dark smoked sapphire glass monolith. Two sleek angled pillars connected by a sweeping luminous diagonal refractive glass prism ribbon. Crisp beveled edges catching razor-sharp icy white-blue specular rim light (#EDF5FF) with deep translucent cobalt-sapphire internal refraction (#2B59FF to #6EA4FF) and a whisper of cool cyan optical caustics along the inner bevel. Must NOT look like Netflix's straight upright red ribbon N. Background: full-bleed deep obsidian midnight gradient (#070911 at corners to #111830 near center) with a soft, restrained deep cobalt ambient glow (#1E46C8) directly behind the glass N. Clean, ultra-crisp iconic silhouette readable at 80×80 pixels. Zero extra text, no watermarks, no borders, no UI chrome.

---

## 2. Master App Icon — Perfected Pass 2 (`sources/icon-master-v2.jpg`)

- **AspectRatio:** `1:1` (output: 1024×1024 JPEG)
- **Reference:** `sources/icon-master-v1.jpg`
- **Prompt:**
  > Refined, perfected flagship 2026 OLED TV app icon for "Nuvio Noir", building directly on the reference image. Keep the exact same dark smoked-sapphire optical crystal "N" aesthetic, oblique architectural slant, beveled glass physics, and obsidian midnight background. Make the geometry purer, cleaner, and more balanced (eliminate the subtle double-crease on the inner left/right diagonal joins so the N reads as three razor-clean, precision-milled interlocking crystal prism planes). Slightly boost the luminous icy-white-to-cobalt rim highlights (#EBF5FF and #5B8EFF) along BOTH the left pillar and right pillar (not just the center diagonal) so all three strokes read with unmistakable clarity even at 80×80 pixels on an LG TV launcher bar. Center the crystal N cleanly with balanced padding on a full-bleed edge-to-edge square deep obsidian midnight background (#060810 corners, soft deep cobalt glow #1B42BA behind center). No rounded-corner mask, no border frame, no white margins, no extra text.

---

## 3. Isolated Crystal N Studio Cutout (`sources/mark-cutout.jpg`)

- **AspectRatio:** `1:1` (output: 1024×1024 JPEG; pixel-aligned 1:1 with `icon-master-v2.jpg`)
- **Reference:** `sources/icon-master-v2.jpg`
- **Prompt:**
  > Edit the reference image to isolate the exact same crystal glass "N" sculpture on a completely flat, uniform pure solid black (#000000) background with NO glow or blue light outside the silhouette of the crystal N. Keep the exact same crystal glass "N" shape, angle, position, scale, crisp beveled edges, icy-white specular rim highlights, and rich translucent cobalt-sapphire internal glow inside the glass body. Remove all background gradient and all ambient glow outside the physical glass N edges so every pixel outside the crystal silhouette is flat, uniform pure #000000 black for clean alpha-channel extraction. Zero text, zero borders, zero floor reflections.

---

## 4. Splash Cinema Chamber Backdrop (`sources/splash-backdrop.jpg`)

- **AspectRatio:** `16:9` (output: 1344×756 JPEG)
- **Prompt:**
  > Dark cinematic OLED splash screen backdrop for "Nuvio Noir" (a luxury native cinema app for LG OLED TVs). Pure atmospheric dark minimalism designed for a 65-inch OLED display in a dark living room. Deep obsidian-noir dark theater space (#06070C around the outer perimeter, blending gracefully toward #101424 in the deep background). Very subtle, architectural dark-glass depth: barely-there sweeping obsidian optical planes and an ultra-soft, restrained deep midnight-sapphire ambient core glow (#162E78) gently centered slightly above middle (around 50% horizontal, 42% vertical), where a floating crystal emblem will sit. Extremely smooth tonal gradations, zero harsh banding, zero text, zero logos, zero letters, zero bright spots that would fight a foreground glass emblem or white typography.

---

## 5. Splash Optical Caustics Layer (`sources/splash-caustics.jpg`)

- **AspectRatio:** `16:9` (output: 1344×756 JPEG; pure `#000000` outer border for additive GL)
- **Prompt:**
  > Optical cobalt-sapphire refractive caustic light-field texture isolated on a PURE SOLID BLACK (#000000) background, to be composited with additive blending in OpenGL behind a glass emblem. Strictly pure solid black (#000000) outer margins and background — all four edges MUST fade completely to pure #000000 black with zero gray vignette or visible border. Centered around the middle of the frame: ethereal, physically realistic optical light caustics and delicate refracted sapphire-cobalt light waves (#2856F0, #5C92FF, and whisper-thin icy cyan-white #CBEBFF caustic filaments) radiating gently outward like light passing through a precision crystal prism in a dark optical lab. Symmetrical-yet-organic, airy, cinematic, refined. Zero text, zero letters, zero logos, zero hard shapes or borders.

---

## 6. Splash Anamorphic Optical Light Sweep (`sources/splash-sweep.jpg`)

- **AspectRatio:** `1:1` (output: 1024×1024 JPEG; pure `#000000` outer border for additive GL)
- **Prompt:**
  > Precision optical anamorphic light-sweep and crystal prism glint texture isolated on a PURE SOLID BLACK (#000000) background, to be animated as an additive GL light sweep across a glass emblem. Strictly pure solid black (#000000) background and all four outer edges fading 100% cleanly to pure #000000 black. Across the center at an elegant 32-degree diagonal slash: a sleek, razor-refined anamorphic optical light beam with a bright icy-white hot core (#F5FAFF), soft electric cobalt-sapphire optical halo (#3E74FF), and a whisper of delicate cyan chromatic refraction (#88E2FF) along one edge, accompanied by one tiny crisp four-point star specular glint near the center of the beam. Smooth, feather-soft falloff to pure #000000 black on all sides. Zero text, zero letters, zero objects, zero background texture.

---

## 7. Empty-State Illustration: No Search Results (`sources/empty-results.jpg`)

- **AspectRatio:** `4:3` (output: 1152×864 JPEG; extracted to 480×360 RGBA PNG)
- **Reference:** `sources/icon-master-v2.jpg`
- **Prompt:**
  > Refined minimalist 3D optical-glass empty-state illustration representing "No Search Results" for "Nuvio Noir" (an OLED LG TV cinema app). Match the exact physical material of the reference image: dark smoked obsidian crystal glass with precision beveled facets, translucent deep cobalt-sapphire internal glow (#2B59FF), and razor-crisp icy-white specular rim highlights (#EDF5FF). Do NOT draw the letter N. Subject: a sleek, modern precision optical cinema lens / minimalist crystal magnifying aperture ring suspended gently at a slight 3/4 architectural angle, with a faint refracted beam of sapphire light passing through empty crystal glass. Centered cleanly with generous padding (~55% of canvas) isolated on a completely flat, uniform pure solid black (#000000) background with zero outer background glow, zero floor reflection, and zero shadow beyond the object so it extracts cleanly to transparent PNG. Zero text, zero letters, zero UI chrome.
