# Nuvio Noir · Source Render Prompts

Renders 1–7 used Google Antigravity's built-in `image-generator` subagent (`default_api:generate_image`, configured on **Nano Banana 3**). Renders 8–11 used the built-in **OpenAI GPT Image** tool. The tool reports the model family. Full-size renders are saved in `docs/design/splash/sources/`.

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

---

## 8. Empty-State Illustration: My List (`sources/empty-list-gpt-image.png`)

- **Render:** 1448×1086 RGBA PNG, finished as a 480×360 RGBA PNG
- **References, in input order:** `assets/art/empty-results.png`, `docs/design/splash/sources/icon-master-v2.jpg`, `docs/design/splash/sources/empty-results.jpg`
- **Prompt:**
  > Create one finished 4:3 transparent empty-state illustration for the Nuvio Noir television cinema app. Image 1 is the finished Search illustration, the reference for framing, contrast, camera and art direction. Image 2 is the optical crystal material reference. Image 3 is the full-resolution Search material reference. All three inputs are visual references only. The subject is a sculpted vertical crystal bookmark ribbon with a simple swallowtail notch, floating in front of two lightly offset, plain beveled obsidian-glass cinema frame cards. Keep all three pieces compact, aligned in the same slight three-quarter architectural perspective, and readable at TV UI scale. Use physically rendered smoked obsidian glass with large clean dark planes, precision-machined facets, subtle internal sapphire and cobalt refractions (#2B59FF to #6EA4FF), and select crisp icy-silver specular bevels (#EDF5FF). Match the restrained exposure of the magnifying lens and the clear scale and thickness of its bevels. Compose the object nearly at canvas center, spanning about 54% of the image width and 72% of the height, with fully visible edges and generous padding. Use a true transparent RGBA background and fully clear padding and gaps, with natural antialiased contours, slightly translucent dark glass interiors and opaque bright rims. No floor, ground shadow, atmospheric glow outside the silhouette, letter N, writing, brand symbols, UI, people or watermark.

---

## 9. Empty-State Illustration: Offline (`sources/empty-offline-gpt-image.png`)

- **Render:** 1448×1086 RGBA PNG, finished as a 480×360 RGBA PNG
- **References, in input order:** `assets/art/empty-results.png`, `docs/design/splash/sources/icon-master-v2.jpg`, `docs/design/splash/sources/empty-results.jpg`
- **Prompt:**
  > Create one finished 4:3 transparent offline empty-state illustration for the Nuvio Noir television cinema app. Image 1 is the finished Search illustration, the reference for framing, contrast, camera and art direction. Image 2 is the optical crystal material reference. Image 3 is the full-resolution Search material reference. All three inputs are visual references only. The subject is exactly three concentric curved optical crystal signal arcs suspended in slightly oblique three-quarter view above a small faceted crystal node. A narrow, clean diagonal air gap interrupts the arcs along a shared diagonal, as if they were precision cut and gently separated along the same axis. The polished facets on the cut edges refract light. Keep the signal shape coherent, quiet and easily recognizable. Match the Search illustration's restrained exposure, dark smoked obsidian glass, precision-chamfered facets, muted cobalt-sapphire internal light (#2850D8 to #5C8FFF) and small razor-clean icy silver specular rims (#E6F1FF). Keep the silhouette compact and centered, about 54% of the image width and up to 72% of its height, with generous padding and all parts fully visible. Use a true transparent RGBA background with clear padding and space between the arcs, slightly translucent dark glass interiors and opaque bright rims. No separate slash, separate warning badge, red, floor, ground shadow, atmospheric glow outside the silhouette, letter N, text, logos, UI, people or watermark.

---

## 10. Sign-In / QR Backdrop (`sources/login-backdrop-gpt-image.png`)

- **Render:** 1672×941 RGB PNG, finished as a 1280×720 RGB JPEG
- **References, in input order:** `assets/splash/backdrop.jpg`, `docs/design/splash/sources/icon-master-v2.jpg`, `assets/splash/caustics.jpg`
- **Prompt:**
  > Create a finished widescreen 16:9 atmospheric sign-in backdrop for Nuvio Noir, a dark OLED cinema app. Image 1 is the splash reference for quiet black levels, cinematic optical depth and restrained saturation. Image 2 is the smoked sapphire glass reference. Image 3 is a reference for the form of refracted light. These are style references only. Render a quiet obsidian cinema interior with an almost empty, seamless dark field in the central 70% of the frame, close to RGB 12,14,22, for white type, a QR code and form controls. Let two or three precision architectural dark-glass fins emerge from the far top-left and far bottom-right corners only, touching or passing outside the frame and dissolving quickly into dark. They catch just a whisper of dim cobalt-sapphire edge light and softly recessed, low-contrast optical caustics. Keep the room in the same low-key exposure as the existing splash, with a near-black base from #08090F to #121214. Restrained wide cinema framing and smooth shadow transitions with imperceptibly fine neutral grain for OLED, no bright focal point. Keep the other two corners quiet. No N, no text, no logos, no app controls, no QR code, no people and no watermark.

---

## 11. Fallback Title Backdrop (`sources/fallback-backdrop-gpt-image.png`)

- **Render:** 1672×941 RGB PNG, finished as a 1280×720 RGB JPEG
- **References, in input order:** `assets/splash/backdrop.jpg`, `docs/design/splash/sources/icon-master-v2.jpg`, `assets/splash/sweep.jpg`, `assets/splash/caustics.jpg`
- **Prompt:**
  > Create a finished widescreen 16:9 fallback title hero backdrop for Nuvio Noir, a dark OLED cinema app. Image 1 is the splash reference for black levels, subtle architecture and restrained saturation. Image 2 is the smoked-sapphire crystal material reference. Images 3 and 4 are references for optical sweep and refraction. The input images are style references only. In the upper right, let one muted diagonal cinema projector beam diffuse softly through monumental vertical fluted obsidian glass ribs. Reveal an elegant rhythm of glass thickness in a few restrained silver-blue specular edges and a whisper of midnight cobalt scatter (#1F45C4), with no visible light source or white hotspot. Keep the full left half and lower third as clean, deep shadow between #0A0B10 and #121214 for white titles, metadata and buttons. Fade both the beam and the ribs gently into those quiet zones. Exposure should stay low and match the existing splash, with the right detail visible through local contrast and colors drawn from dark sapphire, desaturated cool silver and obsidian. Include only very fine unobtrusive neutral grain with smooth tonal transitions for an OLED panel. No lettering, N emblem, logos, people, literal film equipment, stars, UI or watermark.
