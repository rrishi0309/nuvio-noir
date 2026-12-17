/* Exercise phone-link issuance and the HTTP router without a real LAN listener. */
#define SB_PREVIEW 1
#define HTTPD_READ_SECONDS 0.45
#include "../../src/core/httpd.c"
#include <assert.h>

static unsigned fixture;
uint32_t ACC, ACC2;

static int random_ok = 1;

int plat_random(void *buffer, int n) {
  memset(buffer, ++fixture, (size_t)n);
  return random_ok;
}
const char *i18n_lang(void) { return "en"; }
int i18n_rtl(void) { return 0; }
const char *T(const char *en) { return en; }
int diag_left(void) { return 0; }
int diag_route(uint32_t peer, const char *method, const char *path, const char *query,
               const char **type, char **body) {
  (void)peer; (void)method; (void)path; (void)query;
  *type = "";
  *body = NULL;
  return 404;
}
char *applog_share_read(void) { return strdup("log fixture"); }
char *tvprobe_read(unsigned *revision, int *busy) {
  (void)revision; (void)busy;
  return strdup("report fixture");
}

/* Read concurrently. The bundled phone form exceeds some socketpair buffers. */
static void *respond(void *data) {
  HttpRequest *request = data;
  handle(request);
  close(request->fd);
  return NULL;
}

/* Send the header tail and any initial body bytes together, then the rest after parsing. */
static const char *exchange(const char *method, const char *url, const char *override, const char *tail,
                            const char *rest, size_t size, int status) {
  int sockets[2];
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
  const char *target = strstr(url, "/t/");
  assert(target);
  char req[MAX_REQ];
  static char res[32768];
  int length = snprintf(req, sizeof req, "%s %.*s%s HTTP/1.1\r\n%s", method,
                        override ? 3 + PHONE_TOKEN_LEN : (int)strlen(target), target, override ? override : "", tail);
  assert(length > 0 && length < (int)sizeof req);
  assert(write(sockets[0], req, (size_t)length) == length);
  HttpRequest parsed = { .fd = sockets[1], .deadline = mono() + 1 };
  assert(read_headers(&parsed) == 1);
  if (size)
    assert(write(sockets[0], rest, size) == (ssize_t)size);
  assert(!shutdown(sockets[0], SHUT_WR));
  pthread_t responder;
  assert(!pthread_create(&responder, NULL, respond, &parsed));
  ssize_t n = recv(sockets[0], res, sizeof res - 1, MSG_WAITALL);
  assert(!pthread_join(responder, NULL));
  assert(n > 0);
  res[n] = 0;
  int actual;
  assert(sscanf(res, "HTTP/1.1 %d", &actual) == 1 && actual == status);
  close(sockets[0]);
  return res;
}

static void request(const char *method, const char *url, const char *override, int status, const char *contains) {
  const char *res = exchange(method, url, override, "\r\n", NULL, 0, status);
  if (contains)
    assert(strstr(res, contains));
}
static void post(const char *url, const char *path, const char *tail, int status) {
  exchange("POST", url, path, tail, NULL, 0, status);
}

static void gemini_keys(const char *other) {
  char url[192], key[GUIDE_KEY_CAP] = "", small[96];
  assert(!httpd_url("/gemini", small, sizeof small) && !*small);
  assert(httpd_url("/gemini", url, sizeof url));
  char *fragment = strchr(url, '#');
  assert(fragment && strlen(fragment + 1) == 64);
  *fragment++ = 0; /* fragments never travel in the HTTP request */
  const char *page = exchange("GET", url, NULL, "\r\n", NULL, 0, 200);
  assert(strstr(page, "type=\"password\"") && strstr(page, "no-referrer") && strstr(page, "no-store"));
  assert(strstr(page, "aistudio.google.com/apikey") && !strstr(page, fragment));
  assert(!httpd_gemini_take(key, sizeof key) && !*key);
  request("GET", url, "/gemini/set?key=test", 404, NULL);
  post(url, "/tmdb/set", "Content-Length: 4\r\n\r\ntest", 404);
  post(url, "/gemini/set?key=test", "Content-Length: 4\r\n\r\ntest", 400);
  post(url, "/gemini/set", "Content-Length: 4\r\n\r\ntest", 400);
  post(other, "/gemini/set", "Content-Length: 4\r\n\r\ntest", 404);

  const char value[] = "fixture_key_1234567890_AB";
  unsigned char packet[12 + sizeof value - 1 + 16] = { 0 };
  const unsigned char *token = (const unsigned char *)strstr(url, "/t/") + 3;
  sbc_gcm_encrypt(gemini.secret, 256, packet, token, PHONE_TOKEN_LEN, (const unsigned char *)value,
                  sizeof value - 1, packet + 12, packet + sizeof packet - 16);
  char wire[sizeof packet * 2 + 1], headers[64];
  for (size_t i = 0; i < sizeof packet; i++)
    snprintf(wire + i * 2, 3, "%02x", packet[i]);
  snprintf(headers, sizeof headers, "Content-Length: %zu\r\n\r\n", strlen(wire));
  assert(!strstr(wire, value));
  char a = wire[0];
  wire[0] = 'a';
  exchange("POST", url, "/gemini/set", headers, wire, strlen(wire), 400);
  wire[0] = a;
  assert(!httpd_gemini_take(key, sizeof key));
  exchange("POST", url, "/gemini/set", headers, wire, strlen(wire), 204);
  exchange("POST", url, "/gemini/set", headers, wire, strlen(wire), 404);
  request("GET", url, NULL, 404, NULL);
  assert(httpd_gemini_take(key, sizeof key) == 1 && !strcmp(key, value));
  assert(!gemini.pending[0] && httpd_gemini_take(key, sizeof key) == -1);
  assert(httpd_url("/gemini", url, sizeof url));
  *strchr(url, '#') = 0;
  exchange("POST", url, "/gemini/set", headers, wire, strlen(wire), 400); /* new pairing */
  assert(gemini.expires <= mono() + 300);
  gemini.expires = shares[PHONE_GEMINI].deadline = mono() - 1;
  exchange("POST", url, "/gemini/set", headers, wire, strlen(wire), 404);
  assert(httpd_gemini_take(key, sizeof key) == -1);
  assert(httpd_url("/gemini", url, sizeof url));
  *strchr(url, '#') = 0;
  httpd_gemini_cancel();
  request("GET", url, NULL, 404, NULL);
  assert(httpd_gemini_take(key, sizeof key) == -1 && !gemini.pending[0] && !gemini.secret[0]);
}
static int tmdbSaves, traktSaves;
static int save_tmdb(const char *key) {
  assert(!strcmp(key, "test+key"));
  tmdbSaves++;
  return 1;
}
static int save_trakt(const char *key) {
  assert(!strcmp(key, "raw%2Bid"));
  traktSaves++;
  return 1;
}
static void phone_keys(const char *tmdb) {
  char trakt[256];
  assert(httpd_url("/trakt", trakt, sizeof trakt));
  httpd_set_key_handler(save_tmdb);
  httpd_set_trakt_handler(save_trakt);
  for (int i = 0; i < 2; i++) {
    const char *page = exchange("GET", i ? trakt : tmdb, NULL, "\r\n", NULL, 0, 200);
    assert(strstr(page, "x.open(\"POST\",location.pathname+\"/set\")"));
    assert(strstr(page, "x.send(k.value.trim())"));
    assert(!strstr(page, "?key="));
  }
  unsigned opened = httpd_hits();
  const char *valid = "Content-Length: 8\r\n\r\ntest+key";
  post(tmdb, "/tmdb/set", valid, 204);
  exchange("POST", trakt, "/trakt/set", "content-length:\t8 \r\n\r\nraw%", "2Bid", 4, 204);
  request("GET", tmdb, "/tmdb/set?key=fixture", 404, NULL);
  request("GET", trakt, "/trakt/set?key=fixture", 404, NULL);
  post(tmdb, "/trakt/set", valid, 404);
  post(trakt, "/tmdb/set", valid, 404);
  post(tmdb, "/tmdb/set?key=fixture", valid, 400);
  post(trakt, "/trakt/set?", valid, 400);
  post(tmdb, "/tmdb/set", "\r\ntest+key", 400);
  post(tmdb, "/tmdb/set", "Content-Length: 0\r\n\r\n", 400);
  post(tmdb, "/tmdb/set", "Content-Length: 3\r\n\r\n   ", 400);
  post(tmdb, "/tmdb/set", "Content-Length: 8\r\n\r\ntest", 400);
  post(tmdb, "/tmdb/set", "Content-Length: 4\r\n\r\ntest+key", 400);
  char oversized[1025];
  memset(oversized, 'k', 1024);
  oversized[1024] = 0;
  char tail[1100];
  snprintf(tail, sizeof tail, "Content-Length: 1024\r\n\r\n%s", oversized);
  post(tmdb, "/tmdb/set", tail, 400);
  post(tmdb, "/tmdb/set", "Content-Length: 9999999999999999999999999\r\n\r\n", 400);
  exchange("POST", tmdb, "/tmdb/set", "Content-Length: 8\r\n\r\n", "test\0key", 8, 400);
  shares[PHONE_TRAKT].deadline = mono() - 1;
  post(trakt, "/trakt/set", valid, 404);
  assert(tmdbSaves == 1 && traktSaves == 1 && opened == httpd_hits());
}

static void malformed_request(const char *wire, int result) {
  int sockets[2];
  assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, sockets));
  assert(write(sockets[0], wire, strlen(wire)) == (ssize_t)strlen(wire));
  HttpRequest parsed = { .fd = sockets[1], .deadline = mono() + 1 };
  assert(read_headers(&parsed) == result);
  close(sockets[0]);
  close(sockets[1]);
}
static int connect_to(struct sockaddr_in *addr) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  assert(fd >= 0 && !connect(fd, (struct sockaddr *)addr, sizeof *addr));
  return fd;
}
static void slow_headers(const char *url) {
  int listener = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
  socklen_t len = sizeof addr;
  assert(listener >= 0 && !bind(listener, (struct sockaddr *)&addr, len) && !listen(listener, MAX_PENDING));
  assert(!getsockname(listener, (struct sockaddr *)&addr, &len));
  pthread_t server;
  assert(!pthread_create(&server, NULL, srv_main, (void *)(size_t)listener));
  int slow[MAX_CONN + 3];
  const char incomplete[] = "GET / HTTP/1.1\r\nX-Slow: ";
  for (size_t i = 0; i < sizeof slow / sizeof *slow; i++) {
    slow[i] = connect_to(&addr);
    assert(write(slow[i], incomplete, sizeof incomplete - 1) == sizeof incomplete - 1);
  }
  int fast = connect_to(&addr);
  char wire[512], result[512];
  int n = snprintf(wire, sizeof wire, "GET %s HTTP/1.1\r\nHost: fixture\r\n\r\n", strstr(url, "/t/"));
  assert(write(fast, wire, (size_t)n) == n);
  assert(wait_socket(fast, POLLIN, mono() + 0.35));
  ssize_t got = read(fast, result, sizeof result - 1);
  assert(got > 0);
  result[got] = 0;
  assert(strstr(result, "HTTP/1.1 200"));
  close(fast);

  usleep(150000);
  for (size_t i = 0; i < sizeof slow / sizeof *slow; i++)
    assert(write(slow[i], "x", 1) == 1);
  for (size_t i = 0; i < sizeof slow / sizeof *slow; i++) {
    struct pollfd p = { slow[i], POLLIN, 0 };
    assert(poll(&p, 1, 1000) > 0);
    assert(read(slow[i], result, 1) == 0);
    close(slow[i]);
  }
  pthread_mutex_lock(&mu);
  for (int i = 0; i < PHONE_COUNT; i++)
    clear_share(i);
  pthread_mutex_unlock(&mu);
  assert(!pthread_join(server, NULL));
}

int main(int argc, char **argv) {
  alive = 1;
  char logs[256], next[256], report[256], tmdb[256], collections[256];
  assert(httpd_url("/logs", logs, sizeof logs));
  assert(httpd_url("/tvprobe", report, sizeof report));
  assert(httpd_url("/tmdb", tmdb, sizeof tmdb));
  assert(httpd_url("/collections", collections, sizeof collections));
  phone_keys(tmdb);
  gemini_keys(tmdb);
  if (argc == 2) {
    char url[192], headers[64], key[GUIDE_KEY_CAP];
    fixture = 0xa9; /* deterministic token and QR secret shared with phone.cjs */
    assert(httpd_url("/gemini", url, sizeof url));
    *strchr(url, '#') = 0;
    snprintf(headers, sizeof headers, "Content-Length: %zu\r\n\r\n", strlen(argv[1]));
    exchange("POST", url, "/gemini/set", headers, argv[1], strlen(argv[1]), 204);
    assert(httpd_gemini_take(key, sizeof key) == 1 && !strcmp(key, "fixture_key_1234567890_AB"));
  }
  request("GET", logs, NULL, 200, "log fixture");
  request("GET", logs, "/tvprobe", 404, NULL);
  request("GET", logs, "/tmdb/set?key=fixture", 404, NULL);
  request("POST", tmdb, "/collections/clear", 404, NULL);
  const char export[] = "[{\"id\":\"1\",\"title\":\"Test\"}]";
  char headers[64];
  snprintf(headers, sizeof headers, "Content-Length: %zu\r\n\r\n", sizeof export - 1);
  exchange("POST", collections, "/collections/set", headers, export, sizeof export - 1, 204);
  char *pending = httpd_take_collections();
  assert(pending && !strcmp(pending, export));
  free(pending);
  request("POST", collections, "/collections/clear", 204, NULL);
  pending = httpd_take_collections();
  assert(pending && !*pending);
  free(pending);
  assert(httpd_url("/logs", next, sizeof next) && strcmp(logs, next));
  request("GET", logs, NULL, 404, NULL);
  request("GET", next, NULL, 200, "log fixture");
  request("GET", report, NULL, 200, "report fixture");
  shares[PHONE_REPORT].deadline = mono() - 1;
  request("GET", report, NULL, 404, NULL);
  malformed_request("GET / HTTP/1.1\r\nHost: fixture\r\n", 0);
  malformed_request("GET / HTTP/1.1extra\r\n\r\n", -1);
  malformed_request("GET / HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\n", -1);
  malformed_request("POST / HTTP/1.1\r\nContent-Length:\r\n\r\n", -1);
  malformed_request("POST / HTTP/1.1\r\nContent-Length: \t \r\n\r\n", -1);
  malformed_request("POST / HTTP/1.1\r\nContent-Length: -1\r\n\r\n", -1);
  malformed_request("POST / HTTP/1.1\r\nContent-Length: +8\r\n\r\n", -1);
  malformed_request("POST / HTTP/1.1\r\nContent-Length: 8junk\r\n\r\n", -1);
  malformed_request("POST / HTTP/1.1\r\nContent-Length: 8\r\nTransfer-Encoding: chunked\r\n\r\n", -1);
  char oversized[MAX_REQ + 1];
  memset(oversized, 'a', MAX_REQ);
  oversized[MAX_REQ] = 0;
  malformed_request(oversized, -1);
  slow_headers(next);
  alive = 1;
  assert(httpd_url("/logs", next, sizeof next));
  random_ok = 0;
  assert(!httpd_url("/logs", logs, sizeof logs) && !logs[0]);
  request("GET", next, NULL, 404, NULL);
  puts("Phone share tokens, credential POSTs, collections, bounded headers and slow-client isolation passed");
}
