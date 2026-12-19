# GitHub review after Noir 0.6.2

December 18, 2026

This review records observations about Noir 0.6.2. Noir already had seek previews, addon ordering, a Live TV picker and the option to wait for all addons before autoplay. The comparison covered [Noir 0.6.2](https://github.com/rrishi0309/nuvio-noir/releases/tag/v0.6.2), [39 Better Stremio changes](https://github.com/betterstremio/origin/compare/4cf1831b01df0d68e2e21bd1fca4e45868d5193b...6cbfba368939f260eb6c629451d2de64668c7b1b) including [3.3.5](https://github.com/betterstremio/origin/releases/tag/v3.3.5), and [Origin for webOS 1.2.1](https://github.com/stremio-origin/webos/releases/tag/v1.2.1). See the [0.6.3 release notes](../releases/0.6.3.md) for the changes that shipped.

## Why an Atmos search could come up empty

The 0.6.2 picker used one test for two questions. Does an addon list an Atmos track? Can the selected audio output play it? Until LG reported the output, even a DD+ Atmos file could fail that test. A TrueHD file that needed AC-3 conversion could disappear from an Atmos search altogether.

A list containing DD+, TrueHD and Atmos leaves the Atmos track ambiguous. AIOStreams can supply structured metadata and order the displayed audio tags by the viewer’s preferences. In 0.6.3, **Atmos in file** covers file-level evidence, while the ranking bonus uses the playback estimate. See the [AIOStreams metadata transformer](https://github.com/Viren070/AIOStreams/blob/da4347984501f7f32ce40e8e7ebaef008dcb1c54/packages/core/src/transformers/stremio.ts#L125-L142) and [audio tag formatter](https://github.com/Viren070/AIOStreams/blob/da4347984501f7f32ce40e8e7ebaef008dcb1c54/packages/core/src/formatters/base.ts#L610-L616).

## Subtitle fonts, episode timing and original audio in 0.6.2

1. **Subtitle fonts.** Noir 0.6.2 shipped FreeType 2.13.3 and HarfBuzz 10.4.0. Better Stremio updated both libraries to address problems with malformed fonts and also refreshed three other dependencies. See the [FreeType 2.14.3](https://github.com/betterstremio/origin/commit/c2851c58d7e1bc0cf1fd36a1cfd45a14a42eb54e), [HarfBuzz 15.2.0](https://github.com/betterstremio/origin/commit/fa591b6fcc18b61ef2e85df45df7c7a44a238b83) and [FriBidi, cJSON and WebP](https://github.com/betterstremio/origin/commit/a50e3685e0dc5e38622c719fedf6d24fc6a13a00) updates.
2. **Next Episode.** Without a credits marker, the player could offer the next episode 90 seconds early or reuse a previous episode’s longer credits. [Better Stremio capped estimates at 15 seconds](https://github.com/betterstremio/origin/commit/2a827519021222255e2ad8fb99bc4ab59c4a813b).
3. **Original audio language.** Noir’s lookup skipped Kitsu, MAL and custom IDs. [Better Stremio used an IMDb ID from the addon](https://github.com/betterstremio/origin/commit/74db8b665ef7fd33e701b7d171dfe5af9c1b4188) when available.

## Playback observations in 0.6.2

- Noir’s converter read container flags for Dolby Vision 8.1 signalling. The native webOS kit checked the video itself, which can catch mislabeled SDR or missing Dolby metadata. [Native webOS kit change](https://github.com/Native-Webos/webos-native-app-kit/commit/396fa254f7e44d97f3282348054cb8c18aef5208)
- Noir’s proxy closed the local connection after each converted segment. NuvioTVSmart 1.6.5 reused it for consecutive requests. [NuvioTVSmart connection reuse](https://github.com/NuvioMedia/NuvioTVSmart/commit/cfb3a72a2a14c6b51d0a6ea6f95fa10e0026bc89)
- Noir could download discarded torrent pieces again before playback needed them. Better Stremio changed its engine to wait until those pieces were requested. [Better Stremio engine patch](https://github.com/betterstremio/origin/commit/b3edc4010a393f36b1f3646c2f3b39c367927ff1)
