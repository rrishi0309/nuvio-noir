# Product

<!-- impeccable:product-schema 1 -->

## Platform

web

Recorded as `web` to mean one custom design language, not a web app. Nuvio Noir is native C that draws its own
interface with OpenGL ES 2 through SDL2, built on Better Stremio / Origin 3.1.0. It ships for LG webOS, tuned for the
LG C6 (webOS 26), with a Mac preview for development. The base's Android, Windows, macOS and Tizen code stays in the
tree to keep merges from Better Stremio small, but those packages are not built or published. It does not follow
Material, Fluent, webOS or Apple conventions.

## Users

One owner first: an LG OLED65C6PUA in a living room, LG Sound Suite M5 speakers over Dolby Atmos FlexConnect, a
Magic Remote, a Nuvio account shared with a phone, and debrid. Then anyone with a recent LG OLED who wants the same.
They want the best picture and sound the TV can give, Dolby Vision with Dolby Atmos by default, without the slowness
of web-based clients.

## Product Purpose

Nuvio Noir is a fast native client for Nuvio and Stremio accounts and the addons they hold: Home, Discover, Library,
Search, title pages and a player. It keeps Better Stremio's interface and adds what this TV needs: Nuvio sign-in
first, Dolby Vision + DD+ Atmos ranked first and declared to the TV, a sound-system setting, sync that never
overwrites the phone, and honest reporting of what actually played. It succeeds when a title starts quickly in
Dolby Vision with Atmos on the owner's speakers.

## Positioning

A native C app with no web view, in place of the slow official clients. Users keep their own Nuvio or Stremio
accounts, libraries and addons. The app hosts and indexes nothing. Releases carry only Nuvio's public sign-in
settings (the server address and app key Nuvio's own apps ship); every other key is the user's own.

## Operating Context

- Viewed from a sofa on a 65" 4K OLED. Driven by a Magic Remote: arrows, OK and Back do everything; the pointer and
  wheel help but never move a row by hovering.
- Sound: on FlexConnect the TV decodes the audio, so Atmos means DD+ Atmos (E-AC-3 JOC). TrueHD needs an eARC
  receiver. The Sound system setting picks the path; Auto detects it.
- Signing in and typing keys happen on a phone: a QR code, or Settings sent from the phone to the TV.
- Recommendations need the user's own TMDB key. Trakt is optional, with the user's own client id.
- Releases go out as GitHub releases on rrishi0309/nuvio-noir and through the Homebrew Channel feed at
  rrishi0309.github.io/nuvio-noir. The app can update itself from Settings > About.

## Capabilities and Constraints

- Speed comes first. No web views, embedded browsers or heavy runtimes. State the startup, memory and
  focus-to-preview cost of a change up front.
- Playback goes through the TV's own media pipeline by URL. Dolby Vision profile 5 and 8 MKVs play directly on
  webOS 10.3 and later; profile 7 is re-streamed locally as fMP4 HLS with Atmos signalling, then TS, then the original
  file. A developer Dolby Vision route and Atmos declaration setting exist for on-TV A/B tests (`docs/DOLBY.md`).
- Nuvio sync sends only what changed on the TV and never deletes or overwrites newer data from the phone
  (`docs/NUVIO-SYNC.md`).
- No interface sounds: only the media pipeline makes sound.
- Logs stay on the TV. Sharing opens a temporary page on the home network; nothing is uploaded.
- Terminology: Home, Discover, Library, Search, For You, Continue Watching, Sound system, Dolby Vision route, Atmos
  declaration, This TV.

## Brand Commitments

- Name: Nuvio Noir. Package id `io.github.rrishi0309.nuvionoir`. Built by Rishi, on Better Stremio / Origin.
- The launcher and startup screen share a silver and blue N on a dark tile. The master is
  `assets/brand/nuvio-noir-icon.svg`. Run `tools/brand/render-icons.sh` to rebuild the icons and startup artwork.
  See the [artwork guide](docs/design/splash/README.md) for the other screens.
- Every public page carries the notice that Nuvio, Stremio, Dolby and LG are the names of their owners and that the
  project is independent and unofficial. No Nuvio, Stremio, Dolby or LG logos.
- Look: dark and cinematic, near-black surfaces (#121214), restrained colour, one cobalt accent family.
- Voice: plain and short. Privacy is stated directly: no analytics, nothing sent to the developer.

## Evidence on Hand

- Install, features and privacy: `README.md`. What's new: `assets/whatsnew.json`. Release notes: `docs/releases/`.
- Dolby Vision and Atmos: `docs/DOLBY.md` (on-TV procedure), `docs/C6-CAPABILITIES.md`,
  `docs/reviews/noir2-dolby-review-by-fable.md`.
- Research: `docs/research/nuvio-native-vs-noir2.md`, `docs/research/ecosystem-scan.md`. Plan: `docs/ROADMAP.md`.
- Nothing has been verified on the C6 yet. No testimonials, user counts or press exist; do not invent them.

## Product Principles

1. Picture and sound first: Dolby Vision with DD+ Atmos is the default, and the app says honestly what played.
2. Speed beats features. When a choice costs startup time, memory or focus-to-picture time, lean against it.
3. The remote does everything, from across the room. Pointers and touch are added, never required.
4. Never damage the user's other devices: sync writes only what the TV changed.
5. Nothing leaves the home network except what the user's accounts and addons need.

## Accessibility & Inclusion

- The base's 11 languages, including Arabic laid out right to left.
- Text and focus must read from across a room.
- Subtitles: six colours including softer ones, opacity from 100% down to 50%, and sync.
