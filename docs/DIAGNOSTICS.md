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

The watcher connects directly to the TV over local HTTP. No data goes to
a relay or cloud service. While sharing is on, any device with the link
can read the feed from an allowed private or link-local network address.
Keep the link and the watcher's saved files private.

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

Connect the Mac to the same home network. From the checkout, run the watcher
with the TV's full address in place of the example.

```bash
python3 tools/diag/watch.py 'http://TV:PORT/d/TOKEN/'
```

To keep the link out of shell history and Git, use a private file outside
the checkout instead. Run the first command, paste the link on the first
line and press Return, then Control-D. Run the second command to start
the watcher.

```bash
(umask 077; cat > "$HOME/.nuvio-noir-diag-url")
python3 tools/diag/watch.py --url-file "$HOME/.nuvio-noir-diag-url"
```

Add `--once` for a single snapshot. The watcher writes `app.log`,
`status.jsonl`, `summary.md` and `tvreport.txt` under
`~/nuvio-noir-diag/YYYY-MM-DD_HHMM/`. A second run in the same minute uses
a numbered folder. The watcher rejects a symlinked output root.

If the connection drops, the watcher reconnects while the same TV link
remains valid. If the TV's IP changes, reopen the TV menu for its current
address. Press Control-C to end recording.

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
- **Startup and seeking.** First picture time includes source selection. A seek is confirmed when the player’s clock reaches the requested place within tolerance. A ten-second timeout means the clock never confirmed in time. These numbers cannot tell you when sound reached a speaker.
- **Buffering.** `[playback]` counts interruptions after playback begins. Startup, pauses and seeking are excluded. The first `ahead` value is what the player has buffered. On converted streams, `converter input` shows the recent download rate, the estimated rate the file needs and how much data is waiting for the converter. Stats for nerds shows the same figures. A read wait in `[dts] input` can occur while the TV still has plenty to play.
- **Rendering.** `[frame]` shows the 99th percentile and maximum time for interface work, plus the slowest screen. GPU times are sampled only when supported. They measure the interface. Starfish frame counts appear separately when firmware supplies them.

The watcher also writes these measurements to `summary.md` when available. A source number groups events from one playback attempt without including the file URL.

## Dolby Vision and Atmos

Start the watcher before step 0 of [Dolby Vision and Atmos](DOLBY.md).
Watch the terminal for changes in the route, Atmos declaration, the TV's
immersive report, fallbacks and errors. Close playback after each test so
the app writes its `[dv] summary` to the log. Keep `summary.md` with the
notes you took about the TV and speakers during the Dolby tests.
