# Remote diagnostics

Remote diagnostics shares playback status, recent scrubbed app logs, the
**This TV** report and Dolby Vision summaries with a watcher on your home
network. Playback status includes the app build, TV model and software
release, route, audio and video formats, position, and structured playback
error codes. Logs and the text reports scrub recognized URLs, file paths,
network addresses and credential fields. They can still contain viewing
context and other technical details from the app and TV.

The feed uses a private link over local HTTP and sends no data to a relay
or cloud service. A device with the link can read the feed from an allowed
private or link-local network address while sharing is on. Keep the link
and the watcher's saved files private.

## On the TV

1. Open **Settings › About › Remote diagnostics**. Choose **On for 2 hours**
   or **On for 8 hours**.
2. Read the full address on the TV or scan its QR code. Give the address only
   to the watcher on your home network.
3. Play your test clips. A relaunch during the same TV boot keeps the link
   until its original deadline if the saved timer is consistent. A reboot
   or clock rollback that would extend the timer ends the saved session.
   Choose **Turn off** in the same menu to stop sharing immediately.

## On the Mac

Connect the Mac to the same home network and run one of the following from
the checkout. Use the TV's full address in place of the example.

```bash
python3 tools/diag/watch.py 'http://TV:PORT/d/TOKEN/'
```

To keep the link out of shell history and Git, paste it on the first line
of a private file outside the checkout. The following command accepts the
paste on standard input. Press Return, then Control-D to save it.

```bash
(umask 077; cat > "$HOME/.nuvio-noir-diag-url")
python3 tools/diag/watch.py --url-file "$HOME/.nuvio-noir-diag-url"
```

Add `--once` for a single snapshot. The watcher writes `app.log`,
`status.jsonl`, `summary.md` and `tvreport.txt` under
`~/nuvio-noir-diag/YYYY-MM-DD_HHMM/`. A second run in the same minute uses
a numbered folder. The watcher rejects a symlinked output root and
reconnects while the same TV link remains valid. If the
TV's IP changes, reopen the TV menu for its current address. Press
Control-C to end recording.

## Dolby Vision and Atmos

Start the watcher before step 0 of [Dolby Vision and Atmos](DOLBY.md).
Watch the terminal for changes in the route, Atmos declaration, the TV's
immersive report, fallbacks and errors. Close playback after each test so
the app writes its `[dv] summary` to the log. Keep `summary.md` with the
TV and speaker observations recorded in the Dolby guide.
