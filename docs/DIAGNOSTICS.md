# Remote diagnostics

With Remote diagnostics, you can share playback status, recent app logs,
the **This TV** report and Dolby Vision summaries with a watcher on your
home network. Playback status includes the app build, TV model and software
release, route, audio and video formats, position and structured playback
error codes.

The app redacts recognized URLs, file paths, network addresses and
credential fields in logs and text reports. The logs and reports can
still reveal what you were watching and technical details about the app
and TV.

The watcher connects directly to the app over local HTTP. No data goes to
a relay or cloud service. While sharing is on, any device with the TV's
link can read the feed from an allowed private or link-local network
address. The Mac preview serves its link only on the same Mac. Keep the
link and the watcher's saved files private.

## On the TV

1. Open **Settings › About › Remote diagnostics**. Choose **On for 2 hours**
   or **On for 8 hours**.
2. Read the full address on the TV or scan its QR code. Give the address only
   to the watcher on your home network.
3. Play your test clips. Choose **Turn off** in the same menu to stop
   sharing immediately.

If you reopen the app without rebooting the TV, the link keeps its original
expiry time as long as the saved timer is consistent. The saved session ends
if you reboot the TV or set the clock back far enough to extend the timer.

## On the Mac

For a TV test, connect the Mac to the same home network as the TV. For a
Mac preview test, open **Settings › About › Remote diagnostics** in the
preview and choose **On for 2 hours** or **On for 8 hours**. Use the
loopback address shown in the preview.

From the checkout, create a private file for the link. When the second
command waits for input, paste the full link and press Return. The terminal
keeps the pasted link hidden.

```bash
diag_url_file="$(mktemp "$HOME/.nuvio-noir-diag-url.XXXXXX")"
bash -c 'IFS= read -rs diag_url && printf "%s\n" "$diag_url" > "$1"' bash "$diag_url_file"
python3 tools/diag/watch.py --live --url-file "$diag_url_file"
```

`--live` displays every scrubbed line the app serves, including the
retained backlog. Leave it off to see only connection and playback changes
in the terminal. Playback changes include the selected audio codec and
the last HTTP status on a failed converter read when available. Add `--once` to read
the available backlog and exit. The watcher saves `app.log`,
`status.jsonl`, `summary.md` and `tvreport.txt` as data becomes available under
`~/nuvio-noir-diag/YYYY-MM-DD_HHMM/`. A second run in the same minute uses
a numbered folder. The watcher rejects a symlinked output root.

If the app restarts, leave the watcher running. It resumes from the
last saved log sequence while the same link is active. The app can
restore the link after a relaunch within the original sharing window on the
same boot and with the same app data directory. If the feed returns a
lower log sequence after a restart, the watcher reports the reset and
reads from the new sequence.
The app rotates older log lines, so start the watcher before testing.
The watcher can collect logs while the app prepares its first status.

If the link expires or the TV's address changes, check **Remote
diagnostics** for the current link and restart the watcher with it. When
you finish, press Control-C, choose **Turn off** in the app and delete
the temporary link file with `rm "$diag_url_file"`.

## Reading playback failures

Look for `[streams] reply` to see how long each addon took and how many
results it returned. A successful listing means the addon supplied links.
The player still has to open one of them.

A 302 redirects the request. If `[hproxy] redirect` or `[dts] range`
shows 302 alongside curl 7 or 28, the next connection failed or timed
out. A later 206 means the server answered a range request. A proxy
retry keeps the original range and starts only before the final response.
The app omits redirect destinations from these logs.

For Live TV, look for `[video] error` and `[player] failure`. The former
shows the media error code and a category when available. If the latter
shows `probe=skipped`, Noir did not make a separate HTTP request to
diagnose the failure. In that case `probeHTTP=0` says nothing about
the server’s response.

## Search on LG

If the keyboard fails to open, go to **Settings → About → Share logs**
after trying Search. Look for `[ime]` lines. They record keyboard events
without the words you typed or dictated.

- `waiting for focus` means the TV has yet to give Noir keyboard focus.
- `requested` means Noir asked LG to show the keyboard. `panel active`
  confirms it appeared. A brief `panel hidden` can occur during dictation.
- `ignored opening OK` means a second OK or Return arrived as the keyboard
  opened. `retry after early hide` or `retry after early focus loss` means
  Noir asked LG to restore the keyboard. Look for `panel active` afterward.
- A timeout names the missing step, either focus or the panel. If the
  system keyboard is unavailable, Noir shows its own keys. Press Yellow
  to switch keyboards manually.

## Following a title from Search to playback

Start at the time you opened the title. The same movie can appear several
times in a session, so keep the lines on either side of the problem.

- `[catalog]` shows the HTTP status and reply size. Compare `rows` with
  `usable` to see how many entries Noir could display.
- `[guide]` counts channels and those with programme data (`withShows`).
  Day `+0` and `+1` refer to today and tomorrow in UTC. The guide displays
  programme times in the TV's local time.
- `[streams]` distinguishes addons that returned no files from failures.
  Timeouts count as failures. `received` covers the current request, which
  may be a retry of just one addon. `retained` counts provider results after
  limits, before filtering and removing duplicates. `displayed` counts rows
  in the picker and can include a pinned Best or Resume row.
- `[best]` shows how long selection took. `waitAll` is the setting and
  `complete` tells you whether the lookup finished before selection.
  `need` estimates the required bitrate. Audio tiers 0 and 1 mean the
  preferred and fallback languages. Tier 2 covers English, multilingual or
  unlabelled audio, 3 means another language and −1 means unranked.
- `[episodes]` shows whether Next is waiting for an episode order, picked
  an episode, reached the end or fell back to the original order.

`fileAtmos` counts files with an Atmos label or track. `predictedAtmos`
and `predictedDV` reflect the information available in Sources. Check
`[playback]`, `[dv]` and `[sound]` for what the player and TV reported.
For an interrupted stream, keep the range errors and the segment's
`cuts` count alongside the seek and stall timings.

## Reading a playback report

For a one-off report, use **Settings → About → Share logs**. The report keeps the latest catalogue, Sources and Best results separately for movies, shows and Live TV, plus the latest guide and episode order checks. It also keeps up to 48 playback events and the latest interface timing sample. The usual 400 app lines follow. Timestamps use UTC.

- **Sound.** Look for `[sound]` before and after switching speakers. A new revision clears the previous Atmos result. If LG only reports `tv_speaker`, the log can’t tell which physical speakers were active. A missing immersive report means the TV hasn’t confirmed the format.
- **Track changes.** `[sound] LG change` records new details about the same track, including the codec, channel count and Atmos status. LG sometimes sends these details separately when playback starts. A position of `-1` means the TV hasn’t reported a playback time yet. These events can’t tell whether the speakers went silent.
- **Switching languages.** On webOS, `[sound] manual` records the selected file track, its language, codec, channel count and matching LG index. Indices start at zero. `native=-1` means Noir could not match that track to an LG entry. Check the nearby `[sound] candidate` lines and whether the player tried copying the file track. For a native switch, `[sound] LG request` with `sent=1` means the request went out. Look for the matching index in `[sound] LG report` to confirm which track the TV reported.
- **Startup and seeking.** First picture time includes source selection. A seek is confirmed when the player’s clock reaches the requested place within tolerance. A ten-second timeout means the clock never confirmed in time. These numbers cannot tell you when sound reached a speaker.
- **Buffering.** `[playback]` counts interruptions after playback begins. Startup, pauses and seeking are excluded. The first `ahead` value is what the player has buffered. On converted streams, `converter input` shows the recent download rate, the estimated rate the file needs and how much data is waiting for the converter. Stats for nerds shows the same figures. A read wait in `[dts] input` can occur while the TV still has plenty to play.
- **App timing.** `appTickGap` means at least 250 ms passed between two player updates while the TV reported playback. Noir logs at most one gap every 45 seconds. Compare `position` in seconds with the time you heard the sound cut out. The TV can keep playing during a gap, and an audio cutout can happen with zero recorded stalls.
- **Nuvio sync.** `nuvioSync=deferred` means a local change is waiting to sync. `nuvioPull=deferred` means the periodic library check can wait. When you pause or leave the player, one sync can cover both requests.
- **Dolby Digital Plus on webOS 5.6.x.** `checking DD+ 5.1 compatibility` means the original is still playing. Look for `[dts] track=` with `input=EAC3 output=AC3` to confirm a switch. `keeping Direct` means the check stopped before switching. `returning to Direct` means the TV tried the converted stream and went back to the original.
- **Rendering.** `[frame]` shows the 99th percentile and maximum time for interface work, plus the slowest screen. GPU times are sampled only when supported. They measure the interface. Starfish frame counts appear separately when firmware supplies them.

The watcher also writes these measurements to `summary.md` when available. A source number groups events from one playback attempt without including the file URL.

## Dolby Vision and Atmos

Start the watcher before step 0 of [Dolby Vision and Atmos](DOLBY.md).
Watch the terminal for changes in the route, Atmos declaration, the TV's
immersive report, fallbacks and errors. Close playback after each test so
the app writes its `[dv] summary` to the log. Keep `summary.md` with the
notes you took about the TV and speakers during the Dolby tests.
