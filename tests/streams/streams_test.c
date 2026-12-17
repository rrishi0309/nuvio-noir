/* Exercise the production stream request machinery with a synthetic transport and store. */
#undef SB_BEST_PURE
#include "../../src/core/stremio.c"
#include <assert.h>

/* Run the TV sheet's key and pointer handlers without a display or a library. */
#define SB_STREAMS_TEST 1
static int converted;
void player_source_playback(FmtFactsInput *in) {
  if (converted)
    fmtfacts_set_playback(in, FMT_ROUTE_LOCAL, 0, "HDR10", "AC3 5.1");
}
static int watched;
#define lib_toggle_watched(it, videos) ((void)(it), watched++)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/screens/streams.c"
#pragma GCC diagnostic pop
#undef lib_toggle_watched

Screen *app_overlay;
void app_play(const Stream *s, const char *type, const char *id, const char *vid, int start) { abort(); }
void app_play_auto(const Stream *s, const char *type, const char *id, const char *vid, int start) { abort(); }
Uint32 SDL_GetTicks(void) { return 0; }
int app_rtl(void) { return 0; }
void app_refresh_boards(void) {}
void app_occluder_drop(void) {}
void nudge_start(Nudge *n, int k) {}
void sglass_bake(SGlass *g, float x, float y, float w, float h) {}
void audiolang_prefetch(const char *type, const char *id) {}
static BestLangs wanted;
static int originalOrder;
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
                          .mbps = measuredMbps };
}

static cJSON *fixtureAddons;
static double now;
static unsigned scope = 1, issued, promoted;
static int timedOut, allowP2p;
static struct {
  NetCb cb;
  void *ud;
  int timeout, bg, cancelled;
} wire[64];

double app_now(void) { return now; }
const char *nv_user_key(void) { return "fixture"; }
unsigned store_stream_scope(void) { return scope; }
static unsigned profileScope = 1;
unsigned store_scope_serial(void) { return profileScope; }
cJSON *store_node(const char *key) { return !strcmp(key, "addons") ? fixtureAddons : NULL; }
const char *store_get(const char *key, const char *fallback) {
  if (originalOrder && !strcmp(key, "preserveAddonOrder"))
    return "true";
  return !allowP2p && !strcmp(key, "prefStreamType") ? "debrid" : fallback;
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
void net_promote_queued(unsigned id) { assert(wire[id].bg); promoted++; }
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
  assert(!sound.atmos && !*format_tag(&sound));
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
    assert(strstr(r->badges, "AC-3 conversion removes Atmos") && !strstr(r->badges, "TrueHD Atmos"));
    assert(S.rows[1 - remux].dv && S.rows[1 - remux].atmos);
    key(K_RED);
    assert(S.format == FILTER_DV && S.n == 2);
    key(K_RED);
    assert(S.format == FILTER_ATMOS && S.n == 1 && strstr(S.items[0]->url, "web"));
    key(K_RED);
    assert(S.format == (FILTER_DV | FILTER_ATMOS) && S.n == 1 && strstr(S.items[0]->url, "web"));
    key(K_RED);
  }
  streams_close(1);
  passthrough = SOUND_PASS_TRUEHD;
  streams_show("series", "test", "test:1:15", "Title", "Episode 15");
  key(K_RED);
  key(K_RED);
  layout();
  assert(S.format == FILTER_ATMOS && S.n == 2 && S.rows[0].atmos && S.rows[1].atmos);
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
  assert(!S.format && S.formats == (1u << FILTER_DV) && S.n == 2);
  assert(!S.rows[0].atmos && !S.rows[1].atmos && issued == before);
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
  assert(playing_row(0) && !S.rows[0].dv && !S.rows[0].atmos && !S.formats);
  assert(strstr(S.rows[0].badges, "HDR10") && strstr(S.rows[0].badges, "DD 5.1"));
  chip_go(1);
  layout();
  assert(!S.formats);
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
  free(items);
  cJSON_Delete(arr);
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
  assert(S.n == 4 && S.sort == SORT_ADDON && S.kind[0] == R_PLAIN);
  assert(strstr(S.items[0]->url, "/low") && strstr(S.items[1]->url, "/hd") && strstr(S.items[2]->url, "/uhd"));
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
  streams_close(1);
  sb_streams_warm_clear();

  originalOrder = 0;
  wanted = (BestLangs){0};
  streams_show("series", "test", "test:1:10", "Title", "Episode 10");
  assert(issued == first + 10 && S.sort == SORT_QUALITY);
  finish(issued, 200, "{\"streams\":[{\"url\":\"https://fixture.invalid/early\",\"title\":\"720p\"}]}");
  assert(S.n == 1 && S.kind[0] == R_BEST);
  finish(issued - 1, 200, files);
  assert(S.kind[0] == R_BEST && S.idx > 0 && strstr(S.items[S.idx]->url, "/early"));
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

static void late_focus(void) {
  streams_show("series", "test", "test:1:11", "Title", "Episode 11");
  finish(issued, 200, "{\"streams\":[{\"url\":\"https://fixture.invalid/shared\",\"title\":\"720p\"}]}");
  assert(S.n == 1 && !strcmp(S.items[S.idx]->addon, "Late"));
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
  filters_and_health();
  late_focus();
  assert(!streamLookups && !streamRequests);
  cJSON_Delete(fixtureAddons);
  puts("Stream joins, reuse, scope cancellation, filters, order, provider retries and addon health passed");
}
