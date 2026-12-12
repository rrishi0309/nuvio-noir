/* tests/reltime: the episode release time parser (src/core/reltime.c), no app */
#include "core/reltime.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>

static int fails;

static void ok(const char *in, long want) {
  time_t at = 0;
  int got = sb_parse_release(in, &at);
  int pass = got && (long)at == want;
  fails += !pass;
  printf("%s \"%s\" -> %ld\n", pass ? "ok  " : "FAIL", in, got ? (long)at : -1L);
}
static void bad(const char *in) {
  time_t at = 0;
  int got = sb_parse_release(in, &at);
  fails += got;
  printf("%s \"%s\" rejected\n", got ? "FAIL" : "ok  ", in ? in : "(null)");
}

static void clock_labels(void) {
  const struct { int hour, minute; const char *ampm, *full; } cases[] = {
    { 0, 14, "12:14 AM", "00:14" }, { 1, 2, "1:02 AM", "01:02" },
    { 12, 0, "12:00 PM", "12:00" }, { 23, 59, "11:59 PM", "23:59" }
  };
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
    struct tm local = { .tm_hour = cases[i].hour, .tm_min = cases[i].minute };
    char label[16];
    sb_fmt_clock(&local, 1, label, sizeof label);
    assert(!strcmp(label, cases[i].ampm));
    sb_fmt_clock(&local, 0, label, sizeof label);
    assert(!strcmp(label, cases[i].full));
  }
}

int main(void) {
  clock_labels();
  const long midnight = 1714521600; /* 2024-05-01T00:00:00Z */
  const long eight = midnight + 20 * 3600;
  ok("2024-05-01", midnight);
  ok("2024-05-01T20:00:00Z", eight);
  ok("2024-05-01T20:00:00", eight);
  ok("2024-05-01T20:00Z", eight);
  ok("2024-05-01 20:00:00", eight);
  ok("2024-05-01T20:00:00.000Z", eight);
  ok("2024-05-01T20:00:00.5+00:00", eight);
  ok("2024-05-01T20:00:00+02:00", eight - 7200);
  ok("2024-05-01T20:00:00+0200", eight - 7200);
  ok("2024-05-01T20:00:00+02", eight - 7200);
  ok("2024-05-01T20:00:00-0530", eight + 5 * 3600 + 1800);
  ok("2024-05-01T20:00:00-05:30", eight + 5 * 3600 + 1800);
  ok("2024-05-01T20:00:00.250+0530", eight - 5 * 3600 - 1800);
  ok("2024-05-01T20:00:00+14:00", eight - 14 * 3600);
  bad(NULL);
  bad("");
  bad("garbage");
  bad("2024-13-01");
  bad("2024-05-32");
  bad("2024-05-01T20:00:00+2");
  bad("2024-05-01T20:00:00+020");
  bad("2024-05-01T20:00:00+02:");
  bad("2024-05-01T20:00:00+02:0");
  bad("2024-05-01T20:00:00+0260");
  bad("2024-05-01T20:00:00+99");
  bad("2024-05-01T20:00:00+02000");
  bad("2024-05-01T20:00:00+");
  bad("2024-05-01T20:00:00-xx");
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
