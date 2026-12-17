/* The production Nuvio request path with an in-memory profile and fake transport.
   No real keys, storage or network. */
#include "../../src/core/nuvio.c"
#include <assert.h>

static int nuvio = 1, requests, status;
static cJSON *profiles;

int acct_is_nuvio(void) { return nuvio; }
const char *store_get(const char *k, const char *d) {
  if (!strcmp(k, "nvAccess"))
    return "access-fixture";
  if (!strcmp(k, "nvRefresh"))
    return "refresh-fixture";
  if (!strcmp(k, "nvExp"))
    return "4102444800";
  return !strcmp(k, "nvProfile") ? "1" : d;
}
cJSON *store_node(const char *k) { return !strcmp(k, "nvProfiles") ? profiles : NULL; }
void store_remove(const char *k) { assert(0); }
void store_set(const char *k, const char *v) { assert(0); }
int store_set_node(const char *k, cJSON *v) { assert(0); return 0; }
int store_flush(void) { assert(0); return 0; }
void tmdb_key_drop_nuvio(void) { assert(0); }

unsigned net_account(const char *url, const char *headers, const char *body, int timeout, NetCb cb, void *ud) {
  requests++;
  assert(!strcmp(url, "https://account.invalid/rest/v1/rpc/watch_party_enabled"));
  assert(!strcmp(headers, "apikey: test+/=\nAuthorization: Bearer access-fixture\nAccept: application/json"));
  assert(!strcmp(body, "{}"));
  cb(200, (const unsigned char *)"true", 4, ud);
  return 1;
}

static void answer(int st, const unsigned char *body, size_t n, void *ud) {
  status = st;
  assert((st == 0 && !body && !n) || (st == 200 && n == 4 && !memcmp(body, "true", n)));
}
static void blocked(void) {
  char out[1024];
  status = -1;
  nv_party_rpc("watch_party_enabled", "{}", answer, NULL);
  assert(!status && !requests && !nv_party_token(out, sizeof out) && !nv_party_url(out, sizeof out));
}
int main(void) {
  unsetenv("SB_NV_URL");
  assert(!nv_configured());
  profiles = cJSON_Parse("[{\"i\":1,\"pinVerified\":true,\"pin\":false}]");
  blocked();
  strcpy(nvKey, "test+/=");
  strcpy(nvUrl, "https://account.invalid");
  blocked(); /* no fresh PIN decision */
  locksGeneration = authGen;
  nuvio = 0;
  blocked();
  nuvio = 1;
  strcpy(nvUrl, "http://account.invalid");
  blocked();
  strcpy(nvUrl, "https://account.invalid@elsewhere.invalid");
  blocked();
  strcpy(nvUrl, "https://account.invalid");
  char out[1024];
  assert(!nv_party_token(out, 3) && !nv_party_url(out, 5));
  assert(nv_party_token(out, sizeof out) && !strcmp(out, "access-fixture"));
  assert(nv_party_url(out, sizeof out));
  assert(!strcmp(out, "wss://account.invalid/realtime/v1/websocket?nuvio_realtime=1&apikey=test%2B%2F%3D&vsn=1.0.0"));
  nv_party_rpc("watch_party_../other", "{}", answer, NULL);
  assert(!requests && status == 0);
  nv_party_rpc("watch_party_enabled", "{}", answer, NULL);
  assert(requests == 1 && status == 200);
  cJSON_Delete(profiles);
  puts("party account: ok");
}
