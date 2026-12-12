# Nuvio account sync

Each Nuvio profile has its own local copy. Noir pulls the profile list and PIN locks, addons, the Home catalog order, and the profile's saved TMDB credential. The TV verifies PINs with Nuvio. Add profiles in the Nuvio app on your phone.
Both official clients save the whole profile list, so Noir leaves that write to the phone.
[NuvioTV profile sync](https://github.com/NuvioMedia/NuvioTV/blob/c18ef0c6ea924409bbf91758072fd715185c06fc/app/src/main/java/com/nuvio/tv/core/sync/ProfileSyncService.kt#L70-L89) · [NuvioMobile profile repository](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/profiles/ProfileRepository.kt#L201-L221)

At launch Noir checks profile locks before opening Home, even with Ask profile off. A locked profile requires its PIN.
If the lookup fails, use Up to retry in the chooser or select a kept profile to enter its PIN. PIN verification needs
a connection to Nuvio. The last known locks survive a restart. A PIN verified for a profile stays valid during that
account session. If a fresh check finds a PIN on the active profile and it still needs verification, Noir closes
playback and returns to the chooser.

Signing out on the TV revokes only its own Nuvio session. Going Back from the sign-in profile chooser uses
the same local sign-out. If the TV token has expired, the TV still clears its local credentials.

Noir uses a TMDB key from Nuvio only while that profile is open. The key stays in memory. A saved SHA-256
digest lets Noir skip another validation request when the profile supplies the same key again. Signing out,
changing profiles or services, or locking the profile drops the imported key and cancels any pending check.
A successful sync with no TMDB key also drops it. A failed sync leaves the current key in place. Keys entered
in Settings take priority and stay on the TV. Choosing to stop using the Nuvio key prevents automatic import.

## Shared data

Noir pulls each profile's saved library, watch progress and watched marks before sending TV edits.
It remembers the keys it has seen on the server, including confirmed TV writes, and keeps that history per profile.
A pending TV edit can go up if its key is still present or if the title or episode is new to the server as far as
the TV knows. When a complete pull omits a key the TV has seen, the phone's removal wins. Noir discards the TV
edit and clears the matching saved title, resume position or watched mark locally. A save, replay or watched mark
made after that deletion was applied is a new edit. The TV also keeps an acknowledged removal separate from
a later TV re-add. Progress and watched edits use the episode's identity, so clearing one episode does not clear the others. Progress retains the server key and the
season and episode numbers separately from the playback ID. Noir uses episode metadata for a new provider video.
If it cannot establish a series video's episode coordinates, it keeps that position on the TV.
[NuvioMobile progress identity](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/watchprogress/WatchProgressIdentity.kt#L6-L53)

Noir gets a cursor before the first snapshot and replays changes after that cursor. Later syncs resume from the
last applied cursor for each collection. A delete event can catch a phone removal that occurred while the
snapshot was coming down. The official NuvioMobile adapters define the cursor and delta calls.
[Library adapter, lines 38–66](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/library/sync/SupabaseLibrarySyncAdapter.kt#L38-L66) · [Progress adapter, lines 22–56](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/watching/sync/SupabaseProgressSyncAdapter.kt#L22-L56) · [Watched adapter, lines 22–53](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/watching/sync/SupabaseWatchedSyncAdapter.kt#L22-L53)

A failed initial snapshot stops the sync. Incomplete delta history holds writes for its collection. If Noir reaches
its delta page budget, it saves the cursor it reached and schedules another pull. Library snapshots use up to ten
pages of 500 rows and watched snapshots use up to ten pages of 900. Their writes wait for a complete snapshot.

Progress starts with 200 rows. A full response triggers up to ten ordered pages of 200 rows. With a complete delta
and a still-truncated snapshot, Noir checks timestamps and sends newer TV edits for exact matches. It also applies
explicit progress deletes from the delta. Other absences stay pending until a complete read establishes which keys
are missing. Progress paging depends on the server honoring the range requests. Older builds tracked library
and watched keys only.

After a title leaves Library, new playback on the phone can put it back in Continue Watching. The TV looks for
a newer, positive position on a different video or at a different offset. This leaves the title out of Library,
preserves the profile's Continue Watching dismissal rules and sends no edit to Nuvio.

Only explicit TV edits go up. A TV removal needs a matching server row. For progress and watched marks,
an equal or newer server timestamp wins. A phone library re-addition takes precedence over an older TV removal.
Writes are per item in batches of 50 progress rows or 500 library and watched rows. Only the active profile
can send a batch. Noir clears the sent edits after acknowledgement and starts with a fresh pull after a failure.
It sends each batch to one endpoint.

The RPCs take no conditional-write argument. Changes made after the final read and before the TV's write
still depend on the server's conflict handling.
