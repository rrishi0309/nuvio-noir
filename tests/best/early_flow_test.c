/* Exercise the real autoplay callbacks with a controlled clock and speed measurement. */
#include "../../src/core/best.c"
#include <assert.h>

static double now;
static char speed[32];
static int calls;
static unsigned frame;
static cJSON *settings;
static const char *streamType = "both";
static int waitAll, firstMode;
static const char *editionId;
static const char *releaseGroups;
static struct {
  StreamPartCb part;
  StreamDoneCb done;
  void *ud;
} lookup;

double app_now(void) {
  return now;
}
unsigned app_frame(void) {
  return frame;
}
static void tick(void) {
  frame++;
  best_tick();
}
const char *T(const char *en) {
  return en;
}
const char *T1(const char *en, const char *k, const char *v) {
  (void)k;
  (void)v;
  return en;
}
const char *store_get(const char *key, const char *fallback) {
  if (!strcmp(key, BEST_GROUP_KEY) && releaseGroups)
    return releaseGroups;
  if (!strcmp(key, "prefEdition") && editionId)
    return editionId;
  if (!strcmp(key, "autoBestWaitAll") && waitAll)
    return "true";
  if (!strcmp(key, "autoBestMode") && firstMode)
    return "first";
  if (!strcmp(key, "netMbps"))
    return speed;
  if (!strcmp(key, "prefStreamType"))
    return streamType;
  return fallback;
}
void store_set(const char *key, const char *value) {
  if (!strcmp(key, "netMbps"))
    snprintf(speed, sizeof speed, "%s", value);
}
cJSON *store_node(const char *key) {
  return cJSON_GetObjectItemCaseSensitive(settings, key);
}
int store_set_node(const char *key, cJSON *value) {
  if (!settings)
    settings = cJSON_CreateObject();
  cJSON_DeleteItemFromObjectCaseSensitive(settings, key);
  return cJSON_AddItemToObject(settings, key, value);
}
void store_remove(const char *key) {
  cJSON_DeleteItemFromObjectCaseSensitive(settings, key);
}
void sb_stream_info(const Stream *s, char *out, size_t cap) {
  snprintf(out, cap, "%s %s", s->name, s->title);
}
int sb_stream_is_limit(const Stream *s) {
  (void)s;
  return 0;
}
static int p2pOk;
int p2p_available(void) {
  return p2pOk;
}
static unsigned languageVersion;
unsigned audiolang_version(void) { return languageVersion; }
void audiolang_langs(const char *type, const char *id, BestLangs *out) {
  (void)type;
  (void)id;
  memset(out, 0, sizeof *out);
  if (languageVersion) {
    strcpy(out->pri, "jpn");
    strcpy(out->fb, "eng");
  }
}
unsigned sb_streams_ex(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, StreamAnsCb ans,
                       void *ud) {
  (void)ans;
  assert((!strcmp(type, "movie") && !strcmp(vid, "title")) || (!strcmp(type, "tv") && !strcmp(vid, "channel")) ||
         (!strcmp(type, "series") && !strcmp(vid, "show:2:5")));
  lookup.part = part;
  lookup.done = done;
  lookup.ud = ud;
  return 1;
}
void sb_streams_warm_clear(void) {}
void sb_streams_cancel(unsigned tok) {
  (void)tok;
}
static const char *panelReply, *hdrReply, *modelReply;
static int panelLookups;
char *plat_luna_call(const char *uri, const char *payload, int timeoutMs) {
  (void)uri;
  (void)timeoutMs;
  assert(panelReply); /* Autoplay tests hold the probe and deliver the answer directly. */
  if (strstr(payload, "UHD"))
    return strdup(panelReply);
  return strdup(strstr(payload, "tv.model.*") ? modelReply : hdrReply);
}
int plat_panel_lines(void) {
  panelLookups++;
  return 2160;
}
const char *plat_device_name(void) {
  return "Fixture TV";
}
static char lastTitle[160], lastSum[192];
static int nothing; /* done(NULL, NULL): nothing suits */
static int listed; /* done(NULL, line): "Show the list" */
static void picked(const Stream *s, const BestRate *r, void *ud) {
  (void)ud;
  if (!s && !r) {
    nothing++;
    return;
  }
  if (!s) {
    assert(r && r->sum[0]);
    snprintf(lastSum, sizeof lastSum, "%s", r->sum);
    listed++;
    return;
  }
  assert(r && r->s == s);
  snprintf(lastSum, sizeof lastSum, "%s", r->sum);
  snprintf(lastTitle, sizeof lastTitle, "%.*s", (int)sizeof lastTitle - 1, s->title);
  calls++;
}
static void start(const char *mbps) {
  flow_end();
  memset(&F, 0, sizeof F);
  snprintf(speed, sizeof speed, "%s", mbps);
  now = calls = listed = nothing = 0;
  lastTitle[0] = lastSum[0] = 0;
  caps = (TvCaps){ .maxRes = 1080 };
  capsKnown = capsTrusted = 1;
  F.on = 1;
  F.tok = 1;
  F.dur = 100;
  F.durKnown = 1;
  F.cb = picked;
}
static void offer_as(const char *title, int gi) {
  StreamGroup g = { 0 };
  g.items = calloc(1, sizeof *g.items);
  assert(g.items);
  g.n = 1;
  snprintf(g.items->url, sizeof g.items->url, "https://example.test/stream%d", gi);
  snprintf(g.items->title, sizeof g.items->title, "%s", title);
  on_part(&g, gi, (void *)(uintptr_t)F.tok);
}
static void offer_p2p(const char *title, int gi) {
  StreamGroup g = { 0 };
  g.items = calloc(1, sizeof *g.items);
  assert(g.items);
  g.n = 1;
  g.items->p2p = 1;
  snprintf(g.items->url, sizeof g.items->url, "p2p://abcdef/%d", gi);
  snprintf(g.items->title, sizeof g.items->title, "%s", title);
  on_part(&g, gi, (void *)(uintptr_t)1);
}
static void offer(void) {
  offer_as("Movie 1080p WEB-DL 4 GB", 0);
}
static void want_lang(const char *pri, int list) {
  snprintf(F.langs.pri, sizeof F.langs.pri, "%s", pri);
  F.noLangList = list;
}
static void want_order(const char *rank, const char *l) {
  best_order_for(rank, l, &F.ord);
}
static int prefer_episode(const Stream *s) {
  if (strstr(s->title, "Season pack"))
    return strstr(s->title, "Other") ? 2 : 3;
  return strstr(s->title, "Same release") != NULL;
}

static void next_episode_flow(void) {
  for (int first = 0; first < 2; first++) {
    start("100");
    F.first = first;
    F.prefer = prefer_episode;
    want_lang("por", 0);
    offer_as("Season pack English 1080p WEB-DL 4 GB", 1);
    offer_as("Same release English 1080p WEB-DL 4 GB", 0);
    assert(!calls);
    offer_as("Portuguese 720p WEB-DL 2 GB", 2);
    on_done(3, (void *)(uintptr_t)1);
    assert(calls == 1 && strstr(lastTitle, "Portuguese"));

    start("100");
    F.first = first;
    F.prefer = prefer_episode;
    want_lang("por", 0);
    offer_as("Other Season pack Portuguese 1080p WEB-DL 4 GB", 0);
    assert(!calls);
    offer_as("Season pack Portuguese 720p WEB-DL 2 GB", 1);
    assert(calls == 1 && !strstr(lastTitle, "Other"));
  }
  start("100");
  F.prefer = prefer_episode;
  want_lang("por", 1);
  offer_as("Same release English 1080p WEB-DL 4 GB", 1);
  on_done(1, (void *)(uintptr_t)1);
  assert(!calls && listed == 1);

  start("100");
  F.prefer = prefer_episode;
  offer_as("Other Season pack 720p WEB-DL 2 GB", 0);
  assert(!calls);
  now = 12.2;
  tick();
  assert(calls == 1);

  start("100");
  F.prefer = prefer_episode;
  offer_as("Other 1080p WEB-DL 4 GB", 0);
  now = 2;
  tick();
  assert(calls == 0);

  offer_as("Same release 720p WEB-DL 2 GB", 1);
  assert(calls == 0);
  offer_as("Season pack 720p WEB-DL 2 GB", 2);
  assert(calls == 1 && strstr(lastTitle, "Season pack"));

  start("100");
  F.prefer = prefer_episode;
  offer_as("Other 1080p WEB-DL 4 GB", 0);
  offer_as("Same release 720p WEB-DL 2 GB", 1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && strstr(lastTitle, "Same release"));

  start("100");
  F.prefer = prefer_episode;
  F.first = 1;
  offer_as("Other 1080p WEB-DL 4 GB", 1);
  offer_as("First addon 720p WEB-DL 2 GB", 0);
  assert(calls == 0);
  now = 13;
  tick();
  assert(calls == 1 && strstr(lastTitle, "First addon"));

  start("100");
  p2pOk = 1;
  streamType = "debrid";
  F.prefer = prefer_episode;
  offer_p2p("Season pack 1080p WEB-DL 35 GB seeds: 200", 0);
  offer_as("Debrid 1080p WEB-DL 4 GB", 1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && strstr(lastTitle, "Debrid"));
  p2pOk = 0;
  streamType = "both";
}

static void wait_for_all_addons(void) {
  waitAll = 1;
  start("100");
  assert(best_choose("movie", "title", 100, NULL, picked, NULL));
  offer_as("First 720p WEB-DL 2 GB", 0);
  now = 13;
  tick();
  assert(!calls && !nothing);
  offer_as("Late 1080p WEB-DL 4 GB", 1);
  assert(!calls);
  lookup.done(2, lookup.ud);
  assert(calls == 1 && strstr(lastTitle, "Late"));

  start("100");
  firstMode = 1;
  assert(best_choose("movie", "title", 100, NULL, picked, NULL));
  offer();
  assert(!calls);
  now = 30.2;
  tick(); /* A silent addon cannot hold playback indefinitely. */
  assert(calls == 1);
  lookup.done(1, lookup.ud);
  assert(calls == 1);
  firstMode = 0;

  start("100");
  unsigned tok = best_choose_preferred("series", "show:2:5", 42, NULL, picked, NULL, prefer_episode);
  assert(tok);
  offer_as("Season pack 1080p WEB-DL 4 GB", 0);
  assert(!calls);
  best_choose_cancel(tok);
  lookup.done(1, lookup.ud);
  assert(!calls && !nothing);
  start("100");
  assert(best_choose_preferred("series", "show:2:5", 42, NULL, picked, NULL, prefer_episode));
  want_lang("eng", 0);
  offer_as("Season pack French 1080p WEB-DL 4 GB", 0);
  now = 14;
  tick();
  assert(!calls);
  offer_as("Same release English 1080p WEB-DL 2 GB", 1);
  assert(!calls);
  lookup.done(2, lookup.ud);
  assert(calls == 1 && strstr(lastTitle, "English"));
  waitAll = 0;
}

static void lookup_during_caps_probe(void) {
  start("100");
  capsKnown = 0;
  capsAsking = 1;
  memset(&lookup, 0, sizeof lookup);
  assert(best_choose("movie", "title", 100, NULL, picked, NULL));
  assert(lookup.part && F.waitingCaps);

  StreamGroup g = { .n = 1, .items = calloc(1, sizeof(Stream)) };
  assert(g.items);
  snprintf(g.items[0].title, sizeof g.items[0].title, "Debrid 1080p WEB-DL 4 GB");
  snprintf(g.items[0].url, sizeof g.items[0].url, "https://stream.example.test/film");
  lookup.part(&g, 0, lookup.ud);
  lookup.done(1, lookup.ud);
  assert(F.done && !calls);

  mail.caps = (TvCaps){ .maxRes = 1080 };
  mail.capsReady = 1;
  mail.confidence = CAPS_COMPLETE;
  mail.dtsCfg = -1;
  tick();
  assert(calls == 1 && strstr(lastTitle, "Debrid"));
  cJSON_Delete(settings);
  settings = NULL;
}

static void panel_caps(void) {
  unsetenv("SB_TVCAPS");
  store_set_node("tvCaps2", cJSON_Parse("{\"maxRes\":1080,\"dv\":true,\"dv5Hls\":true}"));
  best_learn("dts", 0);
  capsKnown = -1;
  assert(!best_caps()); /* Old probes accepted the string "false" as Dolby Vision support. */
  panelReply = "{\"UHD\":null}";
  hdrReply = "{\"configs\":{\"tv.model.supportHDR\":\"ON\",\"tv.model.supportDolbyVisionHDR\":\"false\"}}";
  modelReply = "{\"configs\":{\"tv.model.supportHDR\":false,\"tv.model.supportDolbyVisionHDR\":true}}";
  caps_worker(NULL);
  tick();
  assert(panelLookups == 1 && caps.maxRes == 2160 && caps.hdr && !caps.dv && !capsTrusted);
  capsKnown = -1;
  assert(!best_caps()); /* SDL fallback is session-only. */

  panelReply = "{\"UHD\":\"0\"}";
  hdrReply = "{\"returnValue\":false,\"configs\":{\"tv.model.supportHDR\":true}}";
  modelReply = "{\"configs\":{\"tv.model.supportHDR\":{},\"tv.model.supportDolbyVisionHDR\":\"off\"}}";
  caps_worker(NULL);
  tick();
  assert(panelLookups == 1 && caps.maxRes == 1080 && !caps.hdr && !caps.dv && capsTrusted);
  capsKnown = -1;
  assert(!best_caps()); /* A partial reply can guide early picks but must be retried next launch. */

  panelReply = "{\"UHD\":1}";
  hdrReply = "{\"configs\":{\"tv.model.supportDolbyVisionHDR\":\"0\"}}";
  modelReply = "{\"configs\":{\"tv.model.supportHDR\":\"1\",\"tv.model.supportDolbyVisionHDR\":true}}";
  caps_worker(NULL);
  tick();
  assert(panelLookups == 1 && caps.maxRes == 2160 && caps.hdr && !caps.dv);
  capsKnown = -1;
  assert(best_caps() && caps.maxRes == 2160 && caps.hdr && !caps.dv);
  assert(best_learned("dv5Hls") == 1 && best_learned("dts") == 0);

  cJSON_DeleteItemFromObjectCaseSensitive(store_node("tvCaps2"), "dv");
  capsKnown = -1;
  assert(!best_caps());
  panelReply = "{\"returnValue\":true,\"UHD\":true}";
  hdrReply = "{\"configs\":{\"tv.model.supportHDR\":true}}";
  modelReply = "{\"configs\":{\"tv.model.supportDolbyVisionHDR\":\"TRUE\"}}";
  caps_worker(NULL);
  tick();
  assert(panelLookups == 1 && caps.maxRes == 2160 && caps.hdr && caps.dv);
  panelReply = NULL;
  cJSON_Delete(settings);
  settings = NULL;
}
static void dolby_lessons(void) {
  best_fmp4_result(7, 0);
  assert(best_learned("dv81Fmp4") == -1);
  best_fmp4_result(7, 0);
  assert(best_learned("dv81Fmp4") == 0 && best_learned("dv5Fmp4") == -1);
  best_fmp4_result(5, 0);
  best_fmp4_result(5, 1);
  assert(best_learned("dv5Fmp4") == 1 && !store_node("dv5Fmp4RefusedAt"));
  best_learn("dv81Fmp4Atmos", 0);
  best_learn("dts", 0);
  best_reset_dolby_lessons();
  assert(best_learned("dv81Fmp4") == -1 && best_learned("dv5Fmp4") == -1);
  assert(best_learned("dv81Fmp4Atmos") == -1 && best_learned("dts") == 0);
  best_fmp4_result(5, 0);
  best_reset_dolby_lessons();
  best_fmp4_result(5, 0);
  assert(best_learned("dv5Fmp4") == -1);
  cJSON_Delete(settings);
  settings = NULL;
}

static void dolby_addon_flow(void) {
  for (int fast = 0; fast < 2; fast++) {
    start(fast ? "500" : "180");
    caps.maxRes = 2160;
    caps.hdr = caps.dv = 1;
    want_order("picture", "");
    offer_as("Film 2160p HEVC BluRay REMUX HDR10 DD+ 5.1 42 GB", 0);
    offer_as("Film 2160p HEVC BluRay REMUX HDR10 DD+ 5.1 72 GB", 1);
    on_done(2, (void *)(uintptr_t)1);
    assert(calls == 1 && strstr(lastTitle, fast ? "72 GB" : "42 GB"));
  }
  start("300");
  caps.maxRes = 2160;
  caps.hdr = caps.dv = 1;
  want_order("picture", "");
  want_lang("eng", 0);
  offer_as("⚡ [TB⚡] 4K\nFixture.2160p.DV.P7.BDRemux.TrueHD.Atmos.7.1\n💾 48 GB\n🌐 English", 0);
  now = 2;
  tick();
  assert(calls == 0);
  offer_as("⚡ [TB⚡] 4K\nFixture.2160p.WEB-DL.DDP5.1.Atmos.HDR10+.DV\n💾 18 GB\n🌐 English", 1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && strstr(lastTitle, "WEB-DL.DDP5.1.Atmos"));
}

static void edition_flow(void) {
  for (int late = 0; late < 2; late++) {
    start("100");
    editionId = "extended";
    assert(best_choose("movie", "title", 100, NULL, picked, NULL));
    assert(F.ord.edition == EDITION_EXTENDED);
    editionId = NULL; /* changing settings mid-request must not affect this pick */
    offer();
    now = 2;
    tick();
    assert(!calls);
    if (late) {
      offer_as("Movie Extended 1080p WEB-DL 4 GB", 1);
      tick();
      assert(calls == 1 && strstr(lastTitle, "Extended"));
    } else {
      now = 13;
      tick();
      assert(calls == 1 && !strstr(lastTitle, "Extended"));
    }
  }
}
static void live_channels(void) {
  for (int i = 0; i < 6; i++) {
    start("0");
    snprintf(F.type, sizeof F.type, "%s", i == 1 ? "movie" : "tv");
    F.durKnown = 0;
    F.waitAll = i == 2;
    F.noLangList = i == 3;
    strcpy(F.langs.pri, "eng");
    if (i == 4)
      offer_p2p("News 720p English", 0);
    else
      offer_as(i == 5 ? "News 720p French" : "News 720p", 0);
    now = BEST_EARLY_GRACE - .01;
    tick();
    assert(!calls);
    now += .02;
    tick();
    assert(calls == (i == 0) && !listed);
    flow_end();
  }
}

static void release_group_flow(void) {
  releaseGroups = "+PlayWEB,-FLUX";
  start("100");
  assert(best_choose("movie", "title", 100, NULL, picked, NULL));
  offer_as("Movie.2024.1080p.WEB-DL.x265-FLUX\n4 GB", 0);
  now = BEST_EARLY_GRACE + .1;
  tick();
  assert(!calls && F.on && F.rank.groupPref == -1);
  offer_as("Movie.2024.1080p.WEB-DL.x265-PlayWEB\n4 GB", 1);
  assert(calls == 1 && strstr(lastTitle, "PlayWEB") && strstr(lastSum, "Preferred release group"));

  start("100");
  assert(best_choose("tv", "channel", 0, NULL, picked, NULL));
  offer_as("Channel 1080p WEB-DL x265-FLUX", 0);
  now = BEST_EARLY_GRACE + .1;
  tick();
  assert(calls == 1 && strstr(lastTitle, "FLUX") && !strstr(lastSum, "release group"));
  releaseGroups = NULL;
}

int main(void) {
  panel_caps();
  /* A lookup can finish after the first ranking pass but before the final provider reply. */
  start("100");
  strcpy(F.type, "movie");
  want_order("lang", "");
  want_lang("eng", 0);
  offer_as("Movie English 720p WEB-DL 4 GB", 0);
  offer_as("Movie Japanese 720p WEB-DL 4 GB", 1);
  now = 2;
  tick();
  assert(!calls && F.ranked == 2 && F.winner == 0);
  languageVersion++;
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && strstr(lastTitle, "Japanese"));
  languageVersion = 0;
  live_channels();
  release_group_flow();
  edition_flow();
  dolby_lessons();
  dolby_addon_flow();
  next_episode_flow();
  wait_for_all_addons();
  lookup_during_caps_probe();
  start("0");
  offer();
  now = 2;
  tick();
  assert(calls == 0 && F.tGrace);
  mail.speedReady = mail.speedOk = 1;
  mail.mbps = 100;
  tick();
  assert(calls == 1 && !F.on);
  offer();
  on_ans(0, 2, 0, (void *)(uintptr_t)1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on && F.n == 0);

  start("100");
  offer();
  assert(calls == 0);
  now = 0.5;
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on);

  start("100");
  F.durKnown = 0;
  offer();
  now = 2;
  tick();
  assert(calls == 0 && F.on);
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on);

  /* "Show the list" (autoBestNoLang): the final reply has no stream in the wanted language -> done(NULL, line) */
  start("100");
  want_lang("por", 1);
  offer_as("Movie 1080p WEB-DL 4 GB English", 0);
  now = 2;
  tick();
  assert(calls == 0 && listed == 0 && F.on); /* (an early pick needs tier 0: none) */
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 0 && listed == 1 && !F.on && strstr(lastSum, "No stream in"));
  /* ...a stream in the language that cannot be played (a cam) does not count */
  start("100");
  want_lang("por", 1);
  offer_as("Movie 1080p WEB-DL 4 GB English", 0);
  offer_as("Movie HDCAM 4 GB Dublado Portuguese", 1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 0 && listed == 1);
  /* ...a late stream in the language: the normal pick stands, in that language even if the winner was another */
  start("100");
  want_lang("por", 1);
  offer_as("Movie 2160p WEB-DL 4 GB English", 0);
  offer_as("Movie 720p WEB-DL 4 GB Dublado Portuguese", 1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && listed == 0 && !F.on);
  /* the same winner in another language with the picture's rules (picture mode): a pick, not the list, as a Portuguese
     stream exists */
  start("100");
  want_lang("por", 1);
  want_order("picture", "");
  offer_as("Movie 2160p WEB-DL 4 GB English", 0);
  offer_as("Movie 720p WEB-DL 4 GB Dublado Portuguese", 1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && listed == 0);
  /* the setting off ("play"): the best of what there is */
  start("100");
  want_lang("por", 0);
  offer_as("Movie 1080p WEB-DL 4 GB English", 0);
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 1 && listed == 0);
  /* "First in the addon's list" is not affected by the list setting */
  start("100");
  F.first = 1;
  want_lang("por", 1);
  offer_as("Movie 1080p WEB-DL 4 GB English", 0);
  on_ans(0, 1, 0, (void *)(uintptr_t)1);
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 1 && listed == 0 && !strcmp(lastTitle, "Movie 1080p WEB-DL 4 GB English"));

  /* the addon criterion: a custom order never picks early; addon 1 (a perfect stream) came first, addon 0's stream
     (the one the order wants) comes later and must win */
  start("100");
  want_order("custom", "addon,res,lang,quality,size,direct");
  offer_as("Movie 1080p WEB-DL 4 GB Addon1", 1);
  now = 2;
  tick();
  assert(calls == 0 && F.on);
  offer_as("Movie 720p WEB-DL 4 GB Addon0", 0);
  now = 4;
  tick();
  assert(calls == 0 && F.on);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on && strstr(lastTitle, "Addon0"));
  /* the control: the language preset takes the same early pick */
  start("100");
  want_order("lang", "");
  offer_as("Movie 1080p WEB-DL 4 GB Addon1", 1);
  now = 2;
  tick();
  assert(calls == 1 && !F.on && strstr(lastTitle, "Addon1"));
  /* the preferences: a ceiling of 720 on a 1080 panel: the 1080p stream is out, the 720p one is an early pick */
  start("100");
  F.ord.res = 720;
  offer_as("Movie 1080p WEB-DL 4 GB", 0);
  now = 2;
  tick();
  assert(calls == 0 && F.on); /* (only a stream above the ceiling: nothing to pick yet) */
  offer_as("Movie 720p WEB-DL 2 GB", 1);
  now = 4;
  tick();
  assert(calls == 1 && !F.on && strstr(lastTitle, "720p"));
  /* ...and no ceiling: the 1080p one is the early pick */
  start("100");
  offer_as("Movie 720p WEB-DL 2 GB", 1);
  offer_as("Movie 1080p WEB-DL 4 GB", 0);
  now = 2;
  tick();
  assert(calls == 1 && !F.on && strstr(lastTitle, "1080p"));
  /* the headroom: a 50 GB 1080p remux over 100 min (68 Mbps) does not fit 100 Mbps at 2.5 times its bitrate, so it is
     no early pick (at 1.3 it was); a lighter one from a later addon is, and wins */
  start("100");
  offer_as("Movie 1080p BluRay REMUX 50 GB", 0);
  now = 2;
  tick();
  assert(calls == 0 && F.on);
  offer_as("Movie 1080p WEB-DL 8 GB", 1);
  now = 4;
  tick();
  assert(calls == 1 && !F.on && strstr(lastTitle, "8 GB"));
  /* an unticked source type is no early pick */
  start("100");
  F.ord.qmask = BEST_Q_BLURAY | BEST_Q_REMUX | BEST_Q_HDTV;
  offer_as("Movie 1080p WEB-DL 4 GB", 0);
  now = 2;
  tick();
  assert(calls == 0 && F.on);
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on); /* (the only stream still plays) */
  /* "Debrid only": a P2P stream is not played in best mode, and not in first mode either */
  p2pOk = 1;
  start("100");
  F.ord.stype = 1;
  offer_p2p("Movie 1080p WEB-DL 4 GB seeds: 200", 0);
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 0 && !F.on && nothing == 1);
  start("100");
  offer_p2p("Movie 1080p WEB-DL 4 GB seeds: 200", 0);
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on); /* (both: it plays) */
  start("100");
  F.first = 1;
  F.ord.stype = 1;
  offer_p2p("Movie 1080p WEB-DL 4 GB seeds: 200", 0);
  offer_as("Movie 720p WEB-DL 2 GB", 1);
  on_ans(0, 1, 0, (void *)(uintptr_t)1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on && strstr(lastTitle, "720p")); /* (the later addon, not the P2P one) */
  start("100");
  F.first = 1;
  offer_p2p("Movie 1080p WEB-DL 4 GB seeds: 200", 0);
  offer_as("Movie 720p WEB-DL 2 GB", 1);
  on_ans(0, 1, 0, (void *)(uintptr_t)1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && strstr(lastTitle, "1080p")); /* (both: the first in the list) */
  /* P2P preferred: never an early pick, and it wins on the full choice */
  start("100");
  F.ord.stype = 2;
  offer_as("Movie 1080p WEB-DL 4 GB", 0);
  now = 2;
  tick();
  assert(calls == 0 && F.on);
  offer_p2p("Movie 1080p WEB-DL 4 GB seeds: 200", 1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on && strstr(lastTitle, "seeds"));
  p2pOk = 0;
  puts("early autoplay flow passed");
}
