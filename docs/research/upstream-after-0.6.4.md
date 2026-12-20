# Search and playback review after Noir 0.6.4

December 19, 2026

## What changed in Noir

Opening Search from the top bar or pressing Green while browsing now requests the LG keyboard immediately. A single press can arrive as both OK and Return. Noir ignores an extra submit during the first 250 milliseconds after the keyboard appears, unless the viewer has started typing.

If the panel disappears or loses focus within half a second of opening, Noir gives it 200 milliseconds to recover, then retries once. Pressing Back cancels the retry. [LG’s keyboard guide](https://webostv.developer.lge.com/develop/guides/virtual-keyboard) describes a brief interruption when voice input starts. Noir keeps the native text session open for up to eight seconds after the panel hides so dictated text can still arrive.

Four changes follow work by nesgarbo in [Better Stremio 3.3.8](https://github.com/betterstremio/origin/releases/tag/v3.3.8) and the same day’s Home update.

- [Refresh watched episodes](https://github.com/betterstremio/origin/pull/382) when the player closes over the series page.
- [Clear the paused picture](https://github.com/betterstremio/origin/pull/389) after eight idle seconds. Open menus and scrubbing keep their controls.
- [Keep the TV recommendation](https://github.com/betterstremio/origin/pull/381) above the original addon rows in All. Size, date and filtered views keep their own order.
- [Draw the hold-OK outline](https://github.com/betterstremio/origin/commit/499571470fbd9f2d80a3dad546a986b5ec1eb447) around the expanded Home card.

## What else changed upstream

[NuvioTVSmart 1.6.5](https://github.com/NuvioMedia/NuvioTVSmart/releases/tag/1.6.5) improved connection reuse and seeking during audio conversion. Noir has reused local segment connections since [0.6.3](../releases/0.6.3.md). Nuvio’s later [webOS layout fix](https://github.com/NuvioMedia/NuvioTVSmart/commit/999ae436726a3c47ea50618517c2db1cf6a674e4) scales CSS to the TV’s graphics plane. Noir measures its native drawing surface and maps pointer coordinates into that space.

[NuvioTV’s subtitle fix](https://github.com/NuvioMedia/NuvioTV/pull/5345) checks for misleading timing matches between different cuts. Noir already compares sequences of cues. A new [subtitle test](../../tests/dialogue/dialogue_test.c) pairs two languages with a missing scene and two timing changes. Noir found both changes and applied the right delay to all three sections.

[Stremio Web 6.3.2](https://github.com/Stremio/stremio-web/releases/tag/v6.3.2) improved text contrast on accent colours. [Nuviofy 2.1.6](https://github.com/jyan1992/nuviofy/releases/tag/v2.1.6) added its Opera layout and tightened autoplay checks. Noir already screens camera recordings in its quality ranking. Sample clips are worth testing separately because a title can contain the word “sample”.

## Checking a Magic Remote

The host tests simulate keyboard events. On an LG TV, open Search from Home, dictate a title if the microphone is available, then press Back and reopen the field. Check that the title survives. Try pointing at the keyboard over a poster and verify only the keyboard responds. Submit, wait for results, open a title and return. The same poster should still be selected. See [Search on LG](../DIAGNOSTICS.md#search-on-lg) for the keyboard log entries.
