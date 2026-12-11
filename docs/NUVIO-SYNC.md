# Nuvio account sync

Each Nuvio profile has its own local copy. Noir pulls the profile list and PIN locks, addons, the Home catalog order, and the profile's saved TMDB credential. The TV can create a profile and verifies its PIN with Nuvio.

The profile's saved library, playback progress, and watched marks sync in both directions. Noir pulls before it writes.

## Saved library

- Saving or removing a title on the TV records that edit with the title. A local row from an older build can still be displayed. A new TV save or removal is needed to send an edit for it.
- Writes use `sync_push_library_items` and `sync_delete_library_items` in batches of at most 500. A deletion names the exact content ID and type and requires a corresponding TV removal. A newer phone re-addition seen on the pull wins.
- The TV infers phone removals only from a complete pull. On a capped pull it holds additions whose keys were absent. A failed write leaves the edits pending for a fresh pull, and an acknowledged batch only clears the edits that it sent.
- NuvioTV and NuvioMobile use the per-item RPCs. NuvioTVSmart still sends a full list through `sync_push_library`.
