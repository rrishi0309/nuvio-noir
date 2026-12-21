/* Stremio EPG. Channel selection never waits for programme data. */
#include "core/tvguide.h"
#include "core/json.h"
#include "core/net.h"
#include "core/reltime.h"
#include "core/store.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UPCOMING 4
typedef struct {
  char id[sizeof(((Item *)0)->id)];
  TvShow shows[UPCOMING];
  unsigned days;
} Channel;
typedef struct {
  int skip, done;
} Day;
static struct {
  Channel *channels;
  int count, active;
  unsigned request, scope;
  time_t updated, now;
  Day days[2];
} guide;
static unsigned serial;

static void copy_title(char *out, size_t cap, const char *title) {
  size_t n = strlen(title);
  if (n >= cap) {
    n = cap - 1;
    while (n && ((unsigned char)title[n] & 0xc0) == 0x80)
      n--;
  }
  memcpy(out, title, n);
  out[n] = 0;
}
int tvguide_show(const cJSON *video, time_t now, TvShow *out) {
  const char *title = js_str(video, "title", js_str(video, "name", ""));
  if (!*title || !sb_parse_programme_time(js_str(video, "endTime", ""), &out->end) || out->end <= now ||
      !sb_parse_programme_time(js_str(video, "startTime", ""), &out->start) || out->end <= out->start)
    return 0;
  copy_title(out->title, sizeof out->title, title);
  return 1;
}
int tvguide_url(const char *path, const char *extra, time_t day, int skip, char *out, size_t cap) {
  char params[CATALOG_EXTRA_CAP], date[16], page[16], tail[CATALOG_EXTRA_CAP + 8];
  struct tm utc;
  snprintf(params, sizeof params, "%s", extra);
  snprintf(page, sizeof page, "%d", skip);
  if ((day && (!gmtime_r(&day, &utc) || !strftime(date, sizeof date, "%Y-%m-%d", &utc) ||
               !catalog_extra_replace(params, "date", date))) ||
      (skip && !catalog_extra_replace(params, "skip", page)))
    return 0;
  snprintf(tail, sizeof tail, "%s%s.json", *params ? "/" : "", params);
  addon_join(out, cap, path, tail);
  return 1;
}

/* Keep the current show and a few successors, even when the provider sends
   the day in reverse order or repeats a show crossing UTC midnight. */
static void collect(TvShow *shows, const cJSON *meta, time_t now) {
  const cJSON *v;
  TvShow show;
  cJSON_ArrayForEach(v, js_arr(meta, "videos")) {
    if (!tvguide_show(v, now, &show))
      continue;
    int i = 0;
    if (shows[0].end && shows[0].start <= now && show.start <= now) {
      if (show.start < shows[0].start)
        continue;
    } else {
      while (i < UPCOMING && shows[i].end && shows[i].start < show.start)
        i++;
      if (i == UPCOMING)
        continue;
      if (shows[i].start != show.start)
        memmove(&shows[i + 1], &shows[i], (UPCOMING - i - 1) * sizeof *shows);
    }
    shows[i] = show;
  }
}

static TvSchedule select_shows(const TvShow *shows, time_t now) {
  TvSchedule result = { 0 };
  for (int i = 0; i < UPCOMING && shows[i].end; i++) {
    if (shows[i].start > now) {
      result.next = shows[i];
      break;
    }
    if (shows[i].end > now)
      result.now = shows[i];
  }
  return result;
}

TvSchedule tvguide_meta(const cJSON *meta, time_t now) {
  TvShow shows[UPCOMING] = { 0 };
  collect(shows, meta, now);
  return select_shows(shows, now);
}

static Channel *lookup(const char *id) {
  for (int i = 0; i < guide.count; i++)
    if (!strcmp(guide.channels[i].id, id))
      return &guide.channels[i];
  return NULL;
}

TvSchedule tvguide_get(const char *channel, time_t now) {
  Channel *c = lookup(channel);
  return c ? select_shows(c->shows, now) : (TvSchedule){ 0 };
}

void tvguide_pause(void) {
  serial++;
  if (guide.request) {
    net_cancel(guide.request);
    guide.days[guide.active].done = 0; /* A non-paginated page was cancelled before it arrived. */
  }
  guide.request = 0;
}
void tvguide_reset(void) {
  tvguide_pause();
  free(guide.channels);
  memset(&guide, 0, sizeof guide);
}

static void received(int status, const unsigned char *body, size_t len, void *ud) {
  if ((unsigned)(uintptr_t)ud != serial)
    return;
  guide.request = 0;
  if (guide.scope != store_stream_scope()) {
    tvguide_reset();
    return;
  }
  cJSON *json = status == 200 && len && body ? net_json(body) : NULL;
  const cJSON *rows = js_arr(json, "metasDetailed"), *m;
  if (!rows)
    rows = js_arr(json, "metas");
  Day *day = &guide.days[guide.active];
  int added = 0, scheduled = 0, start = day->skip;
  cJSON_ArrayForEach(m, rows) {
    if (day->skip >= CATALOG_GRID_LIMIT)
      break;
    day->skip++;
    const char *id = js_str(m, "id", js_str(m, "_id", ""));
    if (!*id || strlen(id) >= sizeof guide.channels->id || strcmp(js_str(m, "type", "tv"), "tv"))
      continue;
    Channel *c = lookup(id);
    if (!c) {
      if (guide.count >= CATALOG_GRID_LIMIT)
        continue;
      c = &guide.channels[guide.count++];
      strcpy(c->id, id);
    }
    unsigned flag = 1u << guide.active;
    added += !(c->days & flag);
    c->days |= flag;
    collect(c->shows, m, guide.now);
    scheduled += !!c->shows[0].end;
  }
  /* A short page is legal. Stop when an addon ignores skip or returns no more channels. */
  if (!added || day->skip >= CATALOG_GRID_LIMIT)
    day->done = 1;
  fprintf(stderr, "[guide] day=+%d skip=%d http=%d bytes=%zu rows=%d added=%d withShows=%d done=%d\n",
          guide.active, start, status, len, day->skip - start, added, scheduled, day->done);
  net_json_free(json);
}

int tvguide_tick(const CatalogDef *def, const char *extra, int wanted, time_t now) {
  if (!def->epg || wanted <= 0 || now <= 0)
    return 0;
  unsigned scope = store_stream_scope();
  if (guide.scope != scope || guide.updated / 86400 != now / 86400 || now < guide.updated ||
      now - guide.updated >= 300) {
    tvguide_reset();
    guide.scope = scope;
    guide.updated = now;
    guide.channels = calloc(CATALOG_GRID_LIMIT, sizeof(Channel));
  }
  guide.now = now;
  if (!guide.channels || guide.request)
    return guide.request != 0;
  /* Ask for tomorrow only when the next programme might be across the UTC boundary. */
  for (int d = 0; d <= (now % 86400 >= 22 * 3600); d++) {
    Day *day = &guide.days[d];
    if (day->done || day->skip >= wanted)
      continue;
    char url[ADDON_URL_MAX + 256];
    if (!tvguide_url(def->path, extra, now + d * 86400, day->skip, url, sizeof url)) {
      day->done = 1;
      continue;
    }
    guide.active = d;
    guide.request = net_addon_get(url, 15000, 1, 4u * 1024 * 1024, received, (void *)(uintptr_t)++serial);
    if (!guide.request || !def->skip)
      day->done = 1;
    if (!guide.request)
      fprintf(stderr, "[guide] day=+%d skip=%d request unavailable\n", d, day->skip);
    return guide.request != 0;
  }
  return 0;
}
