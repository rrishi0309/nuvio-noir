/* Exercise phone-link issuance and the HTTP router without a real LAN listener. */
#define SB_PREVIEW 1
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
  handle(sockets[1]);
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
  random_ok = 0;
  assert(!httpd_url("/logs", logs, sizeof logs) && !logs[0]);
  request("GET", next, NULL, 404, NULL);
  puts("Phone share tokens passed");
}
