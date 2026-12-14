/* Exercise the production stream request machinery with a synthetic transport and store. */
#undef SB_BEST_PURE
#include "../../src/core/stremio.c"
#include <assert.h>

/* Run the TV sheet's key and pointer handlers without a display or a library. */
#define SB_STREAMS_TEST 1
static int watched;
#define lib_toggle_watched(it, videos) ((void)(it), watched++)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/screens/streams.c"
#pragma GCC diagnostic pop
#undef lib_toggle_watched

Screen *app_overlay;
Uint32 SDL_GetTicks(void) { return 0; }
int app_rtl(void) { return 0; }
void app_refresh_boards(void) {}
void app_occluder_drop(void) {}
void nudge_start(Nudge *n, int k) {}
void sglass_bake(SGlass *g, float x, float y, float w, float h) {}
void audiolang_prefetch(const char *type, const char *id) {}
void audiolang_langs(const char *type, const char *id, BestLangs *out) { *out = (BestLangs){0}; }
unsigned audiolang_version(void) { return 0; }
void best_only_langs_sig(char sig[96]) { sig[0] = 0; }
int best_stream_hidden(const Stream *s) { return 0; }
const TvCaps *best_caps(void) { return NULL; }
double best_net_mbps(void) { return 0; }
int best_dur(const cJSON *meta, const char *type) { return 45; }
FmtFactsInput fmtfacts_setup(int durMin, const char *audioLang) { return (FmtFactsInput){ .durMin = durMin }; }

static cJSON *fixtureAddons;
static double now;
static unsigned scope = 1, issued, promoted;
static int timedOut, allowP2p;
static struct {
  NetCb cb;
  void *ud;
  int timeout, bg, cancelled;
} wire[32];

double app_now(void) { return now; }
const char *nv_user_key(void) { return "fixture"; }
unsigned store_stream_scope(void) { return scope; }
cJSON *store_node(const char *key) { return !strcmp(key, "addons") ? fixtureAddons : NULL; }
const char *store_get(const char *key, const char *fallback) {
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
  "\"mediaInfo\":{\"video\":{\"codec\":\"dvhe.08.06\",\"height\":1080},"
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
  retry_empty();
  assert(!streamLookups && !streamRequests);
  cJSON_Delete(fixtureAddons);
  puts("Stream prefetch joins, completed reuse, timeout continuation, scope cancellation and empty retry passed");
}
