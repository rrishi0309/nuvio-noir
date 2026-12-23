#include "core/applog.h"
#include "core/diag.h"
#include "core/logseal.h"
#include "core/httpd.h"
#include "core/tvprobe.h"
#include "core/update.h"
#include "platform/plat.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const char *dataDir;
static time_t jump, monoJump;
static int newBoot;
static unsigned randomCalls;
static int randomFails;

const char *plat_data_dir(void) { return dataDir; }
const char *plat_device_name(void) { return "test"; }
const char *update_current(void) { return "test"; }
Uint32 SDL_GetTicks(void) { return 0; }
int httpd_diag_start(void) { return 1; }
int plat_random(void *out, int n) {
  if (randomFails)
    return 0;
  memset(out, (int)++randomCalls, (size_t)n);
  return 1;
}
char *tvprobe_read(unsigned *rev, int *busy) {
  (void)rev;
  (void)busy;
  return strdup("This TV\ndevice_name = \"Example custom label\"\n");
}
void diag_test_boot_id(char *out) {
  snprintf(out, 37, "11111111-1111-1111-1111-11111111111%d", newBoot);
}

#undef clock_gettime
extern int clock_gettime(clockid_t, struct timespec *);

int diag_test_clock(clockid_t clock, struct timespec *ts) {
  int r = clock_gettime(clock, ts);
  if (!r && clock != CLOCK_REALTIME)
    ts->tv_sec += monoJump;
  return r;
}
time_t diag_test_time(time_t *out) {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  time_t now = ts.tv_sec + jump;
  if (out)
    *out = now;
  return now;
}

#define LOOPBACK UINT32_C(0x7f000001)
static char *request(uint32_t peer, const char *method, const char *key, const char *route,
                     const char *query, int want) {
  char target[100], *body;
  const char *type;
  snprintf(target, sizeof target, "/d/%s/%s", key, route);
  int code = diag_route(peer, method, target, query, &type, &body);
  assert(code == want);
  assert((code == 200) == (body != NULL));
  if (body && (!strcmp(route, "log") || !strcmp(route, "status.json")))
    assert(strstr(type, "application/json"));
  return body;
}
static cJSON *json_body(char *body) {
  cJSON *json = cJSON_ParseWithOpts(body, NULL, 1);
  free(body);
  assert(cJSON_IsObject(json));
  return json;
}
static uint64_t log_ready(uint64_t target) {
  uint64_t next = 0;
  for (int i = 0; i < 200; i++) {
    AppLogLine one;
    if (applog_page(target - 1, &one, 1, &next))
      free(one.text);
    if (next == target)
      return next;
    usleep(10000);
  }
  assert(!"log reader did not catch up");
  return 0;
}
static void assert_scrubbed(const char *s, const char *ip) {
  assert(s && !strstr(s, "example.invalid") && !strstr(s, "dummy-path") && !strstr(s, "fixture-key"));
  assert(!strstr(s, ip) && !strstr(s, "example.test") && !strstr(s, "Example Person"));
  assert(!strstr(s, "db8::1") && !strstr(s, "a1:b2:c3:d4:e5:f6"));
  assert(!strstr(s, "url-tail") && !strstr(s, "path-tail") && !strstr(s, "names with spaces"));
  assert(!strstr(s, "ViewerAlias") && !strstr(s, "ShortServiceAlias"));
}
static void routes(void) {
  char key[DIAG_TOKEN_LEN + 1] = { 0 }, wrong[DIAG_TOKEN_LEN + 1];
  memset(wrong, 'a', DIAG_TOKEN_LEN);
  wrong[DIAG_TOKEN_LEN] = 0;
  diag_restore();
  assert(!diag_left());
  request(LOOPBACK, "GET", wrong, "status.json", NULL, 404);
  assert(diag_set(2) && diag_token(key) && diag_left() <= 2 * 3600);
  assert(strlen(key) == DIAG_TOKEN_LEN);
  char file[1200];
  snprintf(file, sizeof file, "%s/remote-diagnostics", dataDir);
  struct stat st;
  assert(stat(file, &st) == 0 && (st.st_mode & 0777) == 0600);
  request(LOOPBACK, "GET", wrong, "status.json", NULL, 404);
  request(LOOPBACK, "HEAD", key, "status.json", NULL, 404);
  request(LOOPBACK, "POST", key, "log", NULL, 404);
  request(LOOPBACK, "GET", key, "bogus", NULL, 404);
  request(UINT32_C(0x08080808), "GET", key, "status.json", NULL, 404);
  request(UINT32_C(0xac200002), "GET", key, "status.json", NULL, 404);

  char ip[16], unsafe[900];
  snprintf(ip, sizeof ip, "%u.%u.%u.%u", 203u, 0u, 113u, 17u);
  snprintf(unsafe, sizeof unsafe,
           "HTTPS://example.invalid/dummy-path email fixture@example.test at %s and %s / %s\n"
           "debridToken=fixture-key\naccount=\"Example Person\"\n"
           "error: https:\\/\\/example.invalid/O'Connor,(test)!/url-tail;param=7\n"
           "error: https\\u003a\\u002f\\u002fexample.invalid/a'k/url-tail\n"
           "path \\\"\\/tmp\\/O'Connor (names with spaces)\\/path-tail\\\"\n"
           "path C:\\temp\\O'Connor (names with spaces)\\path-tail\n"
           "[addon] streams from ViewerAlias: HTTP error\n"
           "[luna] call refused (helper): ShortServiceAlias",
           ip, "2001" ":db8::1", "a1:b2:c3:d4:e5:f6");
  cJSON *status = cJSON_CreateObject();
  diag_error(status, DIAG_ERROR_NATIVE, 702);
  diag_string(status, "scrubberFixture", unsafe);
  const char *const known[] = { "HEVC", NULL };
  diag_string(status, "videoCodec", diag_choice("Example Person", known));
  diag_publish(status);
  cJSON_Delete(status);
  const uint32_t allowed[] = { LOOPBACK, 0x0a000002, 0xac1f0002, 0xc0a80002, 0xa9fe0002 };
  for (size_t i = 0; i < sizeof allowed / sizeof *allowed; i++) {
    cJSON *s = json_body(request(allowed[i], "GET", key, "status.json", NULL, 200));
    assert(!strcmp(js_str(s, "lastError", ""), "native-video") && js_num(s, "videoErrorCode", 0) == 702);
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(s, "videoCodec")));
    const char *v = js_str(s, "scrubberFixture", "");
    assert_scrubbed(v, ip);
    assert(strstr(v, "[link]") && strstr(v, "[ip]") && strstr(v, "[redacted]") && strstr(v, "[path]"));
    cJSON_Delete(s);
  }
  char *report = request(LOOPBACK, "GET", key, "tvreport.txt", NULL, 200);
  assert(strstr(report, "This TV") && !strstr(report, "Example custom label"));
  free(report);

  char *sample = logscrub_line("x-goog-api-key: AQ.short.12345678.abc geminiKey='abcd.efgh.1234.abcdef'");
  assert(strstr(sample, "[redacted]") && !strstr(sample, "short") && !strstr(sample, "efgh"));
  free(sample);
  applog_start(dataDir);
  fprintf(stderr, "%s\n", unsafe);
  fprintf(stderr, "[sound] revision=1 output=tv_speaker x-goog-api-key: AQ.short.12345678.abc\n");
  fprintf(stderr, "[frame] UI work p99/max 1.3/2.6 ms (player), UI GPU n/a\n");
  fprintf(stderr, "[dts] range at=74368048960 curl=47 http=302 redirects=5\n");
  fprintf(stderr, "[dv] output source=15 route=TS file=8 sent=8\n");
  fprintf(stderr, "[btr] audio target=0\n");
  /* Each lookup must survive a busy Home session without evicting playback errors. */
  fprintf(stderr, "[streams] kind=movie received=6 retained=6 displayed=4 predictedAtmos=1\n");
  fprintf(stderr, "[streams] kind=series received=3 displayed=2\n");
  fprintf(stderr, "[best] kind=series waitAll=1 wait=14000ms audioTier=0\n");
  fprintf(stderr, "[episodes] order=group next=selected\n");
  fprintf(stderr, "[guide] day=+0 http=200 rows=12 withShows=11\n");
  for (int i = 0; i < 60; i++)
    fprintf(stderr, "[catalog] kind=live http=200 rows=%d usable=%d\n", i, i);
  fprintf(stderr, "[playback] nuvioSync=deferred ticks=65000\n");
  fprintf(stderr, "[playback] source=1 appTickGap=405ms position=180.5\n");
  fprintf(stderr, "[sound] LG change index=0 channels=2 codec=EAC3 immersive=none position=181.0\n");
  fprintf(stderr, "[dts] track=0 segments input=EAC3 output=AC3 (no Atmos) channels=6 at=183.0\n");
  fprintf(stderr, "[dts] falling back to native audio\n");
  for (int i = 75; i < 610; i++)
    fprintf(stderr, "[fixture] message %d\n", i);
  fprintf(stderr, "[dv] summary route=Direct\n");
  enum { PRIVATE_LINES = 9, LAST = 611 + PRIVATE_LINES };
  log_ready(LAST);
  char *bundle = applog_bundle();
  assert(bundle && strstr(bundle, "== playback this session (UTC) =="));
  assert(strstr(bundle, "revision=1 output=tv_speaker") && strstr(bundle, "UI work p99/max 1.3/2.6 ms"));
  assert(strstr(bundle, "curl=47 http=302 redirects=5") && strstr(bundle, "route=TS file=8 sent=8"));
  assert(strstr(bundle, "[btr] audio target=0"));
  char *shared = logscrub_share(bundle);
  assert(shared && strstr(shared, "[playback] nuvioSync=deferred"));
  assert(strstr(shared, "appTickGap=405ms position=180.5"));
  assert(strstr(shared, "[sound] LG change index=0 channels=2 codec=EAC3 immersive=none position=181.0"));
  assert(strstr(shared, "[dts] track=0 segments input=EAC3 output=AC3 (no Atmos)"));
  assert(strstr(shared, "[dts] falling back to native audio"));
  assert(shared && strstr(shared, "== latest lookups this session (UTC) =="));
  assert(strstr(shared, "kind=movie received=6 retained=6 displayed=4 predictedAtmos=1"));
  assert(strstr(shared, "kind=series received=3 displayed=2"));
  assert(strstr(shared, "kind=series waitAll=1 wait=14000ms audioTier=0"));
  assert(strstr(shared, "[episodes] order=group next=selected"));
  assert(strstr(shared, "[guide] day=+0 http=200 rows=12 withShows=11"));
  assert(strstr(shared, "[catalog] kind=live http=200 rows=59 usable=59"));
  assert(!strstr(shared, "[catalog] kind=live http=200 rows=58 "));
  free(shared);
  assert(!strstr(bundle, "AQ.short") && !strstr(strstr(bundle, "== app =="), "revision=1"));
  free(bundle);
  cJSON *first = json_body(request(LOOPBACK, "GET", key, "log", "since=0", 200));
  const cJSON *lines = js_arr(first, "lines");
  assert(cJSON_GetArraySize(lines) == 500 && js_num(first, "next", -1) == 500);
  for (int i = 0; i < 500; i++) {
    cJSON *line = cJSON_GetArrayItem(lines, i);
    assert(js_num(line, "seq", -1) == i + 1);
    if (i < PRIVATE_LINES)
      assert_scrubbed(js_str(line, "text", NULL), ip);
  }
  cJSON_Delete(first);
  cJSON *second = json_body(request(LOOPBACK, "GET", key, "log", "since=500", 200));
  lines = js_arr(second, "lines");
  assert(cJSON_GetArraySize(lines) == LAST - 500 && js_num(second, "next", -1) == LAST);
  assert(js_num(cJSON_GetArrayItem(lines, 0), "seq", -1) == 501);
  cJSON_Delete(second);
  char *summary = request(LOOPBACK, "GET", key, "summary", NULL, 200);
  assert(strstr(summary, "[dv] summary route=Direct"));
  free(summary);

  int throttled = 0;
  for (int i = 0; i < 24; i++) {
    const char *type;
    char *body;
    char target[64];
    snprintf(target, sizeof target, "/d/%s/", key);
    throttled += diag_route(LOOPBACK, "GET", target, NULL, &type, &body) == 429;
    free(body);
  }
  assert(throttled);
  jump = 2 * 3600 + 5;
  assert(!diag_left());
  request(LOOPBACK, "GET", key, "status.json", NULL, 404);
  diag_maintain();
  assert(access(file, F_OK) != 0);
  jump = 0;
  assert(diag_set(8) && diag_token(wrong) && strcmp(key, wrong));
  randomFails = 1;
  assert(!diag_set(2) && !diag_token(wrong));
  assert(access(file, F_OK) != 0);
  randomFails = 0;
  assert(diag_set(0));
  request(LOOPBACK, "GET", key, "status.json", NULL, 404);
  assert(diag_set(2));
  /* Exercise the rotation header, leaving a still-enabled session for the next process. */
  for (int i = 0; i < 800; i++)
    fprintf(stderr, "[fixture] rotation %d %0600d\n", i, i);
  log_ready(LAST + 800);
}
static void restored(void) {
  diag_restore();
  char key[DIAG_TOKEN_LEN + 1];
  assert(diag_token(key));
  for (size_t i = 0; i < DIAG_TOKEN_LEN; i++)
    assert(key[i] == (i % 2 == 0 ? '0' : '3'));
  applog_start(dataDir);
  cJSON *page = json_body(request(LOOPBACK, "GET", key, "log", "since=1419", 200));
  assert(js_num(page, "next", -1) >= 1420);
  assert(js_num(cJSON_GetArrayItem(js_arr(page, "lines"), 0), "seq", -1) == 1420);
  cJSON_Delete(page);
  assert(diag_set(0));
}
static void invalid_restore(int reboot) {
  monoJump = 3600; /* an hour elapsed while the wall clock rolled back to the issue time */
  newBoot = reboot;
  if (reboot)
    monoJump = 0; /* timestamps overlap, but the boot identity differs */
  diag_restore();
  assert(!diag_left());
  char file[1200];
  snprintf(file, sizeof file, "%s/remote-diagnostics", dataDir);
  assert(access(file, F_OK) != 0);
}
/* what was watched never reaches a log: a title's id counts as its name */
static void titles_left_out(void) {
  char *line = logscrub_line("[btr] load tt0111161 (video/mp4), 412 MB free; series tt0944947:3:9, tmdb:603 kitsu:1376:4");
  assert(!strstr(line, "0111161") && !strstr(line, "0944947") && !strstr(line, "603") && !strstr(line, "1376"));
  assert(strstr(line, "[btr] load [title] (video/mp4), 412 MB free; series [title]"));
  free(line);
  const char *same = "[http] attempt 12 port:11470 http: 12 matted:77 tt12 mitt0111161 at=74368048960";
  line = logscrub_line(same);
  assert(!strcmp(line, same));
  free(line);
  /* lines an older version kept on the TV */
  char *shared = logscrub_share("2026-01-02T03:04:05.000Z [cast] play \"A Private Film\" at 12 s, 2 subtitles\n"
                                "2026-01-02T03:04:06.000Z [trailer] tt0111161 -> addon A Private Film | Trailer\n"
                                "2026-01-02T03:04:06.000Z [trailer] imdb tt0111161 -> 2 video(s) best=A Private Film\n"
                                "2026-01-02T03:04:07.000Z [clips] tt0111161 -> A Private Film opening\n"
                                "2026-01-02T03:04:08.000Z [parental] tt0111161: status 200, 5 categories\n"
                                "2026-01-02T03:04:09.000Z [anime] taste: 9 seeds, top genres Private Genre\n");
  assert(!strstr(shared, "Private Film") && !strstr(shared, "0111161") && !strstr(shared, "Private Genre"));
  assert(strstr(shared, "[parental] [title]: status 200, 5 categories"));
  free(shared);
}

int main(int argc, char **argv) {
  assert(argc == 3);
  dataDir = argv[1];
  if (!strcmp(argv[2], "first")) {
    titles_left_out();
    routes();
  } else if (!strcmp(argv[2], "restart"))
    restored();
  else
    invalid_restore(!strcmp(argv[2], "reboot"));
  return 0;
}
