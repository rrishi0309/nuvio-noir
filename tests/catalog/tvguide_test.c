/* Drive the production schedule client with a simulated, delayed addon. */
#include "core/tvguide.h"
#include "core/net.h"
#include "core/reltime.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static char last[1024];
static NetCb reply;
static void *pending;
static unsigned scope = 1, calls, cancelled;
static int offline;
unsigned store_stream_scope(void) { return scope; }
void net_cancel(unsigned id) { cancelled = id; }
cJSON *net_json(const unsigned char *s) { return cJSON_Parse((const char *)s); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
unsigned net_addon_get(const char *url, int timeout, int bg, size_t limit, NetCb cb, void *ud) {
  assert(timeout == 15000 && bg && limit == 4u * 1024 * 1024);
  snprintf(last, sizeof last, "%s", url);
  reply = cb;
  pending = ud;
  calls++;
  return offline ? 0 : calls;
}
static void answer(const char *json) {
  reply(200, (const unsigned char *)json, strlen(json), pending);
}
static const char *today = "{\"metasDetailed\":[{\"id\":\"news\",\"type\":\"tv\",\"videos\":["
  "{\"title\":\"Broken\",\"startTime\":\"2026-12-19T23:58Z\",\"endTime\":\"2026-12-19T23:00Z\"},"
  "{\"title\":\"Weather\",\"startTime\":\"2026-12-19T23:55:00Z\",\"endTime\":\"2026-12-20T00:05:00Z\"},"
  "{\"title\":\"News\",\"startTime\":\"2026-12-19T16:30:00-07:00\",\"endTime\":\"2026-12-19T23:55:00Z\"},"
  "{\"title\":\"Last hour\",\"startTime\":\"2026-12-19T22:30:00Z\",\"endTime\":\"2026-12-19T23:30:00Z\"}]}]}";
static const char *tomorrow = "{\"metasDetailed\":[{\"id\":\"news\",\"videos\":["
  "{\"title\":\"Weather\",\"startTime\":\"2026-12-19T23:55:00Z\",\"endTime\":\"2026-12-20T00:05:00Z\"},"
  "{\"title\":\"Sports\",\"startTime\":\"2026-12-20T00:05:00Z\",\"endTime\":\"2026-12-20T01:00:00Z\"}]}]}";

int main(void) {
  time_t now;
  assert(sb_parse_release("2026-12-19T23:54:00.000Z", &now));
  time_t clock;
  assert(sb_parse_programme_time("2026-12-19T16:54:00.000-07:00", &clock) && clock == now);
  assert(sb_parse_programme_time("2026-12-20T01:54+0200", &clock) && clock == now);
  assert(sb_parse_programme_time("2026-12-19T23:54Z", &clock) && clock == now);
  assert(!sb_parse_programme_time("2026-02-29T23:54:00Z", &clock));
  assert(!sb_parse_programme_time("2026-12-19T22:114:00Z", &clock));
  assert(!sb_parse_programme_time("2026-12-19T23:54:99Z", &clock));
  assert(!sb_parse_programme_time("2026-12-19T23:54:00+01:", &clock));
  assert(!sb_parse_programme_time("2026-12-19T23:54:00Zanything", &clock));
  CatalogDef def = { .path = "https://fixture.invalid/catalog/tv/live?key=fixture", .type = "tv", .skip = 1 };
  const char *extra = "genre=A%20%26%20B";
  assert(!tvguide_tick(&def, extra, 2, now) && !calls);
  def.epg = 1;
  assert(tvguide_tick(&def, extra, 2, now));
  assert(!strcmp(last, "https://fixture.invalid/catalog/tv/live/genre=A%20%26%20B&date=2026-12-19.json?key=fixture"));
  assert(tvguide_tick(&def, extra, 2, now) && calls == 1);
  answer(today);
  TvSchedule g = tvguide_get("news", now);
  assert(!strcmp(g.now.title, "News") && !strcmp(g.next.title, "Weather"));
  assert(!tvguide_get("other", now).now.title[0]);
  assert(tvguide_tick(&def, extra, 2, now) && strstr(last, "date=2026-12-19&skip=1.json?key=fixture"));
  answer("{\"metasDetailed\":[{\"id\":\"other\"}]}");
  assert(tvguide_tick(&def, extra, 2, now) && strstr(last, "date=2026-12-20.json"));
  answer(tomorrow);
  assert(tvguide_tick(&def, extra, 2, now) && strstr(last, "date=2026-12-20&skip=1"));
  answer(tomorrow); /* ignored skip */
  assert(!tvguide_tick(&def, extra, 2, now));
  g = tvguide_get("news", now + 60);
  assert(!strcmp(g.now.title, "Weather") && !strcmp(g.next.title, "Sports"));
  assert(tvguide_tick(&def, extra, 3, now) && strstr(last, "skip=2"));
  answer("{\"metasDetailed\":[]}");
  assert(!tvguide_tick(&def, extra, 3, now));
  assert(tvguide_tick(&def, extra, 2, now + 360) && strstr(last, "date=2026-12-20.json"));
  tvguide_reset();
  assert(cancelled == calls);
  void *old = pending;
  def.skip = 0;
  assert(tvguide_tick(&def, "", 7, now - 36000));
  tvguide_pause();
  assert(cancelled == calls);
  assert(tvguide_tick(&def, "", 7, now - 36000) && calls == cancelled + 1);
  reply(200, (const unsigned char *)today, strlen(today), old);
  assert(!tvguide_get("news", now).now.title[0]);
  answer(today);
  assert(!tvguide_tick(&def, "", 7, now - 36000));
  assert(tvguide_get("news", now).now.title[0]);
  scope++;
  assert(tvguide_tick(&def, "", 7, now - 36000));
  assert(!tvguide_get("news", now).now.title[0]);
  scope++;
  answer(today);
  assert(!tvguide_get("news", now).now.title[0]);
  /* A late service failure or empty body leaves the channel list usable.
     Opening a different catalogue must discard the failed page. */
  for (int i = 0; i < 2; i++) {
    assert(tvguide_tick(&def, "", 7, now - 36000));
    reply(i ? 200 : 503, NULL, 0, pending);
    assert(!tvguide_tick(&def, "", 7, now - 35999) && !tvguide_get("news", now).now.title[0]);
    tvguide_reset();
  }
  offline = 1;
  unsigned before = calls;
  assert(!tvguide_tick(&def, "", 7, now - 36000));
  assert(!tvguide_tick(&def, "", 7, now - 35999) && calls == before + 1);
  tvguide_reset();
  puts("TV guide UTC days, paging, rollover, cancellation and profile isolation passed");
}
