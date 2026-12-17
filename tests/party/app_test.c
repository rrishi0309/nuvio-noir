/* The app adapter with an account, a deferred RPC and a player in place of the real ones. */
#include "core/partyapp.h"
#include "core/app.h"
#include "core/i18n.h"
#include "core/nuvio.h"
#include "core/store.h"
#include "core/wsconn.h"
#include "screens/player.h"
#include "platform/plat.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int enabled, opened, connected, result, profile = 1, away, locked, noKeys;
static NvPartyCb reply;
static void *context;
static char method[64];
const char *store_get(const char *k, const char *d) {
  if (!strcmp(k, "partyOn"))
    return enabled ? "true" : "false";
  return profile == 1 && !strcmp(k, "nvPartyDev") ? "origin-test-device" : d;
}
void store_set(const char *k, const char *v) {
  assert(0);
}
int store_flush(void) {
  return 1;
}
int plat_random(void *p, int n) {
  return 0;
}
int acct_is_nuvio(void) {
  return 1;
}
int nv_signed_in(void) {
  return 1;
}
int nv_configured(void) {
  return !noKeys;
}
int nv_profile_can_open(int index) {
  return index > 0 && !locked;
}
const char *nv_user_key(void) {
  return profile == 1 ? "user#1" : "user#2";
}
const char *nv_profile_name(void) {
  return "Test";
}
int nv_profile_current(void) {
  return profile;
}
int nv_profile_count(void) {
  return 0;
}
int nv_profile_get(int i, NvProfile *out) {
  return 0;
}
int nv_party_url(char *out, size_t cap) {
  return snprintf(out, cap, "ws://localhost") > 0;
}
int nv_party_token(char *out, size_t cap) {
  return snprintf(out, cap, "fake") > 0;
}
void nv_party_rpc(const char *fn, const char *json, NvPartyCb cb, void *ud) {
  assert(profile == 1);
  if (!strcmp(fn, "watch_party_join"))
    assert(strstr(json, "ABC234") && strstr(json, "origin-test-device"));
  if (!strcmp(fn, "watch_party_clock")) {
    cb(200, (const unsigned char *)"1700000000000", 13, ud);
    return;
  }
  assert(!reply);
  snprintf(method, sizeof method, "%s", fn);
  reply = cb;
  context = ud;
}
static void respond(const char *fn, const char *json) {
  assert(reply && !strcmp(method, fn));
  NvPartyCb cb = reply;
  reply = NULL;
  cb(200, (const unsigned char *)json, strlen(json), context);
}
int wsconn_supported(void) {
  return 1;
}
int wsconn_connect(const char *url) {
  return connected = 1;
}
int wsconn_send(const char *text) {
  return 1;
}
void wsconn_close(void) {
  connected = 0;
}
void wsconn_poll(WsConnCb cb, void *ud) {}
int app_away(void) {
  return away;
}
double app_now(void) {
  return 10;
}
void partyapp_toast(const char *msg, int ms) {}
const char *T(const char *s) {
  return s;
}
const char *T1(const char *s, const char *k, const char *v) {
  return s;
}
const char *T2(const char *s, const char *k, const char *v, const char *l, const char *w) {
  return s;
}
int video_rate_supported(void) { return 0; }
void player_party_local(PartyLocal *l) {
  memset(l, 0, sizeof *l);
  l->open = l->hasPos = l->rendered = 1;
  l->posMs = 61250;
  snprintf(l->key, sizeof l->key, "movie|tt1||");
}
int player_party_describe(PartyMedia *m) {
  return 0;
}
void player_party_set_rate(float speed) {}
void player_party_reset_rate(void) {}
void player_cast(int cmd, double pos) { assert(cmd != 3); }
void player_party_seek(double pos) { assert(pos >= 0); }
int player_party_open(const PartyMedia *m) {
  assert(!strcmp(m->metaId, "tt1"));
  opened++;
  return 1;
}
static void done(int err, void *ud) {
  result = err;
}

int main(void) {
  partyapp_join("ABC234", done, NULL);
  assert(result == PERR_UNAVAILABLE && !reply);
  enabled = 1;
  noKeys = 1;
  partyapp_join("ABC234", done, NULL);
  assert(result == PARTYAPP_NO_KEYS && !reply);
  noKeys = 0;
  locked = 1;
  partyapp_join("ABC234", done, NULL);
  assert(result == PERR_UNAVAILABLE && !reply);
  locked = 0;
  partyapp_join("https://nuvio.tv/party/abc234", done, NULL);
  respond("watch_party_enabled", "true");
  assert(!partyapp_guest());
  const char *snapshot =
      "{\"party\":{\"id\":\"room\",\"code\":\"ABC234\",\"host_member_id\":\"host\",\"host_only\":true,"
      "\"media\":{\"type\":\"movie\",\"meta_type\":\"movie\",\"meta_id\":\"tt1\"},"
      "\"playback\":{\"seq\":1,\"paused\":true,\"position_ms\":61250,\"rate\":1,\"at\":1700000000000}},"
      "\"member_id\":\"guest\",\"members\":[],\"server_time_ms\":1700000000000}";
  respond("watch_party_join", snapshot);
  assert(result == PERR_NONE && partyapp_active() && partyapp_guest() && opened == 1);
  assert(partyapp_start("movie|tt1||") == 61.25 && !partyapp_start("movie|tt2||"));
  PartyInfo info;
  partyapp_user_seek(61.25, 59.25);
  assert(partyapp_info(&info) && !info.behind);
  partyapp_user_seek(61.25, 59.24);
  partyapp_tick(); /* the user can seek before the first local sample */
  assert(connected);
  assert(partyapp_info(&info) && info.behind);
  partyapp_user_seek(59.24, 61.25);
  assert(partyapp_info(&info) && !info.behind);
  profile = 2;
  assert(!partyapp_active() && !partyapp_guest() && !partyapp_start("movie|tt1||"));
  partyapp_tick();
  assert(!partyapp_active() && !connected);
  profile = 1;
  partyapp_join("ABC234", done, NULL);
  respond("watch_party_enabled", "true");
  partyapp_stop();
  respond("watch_party_join", snapshot);
  assert(!partyapp_active() && opened == 1);
  partyapp_join("ABC234", done, NULL);
  respond("watch_party_enabled", "true");
  locked = 1;
  respond("watch_party_join", snapshot);
  partyapp_tick();
  assert(!partyapp_active() && !connected && opened == 1);
  locked = 0;
  partyapp_join("ABC234", done, NULL);
  respond("watch_party_enabled", "true");
  away = 1;
  respond("watch_party_join", snapshot);
  partyapp_tick();
  assert(!partyapp_active() && !connected && opened == 1);
  puts("party app: ok");
}
