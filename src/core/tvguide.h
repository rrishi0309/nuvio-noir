#ifndef SB_TVGUIDE_H
#define SB_TVGUIDE_H
#include "core/stremio.h"
#include <time.h>

typedef struct {
  time_t start, end;
  char title[160];
} TvShow;
typedef struct {
  TvShow now, next;
} TvSchedule;

/* One visible TV catalogue. Reset on changing catalogue, filters or profile. */
void tvguide_reset(void);
void tvguide_pause(void);
int tvguide_tick(const CatalogDef *def, const char *extra, int wanted, time_t now);
TvSchedule tvguide_get(const char *channel, time_t now);
TvSchedule tvguide_meta(const cJSON *meta, time_t now);
/* One entry of a channel's "videos". 0 when it has ended, or has no title or usable times. */
int tvguide_show(const cJSON *video, time_t now, TvShow *out);
/* A catalogue page, with the UTC day a guide is asked for (0: no day). 0 when it does not fit. */
int tvguide_url(const char *path, const char *extra, time_t day, int skip, char *out, size_t cap);
#endif
