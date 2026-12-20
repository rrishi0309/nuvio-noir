# What other Nuvio apps do well

December 19, 2026

## Changes in 0.7.0

Here’s where the ideas came from and how they work on a TV remote.

1. **Remember which releases play well.** [Nuvio One](https://www.reddit.com/r/NuvioForks/comments/1yeml3u/android_tv_android_windows_nuvio_one_120beta5_is/) lets viewers favour or avoid particular release groups. Noir saves up to eight choices per profile under **Sources → Release groups**. A group preference breaks a tie between comparable files. Avoided releases stay in the list.
2. **Pick something that fits the evening.** [Nuvio ReSeq’s FlickPick](https://www.reddit.com/r/NuvioForks/comments/1y2h1hw/android_tv_nuvio_reseq_10_rc3_is_out_flickpick/) draws from unwatched films. [Nuvio One’s December 19 update](https://www.reddit.com/r/NuvioForks/comments/1yodrxa/android_tv_android_windows_nuvio_one_120beta6/) adds a time limit and another roll. Pick for tonight checks the runtime before recommending an unwatched movie from My List. If a film has no runtime, Noir skips it.
3. **Mix several series.** Noir can already shuffle one show. [ReSeq](https://www.reddit.com/r/NuvioForks/comments/1ya3gz6/android_tv_android_fire_tv_nuvio_reseq_tv_rc6/) and [Nuvio Arc](https://github.com/ysosrs123/NuvioTV-Fork/blob/main/docs/FEATURES.md) let you combine shows. TV Mix can shuffle watched sitcoms while keeping a new series in order. It queues up to 60 episodes from 12 shows.
4. **Find a film for two people.** [Arc’s Scout](https://github.com/ysosrs123/NuvioTV-Fork/blob/main/docs/FEATURES.md) can match several viewers. Noir matches a genre for each guest who opts in on this TV. The suggestion always comes from the active viewer’s list. PIN-protected profiles stay out.
5. **Fix tricky episode orders.** [ReSeq](https://github.com/abbaskip/Nuvio-ReSeq) supports alternate TVDB orders. Noir uses dates from the addon or episode groups from TMDB. The order can change while each episode keeps its ID and watch progress.

[Nuviofy’s two-line poster titles](https://www.reddit.com/r/NuvioForks/comments/1ymgenh/android_tv_nuviofy_215_interface_redesigned/) inspired a second line for long names in Search.

## Sources and Live TV

**Sources** now has a Clear filters action inspired by Nuvio One. It clears the current addon, resolution, cache, audio, edition and format filters together. It leaves the sort order, saved language rules and current playback alone. The addon catalogue filter sheet also offers A–Z for loaded movies, shows and channels.

**Live TV** uses the [Stremio programme guide format](https://github.com/Stremio/stremio-addon-sdk/blob/master/docs/epg.md). [PenguPlay’s developer](https://www.reddit.com/r/nuvioaddons/comments/1yaknzv/penguplay_huge_update_livetv_rework_autostream/) describes support for it. Noir checks the installed addon’s manifest for `behaviorHints.epgProvider` and the catalogue’s `date` option. This works with other addons that advertise the same capabilities. Noir neither installs an addon nor imports a raw playlist.

Yellow lists the addon’s channel catalogues alongside its categories. This makes sports easy to find even when the addon treats each sport as a separate catalogue. Blue on a channel shelf opens the current and next programmes or a plain channel list. The guide requests UTC dates and displays start times using the TV clock. A missing schedule leaves the channel playable. The player asks for the channel ID even when the guide assigns a separate ID to each programme. [Nuvio Legacy](https://www.reddit.com/r/NuvioForks/comments/1wyq79e/android_tv_fire_tv_webos_tizen_nuvio_legacy_20/) uses a dedicated Guide key. Noir keeps the existing Blue shortcut so the same controls work on remotes without one.

## What to check on LG

- With a configured guide addon, choose a category with Yellow. Open Blue from a channel partway down the shelf. Check the selected channel, local time and next programme across a change of show.
- Sort the list A–Z, tune a channel and press CH+ twice. Back should return to the last channel in that order. Hold OK and choose a source manually.
- Try a channel without programme data and one with an expiring link. Check time to first picture, embedded captions and recovery after a stalled start.
- In a movie’s Sources, combine an edition, format and resolution. Clear filters during playback. The film should continue uninterrupted.
