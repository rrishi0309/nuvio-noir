/* The race calendar: parsing, the season's end, the kept copy and what happens without a connection. */
#include "core/f1cal.h"
#include "core/net.h"
#include "core/reltime.h"
#include "core/store.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct { char key[40]; char *body; time_t at; } kept[2];
static time_t now;
static char last[300];
static NetCb reply;
static void *pending;
static unsigned calls, files;
static const char *file;
cJSON *net_json(const unsigned char *s) { return cJSON_Parse((const char *)s); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
void net_cancel(unsigned id) { reply = NULL; }
unsigned net_get_bg_max(const char *url, int timeout, size_t max, NetCb cb, void *ud) {
  assert(!reply && timeout <= 20000 && max && max <= 1024 * 1024);
  snprintf(last, sizeof last, "%s", url);
  reply = cb;
  pending = ud;
  return ++calls;
}
unsigned net_file(const char *path, NetCb cb, void *ud) {
  assert(!reply);
  file = kept[atoi(path)].body;
  reply = cb;
  pending = ud;
  return 1000 + ++files;
}
int cache_file(const char *key, long age, char *path, size_t cap) {
  for (int i = 0; i < 2; i++)
    if (!strcmp(kept[i].key, key) && kept[i].body) {
      snprintf(path, cap, "%d", i);
      return !(age > 0 && now - kept[i].at > age);
    }
  return 0;
}
void cache_write(const char *key, const unsigned char *data, size_t len) {
  int i = kept[0].body && strcmp(kept[0].key, key) ? 1 : 0;
  free(kept[i].body);
  snprintf(kept[i].key, sizeof kept[i].key, "%s", key);
  kept[i].body = malloc(len + 1);
  memcpy(kept[i].body, data, len);
  kept[i].body[len] = 0;
  kept[i].at = now;
}
static void answer(int status, const char *body) {
  NetCb cb = reply;
  assert(cb);
  reply = NULL;
  cb(status, (const unsigned char *)body, body ? strlen(body) : 0, pending);
}
static void from_disk(void) {
  f1cal_want(now);
  assert(files);
  answer(200, file);
}
static void forget(void) {
  for (int i = 0; i < 2; i++) {
    free(kept[i].body);
    kept[i].body = NULL;
  }
}
static time_t at(const char *s) {
  time_t t;
  assert(sb_parse_programme_time(s, &t));
  return t;
}
#define SEASON(year, races) "{\"MRData\":{\"RaceTable\":{\"season\":\"" year "\",\"Races\":[" races "]}}}"
#define RACE(year, round, name, date, rest) \
  "{\"season\":\"" year "\",\"round\":\"" round "\",\"raceName\":\"" name "\",\"Circuit\":{\"circuitName\":\"The Track\"," \
  "\"Location\":{\"locality\":\"Town\",\"country\":\"Land\"}},\"date\":\"" date "\"" rest "}"
#define AT(key, date, time) ",\"" key "\":{\"date\":\"" date "\",\"time\":\"" time "\"}"
static const char *Y26 = SEASON("2026",
  RACE("2026", "2", "Second Grand Prix", "2026-03-15", ",\"time\":\"07:00:00Z\"" AT("FirstPractice", "2026-03-13", "03:30:00Z")
       AT("Qualifying", "2026-03-14", "07:00:00Z") AT("Sprint", "2026-03-14", "03:00:00Z")
       AT("SprintQualifying", "2026-03-13", "07:30:00Z")) ","
  RACE("2026", "1", "First Grand Prix", "2026-03-08", ",\"time\":\"04:00:00Z\"" AT("Qualifying", "2026-03-07", "05:00:00Z")
       ",\"ThirdPractice\":null,\"SecondPractice\":{\"date\":\"soon\"},\"FirstPractice\":{\"date\":\"2026-03-06\"}") ","
  RACE("2026", "3", "Last Grand Prix", "2026-12-06", "") ",{\"round\":\"4\"},7");
static const char *Y27 = SEASON("2027", RACE("2027", "1", "New Grand Prix", "2027-03-07", ",\"time\":\"04:00:00Z\""));
static const char *NONE27 = SEASON("2027", "");

int main(void) {
  unsetenv("SB_F1CAL");
  now = at("2026-03-01T12:00Z");
  assert(f1cal_state(now) == F1CAL_LOADING && !calls); /* nothing before the view asks */
  f1cal_want(now);
  f1cal_want(now);
  assert(calls == 1 && !strcmp(last, "https://api.jolpi.ca/ergast/f1/current/races.json"));
  answer(200, Y26);
  assert(f1cal_state(now) == F1CAL_READY);
  const F1Race *r = f1cal_next(now);
  assert(!strcmp(r->name, "First Grand Prix") && !strcmp(r->circuit, "The Track") && !strcmp(r->place, "Town, Land"));
  /* a session without a time keeps its day, one without a day is left out */
  assert(r->n == 3 && r->round == 1 && r->session[0].kind == F1_PRACTICE1 && r->session[0].dayOnly);
  assert(r->session[0].start == at("2026-03-06T00:00Z") && r->session[1].kind == F1_QUALIFYING);
  assert(r->session[2].kind == F1_RACE && r->session[2].start == at("2026-03-08T04:00Z") && !r->session[2].dayOnly);
  assert(f1cal_session(r, at("2026-03-07T05:30Z")) == &r->session[1]); /* it is on */
  assert(f1cal_session(r, at("2026-03-07T06:30Z")) == &r->session[2]);
  assert(f1cal_next(at("2026-03-08T05:00Z")) == r); /* the race is still on */
  r = f1cal_next(at("2026-03-08T07:00Z"));
  assert(!strcmp(r->name, "Second Grand Prix") && r->n == 5);
  static const int ORDER[] = { F1_PRACTICE1, F1_SPRINT_QUALIFYING, F1_SPRINT, F1_QUALIFYING, F1_RACE };
  for (int i = 0; i < 5; i++)
    assert(r->session[i].kind == ORDER[i]);
  assert(!strcmp(f1cal_label(F1_RACE), "Race") && !*f1cal_label(99) && !*f1cal_label(-1));

  /* kept for 12 hours, on the device as well */
  now += 11 * 3600;
  f1cal_want(now);
  assert(calls == 1);
  f1cal_reset();
  from_disk();
  f1cal_want(now);
  assert(calls == 1 && f1cal_state(now) == F1CAL_READY);
  now += 2 * 3600;
  f1cal_want(now);
  assert(calls == 2 && f1cal_state(now) == F1CAL_READY);
  answer(0, NULL); /* no connection: the old copy stays, and it is not asked for again at once */
  assert(f1cal_state(now) == F1CAL_READY && f1cal_next(now));
  f1cal_want(now + 10);
  assert(calls == 2);
  f1cal_retry();
  f1cal_want(now + 10);
  assert(calls == 3);
  answer(200, "<html>busy</html>");
  assert(f1cal_state(now) == F1CAL_READY);
  now += 400;
  f1cal_want(now);
  assert(calls == 4);
  answer(200, Y26);

  /* after the last race: the next season is asked for once, and its absence is no error */
  now = at("2026-12-21T12:00Z");
  f1cal_reset();
  from_disk();
  assert(f1cal_state(now) == F1CAL_LOADING);
  f1cal_want(now);
  answer(200, Y26);
  assert(calls == 5 && f1cal_state(now) == F1CAL_LOADING);
  f1cal_want(now);
  assert(calls == 6 && !strcmp(last, "https://api.jolpi.ca/ergast/f1/2027/races.json"));
  answer(200, NONE27);
  f1cal_want(now);
  assert(calls == 6 && f1cal_state(now) == F1CAL_BREAK && !f1cal_next(now) && f1cal_season(now) == 2027);
  now += 13 * 3600; /* half a day later it is out */
  f1cal_want(now);
  answer(200, Y26);
  f1cal_want(now);
  answer(200, Y27);
  assert(f1cal_state(now) == F1CAL_READY && !strcmp(f1cal_next(now)->name, "New Grand Prix"));
  assert(f1cal_next(now)->n == 1 && f1cal_next(now)->season == 2027);

  /* a reply for another year is no answer, and is not asked for again and again */
  now += 13 * 3600;
  f1cal_want(now);
  answer(200, Y26);
  f1cal_want(now);
  unsigned wrong = calls;
  answer(200, Y26);
  for (int i = 0; i < 5; i++)
    f1cal_want(now + i);
  assert(calls == wrong && !reply && f1cal_state(now) == F1CAL_READY); /* the calendar it had stays */
  f1cal_want(now + 400);
  assert(calls == wrong + 1);
  answer(200, Y27);
  assert(f1cal_state(now) == F1CAL_READY);

  f1cal_reset();
  forget();
  f1cal_want(now);
  answer(200, Y26);
  f1cal_want(now);
  wrong = calls;
  answer(200, Y26);
  f1cal_want(now);
  assert(calls == wrong && !reply && f1cal_state(now) == F1CAL_FAILED);

  /* in January "current" is already the season that is not out yet */
  forget();
  f1cal_reset();
  now = at("2027-01-05T12:00Z");
  unsigned before = calls;
  f1cal_want(now);
  answer(200, NONE27);
  f1cal_want(now);
  assert(calls == before + 1 && f1cal_state(now) == F1CAL_BREAK && f1cal_season(now) == 2027);

  /* nothing kept and no connection */
  f1cal_reset();
  forget();
  f1cal_want(now);
  answer(503, "{}");
  assert(f1cal_state(now) == F1CAL_FAILED && !f1cal_next(now));
  f1cal_retry();
  assert(f1cal_state(now) == F1CAL_LOADING);
  f1cal_want(now);
  void *old = pending;
  NetCb cb = reply;
  f1cal_reset();
  cb(200, (const unsigned char *)Y26, strlen(Y26), old); /* an answer nobody waits for */
  assert(!f1cal_next(at("2026-03-01T12:00Z")));
  puts("Race calendar: sessions, missing times, the winter break, the kept copy and no connection passed");
  return 0;
}
