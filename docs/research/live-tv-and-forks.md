# What other Nuvio apps do well

December 19, 2026

## Ideas for movie nights

These are proposals for Noir. The links go to the projects and the developers’ release posts.

1. **Remember which releases play well.** [Nuvio One](https://www.reddit.com/r/NuvioForks/comments/1yeml3u/android_tv_android_windows_nuvio_one_120beta5_is/) lets viewers favour or avoid particular release groups. In Noir, a long press on a source could save that choice for the current profile. Use it to break a tie between compatible files. A familiar group should never outweigh the selected language, a playable Atmos track or an explicit choice of cut. Keep every result available, and show the reason for a preference in the source details.
2. **Pick something that fits the evening.** [Nuvio ReSeq’s FlickPick](https://www.reddit.com/r/NuvioForks/comments/1y2h1hw/android_tv_nuvio_reseq_10_rc3_is_out_flickpick/) draws from unwatched films. [Nuvio One’s December 19 update](https://www.reddit.com/r/NuvioForks/comments/1yodrxa/android_tv_android_windows_nuvio_one_120beta6/) adds a time limit and another roll. Start with an unwatched title from My List that will finish before a chosen time. Show the finish time, Play and Pick another. If a film has no runtime, keep it out of a timed pick.
3. **Mix several series.** Noir can already shuffle one show. [ReSeq](https://www.reddit.com/r/NuvioForks/comments/1ya3gz6/android_tv_android_fire_tv_nuvio_reseq_tv_rc6/) and [Nuvio Arc](https://github.com/ysosrs123/NuvioTV-Fork/blob/main/docs/FEATURES.md) let you combine shows. A saved mix could shuffle watched sitcoms while keeping a new series in order, without repeating an episode until the queue runs out.
4. **Find a film for two people.** [Arc’s Scout](https://github.com/ysosrs123/NuvioTV-Fork/blob/main/docs/FEATURES.md) can match several viewers. Noir already builds mood rows and lets you dismiss recommendations. A shared pick could use each participating profile’s likes with permission, keep locked profiles out and show a short reason without exposing anyone’s history.
5. **Fix tricky episode orders.** [ReSeq](https://github.com/abbaskip/Nuvio-ReSeq) supports alternate TVDB orders. A series that aired out of sequence is a good test case. Changing the display order should preserve the watched flag, source and resume position of each actual episode, even for split or combined episodes.

[Nuviofy’s two-line poster titles](https://www.reddit.com/r/NuvioForks/comments/1ymgenh/android_tv_nuviofy_215_interface_redesigned/) are also worth trying on Search. Test long sequels and translations at TV distance before reducing the number of visible rows.

## Changes in this checkout

**Sources** now has a Clear filters action inspired by Nuvio One. It clears the current addon, resolution, cache, audio, edition and format filters together. It leaves the sort order, saved language rules and current playback alone. The addon catalogue filter sheet also offers A–Z for loaded movies, shows and channels.

**Live TV** uses the [Stremio programme guide format](https://github.com/Stremio/stremio-addon-sdk/blob/master/docs/epg.md). [PenguPlay’s developer](https://www.reddit.com/r/nuvioaddons/comments/1yaknzv/penguplay_huge_update_livetv_rework_autostream/) describes support for it. Noir checks the installed addon’s manifest for `behaviorHints.epgProvider` and the catalogue’s `date` option. This works with other addons that advertise the same capabilities. Noir neither installs an addon nor imports a raw playlist.

Blue on a channel shelf opens the current and next programmes or a plain channel list. The guide requests UTC dates and displays start times using the TV clock. A missing schedule leaves the channel playable. The player asks for the channel ID even when the guide assigns a separate ID to each programme. [Nuvio Legacy](https://www.reddit.com/r/NuvioForks/comments/1wyq79e/android_tv_fire_tv_webos_tizen_nuvio_legacy_20/) uses a dedicated Guide key. Noir keeps the existing Blue shortcut so the same controls work on remotes without one.

## What to check on LG

- With a configured guide addon, choose a category with Yellow. Open Blue from a channel partway down the shelf. Check the selected channel, local time and next programme across a change of show.
- Sort the list A–Z, tune a channel and press CH+ twice. Back should return to the last channel in that order. Hold OK and choose a source manually.
- Try a channel without programme data and one with an expiring link. Check time to first picture, embedded captions and recovery after a stalled start.
- In a movie’s Sources, combine an edition, format and resolution. Clear filters during playback. The film should continue uninterrupted.
