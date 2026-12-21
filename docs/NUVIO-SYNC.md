# Nuvio account sync

Noir keeps a local copy of each Nuvio profile on the TV. It fetches the profile list and PIN locks, addons,
the Home catalog order and the profile's saved TMDB credential from Nuvio.

Add profiles in the Nuvio app on your phone. Both official clients save the whole profile list at once,
so Noir leaves that job to the phone.
[NuvioTV profile sync](https://github.com/NuvioMedia/NuvioTV/blob/c18ef0c6ea924409bbf91758072fd715185c06fc/app/src/main/java/com/nuvio/tv/core/sync/ProfileSyncService.kt#L70-L89) · [NuvioMobile profile repository](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/profiles/ProfileRepository.kt#L201-L221)

At launch, Noir checks profile locks before opening Home, even with Ask profile off. It remembers the last
known locks across restarts. If the check fails, press Up in the chooser to retry or select a saved profile
to enter its PIN.

To open a locked profile, the TV needs a connection to Nuvio to verify the PIN. Once verified, the PIN stays
valid for that profile during the account session. If a later check finds that the active profile needs PIN
verification, Noir stops playback and returns to the chooser.

Signing out on the TV revokes only the TV's Nuvio session. Pressing Back in the profile chooser during
sign-in also signs you out on the TV. The TV clears its local credentials even if its token has expired.

TMDB keys you enter in Settings take priority and stay on the TV. Noir uses the TMDB key from a Nuvio
profile only while that profile is open. It keeps the key in memory and saves a SHA-256 digest so it can
skip another validation request when the profile supplies the same key again. If you choose to stop using
the Nuvio key, Noir stops importing it automatically.

When you sign out, change profiles or services, or lock the profile, Noir clears the imported key and
cancels any pending check. A successful sync with no TMDB key also clears it. A failed sync leaves the
current key in place.

## Shared data

Before sending TV edits, Noir fetches the profile's saved library, watch progress and watched marks.
For each profile, it remembers which keys it has seen on the server, including keys from confirmed TV writes.
Noir can send a pending edit if the key is still present or if the TV has never seen the title or episode
on the server.

If a complete download omits a key the TV has seen before, Noir treats it as a removal on the phone.
It discards the pending TV edit and clears the matching saved title, resume position or watched mark on the TV.
Once the TV has applied that removal, saving the title, replaying it or marking it watched counts as a new edit.
If you add the item back on the TV, Noir keeps that edit separate from the acknowledged removal.

Noir tracks progress and watched marks by episode, so clearing one episode leaves the others alone.
For progress, it stores the server key and the season and episode numbers separately from the playback ID.
When a provider supplies a new video, Noir uses its episode metadata. If it can't identify the season and
episode of a series video, it keeps the resume position on the TV.
[NuvioMobile progress identity](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/watchprogress/WatchProgressIdentity.kt#L6-L53)

Before downloading the first snapshot, Noir gets a cursor that marks its place in the server's change history.
It then replays changes since that cursor, so it can catch a deletion you made on the phone during the download.
Later syncs resume from the last cursor Noir applied for each collection. The official NuvioMobile adapters
define the cursor and delta calls.
[Library adapter, lines 38–66](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/library/sync/SupabaseLibrarySyncAdapter.kt#L38-L66) · [Progress adapter, lines 22–56](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/watching/sync/SupabaseProgressSyncAdapter.kt#L22-L56) · [Watched adapter, lines 22–53](https://github.com/NuvioMedia/NuvioMobile/blob/d0241f2b5651b0dfd00f497f03a7faa158ba72ca/composeApp/src/commonMain/kotlin/com/nuvio/app/features/watching/sync/SupabaseWatchedSyncAdapter.kt#L22-L53)

A failed initial snapshot stops the sync. If the change history (delta) is incomplete for a collection,
Noir waits to send edits for that collection. When it reaches the page limit for changes, it saves the current
cursor and schedules another pull. Library snapshots use up to ten pages of 500 rows and watched snapshots use
up to ten pages of 900. For both collections, Noir waits for a complete snapshot before sending edits.

Progress starts with 200 rows. A full response triggers up to ten ordered pages of 200 rows.
Paging depends on the server honoring the range requests. If the snapshot is still incomplete but Noir has
the full delta, it compares timestamps and sends newer TV edits for exact matches. It also applies explicit
progress deletions from the delta. For other missing keys, Noir waits for a complete read to confirm they're
gone. Older builds tracked library and watched keys only.

After you remove a title from Library, playing it again on your phone can put it back in Continue Watching.
The TV looks for a newer position greater than zero, either on a different video or at a different offset.
The title stays out of Library, the profile's Continue Watching dismissal rules still apply and the TV sends
no edit to Nuvio.

My List shows titles you played or marked watched but never saved under In progress and Watched. It only reads what
the TV already keeps for them, so opening My List sends nothing. Remove from history hides the title on this TV for
the current profile. Its watched marks and position stay where they are, on the TV and in Nuvio. A sync never brings
it back: it returns when you play it, mark it watched or save it on this TV.

Starting in 0.5.0, saved titles also carry `status` and `status_updated_at` (milliseconds). Movies can be
Plan to Watch, Completed or Dropped. Series and anime can also be Watching or On Hold.
Playback can update a saved title’s status. For example, a series can move to Watching when you start
an episode. A later save during the finale’s credits keeps a completed series marked Completed.
The TV compares the time of the status change separately from the playback position.
[Library status support in NuvioTVSmart 1.6.2](https://github.com/NuvioMedia/NuvioTVSmart/releases/tag/1.6.2)

Home pins, row changes, remote shortcuts, saved scenes and episode guide settings stay on this TV.
Collections saved here before 0.5.0 stay with the profile using them when you update.

To send a removal, Noir needs a matching server row. For progress and watched
marks, the server's version wins if its timestamp is equal to or newer than the TV's. If you add a title back
to Library on your phone, that change takes precedence over an older removal on the TV.

Only the active profile can send a batch. Noir writes individual items in batches of 50 progress rows or
500 library and watched rows. It sends each batch to one endpoint and clears the sent edits once the server
acknowledges them. After a failure, Noir starts with a fresh pull.

The RPCs take no conditional-write argument. If a change happens between the TV's final read and its write,
the server decides how to handle the conflict.
