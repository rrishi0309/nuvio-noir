# Roadmap

Nuvio Noir is built on Better Stremio / Origin 3.1.0 for the LG C6 (webOS 26) with LG FlexConnect speakers. Sources
for this plan: [the Dolby review](reviews/noir2-dolby-review-by-fable.md),
[nuvio-native research](research/nuvio-native-vs-noir2.md) and [the ecosystem scan](research/ecosystem-scan.md).

## Done
- **0.2.0:**
  - the rebuild on Better Stremio;
  - Nuvio sign-in first;
  - the Dolby Vision + Atmos port, its review fixes, and the Sound system setting;
  - safer Nuvio sync and decorated-label folding;
  - local-only logs, This TV, no interface sounds and the new icon.
- **0.3.0 interface pass:**
  - Format badges, Best for this TV, and the sound and HDR setup summary.
  - Sources grouped by resolution, clearer audio and subtitle pickers.
  - Budgeted source and skip-time prefetch when opening a title or selecting an episode.
  - Playback format reports and a shortcut to diagnostics.
  - Per-profile library sync status and retry.
  - Configurable OLED idle dim and an updated launcher icon.

## Next: 0.2.1
- **Remote diagnostics**, off by default: a time-limited feed on the home network so a remote helper can watch a test
  session from a computer (`docs/DIAGNOSTICS.md`).

## Then: the C6 session (needs the owner)
1. Run the session in [DOLBY.md](DOLBY.md):
   - Direct file vs fMP4 on a profile 5 DD+ Atmos file;
   - each Atmos declaration setting;
   - seeking and sync.
2. Tune Auto from the results. Decide whether ATMOS must be declared, or whether the TV finds JOC by itself.
3. Measure frame timing and memory on Home and in the player.

## 0.3.0
- Read the panel's real HDR mode and the FlexConnect readback, and compare them with the badge (if an app may read them).
- Clear foreign Dolby Vision Level 5 offsets in the profile 7 conversion (dovi_tool's crop API).
- Read `tv.model.edidType` as a DTS hint; actual playback still wins.
- Minimal `requiredACG` declarations, tested in Developer Mode and through Homebrew Channel. LG makes them mandatory
  from March 2027.
- Magic Remote MR26 checks: pointer, wheel, Back, voice typing in the TV keyboard, and wake/resume.
- Nuvio profiles: rename, delete and avatar from the TV, following Nuvio's own TV app.
- Use the folded labels in the player's own label checks too.

## Keeping up with Better Stremio
- The `betterstremio` remote is read-only here. Merge its releases on a branch, keep our identity, privacy and
  Dolby changes, run CI, then merge.

## Later, only if needed
- A buffer-feed player that hands the TV's player elementary streams directly (as Kodi for webOS and nuvio-native
  do). Weeks of device work, and not needed on webOS 26.
