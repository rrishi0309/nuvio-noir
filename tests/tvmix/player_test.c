#include "../../src/screens/player.c"
#include "core/upnext.h"
#include <assert.h>

static unsigned scope = 7;
static int in_party, away, autoplay = 1, enabled = 1;
static cJSON *series, *anime, *meta;
static int order_reads;

unsigned store_scope_serial(void) { return scope; }
int partyapp_active(void) { return in_party; }
int app_away(void) { return away; }
const char *store_get(const char *key, const char *def) {
  if (!strcmp(key, "bingeWatch"))
    return autoplay ? "true" : "false";
  if (!strcmp(key, "enableNextVideo"))
    return enabled ? "true" : "false";
  return def;
}
cJSON *lib_get(const char *id) { return !strcmp(id, "series:1") ? series : anime; }
cJSON *sb_meta_cached(const char *type, const char *id) {
  (void)type;
  return !strcmp(id, "anime:1") ? meta : NULL;
}
const char *eporder_saved(const char *id) {
  order_reads++;
  return "";
}
EpisodeNext eporder_next(const char *id, const cJSON *videos, const char *vid, const cJSON **next) {
  return EPORDER_NEXT_ORIGINAL;
}
unsigned tmdb_episode_orders_revision(void) { return 0; }
int sb_video_unreleased(const cJSON *video) {
  time_t at;
  return sb_video_is_tba(video) || (sb_video_release_at(video, &at) && at > time(NULL));
}

int main(void) {
  series = cJSON_Parse("{\"type\":\"series\",\"name\":\"First Show\"}");
  anime = cJSON_Parse("{\"type\":\"anime\",\"name\":\"Other Show\",\"state\":{\"watchedEpisodes\":[\"anime:1:e2\"]}}");
  meta = cJSON_Parse("{\"videos\":[{\"id\":\"anime:1:e2\",\"episode\":2,\"name\":\"Episode title\"},"
                     "{\"id\":\"anime:1:future\",\"released\":\"2099-01-01\"}]}");
  assert(series && anime && meta);
  mix.queue = (TvMixQueue){
    .titles = { { "series", "series:1", TVMIX_SEQUENTIAL }, { "anime", "anime:1", TVMIX_SHUFFLE } },
    .entries = { { { "series:1:e1" }, 0 }, { { "anime:1:e2" }, 1 }, { { "anime:1:future" }, 1 } },
    .count = 3,
  };
  mix.scope = scope;
  strcpy(P.type, "series");
  strcpy(P.id, "series:1");
  strcpy(P.vid, "series:1:e1");
  assert(mix_current()->title == 0);
  assert(mix_owns_progress());
  assert(mix_start_pending()); /* Best is still choosing a source. */
  P.resolving = 1; /* Best has handed off to P2P or YouTube. */
  away = 1;
  assert(mix_start_pending() && mix_blocks_start());
  P.started = 1;
  P.resolving = 0;
  P.dts.deferUntil = 4;
  assert(mix_start_pending());
  P.dts.deferUntil = 0;
  P.autoNextAt = 5;
  assert(mix_start_pending());
  P.autoNextAt = 0;
  assert(!mix_start_pending()); /* Active playback still takes the normal pause and save path. */
  mix.queue.count = 0;
  P.started = 0;
  P.resolving = 1;
  assert(!mix_start_pending() && !mix_blocks_start()); /* Ordinary playback keeps its lifecycle behavior. */
  mix.queue.count = 3;
  P.resolving = 0;
  away = 0;
  assert(!mix_blocks_start());
  P.meta = cJSON_Parse("{\"name\":\"First Show\",\"videos\":[{\"id\":\"series:1:e1\",\"season\":1,\"episode\":1},"
                       "{\"id\":\"series:1:e2\",\"season\":1,\"episode\":2}]}");
  assert(P.meta);
  fill_from_meta();
  assert(P.next.has && !strcmp(P.next.vid, "anime:1:e2") && !strcmp(P.next.title, "Other Show"));
  assert(!strcmp(P.next.se, "E2") && !strcmp(P.next.ov, "Episode title"));
  assert(P.season == 1 && P.episode == 1 && !order_reads);
  int position = -1;
  assert(mix_upcoming(&position, 1) && position == 1);
  in_party = 1;
  mix_fill_next();
  assert(!P.next.has && !P.sim);
  in_party = 0;
  scope++;
  assert(!mix_owns_progress());
  assert(mix_blocks_start());
  assert(!mix_upcoming(NULL, 0));
  mix.scope = scope;
  mix.queue.count = 1;
  fill_from_meta();
  assert(!P.next.has && !P.sim && !order_reads); /* exhaustion never falls through to original series Next */
  mix.queue.count = 0;
  fill_from_meta();
  assert(P.next.has && !strcmp(P.next.vid, "series:1:e2") && order_reads == 1);
  mix.queue.count = 3;

  mix.at = 1;
  strcpy(P.type, "anime");
  strcpy(P.id, "anime:1");
  strcpy(P.vid, "anime:1:e2");
  assert(mix_current()->title == 1);
  assert(!mix_owns_progress());
  assert(!mix_upcoming(NULL, 1)); /* the refreshed future episode is skipped */
  cJSON_AddTrueToObject(anime, "removed");
  mix_fill_next();
  assert(!P.next.has && !P.sim);

  assert(next_autoplay_enabled());
  enabled = 0;
  assert(!next_autoplay_enabled());
  cJSON_Delete(P.meta);
  enabled = 1;
  autoplay = 0;
  assert(!next_autoplay_enabled());
  cJSON_Delete(meta);
  cJSON_Delete(anime);
  cJSON_Delete(series);
  puts("TV Mix player: cross-title Next, profile and party guards, progress and autoplay passed");
  return 0;
}
