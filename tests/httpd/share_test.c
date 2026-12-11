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

static void request(const char *method, const char *url, const char *override, int status, const char *contains) {
  int sockets[2];
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
  const char *target = strstr(url, "/t/");
  assert(target);
  char req[1024], res[8192];
  int length = snprintf(req, sizeof req, "%s %.*s%s HTTP/1.1\r\n\r\n", method,
                        override ? 3 + PHONE_TOKEN_LEN : (int)strlen(target), target, override ? override : "");
  assert(write(sockets[0], req, (size_t)length) == length);
  HttpRequest parsed = { .fd = sockets[1], .deadline = mono() + 1 };
  assert(read_headers(&parsed) == 1);
  handle(&parsed);
  close(sockets[1]);
  ssize_t n = read(sockets[0], res, sizeof res - 1);
  assert(n > 0);
  res[n] = 0;
  int actual;
  assert(sscanf(res, "HTTP/1.1 %d", &actual) == 1 && actual == status);
  if (contains)
    assert(strstr(res, contains));
  close(sockets[0]);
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

int main(void) {
  alive = 1;
  char logs[256], next[256], report[256], tmdb[256], collections[256];
  assert(httpd_url("/logs", logs, sizeof logs));
  assert(httpd_url("/tvprobe", report, sizeof report));
  assert(httpd_url("/tmdb", tmdb, sizeof tmdb));
  assert(httpd_url("/collections", collections, sizeof collections));
  request("GET", logs, NULL, 200, "log fixture");
  request("GET", logs, "/tvprobe", 404, NULL);
  request("GET", logs, "/tmdb/set?key=fixture", 404, NULL);
  request("POST", tmdb, "/collections/clear", 404, NULL);
  request("POST", collections, "/collections/clear", 204, NULL);
  free(httpd_take_collections());
  assert(httpd_url("/logs", next, sizeof next) && strcmp(logs, next));
  request("GET", logs, NULL, 404, NULL);
  request("GET", next, NULL, 200, "log fixture");
  request("GET", report, NULL, 200, "report fixture");
  shares[PHONE_REPORT].deadline = mono() - 1;
  request("GET", report, NULL, 404, NULL);
  malformed_request("GET / HTTP/1.1\r\nHost: fixture\r\n", 0);
  malformed_request("GET / HTTP/1.1extra\r\n\r\n", -1);
  malformed_request("GET / HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\n", -1);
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
  puts("Phone share tokens, bounded headers and slow-client isolation passed");
}
