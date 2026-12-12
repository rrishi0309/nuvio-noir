/* Exercise the production stream request machinery with a synthetic transport and store. */
#undef SB_BEST_PURE
#include "../../src/core/stremio.c"
#include <assert.h>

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
  assert(!streamLookups && !streamRequests);
  cJSON_Delete(fixtureAddons);
  puts("Stream prefetch joins, completed reuse, timeout continuation and scope cancellation passed");
}
