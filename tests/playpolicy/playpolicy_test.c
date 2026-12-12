#include "core/addons.h"
#include "core/anime_addon.h"
#include "core/best.h"
#include "core/i18n.h"
#include "core/nuvio.h"
#include "core/p2p.h"
#include "core/playpolicy.h"
#include "platform/mem.h"
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static cJSON *state;
static const char *streamType;

const char *store_get(const char *key, const char *def) {
  return strcmp(key, "prefStreamType") ? def : streamType;
}
cJSON *store_node(const char *key) {
  return cJSON_GetObjectItemCaseSensitive(state, key);
}
cJSON *store_branch(const char *key, int array) {
  assert(!array && !strcmp(key, "streams"));
  return store_node(key);
}
int store_set_node(const char *key, cJSON *node) {
  assert(node == store_node(key));
  return 1;
}
cJSON *anime_addons_merge(cJSON *raw) {
  return raw;
}
int anime_addon_is_local(const cJSON *addon) {
  (void)addon;
  return 0;
}
const char *nv_user_key(void) {
  abort();
}
const TvCaps *best_caps(void) {
  return NULL;
}
int best_rate(const Stream *s, const TvCaps *c, double mbps, double durMin, BestRate *out) {
  (void)s;
  (void)c;
  (void)mbps;
  (void)durMin;
  (void)out;
  abort();
}
int best_stream_hidden(const Stream *s) {
  (void)s;
  return 0;
}
StreamCache best_stream_cache(const Stream *s, char *service, size_t cap) {
  (void)s;
  (void)service;
  (void)cap;
  return STREAM_CACHE_UNKNOWN;
}
const char *T(const char *text) {
  return text;
}
const char *store_data_dir(void) {
  abort();
}
long cache_cap_bytes(void) {
  abort();
}
long cache_kept_bytes(void) {
  abort();
}
void plat_thread_background(int nice) {
  (void)nice;
  abort();
}
int plat_mem_free_mb(void) {
  abort();
}
int plat_mem_total_mb(void) {
  abort();
}
Uint32 SDL_GetTicks(void) {
  abort();
}
char *SDL_GetBasePath(void) {
  abort();
}
void SDL_free(void *p) {
  free(p);
}

static void playback_policy(void) {
  const Stream inputs[] = {
    { .p2p = 1, .url = "https://video.example.test/file" },
    { .url = "p2p://0123456789abcdef0123456789abcdef01234567/0?", .size = 35e9 },
    { .url = "MAGNET:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567" },
    { .ext = "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567" },
    { .url = "http://127.0.0.1:1234/stream/torrent-fixture" },
    { .url = "https://video.example.test/resolve/0123456789abcdef0123456789abcdef01234567" },
    { .url = "http://127.0.0.1:1234/s/1/header-proxy" },
    { .url = "https://video.example.test/stream/cached-fixture" },
    { .url = "ytid:fixture" },
  };
  streamType = "debrid";
  for (size_t i = 0; i < sizeof inputs / sizeof *inputs; i++)
    assert(sb_playback_allows(&inputs[i]) == (i >= 5));
  assert(!sb_playback_allows_url("http://localhost:8123/stream/fallback"));
  streamType = "both";
  assert(sb_playback_allows(&inputs[1]));
  streamType = "p2p";
  assert(sb_playback_allows(&inputs[1]) && sb_playback_allows(&inputs[5]));
}

static void startup_rescue(void) {
  const char *url = "https://video.example.test/opaque";
  SbStartup direct = { 0 };
  assert(sb_playback_rescue_candidate(direct, url, "-1 "));
  assert(sb_playback_rescue_candidate(direct, url, "201 unsupported video codec; 203 Codec"));
  const char *errors[] = { "", "load failed", "no media service", "-1 Network", "301", "201 Codec; 302",
                           "702 Resume error", "-1 ; 702", "107", "108", "400" };
  for (size_t i = 0; i < sizeof errors / sizeof *errors; i++)
    assert(!sb_playback_rescue_candidate(direct, url, errors[i]));
  SbStartup blocked[] = { { .pictured = 1 }, { .trailer = 1 }, { .hls = 1 }, { .p2p = 1 },
                          { .alternate = 1 }, { .converted = 1 }, { .seeking = 1 } };
  for (size_t i = 0; i < sizeof blocked / sizeof *blocked; i++)
    assert(!sb_playback_rescue_candidate(blocked[i], url, "-1"));
  assert(!sb_playback_rescue_candidate(direct, "http://127.0.0.1:5000/stream/movie.mkv", "-1"));
  assert(!sb_playback_rescue_candidate(direct, "file:///movie.mp4", "-1"));
  assert(sb_playback_rescue_file(206, MKV_FILE_MATROSKA));
  assert(sb_playback_rescue_file(206, MKV_FILE_MP4));
  assert(!sb_playback_rescue_file(206, MKV_FILE_PENDING));
  assert(!sb_playback_rescue_file(206, MKV_FILE_UNKNOWN));
  int status[] = { 0, 200, 204, 302, 400, 403, 404, 429, 500 };
  for (size_t i = 0; i < sizeof status / sizeof *status; i++)
    assert(!sb_playback_rescue_file(status[i], MKV_FILE_MP4));
}

static void rescue_audio(void) {
  const unsigned receiver = SOUND_PASS_DTS | SOUND_PASS_DTSHD | SOUND_PASS_TRUEHD;
  assert(sb_rescue_convert_audio("A_FLAC", 0, 0, 0));
  assert(sb_rescue_convert_audio("A_ALAC", receiver, 0, 0));
  assert(sb_rescue_convert_audio("A_OPUS", 0, 0, 0));
  assert(sb_rescue_convert_audio("A_VORBIS", 0, 0, 0));
  assert(sb_audio_extra_decoder("opus") && !sb_audio_extra_decoder("A_OPUS_FAKE"));
  assert(!sb_rescue_convert_audio("A_EAC3", 0, 1, 1));
  assert(!sb_rescue_convert_audio("A_AAC", 0, 0, 0));
  assert(!sb_rescue_convert_audio("A_DTS", receiver, 0, 0));
  assert(!sb_rescue_convert_audio("A_TRUEHD", receiver, 0, 0));
  assert(sb_rescue_convert_audio("A_TRUEHD", 0, 0, 0));
  assert(sb_rescue_convert_audio("A_DTS", 0, 0, 0));
  assert(sb_rescue_convert_audio("A_DTS", receiver, 1, 0)); /* Convert */
  assert(!sb_rescue_convert_audio("A_DTS", 0, 2, 1)); /* Off */
}

static void resume_policy(void) {
  state = cJSON_Parse("{\"user\":{\"_id\":\"fixture-account\"},"
                     "\"addons\":[{\"manifest\":{\"name\":\"Fixture addon\"}}],"
                     "\"streams\":{\"show_episode\":{\"acct\":\"fixture-account\",\"addon\":\"Fixture addon\","
                     "\"url\":\"p2p://0123456789abcdef0123456789abcdef01234567/0?\",\"size\":35000000000}}}");
  assert(state);
  Stream out;
  streamType = "debrid";
  assert(sb_resume_lookup("show", "episode", &out) == RESUME_P2P_BLOCKED);
  assert(!sb_resume_stream("show", "episode", &out));
  assert(sb_resume_lookup("show", "other-episode", &out) == RESUME_UNAVAILABLE);

  streamType = "both";
  assert(sb_resume_stream("show", "episode", &out) && out.p2p && out.size == 35e9);
  snprintf(out.url, sizeof out.url, "https://video.example.test/opaque-p2p-link");
  sb_remember_stream("show", "episode", &out);
  streamType = "debrid";
  assert(sb_resume_lookup("show", "episode", &out) == RESUME_P2P_BLOCKED);

  out.p2p = 0;
  snprintf(out.url, sizeof out.url, "https://video.example.test/debrid-link");
  sb_remember_stream("show", "episode", &out);
  assert(sb_resume_stream("show", "episode", &out) && !out.p2p);
  unsigned before = sb_resume_version();
  sb_forget_rejected_stream("show", "episode", "https://video.example.test/different");
  sb_forget_rejected_stream("show", "another", out.url);
  assert(sb_resume_version() == before && sb_resume_stream("show", "episode", &out));
  sb_forget_rejected_stream("show", "episode", out.url);
  assert(sb_resume_version() == before + 1 && !sb_resume_stream("show", "episode", &out));
  cJSON_Delete(state);
}

static void engine_rejected(void *ud, const char *url, const char *error, uint64_t size) {
  int *calls = ud;
  assert(!url && error && strstr(error, "Debrid only") && !size);
  ++*calls;
}

static void engine_policy(void) {
  int calls = 0;
  streamType = "debrid";
  p2p_resolve("p2p://0123456789abcdef0123456789abcdef01234567/0?", engine_rejected, &calls);
  assert(calls == 1 && !p2p_status()[0]);
}

int main(void) {
  playback_policy();
  startup_rescue();
  rescue_audio();
  resume_policy();
  engine_policy();
  puts("playback policy tests passed");
}
