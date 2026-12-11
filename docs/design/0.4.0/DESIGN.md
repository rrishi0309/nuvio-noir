# Noir 0.4.0 · Design for the sofa

A film occupies the canvas. At rest the eye should find the title, the current choice and the next action, in that order. While moving through a row, the focus stays easier to track than the changing picture. In playback, the film regains the whole screen as soon as the controls leave.

## Direction

The [Netflix TV redesign](https://www.netflix.com/tudum/articles/netflix-new-tv-layout) puts useful title information close to browsing. [Apple’s focus guidance](https://developer.apple.com/design/human-interface-guidelines/focus-and-selection/) explains how expansion and separation make remote navigation legible. [Spotify’s TV experience](https://newsroom.spotify.com/2023-11-09/find-your-favorite-audio-more-easily-with-the-redesigned-spotify-on-tv-experience/) makes it possible to inspect the queue without losing playback. Here those ideas apply to a single active rail, continuous artwork and an in-place source picker.

### Surface and type

- Work in 1920 × 1080 design units. Allow artwork to bleed. Keep controls roughly 5% in from the sides and leave room for a focus outline, including on the trailing side in RTL.
- Near-black ink, a cool graphite panel and a cobalt light edge form the neutral palette. Preserve chosen accents and artwork colours. Use a white highlight and a dark foreground for strong contrast where the selected item carries a lot of text. Distinguish selected, focused and playing by shape or words as well as colour.
- Keep the existing shaped type and localisation. Set display titles in a tight bold face, section headings around 36–44, source names at 27 and supporting lines at 22–26. Reserve all caps for short markers. Measure text before allocating trailing actions.
- Use a directional scrim over full-bleed art, a small contact shadow at focus, and a single soft glass surface over the title. Bake the covered area once. Video lives on another plane and gets a darker translucent backing. Do not sample the decoder or allocate a new full-size blur pass.

### Motion

Remote focus changes immediately. A critically damped spring carries position and velocity through repeated arrows and settles without oscillation. Aim for most travel within 140 ms and a precise landing around 230 ms. Fade supporting labels over 120–180 ms. Keep the focused hit target in its logical place. A large jump or a stalled frame must finish predictably.

The title mark follows its matching key from Home into detail, and on into the player. Use the existing shared-element registry and draw one copy above page opacity. Allow 220–320 ms according to distance and about 180 ms for the player. When an image is missing, keep the text title and never delay input for an asset. No interface sounds.

## Screens

| Place | Composition and behaviour |
| --- | --- |
| Home | A wide hero, shaded reading edge and a clear title above the active shelf. Artwork lifts inside a bright rim. Preserve the next shelf as a direction cue and keep hover from moving a row. |
| Title | Give the art the right side. Group metadata and format evidence with the title, then the synopsis and cast. Keep Play or Resume prominent. Move the same title mark across the page change. |
| Streams | Darken the underlying title slightly. Dock a soft sheet with safe outer padding. Give the long-press instruction its own space. Show formats and source size near the best pick, with compact groups below. Keep raw details one hold away. |
| Player | Use a lower scrim and a restrained transport line. Keep actual TV format reports distinct from claims. Let audio, subtitle and source trays sit over dark glass. Show the playing mark independently of focus. |
| Settings | Separate the section index from the reading pane with spacing and depth. Use an anchored section title, one strong focus treatment and muted explanatory lines. Preserve the deep links and remote shortcuts. |
| Profiles | Centre a short row of large portraits or initials, lift the active one and keep names and locks clear. The picker remains above the launch gate. Never draw protected content to create a backdrop. |

## C6 budget and acceptance

Target 16.67 ms when the compositor sustains 60 Hz. Keep the measured 48/50 Hz fallback. Check p95, the worst frame and consecutive misses with Stats during a rail sweep, opening Streams, playing, changing audio and returning. Count driver waits separately. A 120 Hz panel does not prove the app can present at 120 Hz.

Aim to stay near the observed 153–218 MB app footprint. Keep the picture allowance bounded, reuse existing textures and limit request caches. No new startup downloads, fonts, permanent full-screen targets or per-frame source parsing. Check evictions and repeated decodes alongside RSS after a long browse. Measure cold and warm Play-to-first-frame separately. These are targets pending TV validation.
