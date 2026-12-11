# Remote diagnostics

Remote diagnostics shares playback status, recent scrubbed app logs, the
**This TV** report and Dolby Vision summaries with a watcher on your home
network. The feed omits stream and addon URLs, account names and emails,
auth and debrid tokens, IP addresses, device serial numbers and MAC
addresses. It uses a private link over local HTTP and sends no data to a
relay or cloud service. Anyone on the permitted local network who has the
link can read the feed while it is on.

## On the TV

1. Open **Settings › About › Remote diagnostics**. Choose **On for 2 hours**
   or **On for 8 hours**.
2. Read the full address on the TV or scan its QR code. Give the address only
   to the watcher on your home network.
3. Play your test clips. The app keeps the same link after a relaunch until
   the timer expires. Return to the same menu and choose **Turn off** to stop
   sharing immediately.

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
a numbered folder. The watcher reconnects after the app restarts. If the
TV's IP changes, reopen the TV menu for its current address. Press
Control-C to end recording.

## Dolby Vision and Atmos

Start the watcher before step 0 of [Dolby Vision and Atmos](DOLBY.md).
Watch the terminal for changes in the route, Atmos declaration, the TV's
immersive report, fallbacks and errors. Close playback after each test so
the app writes its `[dv] summary` to the log. Keep `summary.md` with the
TV and speaker observations recorded in the Dolby guide.
