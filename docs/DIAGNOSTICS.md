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

## Dolby Vision and Atmos

Start the watcher before step 0 of [Dolby Vision and Atmos](DOLBY.md).
Watch the terminal for changes in the route, Atmos declaration, the TV's
immersive report, fallbacks and errors. Close playback after each test so
the app writes its `[dv] summary` to the log. Keep `summary.md` with the
notes you took about the TV and speakers during the Dolby tests.
