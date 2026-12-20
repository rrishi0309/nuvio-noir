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
#endif
