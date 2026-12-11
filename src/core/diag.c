#include "core/diag.h"
#if SB_WEBOS || SB_PREVIEW || defined(SB_DIAG_TEST)
#include "core/applog.h"
#include "core/httpd.h"
#include "core/logseal.h"
#include "core/tvprobe.h"
#include "platform/plat.h"
#ifndef SB_DIAG_TEST
#include "diagbuild.h"
#endif
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__) && !defined(SB_DIAG_TEST)
#include <sys/sysctl.h>
#endif

#define DIAG_MAX_SECONDS (8 * 3600)
#define DIAG_RATE 12
#define DIAG_PAGE 500
#define BOOT_ID_LEN 36

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char token[DIAG_TOKEN_LEN + 1], path[1200];
static time_t deadline, monoDeadline, rateSecond;
static unsigned requests;
static char *snapshot;

static time_t mono(void) {
  struct timespec ts;
#ifdef CLOCK_BOOTTIME
  if (clock_gettime(CLOCK_BOOTTIME, &ts) == 0)
    return ts.tv_sec;
#endif
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec;
}

static int boot_id(char id[BOOT_ID_LEN + 1]) {
  id[0] = 0;
#ifdef SB_DIAG_TEST
  extern void diag_test_boot_id(char *out);
  diag_test_boot_id(id);
#elif defined(__APPLE__)
  size_t size = BOOT_ID_LEN + 1;
  if (sysctlbyname("kern.bootsessionuuid", id, &size, NULL, 0))
    return 0;
#elif defined(__linux__)
  FILE *file = fopen("/proc/sys/kernel/random/boot_id", "r");
  if (!file)
    return 0;
  int ok = fgets(id, BOOT_ID_LEN + 1, file) != NULL;
  fclose(file);
  if (!ok)
    return 0;
#endif
  id[BOOT_ID_LEN] = 0;
  return strspn(id, "0123456789abcdefABCDEF-") == BOOT_ID_LEN;
}

static int left_locked(void) {
  time_t wallLeft = deadline - time(NULL), monoLeft = monoDeadline - mono();
  time_t left = wallLeft < monoLeft ? wallLeft : monoLeft;
  return token[0] && left > 0 && left <= DIAG_MAX_SECONDS ? (int)left : 0;
}
int diag_left(void) {
  pthread_mutex_lock(&mu);
  int left = left_locked();
  pthread_mutex_unlock(&mu);
  return left;
}
int diag_token(char out[DIAG_TOKEN_LEN + 1]) {
  pthread_mutex_lock(&mu);
  int on = left_locked();
  if (on)
    memcpy(out, token, sizeof token);
  else
    out[0] = 0;
  pthread_mutex_unlock(&mu);
  return on != 0;
}

static void session(const char *key, time_t until, time_t monoUntil) {
  pthread_mutex_lock(&mu);
  snprintf(token, sizeof token, "%s", key);
  deadline = until;
  monoDeadline = monoUntil;
  requests = 0;
  free(snapshot);
  snapshot = NULL;
  pthread_mutex_unlock(&mu);
}
static int save(const char *key, time_t issued, int duration, time_t monoUntil, const char *boot) {
  char tmp[sizeof path + 8], line[160];
  snprintf(tmp, sizeof tmp, "%s.XXXXXX", path);
  int fd = mkstemp(tmp);
  if (fd < 0)
    return 0;
  int n = snprintf(line, sizeof line, "%s %jd %d %jd %s\n", key, (intmax_t)issued, duration,
                   (intmax_t)monoUntil, boot);
  int ok = write(fd, line, (size_t)n) == n && fsync(fd) == 0;
  ok = close(fd) == 0 && ok;
  if (ok && !rename(tmp, path))
    return 1;
  unlink(tmp);
  return 0;
}
void diag_restore(void) {
  const char *dir = plat_data_dir();
  if (!dir || !*dir || snprintf(path, sizeof path, "%s/remote-diagnostics", dir) >= (int)sizeof path) {
    path[0] = 0;
    return;
  }
  FILE *f = fopen(path, "r");
  if (!f)
    return;
  char key[DIAG_TOKEN_LEN + 1], savedBoot[BOOT_ID_LEN + 1], currentBoot[BOOT_ID_LEN + 1], extra;
  int duration = 0;
  intmax_t issued = 0, monoUntil = 0;
  int n = fscanf(f, "%32[0-9a-f] %16jd %5d %16jd %36[0-9a-fA-F-] %c", key, &issued, &duration, &monoUntil,
                 savedBoot, &extra);
  fclose(f);
  intmax_t wallNow = time(NULL), monoNow = mono();
  intmax_t wallLeft = issued + duration - wallNow, monoLeft = monoUntil - monoNow;
  if (n == 5 && strlen(key) == DIAG_TOKEN_LEN && (duration == 2 * 3600 || duration == DIAG_MAX_SECONDS) &&
      boot_id(currentBoot) && !strcmp(savedBoot, currentBoot) &&
      issued > 0 && issued <= wallNow && (intmax_t)(time_t)(issued + duration) == issued + duration &&
      monoUntil >= duration && (intmax_t)(time_t)monoUntil == monoUntil && monoLeft > 0 && monoLeft <= duration &&
      wallLeft > 0 && wallLeft <= monoLeft + 2) {
    session(key, (time_t)(issued + duration), (time_t)monoUntil);
    httpd_diag_start();
  } else {
    session("", 0, 0);
    unlink(path);
  }
}
static int diag_clear_session(void) {
  session("", 0, 0);
  if (!unlink(path) || errno == ENOENT)
    return 1;
  /* A private tombstone also prevents a relaunch from restoring a session. */
  return save("", 0, 0, 0, "-");
}

int diag_set(int hours) {
  if (!path[0])
    return 0;
  if (!hours)
    return diag_clear_session();
  if (hours != 2 && hours != 8)
    return 0;
  unsigned char bytes[DIAG_TOKEN_LEN / 2];
  if (!plat_random(bytes, sizeof bytes)) {
    diag_clear_session();
    return 0;
  }
  char key[DIAG_TOKEN_LEN + 1];
  for (size_t i = 0; i < sizeof bytes; i++)
    snprintf(key + 2 * i, 3, "%02x", bytes[i]);
  int duration = hours * 3600;
  time_t issued = time(NULL), monoUntil = mono() + duration;
  char boot[BOOT_ID_LEN + 1];
  if (!save(key, issued, duration, monoUntil, boot_id(boot) ? boot : "-"))
    return 0;
  session(key, issued + duration, monoUntil);
  if (httpd_diag_start())
    return 1;
  diag_clear_session();
  return 0;
}
void diag_maintain(void) {
  static time_t retryAt;
  pthread_mutex_lock(&mu);
  int armed = token[0] != 0, left = left_locked();
  pthread_mutex_unlock(&mu);
  time_t now = mono();
  if (left && now >= retryAt) {
    httpd_diag_start();
    retryAt = now + 5;
  } else if (!left && armed)
    diag_set(0);
}

const char *diag_build_commit(void) {
#ifdef SB_DIAG_TEST
  return "unknown";
#else
  return SB_DIAG_COMMIT;
#endif
}
const char *diag_choice(const char *value, const char *const choices[]) {
  for (int i = 0; value && choices[i]; i++)
    if (!strcasecmp(value, choices[i]))
      return choices[i];
  return NULL;
}
void diag_error(cJSON *obj, DiagError error, int serviceCode) {
  static const char *const codes[] = { NULL, "playback", "native-video", "conversion", "conversion-timeout", "packaging" };
  const char *code = (unsigned)error < sizeof codes / sizeof *codes ? codes[error] : NULL;
  if (code)
    cJSON_AddStringToObject(obj, "lastError", code);
  else
    cJSON_AddNullToObject(obj, "lastError");
  if (serviceCode > 0)
    cJSON_AddNumberToObject(obj, "videoErrorCode", serviceCode);
  else
    cJSON_AddNullToObject(obj, "videoErrorCode");
}
void diag_string(cJSON *obj, const char *key, const char *value) {
  if (!value || !*value) {
    cJSON_AddNullToObject(obj, key);
    return;
  }
  char *safe = logscrub_diag(value);
  cJSON_AddStringToObject(obj, key, safe);
  free(safe);
}
void diag_publish(const cJSON *status) {
  char *json = cJSON_PrintUnformatted(status);
  if (!json)
    return;
  pthread_mutex_lock(&mu);
  if (left_locked()) {
    free(snapshot);
    snapshot = json;
    json = NULL;
  }
  pthread_mutex_unlock(&mu);
  free(json);
}

int diag_lan_peer(uint32_t ip) {
  return ip >> 24 == 127 || ip >> 24 == 10 || ip >> 20 == 0xac1 || ip >> 16 == 0xc0a8 || ip >> 16 == 0xa9fe;
}
static int token_matches(const char *key) { /* mu held */
  volatile unsigned diff = 0;
  for (int i = 0; i < DIAG_TOKEN_LEN; i++)
    diff |= (unsigned char)key[i] ^ (unsigned char)token[i];
  return diff == 0 && left_locked();
}
static int authorize(const char *key) {
  pthread_mutex_lock(&mu);
  int code = 404;
  if (token_matches(key)) {
    time_t now = mono();
    if (now != rateSecond) {
      rateSecond = now;
      requests = 0;
    }
    code = requests < DIAG_RATE ? 200 : 429;
    if (code == 200)
      requests++;
  }
  pthread_mutex_unlock(&mu);
  return code;
}

static char *log_page(uint64_t since) {
  AppLogLine *lines = calloc(DIAG_PAGE, sizeof *lines);
  cJSON *root = cJSON_CreateObject(), *list = cJSON_AddArrayToObject(root, "lines");
  if (!lines || !list) {
    free(lines);
    cJSON_Delete(root);
    return NULL;
  }
  uint64_t next;
  size_t n = applog_page(since, lines, DIAG_PAGE, &next);
  for (size_t i = 0; i < n; i++) {
    cJSON *line = cJSON_CreateObject();
    if (cJSON_AddItemToArray(list, line)) {
      cJSON_AddNumberToObject(line, "seq", (double)lines[i].seq);
      diag_string(line, "text", lines[i].text);
    } else
      cJSON_Delete(line);
    free(lines[i].text);
  }
  free(lines);
  cJSON_AddNumberToObject(root, "next", (double)next);
  char *json = cJSON_PrintUnformatted(root);
  cJSON_Delete(root);
  return json;
}
int diag_route(uint32_t peer, const char *method, const char *target, const char *query,
               const char **type, char **body) {
  *type = "Content-Type: text/plain; charset=utf-8\r\n";
  *body = NULL;
  if (!diag_lan_peer(peer) || strcmp(method, "GET") || strncmp(target, "/d/", 3) ||
      strlen(target) < 4 + DIAG_TOKEN_LEN || target[3 + DIAG_TOKEN_LEN] != '/')
    return 404;
  int code = authorize(target + 3);
  if (code != 200)
    return code;
  const char *route = target + 4 + DIAG_TOKEN_LEN;
  if (!strcmp(route, "status.json")) {
    *type = "Content-Type: application/json; charset=utf-8\r\n";
    pthread_mutex_lock(&mu);
    *body = snapshot ? strdup(snapshot) : NULL;
    pthread_mutex_unlock(&mu);
  } else if (!strcmp(route, "log")) {
    uint64_t since = 0;
    if (query && *query) {
      if (strncmp(query, "since=", 6) || !query[6] || strspn(query + 6, "0123456789") != strlen(query + 6))
        return 400;
      errno = 0;
      since = strtoull(query + 6, NULL, 10);
      if (errno == ERANGE)
        return 400;
    }
    *type = "Content-Type: application/json; charset=utf-8\r\n";
    *body = log_page(since);
  } else if (!strcmp(route, "tvreport.txt") || !strcmp(route, "summary")) {
    char *raw = route[0] == 't' ? tvprobe_read(NULL, NULL) : applog_dolby_summaries();
    if (raw) {
      *body = logscrub_diag(raw);
      free(raw);
    }
  } else if (!*route)
    *body = strdup("Nuvio Noir remote diagnostics\n\nstatus.json\nlog?since=0\ntvreport.txt\nsummary\n");
  else
    return 404;
  pthread_mutex_lock(&mu);
  int stillAllowed = token_matches(target + 3);
  pthread_mutex_unlock(&mu);
  if (!stillAllowed) {
    free(*body);
    *body = NULL;
    return 404;
  }
  return *body ? 200 : 503;
}
#endif
