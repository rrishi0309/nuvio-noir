# Nuvio account sync

Each Nuvio profile has its own local copy. Noir pulls the profile list and PIN locks, addons, the Home catalog order, and the profile's saved TMDB credential. The TV verifies PINs with Nuvio. Add profiles in the Nuvio app on your phone.
Both official clients save the whole profile list, so Noir leaves that write to the phone.
[NuvioTV profile sync](https://github.com/NuvioMedia/NuvioTV/blob/c18ef0c6ea924409bbf91758072fd715185c06fc/app/src/main/java/com/nuvio/tv/core/sync/ProfileSyncService.kt#L70-L89) · [NuvioMobile profile repository](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/profiles/ProfileRepository.kt#L201-L221)

Signing out on the TV revokes only its own Nuvio session. Going Back from the sign-in profile chooser uses
the same local sign-out. If the TV token has expired, the TV still clears its local credentials.

## Shared data

Noir pulls each profile's saved library, watch progress and watched marks before sending TV edits.
It remembers the keys it has seen on the server, including confirmed TV writes, and keeps that history per profile.
A pending TV edit can go up if its key is still present or if the title or episode is new to the server as far as
the TV knows. When a complete pull omits a key the TV has seen, the phone's removal wins. Noir discards the TV
edit and clears the matching saved title, resume position or watched mark locally. Progress and watched edits use
the episode's identity, so clearing one episode does not clear the others. Progress retains the server key and the
season and episode numbers separately from the playback ID. Noir uses episode metadata for a new provider video.
If it cannot establish a series video's episode coordinates, it keeps that position on the TV.
[NuvioMobile progress identity](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/watchprogress/WatchProgressIdentity.kt#L6-L53)

Noir gets a cursor before the first snapshot and replays changes after that cursor. Later syncs resume from the
last applied cursor for each collection. A delete event can catch a phone removal that occurred while the
snapshot was coming down. The official NuvioMobile adapters define the cursor and delta calls.
[Library adapter, lines 38–66](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/library/sync/SupabaseLibrarySyncAdapter.kt#L38-L66) · [Progress adapter, lines 22–56](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/watching/sync/SupabaseProgressSyncAdapter.kt#L22-L56) · [Watched adapter, lines 22–53](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/watching/sync/SupabaseWatchedSyncAdapter.kt#L22-L53)

A failed snapshot stops the sync. A capped snapshot or an incomplete delta pull holds writes for that collection. When the event history spans
more than a sync can read, Noir saves the keys and cursor it reached and continues on the next sync.
The progress snapshot is capped at 200 rows. Library snapshots use pages of 500 and watched snapshots use pages
of 900, with up to ten pages each. Snapshots from older builds only tracked library and watched keys.

Only explicit TV edits go up. A TV removal needs a matching server row. For progress and watched marks,
an equal or newer server timestamp wins. A phone library re-addition takes precedence over an older TV removal.
Writes are per item in batches of 50 progress rows or 500 library and watched rows. Only the active profile
can send a batch. Noir clears the sent edits after acknowledgement and starts with a fresh pull after a failure.
It sends each batch to one endpoint.

The RPCs take no conditional-write argument. Changes made after the final read and before the TV's write
still depend on the server's conflict handling.
