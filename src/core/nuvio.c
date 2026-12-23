/* The Nuvio account (see nuvio.h). Nuvio's server is Supabase: every call is a POST with the app key and a bearer
   token, the data calls are RPCs under /rest/v1/rpc. The address and key come from the private keys file
   (tools/build.sh), never from the repo.

   Sync pulls before sending local edits. The keys from the previous pull help track removals made on the phone. */
#include "core/nuvio.h"
#include "core/app.h"
#include "core/sync.h"
#include <limits.h>
#include <math.h>
#include "core/stremio.h"
#include "core/nuvio_merge.h"
#include "core/nuvio_home.h"
#include "core/recs.h"
#include "core/tmdb.h"
#include "screens/player.h"
#include "platform/plat.h"
#include "core/net.h"
#include "core/url.h"
#include "core/store.h"
#include "core/json.h"
#include "sbkeys.h"
#include "cJSON.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <sys/stat.h>

/* ---- server settings ------------------------------------------------------------------------- */
static char nvUrl[200], nvFallback[200], nvKey[600], nvLinkBase[200];
static int nvInit;
static void unscr(const unsigned char *s, const unsigned char *pad, int n, char *out, size_t cap) {
  int i;
  for (i = 0; i < n && i + 1 < (int)cap; i++)
    out[i] = (char)(s[i] ^ pad[i % 32]);
  out[i] = 0;
  size_t l = strlen(out);
  while (l && out[l - 1] == '/')
    out[--l] = 0;
}
static void init(void) {
  if (nvInit)
    return;
  nvInit = 1;
  unscr(SBK_NUVIO_SUPABASE_URL, SBK_NUVIO_SUPABASE_URL_PAD, SBK_NUVIO_SUPABASE_URL_LEN, nvUrl, sizeof nvUrl);
  unscr(SBK_NUVIO_SUPABASE_FALLBACK_URL, SBK_NUVIO_SUPABASE_FALLBACK_URL_PAD, SBK_NUVIO_SUPABASE_FALLBACK_URL_LEN,
        nvFallback, sizeof nvFallback);
  unscr(SBK_NUVIO_SUPABASE_ANON_KEY, SBK_NUVIO_SUPABASE_ANON_KEY_PAD, SBK_NUVIO_SUPABASE_ANON_KEY_LEN, nvKey,
        sizeof nvKey);
  unscr(SBK_DEVICE_LOGIN_WEB_BASE_URL, SBK_DEVICE_LOGIN_WEB_BASE_URL_PAD, SBK_DEVICE_LOGIN_WEB_BASE_URL_LEN, nvLinkBase,
        sizeof nvLinkBase);
  if (!nvLinkBase[0])
    snprintf(nvLinkBase, sizeof nvLinkBase, "https://nuvio.tv/link");
  if (getenv("SB_NV_URL")) {
    snprintf(nvUrl, sizeof nvUrl, "%s", getenv("SB_NV_URL"));
    snprintf(nvKey, sizeof nvKey, "%s", getenv("SB_NV_KEY") ? getenv("SB_NV_KEY") : "k");
    snprintf(nvFallback, sizeof nvFallback, "%s", getenv("SB_NV_URL2") ? getenv("SB_NV_URL2") : "");
  } /* development: tests/nuvio's server */
}
int nv_configured(void) {
  init();
  return nvUrl[0] && nvKey[0];
}

/* ---- requests -------------------------------------------------------------------------------- */
enum { BEAR_KEY, BEAR_USER, BEAR_QR };
typedef void (*RawCb)(int st, const cJSON *j, void *ud);
typedef void (*BodyCb)(int st, const unsigned char *b, size_t n,
                       void *ud); /* the big answers: copied and parsed on a thread */
typedef struct NvReq {
  char path[400];
  char *body;
  int bear, retried, fb, get, writeGen, refresh;
  unsigned authGen, loginGen;
  RawCb cb;
  BodyCb bcb;
  void *ud;
} NvReq;
static char qrBearer[2048];
static int lost;
static unsigned authGen = 1, loginGen = 1;
static int syncGen = 1; /* moves with the profile */
static unsigned credsGen;
static double credsAt = -1;
static int hasTmdb;
static void invalidate_profile(void) {
  syncGen++;
  credsGen++;
  credsAt = -1;
  hasTmdb = 0;
  store_remove("nvHasTmdb"); /* older builds kept this hint across profiles */
  tmdb_key_drop_nuvio();
}
static unsigned locksGeneration;
static cJSON *verifiedPins, *pinDeadlines;
static void send_req(NvReq *r);
static void refresh_then(NvReq *r);
static void keep_late_tokens(const NvReq *r, const unsigned char *b, size_t n);
static void finish(NvReq *r, int st, const cJSON *j) {
  if (r->bcb)
    r->bcb(st, NULL, 0, r->ud);
  else if (r->cb)
    r->cb(st, j, r->ud);
  free(r->body);
  free(r);
}
static void on_resp(int st, const unsigned char *b, size_t n, void *ud) {
  NvReq *r = ud;
  if (r->authGen && r->authGen != authGen) {
    if (r->refresh) {
      r->cb = NULL;
      if (st == 200)
        keep_late_tokens(r, b, n);
    }
    finish(r, -1, NULL);
    return;
  }
  if (r->loginGen && r->loginGen != loginGen) {
    finish(r, -1, NULL);
    return;
  }
  if (!r->writeGen && (st == 0 || st == 408 || st >= 500) && !r->fb && nvFallback[0]) {
    r->fb = 1;
    send_req(r);
    return;
  } /* the second address on a network failure or a server error */
  if (st == 401 && r->bear == BEAR_USER && !r->retried) {
    r->retried = 1;
    refresh_then(r);
    return;
  }
  if (st < 200 || st >= 300)
    fprintf(stderr, "[nuvio] %s: HTTP %d\n", r->path, st);
  if (r->bcb) {
    r->bcb(st, b, n, r->ud);
    free(r->body);
    free(r);
    return;
  }
  cJSON *j = b && n ? cJSON_ParseWithLength((const char *)b, n) : NULL;
  finish(r, st, j);
  cJSON_Delete(j);
}
static void send_req(NvReq *r) {
  if ((r->authGen && r->authGen != authGen) || (r->writeGen && r->writeGen != syncGen)) {
    finish(r, -1, NULL);
    return;
  }
  char url[700], hdr[3000];
  snprintf(url, sizeof url, "%s%s", r->fb ? nvFallback : nvUrl, r->path);
  const char *bearer = r->bear == BEAR_USER ? store_get("nvAccess", nvKey) : r->bear == BEAR_QR ? qrBearer : nvKey;
  snprintf(hdr, sizeof hdr, "apikey: %s\nAuthorization: Bearer %s\nAccept: application/json", nvKey, bearer);
  net_account(url, hdr, r->get ? NULL : r->body, 25000, on_resp, r);
}
static void post_str(const char *path, char *bodyOwned, int bear, RawCb cb, BodyCb bcb, void *ud, int writeGen, unsigned attempt) {
  init();
  NvReq *r = calloc(1, sizeof *r);
  snprintf(r->path, sizeof r->path, "%s", path);
  r->body = bodyOwned;
  r->bear = bear;
  if (bear == BEAR_USER)
    r->authGen = authGen;
  r->cb = cb;
  r->bcb = bcb;
  r->ud = ud;
  r->writeGen = writeGen;
  r->loginGen = attempt;
  if (!nv_configured()) {
    finish(r, 0, NULL);
    return;
  }
  if (bear == BEAR_USER && (!store_get("nvRefresh", NULL) || lost)) {
    finish(r, 401, NULL);
    return;
  }
  if (bear == BEAR_USER && atof(store_get("nvExp", "0")) < (double)time(NULL) + 60) {
    refresh_then(r);
    return;
  } /* about to run out: renewed first */
  send_req(r);
}
static void post(const char *path, cJSON *body, int bear, RawCb cb, void *ud) { /* takes body */
  char *t = body ? cJSON_PrintUnformatted(body) : strdup("{}");
  cJSON_Delete(body);
  post_str(path, t, bear, cb, NULL, ud, 0, 0);
}
static void table_get(const char *table, const char *query, RawCb cb,
                      void *ud) { /* a table read: GET /rest/v1/<table>?<query> */
  init();
  NvReq *r = calloc(1, sizeof *r);
  snprintf(r->path, sizeof r->path, "/rest/v1/%s?%s", table, query);
  r->body = strdup("");
  r->get = 1;
  r->bear = BEAR_USER;
  r->authGen = authGen;
  r->cb = cb;
  r->ud = ud;
  if (!nv_configured() || !store_get("nvRefresh", NULL) || lost) {
    finish(r, 401, NULL);
    return;
  }
  if (atof(store_get("nvExp", "0")) < (double)time(NULL) + 60) {
    refresh_then(r);
    return;
  }
  send_req(r);
}
static void rpc(const char *fn, cJSON *params, RawCb cb, void *ud) {
  char p[128];
  snprintf(p, sizeof p, "/rest/v1/rpc/%s", fn);
  post(p, params ? params : cJSON_CreateObject(), BEAR_USER, cb, ud);
}
static void rpc_body(const char *fn, char *body, BodyCb cb, void *ud, int writeGen) {
  char p[128];
  snprintf(p, sizeof p, "/rest/v1/rpc/%s", fn);
  post_str(p, body, BEAR_USER, NULL, cb, ud, writeGen, 0);
}

/* the session: kept fresh with the refresh token; requests that arrive meanwhile wait for it */
static NvReq *waiting[64];
static int nWaiting, refreshing;
static void invalidate_auth(void) {
  authGen++;
  cJSON_Delete(verifiedPins);
  verifiedPins = NULL;
  cJSON_Delete(pinDeadlines);
  pinDeadlines = NULL;
  refreshing = 0;
  NvReq *cancelled[64];
  int n = nWaiting;
  memcpy(cancelled, waiting, sizeof(NvReq *) * n);
  nWaiting = 0;
  for (int i = 0; i < n; i++)
    finish(cancelled[i], -1, NULL);
}
static void keep_tokens(const cJSON *j) {
  const cJSON *s = js_obj(j, "session");
  const cJSON *src = js_str(j, "access_token", NULL) ? j : s;
  const char *at = js_str(src, "access_token", NULL), *rt = js_str(src, "refresh_token", NULL);
  if (!at)
    return;
  store_set("nvAccess", at);
  if (rt && *rt)
    store_set("nvRefresh", rt);
  double exp = js_num(src, "expires_at", 0);
  if (!exp)
    exp = (double)time(NULL) + js_num(src, "expires_in", 3600);
  char e[32];
  snprintf(e, sizeof e, "%.0f", exp);
  store_set("nvExp", e);
  const cJSON *u = js_obj(src, "user");
  if (u) {
    cJSON *keep = cJSON_CreateObject();
    cJSON_AddStringToObject(keep, "id", js_str(u, "id", ""));
    cJSON_AddStringToObject(keep, "email", js_str(u, "email", ""));
    store_set_node("nvUser", keep);
  }
  store_flush();
}
/* A renewal answered after the viewer opened the other service. The server retired the old refresh token when it
   answered, so the kept session takes the new one (a session signed out or replaced meanwhile does not). */
static void keep_late_tokens(const NvReq *r, const unsigned char *b, size_t n) {
  cJSON *sent = cJSON_Parse(r->body);
  if (!strcmp(js_str(sent, "refresh_token", ""), store_get("nvRefresh", "-"))) {
    cJSON *j = b && n ? cJSON_ParseWithLength((const char *)b, n) : NULL;
    keep_tokens(j);
    cJSON_Delete(j);
  }
  cJSON_Delete(sent);
}
/* The account server names the reason it ends a session. A proxy's or a firewall's page with the same status does not,
   and must not sign the viewer out: that erases the profile's data from this TV. */
static int session_refused(int st, const cJSON *j) {
  return (st == 400 || st == 401 || st == 403) &&
         (cJSON_HasObjectItem(j, "error") || cJSON_HasObjectItem(j, "error_code") || cJSON_HasObjectItem(j, "code"));
}
static void on_refresh(int st, const cJSON *j, void *ud) {
  (void)ud;
  refreshing = 0;
  int ok = st == 200 && js_str(j, "access_token", NULL);
  if (ok)
    keep_tokens(j);
  else if (session_refused(st, j)) {
    lost = 1;
    invalidate_profile();
    fprintf(stderr, "[nuvio] the session was refused (HTTP %d): signed out\n", st);
  }
  int n = nWaiting;
  NvReq *w[64];
  memcpy(w, waiting, sizeof(NvReq *) * n);
  nWaiting = 0;
  for (int i = 0; i < n; i++) {
    if (ok) {
      w[i]->retried = 1;
      send_req(w[i]);
    } else
      finish(w[i], st ? 401 : 0, NULL);
  }
}
static void refresh_then(NvReq *r) {
  if (nWaiting < 64)
    waiting[nWaiting++] = r;
  else {
    finish(r, 0, NULL);
    return;
  }
  if (refreshing)
    return;
  refreshing = 1;
  cJSON *b = cJSON_CreateObject();
  cJSON_AddStringToObject(b, "refresh_token", store_get("nvRefresh", ""));
  NvReq *q = calloc(1, sizeof *q);
  snprintf(q->path, sizeof q->path, "/auth/v1/token?grant_type=refresh_token");
  q->body = cJSON_PrintUnformatted(b);
  cJSON_Delete(b);
  q->bear = BEAR_KEY;
  q->authGen = authGen;
  q->refresh = 1;
  q->cb = on_refresh;
  send_req(q);
}

/* Watch Together. Bind writes (including retries after a refresh) to this profile.
   The socket always uses TLS on the configured account server, never an invite address. */
static int party_session(void) {
  return nv_configured() && acct_is_nuvio() && nv_profile_can_open(nv_profile_current()) &&
         !strncmp(nvUrl, "https://", 8) && nvUrl[8] && !strpbrk(nvUrl + 8, "/@?#\\ \r\n\t");
}
void nv_party_rpc(const char *fn, const char *json, NvPartyCb cb, void *ud) {
  if (!party_session() || !fn || strncmp(fn, "watch_party_", 12) ||
      fn[strspn(fn, "abcdefghijklmnopqrstuvwxyz_")]) {
    cb(0, NULL, 0, ud);
    return;
  }
  char *body = strdup(json && *json ? json : "{}");
  if (!body) {
    cb(0, NULL, 0, ud);
    return;
  }
  rpc_body(fn, body, cb, ud, syncGen);
}
int nv_party_token(char *out, size_t cap) {
  const char *t = store_get("nvAccess", NULL);
  if (!party_session() || !t || !*t || strlen(t) >= cap)
    return 0;
  snprintf(out, cap, "%s", t);
  return 1;
}
int nv_party_url(char *out, size_t cap) {
  if (!party_session())
    return 0;
  int prefix = snprintf(out, cap, "wss://%s/realtime/v1/websocket?nuvio_realtime=1&apikey=", nvUrl + 8);
  if (prefix < 0 || (size_t)prefix >= cap)
    return 0;
  size_t n = (size_t)prefix;
  for (const char *k = nvKey; *k; k++) {
    unsigned char c = (unsigned char)*k;
    int safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '-' || c == '_' || c == '.' || c == '~';
    if (cap - n < 4)
      return 0;
    n += (size_t)(safe ? snprintf(out + n, cap - n, "%c", c) : snprintf(out + n, cap - n, "%%%02X", c));
  }
  if (cap - n < sizeof "&vsn=1.0.0")
    return 0;
  memcpy(out + n, "&vsn=1.0.0", sizeof "&vsn=1.0.0");
  return 1;
}

/* ---- account --------------------------------------------------------------------------------- */
int nv_signed_in(void) {
  return store_get("nvRefresh", NULL) != NULL && !lost;
}
int nv_session_lost(void) {
  return lost;
}
const char *nv_email(void) {
  return js_str(store_node("nvUser"), "email", "");
}
static const char *const SCOPED[] = { "addons",     "lib",       "streams",   "recsDismissed", "recsDismissedTT", "cwDismissed", "historyHidden", "searchHistory", "searchHistoryOff",
  "partyOn", "nvPartyDev",
  "discoverMovie", "discoverTV", "seriesTrackPrefs", "rememberSeriesTracks",
  "episodeOrders", "releaseGroups", "tvMix",
  "episodeGuide", "homeRows", "liveRows", "recentChannels", "tvReminders", "savedCollections", "sceneMarks",
  "remoteRed", "remoteGreen", "remoteYellow", "remoteBlue", "preserveAddonOrder",
                                      "nvLastSync", "nvLastSyncError", "nvSyncState", "recsLang1", "recsLang2", "recsLang3",     "recsLang4",
                                      "recsLang5",  "recsLang6", "recsLang7", "recsLang8",     "nvHomeCats", "nvTmdbValidated" };
/* (For You's languages are each profile's own: one watches Hindi and Malayalam, another Tamil. The ones chosen before
   this stay with the profile that was in use; the others start on Automatic. The region stays the TV's) */
#define NSCOPED ((int)(sizeof SCOPED / sizeof *SCOPED))
void nv_scope(int index, char *out, size_t cap) { /* the file names of a profile's own data */
  char o[96];
  size_t k = 0;
  for (const char *p = store_get("nvOwner", ""); *p && k + 1 < sizeof o; p++)
    if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-')
      o[k++] = *p;
  o[k] = 0;
  snprintf(out, cap, "nv-%s-p%d", o, index);
}
void nv_logout(void) {
  nv_login_cancel();
  const char *access = store_get("nvAccess", NULL);
  if (access && *access && !lost && nv_configured()) {
    char url[700], headers[3000];
    snprintf(url, sizeof url, "%s/auth/v1/logout?scope=local", nvUrl);
    snprintf(headers, sizeof headers, "apikey: %s\nAuthorization: Bearer %s\nAccept: application/json", nvKey, access);
    net_account(url, headers, "{}", 25000, NULL, NULL);
  }
  static const char *const k[] = { "nvAccess",  "nvRefresh", "nvExp",    "nvUser",  "nvProfiles",
                                   "nvProfile", "nvOwner",   "acctKind", "nvAvCat", "nvAvAt" };
  for (unsigned i = 0; i < sizeof k / sizeof *k; i++)
    store_remove(k[i]);
  for (int i = 0; i < NSCOPED; i++)
    if (strncmp(SCOPED[i], "recsLang", 8))
      store_remove(SCOPED[i]); /* (the languages in use stay: a preference of the TV's too, not the account's data) */
  invalidate_profile();
  store_scope_forget("nv-");
  store_flush();
  store_forget_copies(); /* (the old copies of state.json keep the session) */
  lost = 0;
  invalidate_auth();
  lib_invalidate();
  recs_account_changed();
}

/* ---- two services on one device ---------------------------------------------------------------- */
/* one is in use (acctKind); the other's own data waits in a file: Stremio's in acct/stremio.json, a Nuvio profile's in
   its usual one. Nuvio's session keys have names of their own and simply stay. A Stremio user who never adds Nuvio
   never comes here */
static const char *const ACCT_KEYS[] = {
  "authKey",         "user",        "addons",     "lib",        "streams",  "recsDismissed",
  "recsDismissedTT", "cwDismissed", "historyHidden", "searchHistory", "searchHistoryOff",
  "discoverMovie", "discoverTV", "nvLastSync", "nvLastSyncError", "nvSyncState", "spProfiles", "spProfile",
  "partyOn", "nvPartyDev",
  "nvTmdbValidated", "seriesTrackPrefs", "rememberSeriesTracks",
  "episodeOrders", "releaseGroups", "tvMix",
  "episodeGuide", "homeRows", "liveRows", "recentChannels", "tvReminders", "savedCollections", "sceneMarks",
  "remoteRed", "remoteGreen", "remoteYellow", "remoteBlue", "preserveAddonOrder"
}; /* (a Stremio account's profiles go with it) */
#define NACCT ((int)(sizeof ACCT_KEYS / sizeof *ACCT_KEYS))
static int stremio_file(void) {
  char p[1400];
  struct stat st;
  snprintf(p, sizeof p, "%s/acct/stremio.json", store_data_dir());
  return stat(p, &st) == 0;
}
static int nuvio_kept(void) {
  return nv_signed_in() && nv_profile_current() > 0;
}
int acct_other_kept(void) {
  return acct_is_nuvio() ? stremio_file() : nuvio_kept();
}
static void acct_moved(void) {
  invalidate_profile();
  invalidate_auth();
  sb_account_moved();
  store_flush();
  lib_invalidate();
  recs_account_changed();
}
void acct_switch(void) {
  if (!acct_other_kept())
    return;
  char s[160];
  nv_scope(nv_profile_current(), s, sizeof s);
  if (acct_is_nuvio()) {
    store_scope_swap(s, "stremio", ACCT_KEYS, NACCT);
    store_remove("acctKind");
  } else {
    store_scope_swap("stremio", s, ACCT_KEYS, NACCT);
    store_set("acctKind", "nuvio");
  }
  acct_moved();
}
void acct_begin_add(void) {
  char s[160];
  nv_scope(nv_profile_current(), s, sizeof s); /* (to a name no file has: nothing comes back) */
  if (acct_is_nuvio()) {
    store_scope_swap(s, "none", ACCT_KEYS, NACCT);
    store_remove("acctKind");
  } else
    store_scope_swap("stremio", "none", ACCT_KEYS, NACCT);
  acct_moved();
}
int acct_restore_kept(void) {
  if (acct_is_nuvio() || sb_auth_key())
    return 0;
  if (stremio_file())
    store_scope_swap(NULL, "stremio", ACCT_KEYS, NACCT);
  else if (nuvio_kept()) {
    char s[160];
    nv_scope(nv_profile_current(), s, sizeof s);
    store_scope_swap(NULL, s, ACCT_KEYS, NACCT);
    store_set("acctKind", "nuvio");
  } else
    return 0;
  acct_moved();
  return 1;
}

/* sign-in with the code: an anonymous session first (the code is asked for under it), then Nuvio's device login */
typedef struct {
  NvDoneCb cb;
  void *ud;
  unsigned attempt;
  int triedAnonymous;
} Box;
static char qrNonce[48], qrDevice[160], qrUser[32], qrLink[400];
static double qrPoll = 3;
void nv_login_cancel(void) {
  loginGen++;
  qrBearer[0] = qrNonce[0] = qrDevice[0] = qrUser[0] = qrLink[0] = 0;
}

static void login_post(const char *path, cJSON *body, int bear, RawCb cb, Box *x) {
  char *text = body ? cJSON_PrintUnformatted(body) : strdup("{}");
  cJSON_Delete(body);
  post_str(path, text, bear, cb, NULL, x, 0, x->attempt);
}
const char *nv_qr_code(void) {
  return qrUser;
}
const char *nv_qr_link(void) {
  return qrLink;
}
double nv_qr_poll_s(void) {
  return qrPoll;
}
static int make_nonce(void) {
  unsigned char random[20];
  if (!plat_random(random, sizeof random))
    return 0;
  for (size_t i = 0; i < sizeof random; i++)
    snprintf(qrNonce + 2 * i, 3, "%02x", random[i]);
  return 1;
}
static void on_qr_session(int st, const cJSON *j, void *ud) {
  Box *x = ud;
  if (x->attempt != loginGen) {
    free(x);
    return;
  }
  const cJSON *row = cJSON_IsArray(j) ? cJSON_GetArrayItem(j, 0) : j;
  const char *dc = js_str(row, "device_code", NULL), *uc = js_str(row, "user_code", NULL),
             *link = js_str(row, "verification_uri_complete", NULL);
  if (st != 200 || !dc || !uc || !link) {
    x->cb(0, "Couldn\xe2\x80\x99t get a sign-in code", x->ud);
    free(x);
    return;
  }
  snprintf(qrDevice, sizeof qrDevice, "%s", dc);
  snprintf(qrUser, sizeof qrUser, "%s", uc);
  snprintf(qrLink, sizeof qrLink, "%s", link);
  qrPoll = js_num(row, "poll_interval_seconds", 3);
  if (qrPoll < 2)
    qrPoll = 2;
  x->cb(1, NULL, x->ud);
  free(x);
}
static void start_session(Box *x) {
  cJSON *p = cJSON_CreateObject();
  cJSON_AddStringToObject(p, "p_device_nonce", qrNonce);
  cJSON_AddStringToObject(p, "p_redirect_base_url", nvLinkBase);
  cJSON_AddStringToObject(p, "p_device_type", "tv");
  cJSON_AddStringToObject(p, "p_device_name", plat_device_name());
  login_post("/rest/v1/rpc/start_device_login_session", p, BEAR_QR, on_qr_session, x);
}
static void on_anon(int st, const cJSON *j, void *ud) {
  Box *x = ud;
  if (x->attempt != loginGen) {
    free(x);
    return;
  }
  const char *at = js_str(j, "access_token", NULL);
  if (st == 200 && at) {
    snprintf(qrBearer, sizeof qrBearer, "%s", at);
    start_session(x);
    return;
  }
  if (!x->triedAnonymous) {
    x->triedAnonymous = 1;
    login_post("/auth/v1/token?grant_type=anonymous", NULL, BEAR_KEY, on_anon, x);
    return;
  } /* (the second way in, once) */
  x->cb(0, "Couldn\xe2\x80\x99t reach Nuvio", x->ud);
  free(x);
}
void nv_qr_start(NvDoneCb cb, void *ud) {
  nv_login_cancel();
  if (!nv_configured()) {
    cb(0, "This build has no Nuvio settings", ud);
    return;
  }
  if (!make_nonce()) {
    cb(0, "Couldn\xe2\x80\x99t create a secure code. Try again.", ud);
    return;
  }
  Box *x = calloc(1, sizeof *x);
  x->cb = cb;
  x->ud = ud;
  x->attempt = loginGen;
  cJSON *b = cJSON_CreateObject();
  cJSON *d = cJSON_AddObjectToObject(b, "data");
  cJSON_AddStringToObject(d, "tv_client", "webos");
  login_post("/auth/v1/signup", b, BEAR_KEY, on_anon, x);
}
static void replace_session(const cJSON *j) {
  lost = 0;
  invalidate_profile();
  store_remove("nvTmdbValidated");
  cJSON *profile;
  cJSON_ArrayForEach(profile, store_node("nvProfiles"))
    cJSON_DeleteItemFromObjectCaseSensitive(profile, "movieGenres");
  keep_tokens(j);
  store_set("acctKind", "nuvio");
  store_flush();
  invalidate_auth();
}
static void on_exchange(int st, const cJSON *j, void *ud) {
  Box *x = ud;
  if (x->attempt != loginGen) {
    free(x);
    return;
  }
  const cJSON *s = js_obj(j, "session");
  const cJSON *src = js_str(j, "access_token", NULL) ? j : s;
  if (st == 200 && js_str(src, "access_token", NULL) && js_str(src, "refresh_token", NULL)) {
    nv_login_cancel();
    replace_session(j);
    x->cb(1, NULL, x->ud);
  } else
    x->cb(0, "Sign-in failed", x->ud);
  free(x);
}
static void on_poll(int st, const cJSON *j, void *ud) {
  Box *x = ud;
  if (x->attempt != loginGen) {
    free(x);
    return;
  }
  const cJSON *row = cJSON_IsArray(j) ? cJSON_GetArrayItem(j, 0) : j;
  const char *status = js_str(row, "status", "");
  if (st == 200 && !strcmp(status, "approved")) {
    cJSON *b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "code", qrDevice);
    cJSON_AddStringToObject(b, "device_nonce", qrNonce);
    login_post("/functions/v1/tv-logins-exchange", b, BEAR_QR, on_exchange, x);
    return;
  }
  double pi = js_num(row, "poll_interval_seconds", 0);
  if (pi >= 2)
    qrPoll = pi;
  if (st == 200 && (!strcmp(status, "expired") || !strcmp(status, "used") || !strcmp(status, "cancelled")))
    x->cb(0, "expired", x->ud);
  else
    x->cb(0, st == 200 ? "pending" : "network", x->ud);
  free(x);
}
void nv_qr_poll(NvDoneCb cb, void *ud) {
  Box *x = calloc(1, sizeof *x);
  x->cb = cb;
  x->ud = ud;
  x->attempt = loginGen;
  if (!qrDevice[0]) {
    cb(0, "expired", ud);
    free(x);
    return;
  }
  cJSON *p = cJSON_CreateObject();
  cJSON_AddStringToObject(p, "p_code", qrDevice);
  cJSON_AddStringToObject(p, "p_device_nonce", qrNonce);
  login_post("/rest/v1/rpc/poll_tv_login_session", p, BEAR_QR, on_poll, x);
}
static void on_password(int st, const cJSON *j, void *ud) {
  Box *x = ud;
  if (x->attempt != loginGen) {
    free(x);
    return;
  }
  if (st == 200 && js_str(j, "access_token", NULL) && js_str(j, "refresh_token", NULL)) {
    nv_login_cancel();
    replace_session(j);
    x->cb(1, NULL, x->ud);
  } else {
    const char *m = js_str(j, "error_description", js_str(j, "msg", NULL));
    x->cb(0, st == 400 ? "Wrong email or password" : m ? m : st ? "Sign-in failed" : "No connection", x->ud);
  }
  free(x);
}
void nv_login_email(const char *email, const char *password, NvDoneCb cb, void *ud) {
  nv_login_cancel();
  Box *x = calloc(1, sizeof *x);
  x->cb = cb;
  x->ud = ud;
  x->attempt = loginGen;
  cJSON *b = cJSON_CreateObject();
  cJSON_AddStringToObject(b, "email", email);
  cJSON_AddStringToObject(b, "password", password);
  login_post("/auth/v1/token?grant_type=password", b, BEAR_KEY, on_password, x);
}

/* ---- profiles -------------------------------------------------------------------------------- */
static unsigned hex_color(const char *h) {
  if (!h)
    return 0x1E88E5;
  if (*h == '#')
    h++;
  return (unsigned)strtoul(h, NULL, 16) & 0xffffff;
}
typedef struct {
  NvDoneCb cb, guestCb;
  void *ud, *guestUd;
  cJSON *profiles, *locks;
  unsigned generation;
  int pending, gate;
} ProfilePull;
static ProfilePull *profilePull, *queuedGuestPull;
static int guestProfilesFresh;
static const char profileLockError[] = "Couldn’t check profile locks";
static void start_profile_pull(ProfilePull *x);
static void avatars_pull(void);

int nv_profiles_loading(void) {
  return profilePull && profilePull->generation == authGen;
}
int nv_profile_locks_fresh(void) {
  return locksGeneration == authGen;
}
int nv_guest_profiles_fresh(void) {
  return guestProfilesFresh && nv_profile_locks_fresh() && !nv_profiles_loading();
}

static int lock_index(const cJSON *row) {
  const cJSON *index = cJSON_GetObjectItemCaseSensitive(row, "profile_index");
  return cJSON_IsNumber(index) && index->valueint > 0 && index->valueint == index->valuedouble &&
                 cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(row, "pin_enabled"))
             ? index->valueint
             : 0;
}

static int apply_locks(cJSON *profiles, const cJSON *locks) {
  if (!profiles || !cJSON_IsArray(locks))
    return 0;
  const cJSON *row;
  cJSON_ArrayForEach(row, locks) {
    int index = lock_index(row);
    if (!index)
      return 0;
    cJSON *p;
    cJSON_ArrayForEach(p, profiles)
      if (js_num(p, "i", 0) == index && js_bool(row, "pin_enabled", 0))
        cJSON_SetBoolValue(cJSON_GetObjectItemCaseSensitive(p, "pin"), 1);
  }
  /* Nuvio's lock snapshot is sparse: an omitted profile has no PIN after a successful read. */
  cJSON *p;
  cJSON_ArrayForEach(p, profiles)
    cJSON_SetBoolValue(cJSON_GetObjectItemCaseSensitive(p, "pinVerified"), 1);
  return 1;
}

/* The TV's consent belongs to an unlocked roster entry. A replaced, renamed,
   removed or PIN-protected profile must opt in again. */
static void keep_movie_genres(cJSON *profiles) {
  cJSON *p;
  cJSON_ArrayForEach(p, profiles) {
    if (js_bool(p, "pin", 1))
      continue;
    const cJSON *old;
    cJSON_ArrayForEach(old, store_node("nvProfiles")) {
      const cJSON *genres = js_arr(old, "movieGenres");
      if (genres && !js_bool(old, "pin", 1) && js_num(p, "i", 0) == js_num(old, "i", -1) &&
          !strcmp(js_str(p, "name", ""), js_str(old, "name", ""))) {
        cJSON *copy = cJSON_Duplicate(genres, 1);
        if (!cJSON_AddItemToObject(p, "movieGenres", copy))
          cJSON_Delete(copy);
        break;
      }
    }
  }
}

static void profiles_done(ProfilePull *x) {
  if (--x->pending)
    return;
  int current = x == profilePull && x->generation == authGen;
  if (x == profilePull)
    profilePull = NULL;
  int fresh = 0;
  if (current) {
    int index = nv_profile_current();
    int wasOpen = nv_profile_can_open(index);
    fresh = apply_locks(x->profiles, x->locks);
    if (fresh)
      keep_movie_genres(x->profiles);
    if (fresh || (!nv_profile_count() && x->profiles)) {
      int published = store_set_node("nvProfiles", x->profiles);
      x->profiles = NULL;
      fresh &= published;
      if (published)
        store_flush();
    }
    guestProfilesFresh = fresh;
    /* An incomplete guest check blocks joint picks. Keep the existing active
       profile decision unless the lock reply explicitly closed it. */
    if (fresh || x->gate)
      locksGeneration = fresh ? authGen : 0;
    if (wasOpen && !nv_profile_can_open(index))
      invalidate_profile(); /* invalidate in-flight profile data and writes before returning to the chooser */
    if (fresh)
      avatars_pull();
    if (x->cb)
      x->cb(fresh, fresh ? NULL : profileLockError, x->ud);
  }
  if (x->guestCb)
    x->guestCb(fresh, fresh ? NULL : profileLockError, x->guestUd);
  cJSON_Delete(x->profiles);
  cJSON_Delete(x->locks);
  free(x);
  if (!nv_profiles_loading() && queuedGuestPull) {
    ProfilePull *next = queuedGuestPull;
    queuedGuestPull = NULL;
    if (next->generation == authGen)
      start_profile_pull(next);
    else {
      next->guestCb(0, profileLockError, next->guestUd);
      free(next);
    }
  }
}

static void on_locks(int st, const cJSON *rows, void *ud) {
  ProfilePull *x = ud;
  if (st == 200 && cJSON_IsArray(rows)) {
    x->locks = cJSON_Duplicate(rows, 1);
    if (x == profilePull && x->generation == authGen) {
      int index = nv_profile_current(), wasOpen = nv_profile_can_open(index);
      int changed = 0, revoked = 0, currentLocked = 0;
      cJSON *profiles = store_node("nvProfiles");
      const cJSON *row;
      cJSON_ArrayForEach(row, rows) {
        int locked = lock_index(row);
        if (!locked || !js_bool(row, "pin_enabled", 0))
          continue;
        currentLocked |= locked == index;
        cJSON *p;
        cJSON_ArrayForEach(p, profiles) {
          if (js_num(p, "i", 0) != locked)
            continue;
          if (cJSON_GetObjectItemCaseSensitive(p, "movieGenres")) {
            cJSON_DeleteItemFromObjectCaseSensitive(p, "movieGenres");
            revoked = changed = 1;
          }
          cJSON *pin = cJSON_GetObjectItemCaseSensitive(p, "pin");
          if (cJSON_IsFalse(pin)) {
            cJSON_SetBoolValue(pin, 1);
            changed = 1;
          }
        }
      }
      if (currentLocked && wasOpen && !nv_profile_can_open(index)) {
        locksGeneration = 0;
        invalidate_profile();
      }
      if (changed) {
        store_set_node("nvProfiles", profiles);
        store_flush();
        if (revoked)
          store_forget_copies();
      }
    } /* A positive lock result closes access and revokes consent before the roster arrives. */
  }
  profiles_done(x);
}
/* Nuvio's avatar catalogue (get_avatar_catalog, public): a profile keeps only the picture's id, the catalogue gives its
   file in the "avatars" bucket. Kept as {id: path}; asked again when a profile's id is missing from it, at most every
   15 min (Nuvio's own refresh), else once a day. Supporters' pictures (a private bucket) are not shown: colour and
   initial then */
#define AVATAR_URL_PATH "/storage/v1/object/public/avatars/"
static double avAskedAt;
static void on_avatars(int st, const cJSON *j, void *ud) {
  (void)ud;
  if (st != 200 || !cJSON_IsArray(j))
    return;
  cJSON *m = cJSON_CreateObject();
  const cJSON *r;
  cJSON_ArrayForEach(r, j) {
    const char *id = js_str(r, "id", ""), *sp = js_str(r, "storage_path", "");
    if (*id && *sp && !cJSON_GetObjectItemCaseSensitive(m, id))
      cJSON_AddStringToObject(m, id, sp);
  }
  store_set_node("nvAvCat", m);
  char t[24];
  snprintf(t, sizeof t, "%.0f", (double)time(NULL));
  store_set("nvAvAt", t);
  store_flush();
}
static void avatars_pull(void) {
  const cJSON *cat = store_node("nvAvCat"), *p;
  int missing = 0;
  double now = (double)time(NULL), mono = SDL_GetTicks() / 1000.0;
  cJSON_ArrayForEach(p, store_node("nvProfiles")) {
    const char *aid = js_str(p, "aid", "");
    if (*aid && !js_str(p, "au", NULL) && !js_str(cat, aid, NULL))
      missing = 1;
  }
  if (!missing && cat && now - atof(store_get("nvAvAt", "0")) < 86400)
    return;
  if (avAskedAt && mono - avAskedAt < 900)
    return;
  avAskedAt = mono;
  rpc("get_avatar_catalog", NULL, on_avatars, NULL);
}
static void on_profiles(int st, const cJSON *j, void *ud) {
  ProfilePull *x = ud;
  if (x != profilePull || st != 200 || !cJSON_IsArray(j)) {
    profiles_done(x);
    return;
  }
  x->profiles = cJSON_CreateArray();
  const cJSON *row = j->child;
  do {
    const cJSON *index = cJSON_GetObjectItemCaseSensitive(row, "profile_index");
    if (row && (!cJSON_IsNumber(index) || index->valueint < 1 || index->valueint != index->valuedouble)) {
      goto malformed;
    }
    int idx = row ? index->valueint : 1;
    char name[64];
    snprintf(name, sizeof name, "%s", js_str(row, "name", ""));
    if (!name[0])
      snprintf(name, sizeof name, "Profile %d", idx);
    cJSON *p = cJSON_CreateObject();
    if (!cJSON_AddItemToArray(x->profiles, p)) {
      cJSON_Delete(p);
      goto malformed;
    }
    if (!cJSON_AddNumberToObject(p, "i", idx) || !cJSON_AddStringToObject(p, "name", name) ||
        !cJSON_AddBoolToObject(p, "pin", 0) || !cJSON_AddBoolToObject(p, "pinVerified", 0)) {
      goto malformed;
    }
    cJSON_AddNumberToObject(p, "color", hex_color(js_str(row, "avatar_color_hex", NULL)));
    cJSON_AddBoolToObject(p, "pa", idx != 1 && js_bool(row, "uses_primary_addons", 0));
    const char *aid = js_str(row, "avatar_id", ""), *au = js_str(row, "avatar_url", "");
    if (*aid)
      cJSON_AddStringToObject(p, "aid", aid);
    if (*au)
      cJSON_AddStringToObject(p, "au", au);
    row = row ? row->next : NULL;
  } while (row);
  profiles_done(x);
  return;
malformed:
  cJSON_Delete(x->profiles);
  x->profiles = NULL;
  profiles_done(x);
}
static void pull_profile_pair(ProfilePull *x) {
  x->pending = 2;
  rpc("sync_pull_profile_locks", NULL, on_locks, x);
  rpc("sync_pull_profiles", NULL, on_profiles, x);
}
static void on_owner(int st, const cJSON *j,
                     void *ud) { /* whose rows these are: the account the profile data belongs to */
  ProfilePull *x = ud;
  const cJSON *row = cJSON_IsArray(j) ? cJSON_GetArrayItem(j, 0) : j;
  const char *id = cJSON_IsString(row) ? row->valuestring : js_str(row, "get_sync_owner", NULL);
  if (x == profilePull && st == 200 && id && *id) {
    store_set("nvOwner", id);
    store_flush();
    pull_profile_pair(x);
    return;
  }
  profiles_done(x);
}
static void start_profile_pull(ProfilePull *x) {
  profilePull = x;
  if (store_get("nvOwner", NULL))
    pull_profile_pair(x);
  else {
    x->pending = 1;
    rpc("get_sync_owner", NULL, on_owner, x);
  }
}
void nv_pull_profiles(NvDoneCb cb, void *ud) {
  if (nv_profiles_loading()) {
    profilePull->gate = 1;
    if (cb && !profilePull->cb) {
      profilePull->cb = cb;
      profilePull->ud = ud;
    }
    return;
  }
  ProfilePull *x = calloc(1, sizeof *x);
  if (!x) {
    if (cb)
      cb(0, "Couldn\xe2\x80\x99t load your profiles", ud);
    return;
  }
  x->cb = cb;
  x->ud = ud;
  x->generation = authGen;
  x->gate = 1;
  start_profile_pull(x);
}
void nv_confirm_guest_profiles(NvDoneCb cb, void *ud) {
  ProfilePull *x = queuedGuestPull ? queuedGuestPull : calloc(1, sizeof *x);
  if (!x) {
    cb(0, profileLockError, ud);
    return;
  }
  /* A newer visit to the same sheet can replace an action that never started. */
  NvDoneCb superseded = x->guestCb;
  void *supersededUd = x->guestUd;
  x->guestCb = cb;
  x->guestUd = ud;
  x->generation = authGen;
  if (nv_profiles_loading())
    queuedGuestPull = x;
  else {
    queuedGuestPull = NULL;
    start_profile_pull(x);
  }
  if (superseded)
    superseded(0, profileLockError, supersededUd);
}
int nv_profile_count(void) {
  const cJSON *a = store_node("nvProfiles");
  return cJSON_IsArray(a) ? cJSON_GetArraySize(a) : 0;
}
int nv_profile_get(int i, NvProfile *o) {
  const cJSON *p = cJSON_GetArrayItem(store_node("nvProfiles"), i);
  if (!p)
    return 0;
  memset(o, 0, sizeof *o);
  o->index = (int)js_num(p, "i", 1);
  snprintf(o->name, sizeof o->name, "%s", js_str(p, "name", ""));
  o->color = (unsigned)js_num(p, "color", 0x1E88E5);
  o->pin = !nv_profile_can_open(o->index);
  o->primaryAddons = js_bool(p, "pa", 0);
  const char *au = js_str(p, "au", ""), *sp = js_str(store_node("nvAvCat"), js_str(p, "aid", ""), NULL);
  if (!strncmp(au, "http", 4))
    snprintf(o->avatar, sizeof o->avatar, "%s", au);
  else if (sp && !strncmp(sp, "http", 4))
    snprintf(o->avatar, sizeof o->avatar, "%s", sp);
  else if (sp && *sp) {
    init();
    snprintf(o->avatar, sizeof o->avatar, "%s" AVATAR_URL_PATH "%s", nvUrl, sp + (*sp == '/'));
  }
  return 1;
}
int nv_profile_current(void) {
  return atoi(store_get("nvProfile", "0"));
}
int nv_profile_can_open(int index) {
  if (index < 1 || !nv_signed_in())
    return 0;
  char key[16];
  snprintf(key, sizeof key, "%d", index);
  const cJSON *p;
  const cJSON *profiles = store_node("nvProfiles");
  cJSON_ArrayForEach(p, profiles)
    if ((int)js_num(p, "i", 0) == index)
      return js_bool(verifiedPins, key, 0) ||
             (nv_profile_locks_fresh() && js_bool(p, "pinVerified", 0) && !js_bool(p, "pin", 1));
  return 0;
}
typedef struct {
  NvDoneCb cb;
  void *ud;
  int index;
} PinCheck;
const char *nv_profile_name(void) {
  static char nm[64];
  NvProfile p;
  int cur = nv_profile_current();
  nm[0] = 0;
  for (int i = 0; i < nv_profile_count(); i++)
    if (nv_profile_get(i, &p) && p.index == cur)
      snprintf(nm, sizeof nm, "%s", p.name);
  return nm;
}
static double pin_clock(void) {
  return (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency();
}
int nv_profile_pin_wait(int index) {
  char key[16];
  snprintf(key, sizeof key, "%d", index);
  double remaining = ceil(js_num(pinDeadlines, key, 0) - pin_clock());
  return remaining > 0 ? (int)remaining : 0;
}
static void on_pin(int st, const cJSON *j, void *ud) {
  PinCheck *x = ud;
  const cJSON *row = cJSON_IsArray(j) ? cJSON_GetArrayItem(j, 0) : j;
  const cJSON *unlocked = cJSON_GetObjectItemCaseSensitive(row, "unlocked");
  double retry = js_num(row, "retry_after_seconds", 0);
  if ((st == 200 || st == 429) && retry > 0) {
    char key[16];
    snprintf(key, sizeof key, "%d", x->index);
    if (!pinDeadlines)
      pinDeadlines = cJSON_CreateObject();
    double deadline = pin_clock() + fmin(retry, INT_MAX);
    if (deadline > js_num(pinDeadlines, key, 0)) {
      cJSON_DeleteItemFromObjectCaseSensitive(pinDeadlines, key);
      cJSON_AddNumberToObject(pinDeadlines, key, deadline);
    }
  }
  int wait = nv_profile_pin_wait(x->index);
  int ok = st == 200 && !wait &&
           (unlocked ? cJSON_IsTrue(unlocked) :
                       cJSON_IsTrue(row) || js_bool(row, "valid", 0) || js_bool(row, "verify_profile_pin", 0));
  if (ok) {
    char key[16];
    snprintf(key, sizeof key, "%d", x->index);
    if (!verifiedPins)
      verifiedPins = cJSON_CreateObject();
    ok = js_bool(verifiedPins, key, 0) || cJSON_AddBoolToObject(verifiedPins, key, 1) != NULL;
  }
  const char *err = wait ? "Try again later" : st == 200 ? "Wrong PIN" : "Couldn’t check the PIN";
  x->cb(ok, ok ? NULL : err, x->ud);
  free(x);
}
void nv_profile_verify_pin(int index, const char *pin, NvDoneCb cb, void *ud) {
  if (nv_profile_pin_wait(index)) {
    cb(0, "Try again later", ud);
    return;
  }
  PinCheck *x = calloc(1, sizeof *x);
  if (!x) {
    cb(0, "Couldn\xe2\x80\x99t check the PIN", ud);
    return;
  }
  x->cb = cb;
  x->ud = ud;
  x->index = index;
  cJSON *p = cJSON_CreateObject();
  cJSON_AddNumberToObject(p, "p_profile_id", index);
  cJSON_AddStringToObject(p, "p_pin", pin);
  rpc("verify_profile_pin", p, on_pin, x);
}
int nv_profile_kept(int index) { /* this device already holds that profile's addons and library */
  if (index == nv_profile_current())
    return sb_addons_account() != NULL;
  char s[160], p[1400];
  struct stat st;
  nv_scope(index, s, sizeof s);
  snprintf(p, sizeof p, "%s/acct/%s.json", store_data_dir(), s);
  return stat(p, &st) == 0;
}
void nv_profile_select(int index) {
  int cur = nv_profile_current();
  if (cur == index || !nv_profile_can_open(index))
    return;
  char from[160], to[160];
  if (cur)
    nv_scope(cur, from, sizeof from);
  nv_scope(index, to, sizeof to);
  invalidate_profile();
  store_scope_swap(cur ? from : NULL, to, SCOPED,
                   NSCOPED); /* the old profile's data set aside, this one's back: instant, nothing downloaded */
  char v[16];
  snprintf(v, sizeof v, "%d", index);
  store_set("nvProfile", v);
  lib_invalidate();
  recs_account_changed();
}
const char *nv_user_key(void) {
  static char b[128];
  snprintf(b, sizeof b, "%s#%d", store_get("nvOwner", ""), nv_profile_current());
  return b;
} /* whose a remembered stream is */
static int addon_profile(void) {
  NvProfile p;
  int cur = nv_profile_current();
  for (int i = 0; i < nv_profile_count(); i++)
    if (nv_profile_get(i, &p) && p.index == cur)
      return p.primaryAddons ? 1 : cur;
  return cur ? cur : 1;
}

/* ---- addons: each manifest kept with the list; a dead or slow one never takes its addon away ------ */
#define MANIFEST_MAX_AGE (24 * 3600)
typedef struct {
  void (*cb)(int, void *);
  void *ud;
  int n, left, gen, fetched[ADDONS_MAX];
  char urls[ADDONS_MAX][ADDON_URL_MAX], names[ADDONS_MAX][96];
  cJSON *man[ADDONS_MAX];
} AddReq;
static int addonsForce, addonsRetries, addonsOut;
static double addonsRetryAt;
int nv_addons_pending(void) {
  return addonsOut;
}
void nv_addons_force_next(void) {
  addonsForce = 1;
}
static void add_end(AddReq *r, int changed) {
  addonsOut--;
  if (r->cb)
    r->cb(changed, r->ud);
  for (int i = 0; i < r->n; i++)
    cJSON_Delete(r->man[i]);
  free(r);
}
static cJSON *old_entry(const char *url) {
  cJSON *a, *old = sb_addons_account();
  if (old)
    cJSON_ArrayForEach(a, old)
      if (!strcmp(js_str(a, "transportUrl", ""), url))
        return a;
  return NULL;
}
static void add_done(AddReq *r) {
  if (r->gen != syncGen) {
    add_end(r, 0);
    return;
  } /* another profile since it was asked */
  cJSON *old = sb_addons_account();
  cJSON *o[ADDONS_MAX];
  int have[ADDONS_MAX], kept = 0, missing = 0, changed = 0, nOld = old ? cJSON_GetArraySize(old) : 0;
  double now = (double)time(NULL);
  for (int i = 0; i < r->n; i++) {
    o[i] = old_entry(r->urls[i]);
    have[i] = r->man[i] || o[i];
    kept += have[i];
    missing += !have[i];
  }
  if (!kept) {
    fprintf(stderr, "[nuvio] addons: none answered, list kept (%d)\n", nOld);
    if (missing && addonsRetries < 3) {
      addonsRetries++;
      addonsRetryAt = now + 60;
    }
    add_end(r, 0);
    return;
  }
  for (int i = 0; i < r->n; i++)
    if (r->man[i] && r->names[i][0]) {
      cJSON_DeleteItemFromObjectCaseSensitive(r->man[i], "name");
      cJSON_AddStringToObject(r->man[i], "name", r->names[i]);
    } /* the name you gave it in Nuvio */
  changed = !old || nOld != kept;
  if (!changed) {
    cJSON *a = old->child;
    for (int i = 0; i < r->n; i++) {
      if (!have[i])
        continue;
      if (a != o[i])
        changed = 1;
      else if (r->man[i] && !cJSON_Compare(js_obj(a, "manifest"), r->man[i], 1))
        changed = 1;
      if (a)
        a = a->next;
    }
  }
  if (!changed) {
    /* A missing manifest retries in the background. Do not invalidate in-flight
       stream and metadata requests for the same set of providers. */
    int refreshed = 0;
    for (int i = 0; i < r->n; i++)
      if (r->fetched[i] && r->man[i] && o[i]) {
        cJSON_DeleteItemFromObjectCaseSensitive(o[i], "nvAt");
        cJSON_AddNumberToObject(o[i], "nvAt", now);
        refreshed = 1;
      }
    if (refreshed)
      store_touch_addon_times();
  } else {
    cJSON *out = cJSON_CreateArray(); /* the kept ones moved across, not copied */
    for (int i = 0; i < r->n; i++) {
      if (!have[i])
        continue;
      cJSON *e;
      if (r->man[i]) {
        e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "transportUrl", r->urls[i]);
        cJSON_AddItemToObject(e, "manifest", r->man[i]);
        r->man[i] = NULL;
        cJSON_AddObjectToObject(e, "flags");
        cJSON_AddNumberToObject(e, "nvAt", now);
      } else
        e = cJSON_DetachItemViaPointer(old, o[i]);
      cJSON_AddItemToArray(out, e);
    }
    store_set_node("addons", out);
  }
  fprintf(stderr, "[nuvio] addons: %d -> %d%s%s\n", nOld, kept, changed ? " (changed)" : "",
          missing ? " (some still to come)" : "");
  if (missing && addonsRetries < 3) {
    addonsRetries++;
    addonsRetryAt = now + 60;
  } else if (!missing)
    addonsRetries = 0;
  add_end(r, changed);
}
typedef struct {
  AddReq *r;
  int i;
  Uint32 started;
} AddOne;
static void on_manifest(int st, const unsigned char *b, size_t n, void *ud) {
  AddOne *o = ud;
  AddReq *r = o->r;
  cJSON *m = st == 200 && b && n ? cJSON_ParseWithLength((const char *)b, n) : NULL;
  if (m && !js_str(m, "id", NULL)) {
    cJSON_Delete(m);
    m = NULL;
  }
  if (!m) {
    HttpOrigin origin;
    const char *host = http_origin(r->urls[o->i], &origin) ? origin.host : "(unknown host)";
    fprintf(stderr, "[nuvio] addon manifest failed: %s HTTP %d\n", host, st);
  }
  if (r->gen == syncGen)
    sb_manifest_health(r->urls[o->i], st, m != NULL, (SDL_GetTicks() - o->started) / 1000.0);
  r->man[o->i] = m;
  free(o);
  if (--r->left == 0)
    add_done(r);
}
static void addons_from_rows(AddReq *r, const cJSON *j) {
  /* in Nuvio's order (sort_order / position), each address as a manifest's; switched off in Nuvio: left out */
  const cJSON *rows[ADDONS_MAX];
  int k = 0;
  const cJSON *row;
  int force = addonsForce;
  addonsForce = 0;
  double now = (double)time(NULL);
  cJSON_ArrayForEach(row, j) {
    const char *u = js_str(row, "url", js_str(row, "base_url", NULL));
    const cJSON *en = cJSON_GetObjectItemCaseSensitive(row, "enabled");
    if (k < ADDONS_MAX && u && *u && !cJSON_IsFalse(en))
      rows[k++] = row;
  }
  for (int a = 1; a < k; a++) {
    const cJSON *t = rows[a];
    int b = a - 1;
    double tv = js_num(t, "sort_order", js_num(t, "position", a));
    while (b >= 0 && js_num(rows[b], "sort_order", js_num(rows[b], "position", b)) > tv) {
      rows[b + 1] = rows[b];
      b--;
    }
    rows[b + 1] = t;
  }
  r->n = 0;
  for (int i = 0; i < k; i++) {
    const char *u = js_str(rows[i], "url", js_str(rows[i], "base_url", ""));
    const char *q = strchr(u, '?');
    size_t base = q ? (size_t)(q - u) : strlen(u);
    while (base && u[base - 1] == '/')
      base--;
    int hasMan = base >= 14 && !strncmp(u + base - 14, "/manifest.json", 14);
    int dup = 0;
    char url[ADDON_URL_MAX];
    if (hasMan)
      snprintf(url, sizeof url, "%s", u);
    else
      snprintf(url, sizeof url, "%.*s/manifest.json%s", (int)base, u, q ? q : "");
    for (int d = 0; d < r->n; d++)
      if (!strcmp(r->urls[d], url))
        dup = 1;
    if (!dup) {
      const char *dn = js_str(rows[i], "display_name", js_str(rows[i], "custom_name", js_str(rows[i], "alias", "")));
      snprintf(r->names[r->n], 96, "%s", dn);
      snprintf(r->urls[r->n++], sizeof r->urls[0], "%s", url);
    }
  }
  if (!r->n) {
    add_end(r, 0);
    return;
  } /* an empty answer never wipes the list here */
  /* a manifest younger than a day is not asked for again: a start costs one small query, not one per addon */
  for (int i = 0; i < r->n; i++) {
    cJSON *e = old_entry(r->urls[i]);
    r->fetched[i] = force || !e || now - js_num(e, "nvAt", 0) > MANIFEST_MAX_AGE;
    if (r->fetched[i])
      r->left++;
  }
  if (!r->left) {
    add_done(r);
    return;
  }
  for (int i = 0; i < r->n; i++)
    if (r->fetched[i]) {
      AddOne *o = malloc(sizeof *o);
      if (o) {
        o->r = r;
        o->i = i;
        o->started = SDL_GetTicks();
        if (net_get_bg(r->urls[i], 15000, on_manifest, o))
          continue;
        free(o);
      }
      if (--r->left == 0) {
        add_done(r);
        return;
      }
    }
}
static void on_addons_rpc(int st, const cJSON *j, void *ud) {
  AddReq *r = ud;
  if (st == 200 && cJSON_IsArray(j))
    addons_from_rows(r, j);
  else
    add_end(r, 0);
}
static void on_addons_tv(int st, const cJSON *j, void *ud) {
  AddReq *r = ud;
  if (r->gen != syncGen) {
    add_end(r, 0);
    return;
  }
  if (st == 200 && cJSON_IsArray(j) && cJSON_GetArraySize(j)) {
    addons_from_rows(r, j);
    return;
  }
  cJSON *p = cJSON_CreateObject();
  cJSON_AddNumberToObject(p, "p_profile_id", addon_profile());
  rpc("sync_pull_addons", p, on_addons_rpc, r);
}
static void on_addons(int st, const cJSON *j, void *ud) {
  AddReq *r = ud;
  if (r->gen != syncGen) {
    add_end(r, 0);
    return;
  }
  if (st == 200 && cJSON_IsArray(j) && cJSON_GetArraySize(j)) {
    addons_from_rows(r, j);
    return;
  }
  char q[300];
  snprintf(q, sizeof q, "owner_id=eq.%s&select=*&order=position.asc", store_get("nvOwner", ""));
  table_get("tv_addons", q, on_addons_tv, r);
}
/* the profile's saved keys (Nuvio's own apps keep them per profile): its TMDB key turns on the recommendations without
   anyone typing one. Only a few names come back: the rows hold other services' keys too, which are left alone */
static void on_creds(int st, const cJSON *j, void *ud) {
  if ((uintptr_t)ud != credsGen || !acct_is_nuvio() || !nv_profile_can_open(nv_profile_current()))
    return;
  if (st != 200 || !cJSON_IsArray(j)) {
    fprintf(stderr, "[nuvio] saved keys: http %d\n", st);
    return;
  }
  const char *key = "";
  const cJSON *r;
  cJSON_ArrayForEach(r, j) {
    if (strcmp(js_str(r, "provider", ""), "tmdb"))
      continue;
    key = js_str(js_obj(r, "credential_json"), "api_key", "");
    if (*key)
      break;
  }
  store_remove("nvHasTmdb");
  hasTmdb = *key != 0;
  if (!hasTmdb) {
    store_remove("nvTmdbValidated");
    tmdb_key_drop_nuvio();
  } else if (tmdb_key_offer(key, 1) == TKO_CHECKING)
    fprintf(stderr, "[nuvio] its TMDB key is being checked\n");
}
static void pull_creds(void) {
  double now = SDL_GetTicks() / 1000.0;
  if (!acct_is_nuvio() || (credsAt >= 0 && now >= credsAt && now - credsAt < 600))
    return;
  credsAt = now; /* (at most every 10 minutes) */
  cJSON *p = cJSON_CreateObject();
  cJSON_AddNumberToObject(p, "p_profile_id", nv_profile_current());
  /* An explicit Settings refresh can overtake a pull for the same profile. */
  rpc("sync_pull_provider_credentials", p, on_creds, (void *)(uintptr_t)++credsGen);
}
int nv_has_tmdb_key(void) {
  return hasTmdb && acct_is_nuvio() && nv_profile_can_open(nv_profile_current());
}
void nv_use_tmdb_key(
    void) { /* "Use the key from your Nuvio account": the user's own key goes, the account's is asked for at once */
  if (!acct_is_nuvio() || !nv_profile_can_open(nv_profile_current()))
    return;
  if (tmdb_has_key() && !tmdb_key_from_nuvio())
    tmdb_key_clear();
  store_remove("tmdbNoNuvio");
  credsAt = -1;
  pull_creds();
}
/* what Nuvio shows on Home: which of the addons' catalogues, in what order, under what titles (its "Catalog order"
   screen). Kept as the list of items ("nvHomeCats": addon_id, type, catalog_id, enabled, order, custom_title,
   is_collection); core/stremio.c applies it to Home. A profile that never set it has no row: Home as before */
static int homePullGen; /* the profile generation a Home pull is out for: one at a time, so a slower reply never lands
                           after a newer one */
static void on_home_cats(int st, const cJSON *j, void *ud) {
  int gen = (int)(intptr_t)ud;
  if (homePullGen == gen)
    homePullGen = 0;
  if (gen != syncGen || st != 200 || !cJSON_IsArray(j))
    return; /* (another profile since it was asked, or no answer: what is kept stays) */
  const cJSON *row = cJSON_GetArrayItem(j, 0), *items = js_arr(js_obj(row, "settings_json"), "items");
  if (!row || !nv_home_items_ok(items))
    return; /* (no row, or one this build cannot read: what is kept stays) */
  cJSON *cur = store_node("nvHomeCats");
  int n = cJSON_GetArraySize(items);
  if (n ? cur && cJSON_Compare(items, cur, 1) : !cur)
    return;
  if (n) {
    cJSON *copy = cJSON_Duplicate(items, 1);
    if (!copy || !store_set_node("nvHomeCats", copy))
      return;
  } else
    store_remove("nvHomeCats");
  store_flush();
  fprintf(stderr, "[nuvio] Home's catalogue settings: %d entries\n", n);
  sync_home_changed(); /* Home is asked again with the new order, in a pause of the remote */
}
void nv_sync_addons(void (*cb)(int, void *), void *ud) {
  if (!nv_profile_can_open(nv_profile_current()) || !store_get("nvOwner", NULL)) {
    if (cb)
      cb(0, ud);
    return;
  }
  if (!tmdb_builtin())
    pull_creds();
  if (homePullGen != syncGen) {
    cJSON *hp = cJSON_CreateObject();
    cJSON_AddNumberToObject(hp, "p_profile_id", nv_profile_current());
    cJSON_AddStringToObject(hp, "p_platform", "home_catalog_shared");
    homePullGen = syncGen;
    rpc("sync_pull_home_catalog_settings", hp, on_home_cats, (void *)(intptr_t)syncGen);
  }
  AddReq *r = calloc(1, sizeof *r);
  r->cb = cb;
  r->ud = ud;
  r->gen = syncGen;
  addonsOut++;
  char q[300];
  snprintf(q, sizeof q, "user_id=eq.%s&profile_id=eq.%d&select=*&order=sort_order.asc", store_get("nvOwner", ""),
           addon_profile());
  table_get("addons", q, on_addons, r);
}

/* ---- library, progress, watched ----------------------------------------------------------------
   Pulled here (bodies copied, not parsed), the device library copied a few titles a frame, the rest on a thread:
   parsing, merging and building what goes back. The results come back a few titles a frame. No frame pays for it. */
enum { J_PULL, J_SNAP, J_MERGE, J_APPLY, J_PUSH };
#define PROGRESS_PAGES 10
#define SNAPSHOT_PAGES (21 + PROGRESS_PAGES)
typedef struct Job {
  void (*cb)(int, void *);
  void *ud;
  int phase, stage, off, page, gen, profile, libCapped, progCapped, watCapped, changed, restarts, at, orphan;
  char *bodies[SNAPSHOT_PAGES];
  int kind[SNAPSHOT_PAGES], nb;
  int progressPage, progressFirst;
  cJSON *progDeleted;
  cJSON *snap, *walk;
  unsigned libV;
  double startMs, snapMs;
  char scope[160], client[48];
  int done, invalid, writing, writeFailed;
  cJSON *rows[NM_COLLECTIONS], *events[NM_COLLECTIONS], *seen;
  double cursor[NM_COLLECTIONS], nextCursor[NM_COLLECTIONS];
  int deltaKind, deltaPages, deltaFailed[NM_COLLECTIONS], deltaMore[NM_COLLECTIONS];
  NmIn in;
  NmOut out;
  NmWrite *write;
} Job;
static Job *J;
static int pendSync;
static void (*pendCb)(int, void *);
static void *pendUd;
static Uint32 syncT;
static double pushAt;
#if SB_WEBOS
static int pushDeferred;
#else
static double lastSyncDone;
#endif
static int fillDirty;
static double fillAt;
NvSyncStatus nv_sync_status(void) {
  static unsigned version, serial;
  static int pending, loaded;
  unsigned v = lib_version(), s = store_serial();
  if (!loaded || v != version || s != serial) {
    const cJSON *item, *all = lib_all();
    pending = 0;
    cJSON_ArrayForEach(item, all) {
      pending += js_num(item, NM_LIBRARY_EDIT, 0) != 0;
      pending += js_num(item, NM_PROGRESS_EDIT, 0) != 0;
      const cJSON *edit, *watched = js_obj(item, NM_WATCHED_EDITS);
      cJSON_ArrayForEach(edit, watched)
        pending += cJSON_IsNumber(edit) && edit->valuedouble != 0;
    }
    version = v;
    serial = s;
    loaded = 1;
  }
  return (NvSyncStatus){ .last = (time_t)strtoll(store_get("nvLastSync", "0"), NULL, 10), .pending = pending,
                         .busy = J && J->gen == syncGen, .error = atoi(store_get("nvLastSyncError", "0")) };
}
unsigned nv_lib_sync_age(void) {
  return syncT ? SDL_GetTicks() - syncT : 0xffffffffu;
}
void nv_push_soon(void) {
  if (nv_signed_in() && !pushAt)
    pushAt = SDL_GetTicks() / 1000.0 + 5;
}
static void job_free(Job *j) {
  for (int i = 0; i < j->nb; i++)
    free(j->bodies[i]);
  cJSON_Delete(j->snap);
  cJSON_Delete(j->progDeleted);
  for (int i = 0; i < NM_COLLECTIONS; i++) {
    cJSON_Delete(j->rows[i]);
    cJSON_Delete(j->events[i]);
  }
  cJSON_Delete(j->seen);
  nm_out_free(&j->out);
  free(j);
}
static void job_end(Job *j, int ok) {
  void (*cb)(int, void *) = j->cb;
  void *ud = j->ud;
  int ch = ok && j->changed;
  if (j->gen == syncGen) {
    int readFailed = !ok, more = 0;
    for (int k = 0; k < NM_COLLECTIONS; k++) {
      readFailed |= j->deltaFailed[k];
      more |= j->deltaMore[k];
    }
    int error = j->writeFailed ? NV_SYNC_ERROR_WRITE : readFailed ? NV_SYNC_ERROR_READ : NV_SYNC_ERROR_NONE;
    if (error || !more) {
      char value[32];
      snprintf(value, sizeof value, "%d", error);
      store_set("nvLastSyncError", value);
      if (!error) {
        snprintf(value, sizeof value, "%lld", (long long)time(NULL));
        store_set("nvLastSync", value);
      }
    }
  }
  J = NULL;
  job_free(j);
#if !SB_WEBOS
  lastSyncDone = SDL_GetTicks() / 1000.0;
#endif
  if (cb)
    cb(ch, ud);
  if (pendSync) {
    pendSync = 0;
    nv_sync_library(pendCb, pendUd);
  }
}
static void job_step(Job *j);
static const char *const syncCollections[NM_COLLECTIONS] = { "library", "watch_progress", "watched_items" };
static const char *const syncKeys[NM_COLLECTIONS] = { "ids", "p", "w" };
static const char *const deleteAcks[NM_COLLECTIONS] = { "deletedIds", "deletedP", "deletedW" };
#define DELTA_LIMIT 500
#define DELTA_PAGES 8
static void job_cursor(Job *j);
static void job_delta(Job *j);

static int usable_pull(Job *j) {
  if (j->orphan) {
    job_free(j);
    return 0;
  }
  if (j->gen != syncGen) {
    job_end(j, 0);
    return 0;
  }
  return 1;
}

static int valid_cursor(const cJSON *value) {
  return cJSON_IsNumber(value) && value->valuedouble >= 0 && value->valuedouble <= 9007199254740991.0 &&
         value->valuedouble == (double)(long long)value->valuedouble;
}

static void on_cursor(int st, const cJSON *value, void *ud) {
  Job *j = ud;
  if (!usable_pull(j))
    return;
  int kind = j->deltaKind++;
  if (st == 200 && valid_cursor(value))
    j->cursor[kind] = j->nextCursor[kind] = value->valuedouble;
  else
    j->deltaFailed[kind] = 1;
  job_cursor(j);
}

static void job_cursor(Job *j) {
  while (j->deltaKind < NM_COLLECTIONS && j->cursor[j->deltaKind] >= 0)
    j->deltaKind++;
  if (j->deltaKind == NM_COLLECTIONS) {
    j->deltaKind = 0;
    job_step(j);
    return;
  }
  char fn[96];
  snprintf(fn, sizeof fn, "sync_get_%s_delta_cursor", syncCollections[j->deltaKind]);
  cJSON *body = cJSON_CreateObject();
  cJSON_AddNumberToObject(body, "p_profile_id", j->profile);
  rpc(fn, body, on_cursor, j);
}

static void on_delta(int st, const cJSON *page, void *ud) {
  Job *j = ud;
  if (!usable_pull(j))
    return;
  int kind = j->deltaKind;
  int rows = cJSON_GetArraySize(page);
  if (st != 200 || !cJSON_IsArray(page) || rows > DELTA_LIMIT)
    j->deltaFailed[kind] = 1;
  else {
    const cJSON *row;
    double since = j->nextCursor[kind];
    cJSON_ArrayForEach(row, page) {
      const cJSON *id = cJSON_GetObjectItemCaseSensitive(row, "event_id");
      if (!valid_cursor(id) || id->valuedouble <= since) {
        j->deltaFailed[kind] = 1;
        break;
      }
      cJSON *copy = cJSON_Duplicate(row, 1);
      if (!cJSON_AddItemToArray(j->events[kind], copy)) {
        cJSON_Delete(copy);
        j->deltaFailed[kind] = 1;
        break;
      }
      if (id->valuedouble > j->nextCursor[kind])
        j->nextCursor[kind] = id->valuedouble;
    }
    if (rows == DELTA_LIMIT && !j->deltaFailed[kind]) {
      if (++j->deltaPages < DELTA_PAGES) {
        job_delta(j);
        return;
      }
      j->deltaMore[kind] = 1;
    }
  }
  j->deltaKind++;
  j->deltaPages = 0;
  job_delta(j);
}

static void job_delta(Job *j) {
  while (j->deltaKind < NM_COLLECTIONS && j->deltaFailed[j->deltaKind])
    j->deltaKind++;
  if (j->deltaKind == NM_COLLECTIONS) {
    j->snap = cJSON_CreateObject();
    j->walk = lib_all()->child;
    j->libV = lib_version();
    j->snapMs = nm_now_ms();
    j->phase = J_SNAP;
    return;
  }
  int kind = j->deltaKind;
  if (!j->events[kind])
    j->events[kind] = cJSON_CreateArray();
  char fn[96];
  snprintf(fn, sizeof fn, "sync_pull_%s_delta", syncCollections[kind]);
  cJSON *body = cJSON_CreateObject();
  cJSON_AddNumberToObject(body, "p_profile_id", j->profile);
  cJSON_AddNumberToObject(body, "p_since_event_id", j->nextCursor[kind]);
  cJSON_AddNumberToObject(body, "p_limit", DELTA_LIMIT);
  rpc(fn, body, on_delta, j);
}

static int count_rows(const char *b) {
  int n = 0;
  for (const char *p = b; (p = strstr(p, "\"content_id\"")); p += 12)
    n++;
  return n;
} /* (the page's length, no parse here) */
static void on_pull(int st, const unsigned char *b, size_t n, void *ud) {
  Job *j = ud;
  if (!usable_pull(j))
    return;
  if (j->stage == NM_PROGRESS && j->progressPage &&
      (st != 200 || !b || !n || *b != '[')) {
    j->stage = NM_WATCHED; /* use the bounded snapshot if the optional paging call is unavailable */
    j->page = 1;
    job_step(j);
    return;
  }
  if (st != 200 || !b || !n || *b != '[' || j->nb == SNAPSHOT_PAGES) {
    fprintf(stderr, "[nuvio] sync stopped at stage %d (HTTP %d)\n", j->stage, st);
    job_end(j, 0);
    return;
  }
  char *c = malloc(n + 1);
  if (!c) {
    job_end(j, 0);
    return;
  }
  memcpy(c, b, n);
  c[n] = 0;
  j->bodies[j->nb] = c;
  j->kind[j->nb++] = j->stage;
  int rows = count_rows(c);
  if (j->stage == 0) {
    if (rows >= 500) {
      if (j->off < 4500) {
        j->off += 500;
        job_step(j);
        return;
      }
      j->libCapped = 1;
    }
    j->stage = 1;
  } else if (j->stage == NM_PROGRESS) {
    if (!j->progressPage) {
      j->progCapped = rows >= NM_PROGRESS_PULL_LIMIT;
      if (j->progCapped) {
        j->progressFirst = j->nb - 1;
        j->progressPage = 1;
        job_step(j);
        return;
      }
    } else if (rows <= NM_PROGRESS_PULL_LIMIT &&
               (j->progressPage > 1 || rows == NM_PROGRESS_PULL_LIMIT) &&
               (j->progressPage == 1 || strcmp(c, j->bodies[j->nb - 2]))) {
      if (j->progressPage == 1) {
        free(j->bodies[j->progressFirst]);
        j->bodies[j->progressFirst] = NULL;
      }
      j->progCapped = rows >= NM_PROGRESS_PULL_LIMIT;
      if (j->progCapped && j->progressPage < PROGRESS_PAGES) {
        j->progressPage++;
        job_step(j);
        return;
      }
    } else { /* the server returned an unexpected size for the requested range */
      free(j->bodies[--j->nb]);
      j->bodies[j->nb] = NULL;
    }
    j->stage = NM_WATCHED;
    j->page = 1;
  } else {
    if (rows >= 900) {
      if (j->page < 10) {
        j->page++;
        job_step(j);
        return;
      }
      j->watCapped = 1;
    }
    job_delta(j);
    return;
  }
  job_step(j);
}
static void job_step(Job *j) {
  char body[160], progressFn[110];
  const char *fn;
  if (j->stage == 0) {
    fn = "sync_pull_library";
    snprintf(body, sizeof body, "{\"p_profile_id\":%d,\"p_limit\":500,\"p_offset\":%d}", j->profile, j->off);
  } else if (j->stage == 1) {
    fn = "sync_pull_watch_progress";
    int limit = NM_PROGRESS_PULL_LIMIT;
    if (j->progressPage) {
      /* The official progress RPC takes p_limit. PostgREST ranges page its returned rows. */
      snprintf(progressFn, sizeof progressFn, "%s?order=last_watched.desc,progress_key.asc&limit=%d&offset=%d",
               fn, NM_PROGRESS_PULL_LIMIT, (j->progressPage - 1) * NM_PROGRESS_PULL_LIMIT);
      fn = progressFn;
      limit = PROGRESS_PAGES * NM_PROGRESS_PULL_LIMIT + 1;
    }
    snprintf(body, sizeof body, "{\"p_profile_id\":%d,\"p_limit\":%d}", j->profile, limit);
  } else {
    fn = "sync_pull_watched_items";
    snprintf(body, sizeof body, "{\"p_profile_id\":%d,\"p_page\":%d,\"p_page_size\":900}", j->profile, j->page);
  }
  rpc_body(fn, strdup(body), on_pull, j, 0);
}
static cJSON *read_json(const char *p) {
  FILE *f = fopen(p, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *b = n > 0 ? malloc((size_t)n + 1) : NULL;
  cJSON *j = NULL;
  if (b && fread(b, 1, (size_t)n, f) == (size_t)n) {
    b[n] = 0;
    j = cJSON_Parse(b);
  }
  free(b);
  fclose(f);
  return j;
}
static void *merge_thread(void *a) {
  plat_thread_background(15);
  Job *j = a;
  for (int k = 0; k < NM_COLLECTIONS; k++)
    j->rows[k] = cJSON_CreateArray();
  for (int i = 0; i < j->nb; i++) {
    if (!j->bodies[i])
      continue;
    cJSON *t = cJSON_Parse(j->bodies[i]);
    free(j->bodies[i]);
    j->bodies[i] = NULL;
    cJSON *to = j->rows[j->kind[i]];
    if (cJSON_IsArray(t)) {
      cJSON *e;
      while ((e = t->child)) {
        if (!js_str(e, "content_id", "")[0])
          j->invalid = 1;
        cJSON_AddItemToArray(to, cJSON_DetachItemViaPointer(t, e));
      }
    } else
      j->invalid = 1;
    cJSON_Delete(t);
  }
  if (j->progressPage) {
    /* An ignored range or shifting snapshot can repeat keys. Its absences stay inconclusive. */
    cJSON *uniques = cJSON_CreateObject();
    cJSON *row;
    cJSON_ArrayForEach(row, j->rows[NM_PROGRESS]) {
      const char *key = js_str(row, "progress_key", "");
      if (!*key || cJSON_GetObjectItemCaseSensitive(uniques, key) || !cJSON_AddBoolToObject(uniques, key, 1))
        j->progCapped = 1;
    }
    cJSON_Delete(uniques);
  }
  if (j->invalid) {
    __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
    return NULL;
  }
  if (!j->seen) {
    char p[1400];
    snprintf(p, sizeof p, "%s/acct/%s.keys.json", store_data_dir(), j->scope);
    j->seen = read_json(p); /* migrate the saved library and watched keys from older releases */
  }
  if (!j->seen)
    j->seen = cJSON_CreateObject();
  for (int k = 0; k < NM_COLLECTIONS; k++) {
    if (j->deltaFailed[k] || !cJSON_GetArraySize(j->events[k]))
      continue;
    const cJSON *previous = js_arr(j->seen, syncKeys[k]);
    cJSON *history = previous ? cJSON_Duplicate(previous, 1) : cJSON_CreateArray();
    cJSON *acknowledged = cJSON_GetObjectItemCaseSensitive(j->seen, deleteAcks[k]);
    if (k == NM_PROGRESS && !j->deltaMore[k])
      j->progDeleted = cJSON_CreateArray();
    cJSON *rows = history ? nm_reconcile_delta(k, j->rows[k], j->events[k], history, acknowledged, k == NM_PROGRESS ? j->progDeleted : NULL) : NULL;
    if (rows && (!previous ? cJSON_AddItemToObject(j->seen, syncKeys[k], history) :
                             cJSON_ReplaceItemInObjectCaseSensitive(j->seen, syncKeys[k], history))) {
      /* A partial log may end with an event superseded by another page. Keep its history but
         display the snapshot until the log is caught up. */
      if (j->deltaMore[k])
        cJSON_Delete(rows);
      else {
        cJSON_Delete(j->rows[k]);
        j->rows[k] = rows;
      }
    } else {
      cJSON_Delete(history);
      cJSON_Delete(rows);
      j->deltaFailed[k] = 1;
    }
  }
  NmIn *in = &j->in;
  memset(in, 0, sizeof *in);
  in->lib = j->snap;
  in->rLib = j->rows[0];
  in->rProg = j->rows[1];
  in->rWat = j->rows[2];
  in->prevIds = js_arr(j->seen, "ids");
  in->prevW = js_arr(j->seen, "w");
  in->prevP = js_arr(j->seen, "p");
  in->now = j->startMs;
  in->profile = j->profile;
  in->client = j->client;
  in->libCapped = j->libCapped || j->deltaFailed[NM_LIBRARY] || j->deltaMore[NM_LIBRARY];
  in->progCapped = j->progCapped;
  in->progDeltaIncomplete = j->deltaFailed[NM_PROGRESS] || j->deltaMore[NM_PROGRESS];
  in->progDeleted = in->progDeltaIncomplete ? NULL : j->progDeleted;
  in->watCapped = j->watCapped || j->deltaFailed[NM_WATCHED] || j->deltaMore[NM_WATCHED];
  nm_merge(in, &j->out);
  __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
  return NULL;
}
void nv_sync_library(void (*cb)(int, void *), void *ud) {
  if (!nv_profile_can_open(nv_profile_current())) {
    if (cb)
      cb(0, ud);
    return;
  }
  if (J && J->gen == syncGen) {
    if (cb)
      cb(0, ud);
    return;
  } /* one at a time */
  if (J && J->phase == J_MERGE) {
    pendSync = 1;
    pendCb = cb;
    pendUd = ud;
    return;
  } /* the old profile's thread finishes first */
  if (J) {
    Job *o = J;
    J = NULL;
    if (o->cb)
      o->cb(0, o->ud);
    o->cb = NULL;
    if (o->phase == J_PULL || o->writing)
      o->orphan = 1;
    else
      job_free(o);
  }
  if (!store_get("nvClient", NULL)) {
    char c[40];
    unsigned s = (unsigned)time(NULL) ^ SDL_GetTicks() * 2246822519u;
    for (int i = 0; i < 32; i++) {
      s = s * 1103515245u + 12345u;
      c[i] = "abcdef0123456789"[(s >> 16) & 15];
    }
    c[32] = 0;
    store_set("nvClient", c);
  }
  syncT = SDL_GetTicks();
  pushAt = 0;
#if SB_WEBOS
  if (pushDeferred) {
    pushDeferred = 0;
    fprintf(stderr, "[playback] nuvioSync=started ticks=%u\n", (unsigned)syncT);
  }
#endif
  Job *j = calloc(1, sizeof *j);
  j->cb = cb;
  j->ud = ud;
  j->gen = syncGen;
  j->profile = nv_profile_current();
  j->startMs = nm_now_ms();
  j->seen = cJSON_Duplicate(store_node("nvSyncState"), 1);
  const cJSON *cursors = js_arr(j->seen, "cursor");
  for (int k = 0; k < NM_COLLECTIONS; k++) {
    const cJSON *cursor = cJSON_GetArrayItem(cursors, k);
    j->cursor[k] = j->nextCursor[k] = valid_cursor(cursor) ? cursor->valuedouble : -1;
  }
  nv_scope(j->profile, j->scope, sizeof j->scope);
  snprintf(j->client, sizeof j->client, "%s", store_get("nvClient", ""));
  J = j;
  job_cursor(j);
}
/* names and pictures for titles that came down without them (progress rows carry none): one change for all of them */
static void on_meta_fill(cJSON *m, void *ud) {
  char *id = ud;
  cJSON *l = lib_get(id);
  free(id);
  if (!l || !m)
    return;
  static const char *const k[4] = { "name", "poster", "background", "logo" };
  for (int i = 0; i < 4; i++) {
    const char *v = js_str(m, k[i], "");
    if (*v && !js_str(l, k[i], "")[0]) {
      cJSON_DeleteItemFromObjectCaseSensitive(l, k[i]);
      cJSON_AddStringToObject(l, k[i], v);
      fillDirty = 1;
      fillAt = SDL_GetTicks() / 1000.0 + 1;
    }
  }
}
static void fill_names(void) {
  int n = 0;
  cJSON *it;
  cJSON_ArrayForEach(it, lib_all()) {
    if (n >= 40)
      break;
    if (js_str(it, "name", "")[0])
      continue;
    sb_meta(js_str(it, "type", "movie"), js_str(it, "_id", ""), on_meta_fill, strdup(js_str(it, "_id", "")));
    n++;
  }
}
#define SNAP_SLICE 40
#define APPLY_SLICE 40
static cJSON *edit_parent(const NmWrite *w, const NmEdit *e) {
  cJSON *it = lib_get(e->id);
  return e->key ? cJSON_GetObjectItemCaseSensitive(it, w->field) : it;
}
static const char *edit_key(const NmWrite *w, const NmEdit *e) {
  return e->key ? e->key : w->field;
}
static cJSON *find_sync_key(cJSON *keys, const char *key) {
  cJSON *item;
  cJSON_ArrayForEach(item, keys)
    if (cJSON_IsString(item) && !strcmp(item->valuestring, key))
      return item;
  return NULL;
}
static int add_sync_key(cJSON *keys, const char *key) {
  if (find_sync_key(keys, key))
    return 1;
  cJSON *item = cJSON_CreateString(key);
  if (cJSON_AddItemToArray(keys, item))
    return 1;
  cJSON_Delete(item);
  return 0;
}
static void on_write(int st, const unsigned char *b, size_t n, void *ud) {
  Job *j = ud;
  (void)b;
  (void)n;
  j->writing = 0;
  if (j->orphan) {
    job_free(j);
    return;
  }
  if (j->gen != syncGen)
    return;
  if (st < 200 || st >= 300) {
    if (!pushAt)
      pushAt = SDL_GetTicks() / 1000.0 + 30;
    j->writeFailed = 1;
    j->write = NULL;
    return;
  }
  NmWrite *w = j->write;
  NmCollection collection = !strcmp(w->field, NM_LIBRARY_EDIT) ? NM_LIBRARY :
                            !strcmp(w->field, NM_PROGRESS_EDIT) ? NM_PROGRESS : NM_WATCHED;
  cJSON *seen = store_node("nvSyncState"), *keys = cJSON_GetObjectItemCaseSensitive(seen, syncKeys[collection]);
  int dirty = 0, learned = 0;
  for (NmEdit *e = w->edits; e; e = e->next) {
    if (e->seenKey) {
      if (e->stamp < 0) {
        cJSON *acks = cJSON_GetObjectItemCaseSensitive(seen, deleteAcks[collection]);
        if (!acks)
          acks = cJSON_AddArrayToObject(seen, deleteAcks[collection]);
        const char *server = e->serverKey ? e->serverKey : e->seenKey;
        if (!add_sync_key(acks, server)) {
          nv_push_soon();
          continue;
        }
        cJSON_Delete(cJSON_DetachItemViaPointer(keys, find_sync_key(keys, e->seenKey)));
      } else if (!add_sync_key(keys, e->seenKey)) {
        nv_push_soon();
        continue; /* keep this edit until its acknowledged key can be remembered */
      }
      learned = 1;
    }
    cJSON *parent = edit_parent(w, e);
    const char *key = edit_key(w, e);
    if (js_num(parent, key, 0) == e->stamp) {
      cJSON_DeleteItemFromObjectCaseSensitive(parent, key);
      dirty = 1;
    }
  }
  if (dirty)
    store_set_node("lib", lib_all());
  if (learned)
    store_set_node("nvSyncState", seen);
  j->write = w->next;
}
static void job_push(Job *j) {
  if (j->writing)
    return;
  NmWrite *w = j->write;
  if (!w) {
    fill_names();
    job_end(j, 1);
    return;
  }
  for (const NmEdit *e = w->edits; e; e = e->next)
    if (js_num(edit_parent(w, e), edit_key(w, e), 0) != e->stamp) {
      /* An edit changed after the merge. Fetch fresh rows before sending this batch. */
      j->write = w->next;
      nv_push_soon();
      return;
    }
  char *body = w->body;
  w->body = NULL;
  j->writing = 1;
  rpc_body(w->rpc, body, on_write, j, j->gen);
}
static void job_tick(Job *j) {
  if (j->phase == J_PULL)
    return;
  if (j->phase == J_MERGE) {
    if (!__atomic_load_n(&j->done, __ATOMIC_ACQUIRE))
      return;
    j->phase = J_APPLY;
    j->at = 0;
  }
  if (j->writing)
    return;
  if (j->gen != syncGen || j->invalid) {
    job_end(j, 0);
    return;
  }
  if (j->phase == J_PUSH) {
    job_push(j);
    return;
  }
  if (j->phase == J_SNAP) {
    if (lib_version() != j->libV) {
      if (++j->restarts > 3) {
        job_end(j, 0);
        return;
      }
      cJSON_Delete(j->snap);
      j->snap = cJSON_CreateObject();
      j->walk = lib_all()->child;
      j->libV = lib_version();
      j->snapMs = nm_now_ms();
      return;
    } /* changed under the walk (it holds a pointer in) */
    for (int k = 0; k < SNAP_SLICE && j->walk; k++, j->walk = j->walk->next) {
      cJSON *d = cJSON_Duplicate(j->walk, 1);
      if (d && d->string)
        cJSON_AddItemToObject(j->snap, j->walk->string, d);
      else
        cJSON_Delete(d);
    }
    if (j->walk)
      return;
    j->phase = J_MERGE;
    pthread_t t;
    if (pthread_create(&t, NULL, merge_thread, j)) {
      j->phase = J_APPLY;
      job_end(j, 0);
    } else
      pthread_detach(t);
    return;
  }
  /* J_APPLY: into the live library; a title changed here since the walk began is left for the next sync */
  cJSON *lib = lib_all();
  NmOut *o = &j->out;
  /* Consuming a deletion clears the pending revision and retires the key together. An edit
     made while the worker ran must be reconciled against the same history before we retire it. */
  if (o->retired && lib_version() != j->libV) {
    nv_push_soon();
    job_end(j, 0);
    return;
  }
  for (int k = 0; (o->retired || k < APPLY_SLICE) && j->at < o->nChanged; k++, j->at++) {
    cJSON *it = o->changed[j->at];
    const char *id = js_str(it, "_id", "");
    cJSON *live = lib_get(id);
    if (!o->retired && live && nm_row_ms(cJSON_GetObjectItemCaseSensitive(live, "_mtime")) >= j->snapMs)
      continue;
    cJSON_DetachItemViaPointer(j->snap, it);
    if (live)
      cJSON_ReplaceItemViaPointer(lib, live, it);
    else
      cJSON_AddItemToObject(lib, js_str(it, "_id", ""), it);
    j->changed = 1;
  }
  if (j->changed)
    store_set_node("lib", lib); /* (the store's serial moves: whoever walks the library starts its walk again) */
  if (j->at < o->nChanged)
    return;
  cJSON *seen = cJSON_CreateObject();
  cJSON *cursors = cJSON_AddArrayToObject(seen, "cursor");
  cJSON **keys[NM_COLLECTIONS] = { &o->libIds, &o->pKeys, &o->wKeys };
  int kept = cursors != NULL;
  for (int k = 0; k < NM_COLLECTIONS && kept; k++) {
    if (cJSON_AddItemToObject(seen, syncKeys[k], *keys[k]))
      *keys[k] = NULL;
    else
      kept = 0;
    if (j->deltaFailed[k] || j->deltaMore[k]) {
      const cJSON *old = js_arr(j->seen, deleteAcks[k]);
      if (old) {
        cJSON *acks = cJSON_Duplicate(old, 1);
        if (!cJSON_AddItemToObject(seen, deleteAcks[k], acks)) {
          cJSON_Delete(acks);
          kept = 0;
        }
      }
    }
    cJSON *cursor = cJSON_CreateNumber(j->deltaFailed[k] ? j->cursor[k] : j->nextCursor[k]);
    if (!cJSON_AddItemToArray(cursors, cursor)) {
      cJSON_Delete(cursor);
      kept = 0;
    }
  }
  if (kept)
    kept = store_set_node("nvSyncState", seen);
  else
    cJSON_Delete(seen);
  if (j->changed)
    lib_commit();
  if (!kept) {
    job_end(j, 0);
    return;
  }
  for (int k = 0; k < NM_COLLECTIONS; k++)
    if (j->deltaMore[k] && !j->deltaFailed[k])
      nv_push_soon();
  j->phase = J_PUSH;
  j->write = o->writes;
  job_push(j);
}
static int push_ready(double now) {
  if (!pushAt || now < pushAt || J)
    return 0;
#if SB_WEBOS
  /* A push also reads and merges the entire library. Leave the timer due until pause or close. */
  if (player_open() && !player_paused()) {
    if (!pushDeferred) {
      pushDeferred = 1;
      fprintf(stderr, "[playback] nuvioSync=deferred ticks=%u\n", (unsigned)SDL_GetTicks());
    }
    return 0;
  }
  return 1;
#else
  return !player_open() || now - lastSyncDone >= 180;
#endif
}
void nv_tick(void) {
  double now = SDL_GetTicks() / 1000.0;
  if (J)
    job_tick(J);
  if (push_ready(now)) {
    pushAt = 0;
    nv_sync_library(NULL, NULL);
  }
  if (fillDirty && now >= fillAt) {
    fillDirty = 0;
    lib_commit();
  }
  if (addonsRetryAt > 0 && (double)time(NULL) >= addonsRetryAt) {
    addonsRetryAt = 0;
    nv_sync_addons(NULL, NULL);
  }
}
