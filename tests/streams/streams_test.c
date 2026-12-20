/* Exercise the production stream request machinery with a synthetic transport and store. */
#undef SB_BEST_PURE
#include "../../src/core/stremio.c"
#include <assert.h>

/* Run the TV sheet's key and pointer handlers without a display or a library. */
#define SB_STREAMS_TEST 1
static int converted;
static int observedLive, observedImmersive = -1;
static const char *observedHdr;
void player_source_playback(FmtFactsInput *in) {
  if (converted)
    fmtfacts_set_playback(in, FMT_ROUTE_LOCAL, 0, "HDR10", "AC3 5.1");
  else if (observedLive)
    fmtfacts_set_playback(in, FMT_ROUTE_DIRECT, observedImmersive, observedHdr, NULL);
}
static int watched;
#define lib_toggle_watched(it, videos) ((void)(it), watched++)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/screens/streams.c"
#pragma GCC diagnostic pop
#undef lib_toggle_watched

Screen *app_overlay;
unsigned anim_moves;
static int okDown;
void app_play(const Stream *s, const char *type, const char *id, const char *vid, int start) { abort(); }
void app_play_auto(const Stream *s, const char *type, const char *id, const char *vid, int start) { abort(); }
Uint32 SDL_GetTicks(void) { return 0; }
int app_rtl(void) { return 0; }
int app_ptr_hold(void) { return 0; }
int app_ok_down(void) { return okDown; }
float app_hold_k(double since) { return 0; }
void app_refresh_boards(void) {}
void app_occluder_drop(void) {}
void nudge_start(Nudge *n, int k) {}
void nudge_tick(Nudge *n, float dt) {}
void sglass_bake(SGlass *g, float x, float y, float w, float h) {}
void sglass_tick(SGlass *g, float dt) {}
void audiolang_prefetch(const char *type, const char *id) {}
static BestLangs wanted;
static int originalOrder;
static const char *skippedUrl;
int best_was_skipped(const Stream *s) { return skippedUrl && !strcmp(skippedUrl, s->url); }
int best_first_on(void) { return 0; }
static unsigned passthrough;
static int noAtmos;
static double measuredMbps;
int text_line_height(int px) { return px; }
float text_width(const char *s, int px, int weight, float tracking) { return strlen(s) * px / 2; }
int text_wrap_count(const char *s, float w, int lines, int px, int weight, float tracking) { return !!*s; }
const char *stream_cache_icon(const Stream *s) { return NULL; }
void audiolang_langs(const char *type, const char *id, BestLangs *out) { *out = wanted; }
unsigned audiolang_version(void) { return 0; }
void best_only_langs_sig(char sig[96]) { sig[0] = 0; }
int best_stream_hidden(const Stream *s) { return 0; }
const TvCaps *best_caps(void) {
  static const TvCaps panel = { .maxRes = 2160, .hdr = 1, .dv = 1 };
  return &panel;
}
double best_net_mbps(void) { return measuredMbps; }
int best_dur(const cJSON *meta, const char *type) { return 45; }
int best_runtime(const cJSON *meta) { return 45; }
FmtFactsInput fmtfacts_setup(int durMin, const char *audioLang) {
  return (FmtFactsInput){ .caps = best_caps(), .durMin = durMin, .pass = passthrough, .noAtmos = noAtmos,
                          .mbps = measuredMbps, .audioLang = audioLang, .immersive = -1 };
}

static cJSON *fixtureAddons;
static char releasePrefs[BEST_GROUP_PREF_CAP];
static double now;
static unsigned scope = 1, issued, promoted;
static int timedOut, allowP2p;
static struct {
  NetCb cb;
  void *ud;
  int timeout, bg, cancelled;
} wire[192];

double app_now(void) { return now; }
const char *nv_user_key(void) { return "fixture"; }
unsigned store_stream_scope(void) { return scope; }
static unsigned profileScope = 1;
unsigned store_scope_serial(void) { return profileScope; }
cJSON *store_node(const char *key) { return !strcmp(key, "addons") ? fixtureAddons : NULL; }
const char *store_get(const char *key, const char *fallback) {
  if (!strcmp(key, BEST_GROUP_KEY))
    return releasePrefs;
  if (originalOrder && !strcmp(key, "preserveAddonOrder"))
    return "true";
  return !allowP2p && !strcmp(key, "prefStreamType") ? "debrid" : fallback;
}
void store_set(const char *key, const char *value) {
  assert(!strcmp(key, BEST_GROUP_KEY));
  snprintf(releasePrefs, sizeof releasePrefs, "%s", value);
  BestOrder order;
  best_order_load(&order);
  best_groups_parse(&order.groups, releasePrefs);
  best_set_order(&order);
}
cJSON *store_branch(const char *key, int array) { return NULL; }
int store_set_node(const char *key, cJSON *node) { abort(); }
cJSON *anime_addons_merge(cJSON *a) { return a; }
int anime_addon_is_local(const cJSON *a) { return 0; }
const char *T(const char *s) { return s; }
const char *T1(const char *s, const char *key, const char *value) { return s; }
void bgt_addons_limited(int idx, const char *cause) {}
unsigned net_addon_get(const char *url, int timeout, int bg, size_t max, NetCb cb, void *ud) {
  assert(!url[0] || !strncmp(url, "https://fixture.invalid/", 24));
  assert(issued + 1 < sizeof wire / sizeof *wire);
  ++issued;
  wire[issued].cb = cb;
  wire[issued].ud = ud;
  wire[issued].timeout = timeout;
  wire[issued].bg = bg;
  return issued;
}
unsigned net_get_bg_max(const char *u, int t, size_t m, NetCb cb, void *ud) {
  return net_addon_get(u, t, 1, m, cb, ud);
}
unsigned net_get_bg(const char *u, int t, NetCb cb, void *ud) { return net_get_bg_max(u, t, 0, cb, ud); }
unsigned net_get_timeout(const char *u, int t, NetCb cb, void *ud) { return net_addon_get(u, t, 0, 0, cb, ud); }
unsigned net_file(const char *u, NetCb cb, void *ud) { return net_get_timeout(u, 0, cb, ud); }
static unsigned foregroundListings;
void net_promote_queued(unsigned id) {
  assert(wire[id].cb);
  if (wire[id].bg)
    promoted++;
  else
    foregroundListings++;
}
void net_cancel(unsigned id) { assert(wire[id].cb); wire[id].cancelled = 1; }
int net_addon_timed_out(void) { return timedOut; }
cJSON *net_json(const unsigned char *body) { return cJSON_Parse((const char *)body); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }

typedef struct { int parts, done, total; } Reader;
static void receive(StreamGroup *g, int idx, void *ud) {
  Reader *r = ud;
  StreamFormat f;
  assert(g->n == 1 && idx == 0);
  best_stream_format(&g->items[0], &f);
  assert(!strcmp(f.audio, "EAC3 5.1") && !strcmp(f.res, "1080p") && f.dvProfile == 8);
  assert(f.dvLevel == 6 && f.dvCompat == 1);
  assert(g->items[0].cache == STREAM_CACHE_PENDING);
  r->parts++;
  free(g->items);
}
static void done(int total, void *ud) {
  Reader *r = ud;
  r->total += total;
  r->done++;
}
static const char fixture[] = "{\"streams\":["
  "{\"url\":\"https://fixture.invalid/file\",\"name\":\"⚡ 4K TrueHD Atmos\",\"description\":\"DD+ Atmos\","
  "\"behaviorHints\":{\"filename\":\"Sample.2160p.DV.5.DD+.Atmos.mkv\",\"cached\":false,"
  "\"mediaInfo\":{\"video\":{\"codec\":\"dvhe.08.06\",\"dvCompatibilityId\":1,\"height\":1080},"
  "\"audioTracks\":[{\"codec\":\"TrueHD\",\"atmos\":true},{\"codec\":\"A_EAC3\",\"channels\":6,\"selected\":true}]}}},"
  "{\"url\":\"p2p://fixture/file\"}]}";
static void finish(unsigned id, int status, const char *body) {
  NetCb cb = wire[id].cb;
  assert(cb);
  cb(wire[id].cancelled ? -1 : status, (const unsigned char *)body, body ? strlen(body) : 0, wire[id].ud);
  wire[id].cb = NULL;
}
static unsigned request(Reader *r) { return sb_streams("series", "test:1:1", receive, done, r); }

static void retry_empty(void) {
  unsigned first = issued + 1;
  sb_streams_warm("series", "test:1:1");
  finish(first, 200, "{\"streams\":[]}");
  streams_show("series", "test", "test:1:1", "Title", "Episode");
  assert(issued == first + 1 && !wire[issued].timeout && !can_retry());
  finish(issued, 0, NULL); /* the empty prefetched answer */
  assert(can_retry());
  streams_empty_note("Not aired");
  key(K_OK);
  retry_act(0, S.rev);
  assert(!can_retry() && issued == first + 1);
  streams_empty_note(NULL);
  S.filter = 1;
  key(K_OK);
  assert(!can_retry() && issued == first + 1);
  S.filter = -1;
  ++scope;
  retry_act(0, S.rev);
  assert(!can_retry() && issued == first + 1);
  --scope;
  key(K_UP);
  key(K_OK);
  assert(watched == 1 && issued == first + 1);
  key(K_DOWN);
  int rev = S.rev;
  key(K_OK);
  assert(issued == first + 2 && !wire[issued].bg && wire[issued].timeout == 45000);
  assert(S.loading && S.request && !can_retry() && !S.holding && S.spA.v == 1 && !S.msgA.v);
  key(K_OK);
  retry_act(0, S.rev);
  assert(issued == first + 2);
  finish(issued, 200, "{\"streams\":[]}");
  assert(can_retry() && !S.request);
  retry_act(0, rev); /* release from the old frame */
  assert(issued == first + 2);
  key(K_UP);
  retry_focus(0, S.rev);
  assert(S.zone == 0);
  retry_act(0, S.rev);
  assert(issued == first + 3 && wire[issued].timeout == 45000);
  finish(issued, 200, fixture);
  assert(S.n && !S.loading && !S.request && !can_retry() && !S.holding);
  assert(!strcmp(S.vid, "test:1:1") && !strcmp(S.ep, "Episode"));

  /* Simulate the language filter in the pure scoring build. OK must reveal the saved source. */
  S.groups[1].tier[0] = BEST_TIER_HIDDEN;
  derive(1);
  count_redo();
  render_chips();
  rebuild();
  assert(all_hidden() && !can_retry());
  key(K_OK);
  assert(S.showAll && S.n && issued == first + 3);

  /* Retrying a different episode must leave the detail page's prefetch intact. */
  sb_streams_warm("series", "test:1:1");
  unsigned other = issued;
  streams_show("series", "test", "test:1:2", "Title", "Episode 2");
  finish(issued, 200, "{\"streams\":[]}");
  key(K_OK);
  assert(issued == other + 2 && S.request && S.loading && !wire[other].cancelled);
  streams_close(1);
  assert(wire[issued].cancelled && !can_retry());
  finish(issued, 200, fixture);
  assert(!S.n && !S.request && !S.loading);
  finish(other, 200, fixture);
  sb_streams_warm_clear();

  char longId[128];
  memset(longId, 'a', sizeof longId - 1);
  longId[sizeof longId - 1] = 0;
  streams_show("series", "test", longId, "Title", "Episode 3");
  finish(issued, 200, "{\"streams\":[]}");
  unsigned before = issued;
  key(K_OK);
  assert(!can_retry() && issued == before); /* never retry a different, truncated ID */
  streams_close(1);
}

static void stream_inputs(void) {
  Stream parsed;
  cJSON *fields = cJSON_Parse("{\"streamData\":{\"parsedFile\":{\"dvProfile\":8,\"dvLevel\":\"06\",\"dvCompatId\":0}}}");
  StreamFormat fmt;
  Stream dv = {0};
  addon_stream_labels(fields, &dv);
  best_stream_format(&dv, &fmt);
  assert(fmt.dvProfile == 8 && fmt.dvLevel == 6 && fmt.dvCompat == 0);
  cJSON_Delete(fields);
  fields = cJSON_Parse("{\"behaviorHints\":{\"video\":{\"dvProfile\":8,\"dvLevel\":\"6GB\",\"dvCompatId\":-1}}}");
  addon_stream_labels(fields, &dv);
  best_stream_format(&dv, &fmt);
  assert(fmt.dvProfile == 8 && !fmt.dvLevel && fmt.dvCompat == -1);
  cJSON_Delete(fields);
  /* AIOStreams' parsedFile lists file-wide tags in preference order. Their
     positions don't identify an Atmos track or its language. */
  fields = cJSON_Parse("{\"streamData\":{\"parsedFile\":{\"audioTags\":[\"DD+\",\"TrueHD\",\"Atmos\"],"
                       "\"audioChannels\":[\"5.1\",\"7.1\"]}},\"filename\":\"Film.DDP5.1.mkv\"}");
  Stream tags = { 0 };
  addon_stream_labels(fields, &tags);
  best_stream_format(&tags, &fmt);
  assert(fmt.fileAtmos && !strcmp(fmt.audio, "EAC3 5.1"));
  cJSON_AddItemToObject(fields, "behaviorHints", cJSON_Parse("{\"audio\":{\"codec\":\"DD+\",\"atmos\":false}}"));
  addon_stream_labels(fields, &tags);
  best_stream_format(&tags, &fmt);
  assert(!fmt.fileAtmos);
  cJSON_Delete(fields);
  fields = cJSON_Parse("{\"streamData\":{\"audio\":{\"atmos\":true,\"channels\":6}}}");
  addon_stream_labels(fields, &tags);
  best_stream_format(&tags, &fmt);
  assert(fmt.fileAtmos && !*fmt.audio);
  cJSON_Delete(fields);
  fields = cJSON_Parse("{\"behaviorHints\":{\"audio\":{\"codec\":\"AAC\",\"lang\":\"eng\"},"
                       "\"audioTracks\":[{\"codec\":\"DD+\",\"atmos\":true,\"lang\":\"eng\",\"channels\":2},"
                       "{\"codec\":\"DD+\",\"atmos\":true,\"lang\":\"eng\",\"channels\":6}]}}");
  addon_stream_labels(fields, &tags);
  best_stream_format(&tags, &fmt);
  assert(fmt.fileAtmos && !strcmp(fmt.audio, "EAC3 Atmos 5.1"));
  cJSON_Delete(fields);
  allowP2p = 1;
  cJSON *entry = cJSON_CreateObject();
  cJSON_AddStringToObject(entry, "infoHash", "not-a-hash");
  assert(!stream_parse(&parsed, entry, "Test", 0));
  cJSON_DeleteItemFromObject(entry, "infoHash");
  cJSON_AddStringToObject(entry, "infoHash", "0123456789abcdef0123456789abcdef01234567");
  cJSON *index = cJSON_AddNumberToObject(entry, "fileIdx", 1e15);
  assert(!stream_parse(&parsed, entry, "Test", 0));
  cJSON_SetNumberValue(index, 7);
  cJSON *trackers = cJSON_AddArrayToObject(entry, "sources");
  char oversized[701] = "tracker:";
  memset(oversized + 8, 'x', sizeof oversized - 9);
  cJSON_AddItemToArray(trackers, cJSON_CreateString(oversized));
  cJSON_AddItemToArray(trackers, cJSON_CreateString("tracker:https://fixture.invalid"));
  assert(stream_parse(&parsed, entry, "Test", 0));
  assert(!strcmp(parsed.url, "p2p://0123456789abcdef0123456789abcdef01234567/7?tr=https%3A%2F%2Ffixture.invalid"));
  cJSON_Delete(entry);
  allowP2p = 0;
}

static void picker_labels(void) {
  Stream title = { .title = "Film 2160p TrueHD Atmos", .url = "https://fixture.invalid/film.mkv" };
  FmtFactsInput setup = fmtfacts_setup(90, "eng");
  SourceLabel sound = { 0 };
  source_label(&sound, &title, &setup, 1);
  assert(sound.fileAtmos && !sound.atmos && !*format_tag(&sound));
  setup.pass = SOUND_PASS_TRUEHD;
  source_label(&sound, &title, &setup, 1);
  assert(!strcmp(format_tag(&sound), "File · Dolby Atmos"));
  setup.pass = 0;
  strcpy(title.title, "Film 2160p TrueHD Atmos / DD+ Atmos");
  source_label(&sound, &title, &setup, 0);
  assert(sound.atmos && strstr(sound.badges, "DD+ Atmos")); /* original companion */
  /* A later original DD+ Atmos track beats an AC-3 core in the same language. */
  cJSON *entry = cJSON_Parse("{\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"TrueHD\",\"atmos\":true,\"lang\":\"eng\"},"
      "{\"codec\":\"AC3\",\"lang\":\"eng\"},"
      "{\"codec\":\"EAC3\",\"profile\":\"JOC\",\"lang\":\"en\"}]}}");
  assert(entry);
  Stream multi = { .url = "https://fixture.invalid/multi.mkv" };
  addon_stream_labels(entry, &multi);
  source_label(&sound, &multi, &setup, 0);
  assert(sound.atmos && !sound.losesAtmos && strstr(sound.badges, "DD+ Atmos"));
  cJSON *last = cJSON_GetArrayItem(js_arr(js_obj(entry, "behaviorHints"), "audioTracks"), 2);
  cJSON_AddStringToObject(last, "title", "Director Commentary");
  addon_stream_labels(entry, &multi);
  source_label(&sound, &multi, &setup, 0);
  assert(!sound.atmos && !sound.losesAtmos);
  cJSON_DeleteItemFromObject(last, "title");
  cJSON_ReplaceItemInObject(last, "lang", cJSON_CreateString("fra"));
  addon_stream_labels(entry, &multi);
  source_label(&sound, &multi, &setup, 0);
  assert(!sound.atmos && !sound.losesAtmos);
  cJSON_Delete(entry);
  entry = cJSON_Parse("{\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"AAC\",\"channels\":2,\"lang\":\"eng\"},"
      "{\"codec\":\"EAC3\",\"title\":\"English Dolby Atmos\",\"channels\":6,\"lang\":\"en\"}]}}");
  addon_stream_labels(entry, &multi);
  source_label(&sound, &multi, &setup, 0);
  assert(sound.atmos && strstr(sound.badges, "DD+ Atmos 5.1"));
  last = cJSON_GetArrayItem(js_arr(js_obj(entry, "behaviorHints"), "audioTracks"), 1);
  cJSON_ReplaceItemInObject(last, "lang", cJSON_CreateString("fra"));
  addon_stream_labels(entry, &multi);
  source_label(&sound, &multi, &setup, 0);
  assert(sound.fileAtmos && !sound.atmos && !sound.losesAtmos);
  cJSON *record = cJSON_CreateObject();
  Stream saved;
  stream_to_saved(&multi, record);
  stream_from_saved(&saved, record);
  cJSON_Delete(record);
  source_label(&sound, &saved, &setup, 0);
  assert(sound.fileAtmos && !sound.atmos);
  cJSON_AddBoolToObject(last, "atmos", 0);
  addon_stream_labels(entry, &multi);
  source_label(&sound, &multi, &setup, 0);
  assert(!sound.fileAtmos && !sound.atmos);
  assert(sb_stream_refresh(&saved, &multi) && !saved.hasAtmosTrack);
  cJSON_DeleteItemFromObject(last, "atmos");
  cJSON_ReplaceItemInObject(last, "title", cJSON_CreateString("No Atmos"));
  addon_stream_labels(entry, &multi);
  assert(!multi.hasAtmosTrack);
  cJSON_ReplaceItemInObject(last, "title", cJSON_CreateString("Dolby Atmos"));
  cJSON_ReplaceItemInObject(last, "codec", cJSON_CreateString("AAC"));
  addon_stream_labels(entry, &multi);
  assert(!multi.hasAtmosTrack);
  cJSON_ReplaceItemInObject(last, "codec", cJSON_CreateString("EC-3"));
  cJSON_ReplaceItemInObject(last, "lang", cJSON_CreateString("eng"));
  addon_stream_labels(entry, &multi);
  source_label(&sound, &multi, &setup, 0);
  assert(sound.fileAtmos && sound.atmos);
  cJSON_Delete(entry);
  SourceLabel row = { .edition = EDITION_IMAX | EDITION_ENCORE, .badges = "Dolby Vision", .caption = "North" };
  row_prefixes(&row, 20261004);
  assert(!strcmp(row.badges, "IMAX · Encore · Dolby Vision"));
  assert(!strcmp(row.caption, "2026-10-04 · North"));
  row = (SourceLabel){ .edition = EDITION_EXTENDED };
  row_prefixes(&row, 20261201);
  assert(!strcmp(row.badges, "Extended") && !strcmp(row.caption, "2026-12-01"));

  /* An accent and a three-byte character both straddle the last available byte. */
  row.edition = EDITION_IMAX;
  size_t b = sizeof row.badges - sizeof "IMAX · " - 1;
  size_t c = sizeof row.caption - sizeof "2026-12-01 · " - 1;
  memset(row.badges, 'a', b);
  strcpy(row.badges + b, "éclair");
  memset(row.caption, 'b', c);
  strcpy(row.caption + c, "旅館");
  row_prefixes(&row, 20261201);
  assert(!strncmp(row.badges, "IMAX · ", strlen("IMAX · ")));
  assert(!strncmp(row.caption, "2026-12-01 · ", strlen("2026-12-01 · ")));
  assert(strlen(row.badges) == sizeof row.badges - 2 && row.badges[sizeof row.badges - 3] == 'a');
  assert(strlen(row.caption) == sizeof row.caption - 2 && row.caption[sizeof row.caption - 3] == 'b');
}

static int switches;
static void picker_bitrate(void) {
  const char *files = "{\"streams\":["
    "{\"url\":\"https://fixture.invalid/small.mkv\",\"title\":\"2160p HEVC DD+ 9 GB\"},"
    "{\"url\":\"https://fixture.invalid/large.mkv\",\"title\":\"2160p HEVC DD+ 18 GB\"}]}";
  measuredMbps = 100;
  streams_show("series", "test", "test:1:16", "Title", "Episode 16");
  finish(issued, 200, files);
  unsigned before = issued;
  layout();
  assert(S.n == 2 && S.kind[0] == R_BEST && strstr(S.items[0]->url, "small"));
  assert(!S.rows[0].mayBuffer && !strcmp(S.rows[1].bitrate, "53 Mb/s"));
  assert(S.rows[1].mayBuffer && strstr(S.rows[1].caption, "May buffer"));
  streams_close(1);
  measuredMbps = 300;
  streams_show("series", "test", "test:1:16", "Title", "Episode 16");
  layout();
  assert(issued == before && S.kind[0] == R_BEST && strstr(S.items[0]->url, "large"));
  assert(!S.rows[0].mayBuffer && !S.rows[1].mayBuffer);
  streams_close(1);
  measuredMbps = 0;
}
static void picker_dolby(void) {
  const char *files = "{\"streams\":["
    "{\"url\":\"https://fixture.invalid/remux.mkv\",\"title\":\"2160p DV TrueHD Atmos 7.1\"},"
    "{\"url\":\"https://fixture.invalid/web.mkv\",\"title\":\"1080p DV DD+ Atmos 5.1\"}]}";
  streams_show("series", "test", "test:1:15", "Title", "Episode 15");
  finish(issued, 200, files);
  unsigned before = issued;
  for (int view = 0; view < 2; view++) {
    if (view)
      chip_go(1);
    layout();
    assert(S.n == 2);
    int remux = strstr(S.items[0]->url, "remux") ? 0 : 1;
    const SourceLabel *r = &S.rows[remux];
    assert(r->dv && !r->atmos && !strcmp(format_tag(r), "Dolby Vision"));
    assert(r->fileAtmos && strstr(r->caption, "Atmos in file"));
    assert(strstr(r->badges, "AC-3 conversion removes Atmos") && !strstr(r->badges, "TrueHD Atmos"));
    assert(S.rows[1 - remux].dv && S.rows[1 - remux].atmos);
    key(K_RED);
    assert(S.format == FILTER_DV && S.n == 2);
    key(K_RED);
    assert(S.format == FILTER_ATMOS && S.n == 1 && strstr(S.items[0]->url, "web"));
    key(K_RED);
    assert(S.format == (FILTER_DV | FILTER_ATMOS) && S.n == 1 && strstr(S.items[0]->url, "web"));
    key(K_RED);
    assert(S.format == FILTER_FILE_ATMOS && S.n == 2);
    key(K_RED);
    assert(!S.format);
  }
  streams_close(1);
  passthrough = SOUND_PASS_TRUEHD;
  streams_show("series", "test", "test:1:15", "Title", "Episode 15");
  key(K_RED);
  key(K_RED);
  layout();
  assert(S.format == FILTER_ATMOS && S.n == 2 && S.rows[0].atmos && S.rows[1].atmos);
  assert(!(S.formats & (1u << FILTER_FILE_ATMOS))); /* no redundant filter */
  assert(!strstr(S.rows[0].badges, "conversion") && !strstr(S.rows[1].badges, "conversion"));
  noAtmos = 1;
  refresh_formats();
  rebuild();
  layout();
  assert(!S.format && S.n == 2 && !S.rows[0].atmos && !S.rows[1].atmos);
  streams_close(1);
  passthrough = 0;
  noAtmos = 1;
  streams_show("series", "test", "test:1:15", "Title", "Episode 15");
  layout();
  assert(!S.format && S.formats == ((1u << FILTER_DV) | (1u << FILTER_FILE_ATMOS)) && S.n == 2);
  assert(!S.rows[0].atmos && !S.rows[1].atmos && issued == before);
  assert(strstr(S.rows[0].caption, "Atmos in file") && strstr(S.rows[1].caption, "Atmos in file"));
  key(K_RED);
  key(K_RED);
  assert(S.format == FILTER_FILE_ATMOS && S.n == 2);
  noAtmos = 0;
  streams_close(1);
}
static void switched(const Stream *s, const char *vid) {
  assert(!streams_over_video() && !strcmp(vid, "test:1:7"));
  assert(best_edition(s) == EDITION_ENCORE);
  switches++;
}
static void picker(void) {
  const char *files = "{\"streams\":["
    "{\"url\":\"https://fixture.invalid/std\",\"title\":\"2026 1080p\",\"uploadDate\":\"2026-02-29\","
    "\"behaviorHints\":{\"videoSize\":3000000000}},"
    "{\"url\":\"https://fixture.invalid/a\",\"title\":\"1080p IMAX DV DD+ Atmos\","
    "\"uploadedAt\":\"2026-10-04T16:00:00Z\",\"behaviorHints\":{\"videoSize\":7000000000}},"
    "{\"url\":\"https://fixture.invalid/b\",\"title\":\"1080p Encore AAC\","
    "\"behaviorHints\":{\"uploadDate\":\"2026-12-10\"}}]}";
  streams_show("series", "test", "test:1:7", "Title", "Episode 7");
  finish(issued, 200, files);
  assert(S.n == 3 && S.editions == (EDITION_IMAX | EDITION_ENCORE));
  assert(S.kind[0] == R_BEST && best_edition(S.items[0]) == EDITION_IMAX);
  Stream current = *S.items[0], saved;
  cJSON *record = cJSON_CreateObject();
  stream_to_saved(&current, record);
  stream_from_saved(&saved, record);
  assert(saved.uploadDay == 20261004 && same_route(&current, &saved));
  cJSON_Delete(record);
  SourceLabel row;
  FmtFactsInput setup = fmtfacts_setup(50, "");
  source_label(&row, &current, &setup, 0);
  assert(row.dv && row.atmos && !strcmp(row.size, "7.0 GB"));
  key(K_RED);
  assert(S.n == 1 && S.format == FILTER_DV && S.editions == EDITION_IMAX);
  key(K_RED);
  assert(S.n == 1 && S.format == FILTER_ATMOS);
  key(K_RED);
  assert(S.n == 1 && S.format == (FILTER_DV | FILTER_ATMOS));
  key(K_BLUE);
  assert(S.n == 1 && S.edition && S.format == 3);
  key(K_BLUE);
  assert(S.n == 1 && !S.edition && S.format == 3);
  key(K_RED);
  assert(!S.format && S.n == 3);
  S.zone = 3;
  key(K_RIGHT);
  key(K_RIGHT);
  assert(S.control == CTRL_FORMAT);
  key(K_DOWN);
  assert(best_size_mb(&(Stream){.title = "7.0 GB"}) == best_size_mb(&current));
  key(K_YELLOW);
  assert(S.sort == SORT_LARGE && S.n == 3 && S.items[0]->size == 7e9 && !S.items[2]->size);
  key(K_YELLOW);
  assert(S.sort == SORT_SMALL && S.items[0]->size == 3e9 && !S.items[2]->size);
  key(K_YELLOW);
  assert(S.sort == SORT_NEW && S.items[0]->uploadDay == 20261210 && S.items[1]->uploadDay == 20261004);
  assert(!S.items[2]->uploadDay);
  key(K_BLUE);
  assert(S.n == 1 && best_edition(S.items[0]) == EDITION_IMAX);
  key(K_BLUE);
  assert(S.n == 1 && best_edition(S.items[0]) == EDITION_ENCORE);
  key(K_RED);
  assert(!S.formats && !S.format && S.n == 1);
  streams_close(1);
  unsigned before = issued;
  converted = 1;
  streams_in_video("series", "test", "test:1:7", "Title", "", &current, switched);
  layout();
  assert(playing_row(0) && !S.rows[0].dv && !S.rows[0].atmos && S.formats == (1u << FILTER_FILE_ATMOS));
  assert(strstr(S.rows[0].caption, "Atmos in file"));
  assert(strstr(S.rows[0].badges, "HDR10") && strstr(S.rows[0].badges, "DD 5.1"));
  chip_go(1);
  layout();
  assert(S.formats == (1u << FILTER_FILE_ATMOS));
  key(K_RED);
  layout();
  assert(S.format == FILTER_FILE_ATMOS && S.n == 1 && playing_row(0) && !S.rows[0].atmos);
  assert(!*format_tag(&S.rows[0]) && strstr(S.rows[0].badges, "DD 5.1"));
  key(K_BLUE);
  assert(S.edition && S.n == 1 && best_edition(S.items[0]) == EDITION_IMAX);
  streams_close(1);
  converted = 0;
  streams_in_video("series", "test", "test:1:7", "Title", "", &current, switched);
  assert(streams_over_video() && before == issued && S.n == 3 && S.idx == 0 && S.kind[0] == R_RESUME);
  layout();
  assert(S.rows[0].dv && S.rows[0].atmos && S.formats);
  key(K_YELLOW);
  assert(S.sort == SORT_LARGE && S.kind[0] == R_PLAIN && playing_row(0));
  play(0);
  assert(!switches && !streams_open());
  streams_in_video("series", "test", "test:1:7", "Title", "", &current, switched);
  int old = S.rev;
  key(K_GREEN);
  key(K_GREEN);
  assert(S.loading && issued == before + 1 && S.n == 1 && S.kind[0] == R_RESUME);
  finish(issued, 200, files);
  assert(S.n == 3 && S.kind[0] == R_RESUME);
  item_act(1, old);
  assert(streams_open() && !switches);
  key(K_BLUE);
  key(K_BLUE);
  item_act(0, S.rev);
  assert(!streams_open() && switches == 1);

  /* A late addon can replace the recommendation between OK down and OK up. */
  streams_show("series", "test", "test:1:8", "Title", "Episode 8");
  finish(issued, 200, "{\"streams\":[{\"url\":\"https://fixture.invalid/early\",\"title\":\"720p\"}]}");
  assert(S.kind[0] == R_BEST);
  key(K_OK);
  add(&current, 1, 2, "Late", 0);
  key(K_UP);
  control_focus(0, S.rev);
  assert(S.zone == 0);
  assert(S.holding && S.idx != 0 && !strcmp(S.items[S.idx]->url, "https://fixture.invalid/early"));
  streams_close(1);

  cJSON *meta = cJSON_Parse("{\"url\":\"https://fixture.invalid/edition\","
                            "\"streamData\":{\"parsedFile\":{\"edition\":\"Final Cut\"}}}");
  Stream structured;
  assert(stream_parse(&structured, meta, "Test", 0));
  assert(best_edition(&structured) == EDITION_FINAL);
  cJSON_Delete(meta);
  record = cJSON_CreateObject();
  stream_to_saved(&structured, record);
  stream_from_saved(&saved, record);
  assert(best_edition(&saved) == EDITION_FINAL);
  strcpy(structured.editionLabel, "Theatrical Cut");
  assert(sb_stream_refresh(&saved, &structured) && best_edition(&saved) == EDITION_THEATRICAL);
  cJSON_Delete(record);

  cJSON *arr = cJSON_CreateArray();
  for (int i = 0; i < 47; i++) {
    cJSON *item = cJSON_CreateObject();
    cJSON_AddStringToObject(item, "url", "https://fixture.invalid/file");
    cJSON_AddStringToObject(item, "title", i == 46 ? "Encore" : "Standard");
    cJSON_AddItemToArray(arr, item);
  }
  Stream *items = calloc(40, sizeof *items);
  assert(items && display_streams(arr, "Test", items, 40, 1, 0, 0) == 40);
  assert(best_edition(&items[39]) == EDITION_ENCORE && !best_edition(items));
  for (int i = 0; i < 32; i++) {
    cJSON *item = cJSON_CreateObject();
    cJSON_AddStringToObject(item, "url", "https://fixture.invalid/file");
    cJSON_AddStringToObject(item, "title", i == 31 ? "IMAX" : "Remastered");
    cJSON_AddItemToArray(arr, item);
  }
  assert(display_streams(arr, "Test", items, 40, 1, 0, 0) == 40);
  assert(!best_edition(&items[31]) && best_edition(&items[39]) == EDITION_ENCORE);
  assert(best_edition(&items[38]) == EDITION_REMASTERED && best_edition(&items[37]) == EDITION_IMAX);
  const char *more[] = { "Unrated", "Open Matte", "Theatrical", "Special Edition", "Uncut", "Extended" };
  for (size_t i = 0; i < sizeof more / sizeof *more; i++) {
    cJSON *item = cJSON_CreateObject();
    cJSON_AddStringToObject(item, "url", "https://fixture.invalid/file");
    cJSON_AddStringToObject(item, "title", more[i]);
    cJSON_AddItemToArray(arr, item);
  }
  BestOrder order = { .picture = 1, .edition = EDITION_EXTENDED };
  best_set_order(&order);
  assert(display_streams(arr, "Test", items, 40, 1, 0, 0) == 40);
  assert(!best_edition(&items[31]) && best_edition(&items[39]) == EDITION_EXTENDED);
  best_set_order(NULL);
  assert(display_streams(arr, "Test", items, 40, 1, 0, 1) == 40 && !best_edition(&items[39]));
  cJSON_Delete(arr);
  arr = cJSON_CreateArray();
  for (int i = 0; i < 42; i++) {
    cJSON *item = cJSON_CreateObject();
    cJSON_AddStringToObject(item, "url", "https://fixture.invalid/long");
    cJSON_AddStringToObject(item, "title", i == 41 ? "DV DDP5.1 Atmos" : i == 40 ? "EAC3 JOC" : "TrueHD Atmos");
    cJSON_AddItemToArray(arr, item);
  }
  assert(display_streams(arr, "Test", items, 40, 1, 0, 0) == 40);
  assert(!strcmp(items[31].title, "TrueHD Atmos") && !strcmp(items[39].title, "EAC3 JOC"));
  assert(!strcmp(items[38].title, "DV DDP5.1 Atmos"));
  assert(display_streams(arr, "Test", items, 40, 1, 0, 1) == 40);
  assert(!strcmp(items[39].title, "TrueHD Atmos"));
  for (int i = 0; i < 42; i++) {
    cJSON *item = cJSON_GetArrayItem(arr, i);
    cJSON_ReplaceItemInObject(item, "title", cJSON_CreateString(i == 41 ? "TrueHD Atmos" : "DV DDP5.1 Atmos"));
  }
  assert(display_streams(arr, "Test", items, 40, 1, 0, 0) == 40);
  assert(!strcmp(items[39].title, "TrueHD Atmos"));
  free(items);
  cJSON_Delete(arr);
}

static void clipped_atmos(void) {
  streams_show("series", "test", "test:1:16", "Title", "Episode 16");
  S.per = 2; /* The per-addon share with many providers. */
  S.extra = 0;
  noAtmos = 1;
  finish(issued, 200, "{\"streams\":["
                      "{\"url\":\"https://fixture.invalid/one\",\"title\":\"2160p AAC\"},"
                      "{\"url\":\"https://fixture.invalid/two\",\"title\":\"1080p AAC\"},"
                      "{\"url\":\"https://fixture.invalid/atmos\",\"title\":\"720p DD+ Atmos\"}]}");
  assert(S.formats == (1u << FILTER_FILE_ATMOS));
  assert(S.n == 2);
  key(K_RED);
  assert(S.format == FILTER_FILE_ATMOS && S.n == 1 && strstr(S.items[0]->url, "/atmos"));
  noAtmos = 0;
  streams_close(1);
}

static void filters_and_health(void) {
  streams_scope_moved();
  cJSON *more = cJSON_Parse("{\"transportUrl\":\"https://fixture.invalid/private/manifest.json?token=secret\","
                           "\"manifest\":{\"name\":\"Late\",\"types\":[\"series\"],\"resources\":[\"stream\"]}}");
  cJSON_AddItemToArray(fixtureAddons, more);
  const char *u = js_str(more, "transportUrl", "");
  unsigned long long late = stream_addon_key(more);
  sb_manifest_health(u, 200, 1, .35);
  sb_manifest_health(u, 503, 0, .6);
  AddonHealth a = sb_addon_stats(late);
  assert(a.manifest.requests == 2 && a.manifest.succeeded == 1 && a.manifest.lastSuccess);
  assert(a.manifest.last.status == 503 && a.manifest.last.seconds == .6);
  assert(!strcmp(public_name(u), "Addon") && !strcmp(public_name("Late API_KEY=secret"), "Addon"));
  assert(!strcmp(public_name("Late"), "Late"));
  timedOut = 0;
  originalOrder = 1;
  wanted = (BestLangs){ .pri = "por" };
  const char *files = "{\"streams\":["
    "{\"url\":\"https://fixture.invalid/low\",\"title\":\"720p English\"},"
    "{\"url\":\"https://fixture.invalid/hd\",\"title\":\"1080p English\",\"behaviorHints\":{\"cached\":true}},"
    "{\"url\":\"https://fixture.invalid/uhd\",\"title\":\"4K Portuguese IMAX DV DD+ Atmos\",\"behaviorHints\":{\"cached\":true}},"
    "{\"url\":\"https://fixture.invalid/other\",\"title\":\"4K English [RD+]\",\"behaviorHints\":{\"cached\":false}},"
    "{\"url\":\"p2p://fixture/blocked\",\"title\":\"4K Portuguese\"}]}";
  now = 100;
  unsigned first = issued + 1;
  sb_streams_warm("series", "test:1:10");
  assert(issued == first + 1);
  now = 101;
  finish(first + 1, 200, "{\"streams\":[]}");
  finish(first, 200, files);
  streams_show("series", "test", "test:1:10", "Title", "Episode 10");
  assert(issued == first + 3);
  finish(first + 2, 0, NULL);
  finish(first + 3, 0, NULL);
  assert(S.n == 5 && S.sort == SORT_ADDON && S.kind[0] == R_BEST && S.items[0] == S.items[3]);
  assert(strstr(S.items[1]->url, "/low") && strstr(S.items[2]->url, "/hd") && strstr(S.items[3]->url, "/uhd"));
  S.idx = 3;
  rebuild();
  assert(S.idx == 3 && S.kind[S.idx] == R_PLAIN);
  S.idx = 0;
  rebuild();
  assert(S.idx == 0 && S.kind[S.idx] == R_BEST);
  assert(S.replies[1].state == ADDON_EMPTY && S.replies[1].seconds == 1);
  a = sb_addon_stats(late);
  assert(a.streams.requests == 1 && a.streams.succeeded == 1 && a.streams.empty == 1);
  long long last = a.streams.lastSuccess;
  assert(last);
  quick_focus(QUICK_4K, S.rev);
  key(K_OK);
  assert(S.n == 2 && S.quick == Q_4K);
  key(K_RIGHT);
  key(K_OK);
  assert(S.n == 1 && S.quick == Q_HD && !(S.options & Q_LANG));
  key(K_LEFT);
  key(K_OK);
  quick_act(QUICK_CACHED, S.rev);
  assert(S.n == 1 && strstr(S.items[0]->url, "/uhd"));
  quick_act(QUICK_LANG, S.rev);
  key(K_RED);
  key(K_BLUE);
  assert(S.quick == (Q_4K | Q_CACHED | Q_LANG) && S.format == FILTER_DV && S.edition && S.n == 1);
  quick_act(QUICK_HEALTH, S.rev);
  assert(S.health && !health_retryable(0) && health_retryable(1));
  key(K_DOWN);
  key(K_OK);
  key(K_OK);
  assert(issued == first + 4 && S.loading && wire[issued].timeout == 45000);
  assert(warmStreams.group[0] && !warmStreams.group[1]);
  finish(issued, 429, NULL);
  a = sb_addon_stats(late);
  assert(a.streams.requests == 2 && a.streams.lastSuccess == last && a.streams.succeeded == 1);
  assert(S.replies[1].state == ADDON_FAILED && S.replies[1].status == 429);
  key(K_OK);
  finish(issued, 200, "{\"message\":\"secret\"}");
  assert(S.replies[1].state == ADDON_INVALID);
  key(K_OK);
  timedOut = 1;
  finish(issued, 0, NULL);
  assert(S.replies[1].state == ADDON_TIMEOUT);
  timedOut = 0;
  key(K_OK);
  finish(issued, 200, "{\"streams\":[{\"title\":\"Rate limit\",\"url\":\"https://fixture.invalid/notice\"}]}");
  assert(S.replies[1].status == 429 && health_retryable(1));
  key(K_OK);
  finish(issued, 200, "{\"streams\":[{\"title\":\"4K Portuguese IMAX DV [RD+]\",\"url\":\"https://fixture.invalid/late\"}]}");
  assert(S.replies[1].state == ADDON_OK && !health_retryable(1));
  assert(S.n == 2 && S.idx == 0 && S.quick == (Q_4K | Q_CACHED | Q_LANG) && S.format && S.edition);
  key(K_BACK);
  assert(S.open && !S.health);
  unsigned beforeReset = issued;
  const Stream *selected = S.items[S.idx];
  assert(S.options & (1u << QUICK_RESET));
  quick_act(QUICK_RESET, S.rev - 1);
  assert(S.quick && S.format && S.edition);
  quick_focus(QUICK_RESET, S.rev);
  key(K_OK);
  assert(S.n > 2 && !S.quick && !S.format && !S.edition && S.filter == -1 && !S.zone);
  assert(S.sort == SORT_ADDON && S.items[S.idx] == selected && issued == beforeReset && !S.showAll);
  assert(!(S.options & (1u << QUICK_RESET)));
  chip_go(1);
  assert(S.filter >= 0 && (S.options & (1u << QUICK_RESET)));
  quick_act(QUICK_RESET, S.rev);
  assert(S.filter == -1 && !S.chipIdx && issued == beforeReset);
  streams_close(1);
  sb_streams_warm_clear();

  originalOrder = 0;
  wanted = (BestLangs){0};
  streams_show("series", "test", "test:1:10", "Title", "Episode 10");
  assert(issued == first + 10 && S.sort == SORT_QUALITY);
  finish(issued, 200, "{\"streams\":[{\"url\":\"https://fixture.invalid/early\",\"title\":\"720p\"}]}");
  assert(S.n == 1 && S.kind[0] == R_BEST);
  finish(issued - 1, 200, files);
  /* No navigation yet. An early slow source must not pull the viewer down
     the sorted results when the final recommendation arrives. */
  assert(S.kind[0] == R_BEST && S.idx == 0 && !strstr(S.items[0]->url, "/early"));
  streams_close(1);
  unsigned before = issued;
  streams_addon_health();
  assert(app_overlay == &healthSheet && H.n == 2 && !H.title);
  health_key(K_DOWN);
  health_key(K_OK);
  assert(H.idx == 1 && before == issued);
  health_key(K_BACK);
  assert(!app_overlay);
  streams_scope_moved();
  assert(!sb_addon_stats(late).streams.requests);
  sb_manifest_health("https://fixture.invalid/missing/manifest.json?token=secret", 0, 0, 1);
  streams_addon_health();
  assert(H.n == 3 && !strcmp(H.addons[2].name, "Addon 3"));
  health_key(K_BACK);
  ++scope;
  ++profileScope;
  streams_addon_health();
  assert(H.n == 2 && !sb_addon_stats(late).streams.requests);
  health_key(K_BACK);
  streams_scope_moved();
}

static void late_movie_sources(void) {
  cJSON *addon;
  cJSON_ArrayForEach(addon, fixtureAddons)
    cJSON_AddItemToArray(cJSON_GetObjectItem(cJSON_GetObjectItem(addon, "manifest"), "types"), cJSON_CreateString("movie"));
  const char *early = "{\"streams\":[{\"url\":\"https://fixture.invalid/early\",\"title\":\"1080p WEB-DL 4 GB English\"}]}";
  const char *late = "{\"streams\":[{\"url\":\"https://fixture.invalid/late\",\"title\":\"4K WEB-DL 16 GB English DV DD+ Atmos\"}]}";
  measuredMbps = 200;
  wanted = (BestLangs){ .pri = "eng" };
  for (int manual = 0; manual < 2; manual++) {
    const char *id = manual ? "filmB" : "filmA";
    unsigned first = issued + 1;
    streams_show("movie", id, id, "Film", "");
    assert(issued == first + 1);
    finish(first, 200, early);
    assert(S.n == 1 && S.idx == 0 && S.kind[0] == R_BEST && S.loading);
    if (manual)
      item_focus(0, S.rev);
    now += 2.75;
    finish(first + 1, 200, late);
    layout();
    assert(!S.loading && S.n == 2 && S.kind[0] == R_BEST && S.rows[0].atmos);
    assert(strstr(S.items[S.idx]->url, manual ? "/early" : "/late"));
    streams_close(1);
  }
  wanted = (BestLangs){0};
  measuredMbps = 0;
}
static void stuck_sources(void) {
  now += 100;
  unsigned listings = foregroundListings;
  streams_show("tv", "stall", "stall", "Live", "");
  unsigned old = issued;
  assert(S.loading && S.providers == 1 && foregroundListings == listings + 1);
  now += 51;
  tick(.016f);
  assert(can_retry() && S.replies[0].state == ADDON_TIMEOUT);
  key(K_OK);
  assert(S.loading && issued == old + 1);
  finish(old, 200, fixture);
  assert(S.loading && !S.n);
  finish(issued, 200, fixture);
  assert(!S.loading && S.n == 1);
  streams_close(1);

  streams_show("movie", "partial", "partial", "Film", "");
  finish(issued - 1, 200, fixture);
  assert(S.loading && S.n == 1);
  now += 51;
  tick(.016f);
  assert(!S.loading && S.n == 1 && S.replies[0].state == ADDON_OK && S.replies[1].state == ADDON_TIMEOUT);
  finish(issued, 200, fixture);
  assert(S.n == 1);
  streams_close(1);

  streams_show("movie", "switch", "switch", "Film", "");
  finish(issued - 1, 200, fixture);
  assert(S.loading && S.n == 1);
  ++scope;
  finish(issued, 200, fixture);
  assert(!*streams_title_badges("movie", "switch"));
  tick(.016f);
  assert(!S.open && !S.loading && !S.n && !S.ng);
}
static void late_focus(void) {
  streams_show("series", "test", "test:1:11", "Title", "Episode 11");
  finish(issued, 200, "{\"streams\":[{\"url\":\"https://fixture.invalid/shared\",\"title\":\"720p\"}]}");
  assert(S.n == 1 && !strcmp(S.items[S.idx]->addon, "Late"));
  item_focus(0, S.rev); /* Explicit pointer focus follows the file, even on row zero. */
  finish(issued - 1, 200, "{\"streams\":[{\"url\":\"https://fixture.invalid/shared\",\"title\":\"720p [RD+]\"}]}");
  assert(S.n == 2 && !strcmp(S.items[S.idx]->addon, "Late") && (S.options & Q_CACHED));
  streams_close(1);

  /* The selected low-resolution file arrived first, so a cap based on
     arrival position instead of the active sort would lose it. */
  streams_show("series", "test", "test:1:12", "Title", "Episode 12");
  finish(issued, 200, "{\"streams\":[]}");
  finish(issued - 1, 200, "{\"streams\":[]}");
  Stream *rows = calloc(SRC_MAX, sizeof *rows);
  assert(rows);
  for (int g = 4; g > 0; g--) {
    for (int i = 0; i < SRC_MAX; i++) {
      snprintf(rows[i].url, sizeof rows[i].url, "https://fixture.invalid/%d/%d", g, i);
      snprintf(rows[i].title, sizeof rows[i].title, "%s", i ? "1080p" : "720p");
      rows[i].addonKey = g;
    }
    add(rows, SRC_MAX, g, "List", 0);
    if (g == 4)
      S.idx = S.n - 1;
    assert(!strcmp(S.items[S.idx]->url, "https://fixture.invalid/4/0"));
  }
  assert(S.n <= MAXITEMS);
  free(rows);
  streams_close(1);
}

static void unexpected_switch(const Stream *s, const char *vid) { abort(); }

static void picker_audio_language(int inPlayer) {
  /* Both files default to French and swap which language has DD+ Atmos. */
  const char *files = "{\"streams\":["
      "{\"url\":\"https://fixture.invalid/french-atmos.mkv\",\"title\":\"1080p English French\","
      "\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"DD+\",\"atmos\":true,\"channels\":6,\"language\":\"fra\",\"default\":true},"
      "{\"codec\":\"AC3\",\"channels\":6,\"language\":\"eng\"}]}},"
      "{\"url\":\"https://fixture.invalid/english-atmos.mkv\",\"title\":\"1080p English French\","
      "\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"AC3\",\"channels\":6,\"language\":\"fra\",\"default\":true},"
      "{\"codec\":\"DD+\",\"atmos\":true,\"channels\":6,\"language\":\"eng\"}]}}]}";
  const Stream current = { .url = "https://fixture.invalid/now.mkv", .title = "720p AAC" };
  wanted = (BestLangs){ .pri = "eng" };
  if (inPlayer)
    streams_in_video("series", "test", "test:1:36", "Title", "", &current, unexpected_switch);
  else
    streams_show("series", "test", "test:1:34", "Title", "");
  unsigned last = issued;
  finish(last - 1, 200, files);
  finish(last, 200, "{\"streams\":[]}");
  layout();
  assert(S.n == 2 + inPlayer && S.kind[inPlayer] == R_BEST);
  assert(!inPlayer || playing_row(0));
  const Stream *best = S.items[inPlayer];
  assert(strstr(best->url, "/english-atmos.mkv") && S.rows[inPlayer].atmos);
  int french = inPlayer + 1;
  assert(strstr(S.items[french]->url, "/french-atmos.mkv"));
  assert(S.rows[french].fileAtmos && !S.rows[french].atmos && !S.rows[french].losesAtmos);
  assert(strstr(S.rows[french].caption, "Atmos in file") && !*format_tag(&S.rows[french]));

  key(K_RED);
  layout();
  assert(S.format == FILTER_ATMOS && S.n == 1 && S.items[0] == best && S.rows[0].atmos);
  key(K_RED);
  assert(S.format == FILTER_FILE_ATMOS && S.n == 2);
  int other = S.items[0] == best ? 1 : 0;
  assert(S.items[1 - other] == best && strstr(S.items[other]->url, "/french-atmos.mkv"));
  streams_close(1);
  wanted = (BestLangs){0};
}

static void late_companion(int inPlayer) {
  const Stream current = { .url = "https://fixture.invalid/now.mkv", .title = "720p AAC" };
  if (inPlayer)
    streams_in_video("series", "test", "test:1:32", "Title", "", &current, unexpected_switch);
  else
    streams_show("series", "test", "test:1:31", "Title", "");
  unsigned late = issued;
  finish(late - 1, 200, "{\"streams\":["
      "{\"url\":\"https://fixture.invalid/regular.mkv\",\"title\":\"2160p AAC\"},"
      "{\"url\":\"https://fixture.invalid/original.mkv\",\"title\":\"1080p TrueHD Atmos / DD+ Atmos\","
      "\"infoHash\":\"0123456789abcdef0123456789abcdef01234567\",\"fileIdx\":0,"
      "\"behaviorHints\":{\"proxyHeaders\":{\"request\":{\"X-Route\":\"original\"}}}}]}");
  assert(S.formats & (1u << FILTER_ATMOS));
  finish(late, 200, "{\"streams\":["
      "{\"url\":\"https://fixture.invalid/cached.mkv\",\"title\":\"1080p TrueHD Atmos [RD+]\","
      "\"infoHash\":\"0123456789abcdef0123456789abcdef01234567\",\"fileIdx\":0,"
      "\"behaviorHints\":{\"cached\":true,\"proxyHeaders\":{\"request\":{\"X-Route\":\"cached\"}}}}]}");
  const Stream *original = &S.groups[1].items[1], *cached = &S.groups[2].items[0];
  assert(original->releaseFile[0] && !strcmp(original->releaseFile, cached->releaseFile));
  assert(original->addonKey != cached->addonKey && best_stream_cache(cached, NULL, 0) == STREAM_CACHE_READY);
  assert(S.n == 3 + inPlayer && S.formats == ((1u << FILTER_ATMOS) | (1u << FILTER_FILE_ATMOS)));
  key(K_RED);
  layout();
  assert(S.format == FILTER_ATMOS && S.n == 1 && S.items[0] == original && S.rows[0].atmos);
  assert(!strcmp(S.items[0]->hdrs, "X-Route: original\n"));
  key(K_RED);
  layout();
  assert(S.format == FILTER_FILE_ATMOS && S.n == 2);
  int i = S.items[0] == cached ? 0 : 1;
  assert(S.items[i] == cached && !strcmp(S.items[i]->hdrs, "X-Route: cached\n"));
  assert(S.rows[i].losesAtmos && !S.rows[i].atmos);
  chip_go(2);
  assert(S.n == 1 && S.items[0] == cached && !(S.formats & (1u << FILTER_ATMOS)));
  streams_close(1);
}

static void late_playback_report(void) {
  const Stream current = { .url = "https://fixture.invalid/now.mkv", .title = "1080p DV DD+ Atmos" };
  observedLive = 1;
  streams_in_video("series", "test", "test:1:33", "Title", "", &current, unexpected_switch);
  finish(issued - 1, 200, "{\"streams\":["
      "{\"url\":\"https://fixture.invalid/now.mkv\",\"title\":\"1080p DV DD+ Atmos\"},"
      "{\"url\":\"https://fixture.invalid/other.mkv\",\"title\":\"720p AAC\"}]}");
  finish(issued, 200, "{\"streams\":[]}");
  tick(.016f);
  assert(S.n == 2 && playing_row(0) && S.rows[0].atmos && S.rows[0].dv);
  S.idx = 1;
  const Stream *focused = S.items[S.idx];
  assert(!playing_row(S.idx));
  okDown = S.holding = 1;
  S.infoCopy = *focused;
  observedHdr = "HDR10";
  tick(.016f);
  assert(S.rows[0].atmos && !S.rows[0].dv && S.formats == (1u << FILTER_ATMOS));
  assert(S.items[S.idx] == focused);
  observedImmersive = 0;
  tick(.016f);
  assert(!S.rows[0].atmos && !S.rows[0].dv && strstr(S.rows[0].badges, "HDR10"));
  assert(S.formats == (1u << FILTER_FILE_ATMOS) && S.items[S.idx] == focused);
  int rev = S.rev;
  for (int i = 0; i < 5; ++i)
    tick(.016f);
  assert(S.rev == rev && S.items[S.idx] == focused && S.holding);
  okDown = S.holding = 0;

  chip_go(1);
  key(K_RED);
  assert(S.format == FILTER_FILE_ATMOS && S.n == 1 && playing_row(0));
  focused = S.items[0];
  observedImmersive = 1;
  observedHdr = "Dolby Vision";
  tick(.016f);
  assert(S.rows[0].dv && S.rows[0].atmos && (S.formats & (1u << (FILTER_DV | FILTER_ATMOS))));
  assert(S.items[S.idx] == focused && S.format == FILTER_FILE_ATMOS);
  observedImmersive = 0;
  observedHdr = "HDR10";
  tick(.016f);
  assert(!S.rows[0].dv && !S.rows[0].atmos && S.formats == (1u << FILTER_FILE_ATMOS));
  observedImmersive = -1;
  observedHdr = NULL;
  tick(.016f);
  assert(S.rows[0].dv && S.rows[0].atmos && S.items[S.idx] == focused);
  observedImmersive = 0;
  observedHdr = "HDR10";
  tick(.016f);
  assert(!S.rows[0].dv && !S.rows[0].atmos);
  observedLive = 0;
  tick(.016f);
  assert(!S.playback.observed && S.rows[0].dv && S.rows[0].atmos && S.items[S.idx] == focused);
  observedImmersive = -1;
  observedHdr = NULL;
  streams_close(1);
}

static void clipped_playback_atmos(void) {
  for (int i = 2; i < 25; i++) {
    cJSON *addon = cJSON_Duplicate(cJSON_GetArrayItem(fixtureAddons, 1), 1);
    char url[96];
    snprintf(url, sizeof url, "https://fixture.invalid/addon-%d/manifest.json", i);
    cJSON_ReplaceItemInObject(addon, "transportUrl", cJSON_CreateString(url));
    cJSON_AddItemToArray(fixtureAddons, addon);
  }
  cJSON *reply = cJSON_CreateObject();
  cJSON *rows = cJSON_AddArrayToObject(reply, "streams");
  for (int i = 0; i < 40; i++) {
    cJSON *row = cJSON_CreateObject();
    char url[96];
    snprintf(url, sizeof url, "https://fixture.invalid/clipped-%d.mkv", i);
    cJSON_AddStringToObject(row, "url", url);
    cJSON_AddStringToObject(row, "title", i == 0 ? "1080p TrueHD Atmos" :
                           i == 39 ? "720p DD+ Atmos" : "2160p AAC");
    cJSON_AddItemToArray(rows, row);
  }
  char *body = cJSON_PrintUnformatted(reply);
  unsigned first = issued + 1;
  streams_show("series", "test", "test:1:35", "Title", "");
  assert(issued == first + 24);
  finish(first, 200, body);
  for (unsigned request = first + 1; request <= issued; request++)
    finish(request, 200, "{\"streams\":[]}");
  free(body);
  cJSON_Delete(reply);
  assert(S.sort == SORT_QUALITY && S.groups[1].nsrc == 40 && S.groups[1].n == 39);
  assert(S.kind[0] == R_BEST && !strcmp(S.items[0]->title, "2160p AAC"));
  key(K_RED);
  assert(S.format == FILTER_ATMOS && S.n == 1 && strstr(S.items[0]->url, "clipped-39"));
  key(K_RED);
  assert(S.format == FILTER_FILE_ATMOS && S.n == 2);
  streams_close(1);

  const Stream current = { .url = "https://fixture.invalid/now.mkv", .title = "720p AAC" };
  streams_in_video("series", "test", "test:1:35", "Title", "", &current, unexpected_switch);
  assert(issued == first + 24 && playing_row(0) && S.kind[1] == R_BEST);
  chip_go(1);
  key(K_RED);
  assert(S.format == FILTER_ATMOS && S.n == 1 && strstr(S.items[0]->url, "clipped-39"));
  noAtmos = 1;
  refresh_formats();
  rebuild();
  assert(!S.format && S.formats == (1u << FILTER_FILE_ATMOS) && S.groups[1].iord[38] == 38);
  noAtmos = 0;
  refresh_formats();
  rebuild();
  assert(S.groups[1].iord[38] == 39);
  key(K_YELLOW);
  key(K_YELLOW);
  key(K_YELLOW);
  assert(S.sort == SORT_ADDON && S.n == 39 && S.formats == (1u << FILTER_FILE_ATMOS));
  for (int i = 0; i < S.n; i++)
    assert(S.groups[1].iord[i] == i && S.items[i] == &S.groups[1].items[i]);
  streams_close(1);
  /* A preferred group beyond the 39-row share is still retained. The pin
     should match Best without displacing a row from the original order. */
  originalOrder = 1;
  first = issued + 1;
  streams_show("series", "test", "test:1:36", "Title", "");
  reply = cJSON_CreateObject();
  rows = cJSON_AddArrayToObject(reply, "streams");
  for (int i = 0; i < 40; i++) {
    cJSON *row = cJSON_CreateObject();
    char url[96];
    snprintf(url, sizeof url, "https://fixture.invalid/group-%d.mkv", i);
    cJSON_AddStringToObject(row, "url", url);
    cJSON_AddStringToObject(row, "title", i == 39 ? "Show.S01E36.1080p.WEB-DL.x265-PlayWEB"
                                                  : "Show.S01E36.1080p.WEB-DL.x265-FLUX");
    cJSON_AddItemToArray(rows, row);
  }
  body = cJSON_PrintUnformatted(reply);
  finish(first, 200, body);
  for (unsigned request = first + 1; request <= issued; request++)
    finish(request, 200, "{\"streams\":[]}");
  free(body);
  cJSON_Delete(reply);
  assert(S.groups[1].n == 39 && S.kind[0] == R_BEST && strstr(S.items[0]->url, "/group-0."));
  group_editor_open();
  assert(S.groupN == 2 && !strcmp(S.groupRows[1], "playweb"));
  group_act(1, S.rev);
  assert(S.kind[0] == R_BEST && strstr(S.items[0]->url, "/group-39."));
  key(K_BACK);
  streams_close(1);
  streams_in_video("series", "test", "test:1:36", "Title", "", &current, unexpected_switch);
  assert(S.kind[1] == R_BEST && strstr(S.items[1]->url, "/group-39."));
  for (int i = 0; i < 39; i++)
    assert(S.groups[1].iord[i] == i);
  streams_close(1);
  store_set(BEST_GROUP_KEY, "");
  originalOrder = 0;
  while (cJSON_GetArraySize(fixtureAddons) > 2)
    cJSON_DeleteItemFromArray(fixtureAddons, 2);
}

static void channel_links(void) {
  cJSON *manifest = cJSON_GetObjectItemCaseSensitive(fixtureAddons->child, "manifest");
  assert(cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(manifest, "types"), cJSON_CreateString("tv")));
  unsigned before = issued;
  now += 1000;
  streams_show("tv", "news", "news", "News", "");
  assert(issued == before + 1);
  finish(issued, 200, "{\"streams\":[{\"url\":\"https://fixture.invalid/first.m3u8\"}]}");
  assert(S.n == 1 && S.kind[0] != R_RESUME);
  streams_close(1);
  now += 5;
  streams_show("tv", "news", "news", "News", "");
  assert(issued == before + 1 && S.n == 1);
  streams_close(1);
  now += 26;
  streams_show("tv", "news", "news", "News", "");
  assert(issued == before + 2 && S.loading);
  finish(issued, 200, "{\"streams\":[{\"url\":\"https://fixture.invalid/next.m3u8\"}]}");
  assert(S.n == 1 && strstr(S.items[0]->url, "next.m3u8"));
  streams_close(1);
  streams_show("tv", "race", "race", "Sports", "");
  finish(issued, 200, "{\"streams\":[{\"url\":\"https://fixture.invalid/one.m3u8\"},"
                     "{\"url\":\"https://fixture.invalid/two.m3u8\","
                     "\"behaviorHints\":{\"proxyHeaders\":{\"request\":{\"X-Route\":\"second\"}}}},"
                     "{\"url\":\"https://fixture.invalid/three.m3u8\"}]}");
  streams_close(1);
  unsigned lookups = issued;
  now += 22; /* original listing and native startup each took about ten seconds */
  const char *failed = "https://fixture.invalid/one.m3u8";
  Stream alt;
  assert(!streams_live_alternative("other", "race", failed, &alt));
  assert(!streams_live_alternative("race", "other", failed, &alt));
  assert(!streams_live_alternative("race", "race", "https://fixture.invalid/unrelated", &alt));
  assert(streams_live_alternative("race", "race", failed, &alt));
  assert(strstr(alt.url, "/two.m3u8") && !strcmp(alt.hdrs, "X-Route: second\n"));
  skippedUrl = failed;
  assert(streams_live_alternative("race", "race", "https://fixture.invalid/two.m3u8", &alt));
  assert(strstr(alt.url, "/three.m3u8") && issued == lookups);
  skippedUrl = NULL;
  scope++;
  assert(!streams_live_alternative("race", "race", failed, &alt));
  scope--;
  now += 8;
  assert(!streams_live_alternative("race", "race", failed, &alt));
}

static void picker_release_groups(int livePicker) {
  const char *files = "{\"streams\":["
    "{\"url\":\"https://fixture.invalid/flux\",\"title\":\"Show.S01E20.1080p.WEB-DL.x265-FLUX\"},"
    "{\"url\":\"https://fixture.invalid/playweb\",\"title\":\"Show.S01E20.1080p.WEB-DL.x265-PlayWEB\"}]}";
  unsigned before = issued;
  originalOrder = 1;
  store_set(BEST_GROUP_KEY, "-stale");
  Stream current = { .url = "https://fixture.invalid/current" };
  if (livePicker)
    streams_in_video("series", "test", "test:1:20", "Title", "Episode 20", &current, switched);
  else
    streams_show("series", "test", "test:1:21", "Title", "Episode 21");
  unsigned last = issued;
  finish(before + 1, 200, files);
  for (unsigned req = before + 2; req <= last; req++)
    finish(req, 200, "{\"streams\":[]}");
  int pin = livePicker ? 1 : 0;
  assert(S.kind[pin] == R_BEST && strstr(S.items[pin]->url, "/flux"));
  assert(S.sort == SORT_ADDON && S.n == pin + 3);
  if (livePicker)
    assert(S.kind[0] == R_RESUME && playing_row(0));
  key(K_UP);
  while (S.quickFocus != QUICK_GROUPS)
    key(K_RIGHT);
  key(K_OK);
  assert(S.groupEditor && S.groupN == 3);
  int playweb = -1;
  for (int i = 0; i < S.groupN; i++)
    if (!strcmp(S.groupRows[i], "playweb"))
      playweb = i;
  assert(playweb >= 0);
  group_focus(playweb, S.rev); /* Pointer focus and activation follow the same saved row. */
  group_act(playweb, S.rev);
  assert(strstr(releasePrefs, "+playweb"));
  assert(S.kind[pin] == R_BEST && strstr(S.items[pin]->url, "/playweb"));
  assert(strstr(S.items[pin + 1]->url, "/flux") && strstr(S.items[pin + 2]->url, "/playweb"));
  layout();
  assert(strstr(S.rows[pin].badges, "Preferred release group"));
  key(K_OK);
  assert(strstr(releasePrefs, "-playweb") && strstr(S.items[pin]->url, "/flux"));
  key(K_BACK);
  assert(S.open && !S.groupEditor);
  quick_act(QUICK_HD, S.rev);
  assert(S.quick == Q_HD);
  quick_act(QUICK_RESET, S.rev);
  assert(!S.quick && strstr(releasePrefs, "-playweb"));
  quick_act(QUICK_GROUPS, S.rev);
  int rev = S.rev;
  profileScope++;
  group_act(S.groupN, rev);
  assert(strstr(releasePrefs, "-playweb"));
  key(K_BACK);
  quick_act(QUICK_GROUPS, S.rev);
  group_act(S.groupN, S.rev);
  assert(!*releasePrefs && S.open && S.groupEditor && issued == last);
  key(K_BACK);
  streams_close(1);
  originalOrder = 0;
}

int main(void) {
  stream_inputs();
  fixtureAddons = cJSON_Parse("[{\"transportUrl\":\"https://fixture.invalid/manifest.json\","
                           "\"manifest\":{\"name\":\"Test\",\"types\":[\"series\"],\"resources\":[\"stream\"]}}]");
  assert(fixtureAddons);
  Reader play = {0}, sources = {0}, again = {0}, old = {0};
  sb_streams_warm("series", "test:1:1");
  assert(issued == 1 && wire[1].bg && wire[1].timeout == 5000);
  unsigned playId = request(&play);
  request(&sources);
  assert(issued == 1 && promoted == 1);
  sb_streams_cancel(playId);
  assert(!wire[1].cancelled);
  finish(1, 200, fixture);
  assert(!play.done && sources.done == 1 && sources.parts == 1);
  request(&again);
  assert(issued == 2 && !again.done && wire[2].timeout == 0); /* asynchronous completed reuse */
  finish(2, 0, NULL);
  assert(again.done == 1 && again.parts == 1);
  assert(sb_addon_stats(stream_addon_key(fixtureAddons->child)).streams.requests == 1);

  sb_streams_warm_clear();
  sb_streams_warm("series", "test:1:1");
  request(&again);
  request(&sources);
  sb_streams_warm_clear();
  assert(!wire[3].cancelled);
  timedOut = 1;
  finish(3, 0, NULL);
  assert(issued == 4 && !wire[4].bg && wire[4].timeout == 12000);
  finish(4, 200, fixture);
  assert(again.done == 2 && again.parts == 2 && sources.done == 2 && sources.parts == 2);

  sb_streams_warm("series", "test:1:1");
  request(&old);
  ++scope;
  request(&play);
  assert(issued == 6 && wire[5].cancelled && !wire[6].bg);
  finish(5, 200, fixture);
  assert(!old.done && !old.parts);
  finish(6, 200, fixture);
  assert(play.done == 1 && play.parts == 1 && play.total == 1);

  Reader throttled = {0}, cancelled = {0};
  sb_streams_warm("series", "test:1:1");
  request(&throttled);
  finish(7, 429, NULL);
  assert(issued == 7 && throttled.done == 1 && !throttled.total);
  sb_streams_warm_clear();
  sb_streams_warm("series", "test:1:1");
  unsigned cancelledId = request(&cancelled);
  sb_streams_warm_clear();
  sb_streams_cancel(cancelledId);
  assert(wire[8].cancelled);
  finish(8, 200, fixture);
  assert(!cancelled.done && !cancelled.parts);
  assert(sb_addon_stats(stream_addon_key(fixtureAddons->child)).streams.requests == 4);
  retry_empty();
  picker_labels();
  picker_bitrate();
  picker_dolby();
  picker();
  clipped_atmos();
  filters_and_health();
  late_focus();
  late_companion(0);
  late_companion(1);
  late_playback_report();
  picker_audio_language(0);
  picker_audio_language(1);
  clipped_playback_atmos();
  channel_links();
  picker_release_groups(0);
  picker_release_groups(1);
  late_movie_sources();
  stuck_sources();
  assert(!streamLookups && !streamRequests);
  cJSON_Delete(fixtureAddons);
  puts("Stream joins, reuse, scope cancellation, filters, order, provider retries and addon health passed");
}
