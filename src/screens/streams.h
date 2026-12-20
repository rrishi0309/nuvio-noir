/* The same source list appears over a title and over TV playback. */
#ifndef SB_STREAMS_H
#define SB_STREAMS_H
#include "core/stremio.h"
typedef void (*StreamPick)(const Stream *stream, const char *vid);
void streams_in_video(const char *type, const char *id, const char *vid, const char *title, const char *episode,
                      const Stream *playing, StreamPick pick);
int streams_over_video(void);
void streams_empty_note(const char *text); /* after streams_show: the words instead of "No streams found." */
void streams_show(const char *type, const char *id, const char *vid, const char *title, const char *epLabel);
void streams_close(int instant);
int streams_open(void);
void streams_addon_health(void); /* Settings overlay, current session only */
const char *streams_title_badges(const char *type, const char *vid);
void streams_invalidate_cache(void); /* the next streams_show asks the addons again */
/* Retry a failed Live TV source from the same fresh, completed listing. */
int streams_live_alternative(const char *id, const char *vid, const char *failed, Stream *out);
#endif
