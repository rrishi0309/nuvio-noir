# Nuvio account sync

Each Nuvio profile has its own local copy. Noir pulls the profile list and PIN locks, addons, the Home catalog order, and the profile's saved TMDB credential. The TV verifies PINs with Nuvio. Add profiles in the Nuvio app on your phone.
Both official clients save the whole profile list, so Noir leaves that write to the phone.
[NuvioTV profile sync](https://github.com/NuvioMedia/NuvioTV/blob/c18ef0c6ea924409bbf91758072fd715185c06fc/app/src/main/java/com/nuvio/tv/core/sync/ProfileSyncService.kt#L70-L89) · [NuvioMobile profile repository](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/profiles/ProfileRepository.kt#L201-L221)

Signing out on the TV revokes only its own Nuvio session. Going Back from the sign-in profile chooser uses
the same local sign-out. If the TV token has expired, the TV still clears its local credentials.

The profile's saved library, playback progress, and watched marks sync in both directions. Noir pulls before it writes.

## Saved library

- Saving or removing a title on the TV records that edit with the title. A local row from an older build can still be displayed. A new TV save or removal is needed to send an edit for it.
- Writes use `sync_push_library_items` and `sync_delete_library_items` in batches of at most 500. A deletion names the exact content ID and type and requires a corresponding TV removal. A newer phone re-addition seen on the pull wins.
- The TV infers phone removals only from a complete pull. On a capped pull it holds additions whose keys were absent. A failed write leaves the edits pending for a fresh pull, and an acknowledged batch only clears the edits that it sent.
- NuvioTV and NuvioMobile use the per-item RPCs. NuvioTVSmart still sends a full list through `sync_push_library`.

## Watch progress

- The TV records position changes from local playback and sends just those rows to `sync_push_watch_progress`. It uses the server's key when the pull supplied one for the same movie or episode. A position cleared on the TV can delete the matching, older server row through `sync_delete_watch_progress`. Both writes carry the profile and origin client ID.
- A remote row at least as new as the TV edit wins. The TV compares timestamps with millisecond precision.
- Each request writes at most 50 rows. Each snapshot requests up to 200 rows. If a snapshot hits the limit, a second bounded pull checks for positions newer than the pending TV edits before allowing an unseen key to be upserted. Deletes always require an observed key.
- The official clients leave the progress snapshot and bulk write limits unspecified. Noir uses Android TV's 200-item recent-history size for the snapshot and the third-party client's 50-row write size.
- The published RPC calls carry no conditional write parameter. A newer change visible on the pull is protected. An edit to the same key after that pull depends on the server's own conflict handling.

## Watched marks

- Explicit TV mark and unmark actions record an edit per movie or episode. Noir writes only those keys through `sync_push_watched_items` and `sync_delete_watched_items`. A mark with an equal or newer timestamp from the phone wins.
- Watched snapshots use the official clients' 900-row pages. Absence on a capped pull cannot clear local marks or trigger an upsert. Noir sends at most 500 watched edits per request. The official watched RPC callers do not specify a batch limit.
- Only the active Nuvio profile sends queued writes. Batches wait for acknowledgement. After a write failure, the next attempt starts with fresh pulls. No write retries automatically against the fallback endpoint after a transport error.
