#include "core/f1cal.h"
#include "core/json.h"
#include "core/net.h"
#include "core/reltime.h"
#include "core/store.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RACES_MAX 40
#define FRESH (12 * 3600)
#define RETRY 300
#define BODY_MAX (512 * 1024)

/* This season, and the next one once this is over */
typedef struct {
  F1Race race[RACES_MAX];
  int n, season;
  int loaded; /* a copy was read or an answer came, even one without races */
  int failed, disk; /* disk: the kept copy was looked for */
  unsigned request;
  time_t asked, fresh; /* fresh: when the answer in use came, or when its copy was last seen to be young enough */
  int copied; /* the kept copy is in use */
} Season;
static Season seasons[2];
static unsigned version = 1, serial;

static const struct {
  const char *key, *label;
  int minutes;
} KINDS[F1_KINDS] = {
  { "FirstPractice", "Practice 1", 60 },      { "SecondPractice", "Practice 2", 60 },
  { "ThirdPractice", "Practice 3", 60 },      { "SprintQualifying", "Sprint qualifying", 60 },
  { "Sprint", "Sprint", 60 },                 { "Qualifying", "Qualifying", 75 },
  { NULL, "Race", 150 },
};
const char *f1cal_label(int kind) {
  return kind >= 0 && kind < F1_KINDS ? KINDS[kind].label : "";
}

static void text(char *out, size_t cap, const char *s) {
  size_t n = strlen(s);
  if (n >= cap)
    for (n = cap - 1; n && ((unsigned char)s[n] & 0xc0) == 0x80;)
      n--;
  memcpy(out, s, n);
  out[n] = 0;
}
static int when(const cJSON *o, F1Session *s) {
  const char *date = js_str(o, "date", ""), *clock = js_str(o, "time", "");
  char at[64];
  if (strlen(date) != 10)
    return 0;
  snprintf(at, sizeof at, "%sT%.40s", date, clock);
  s->dayOnly = !*clock || !sb_parse_programme_time(at, &s->start);
  snprintf(at, sizeof at, "%sT00:00Z", date);
  return !s->dayOnly || sb_parse_programme_time(at, &s->start);
}
static void add(F1Race *r, const cJSON *o, int kind) {
  F1Session s = { .kind = kind };
  if (!cJSON_IsObject(o) || !when(o, &s))
    return;
  s.end = s.start + (s.dayOnly ? 86400 : KINDS[kind].minutes * 60);
  int i = r->n++;
  for (; i && r->session[i - 1].start > s.start; i--)
    r->session[i] = r->session[i - 1];
  r->session[i] = s;
}
static int year_after(time_t now);
static int parse(Season *to, const cJSON *json) {
  const cJSON *table = js_obj(js_obj(json, "MRData"), "RaceTable"), *races = js_arr(table, "Races"), *m;
  int season = (int)js_numstr(table, "season", 0);
  if (!races || (to != seasons && season && season != year_after(to->asked)))
    return 0; /* another year than the one asked for is no answer: taken, it would be asked for over and over */
  to->n = 0;
  to->season = season;
  cJSON_ArrayForEach(m, races) {
    if (to->n >= RACES_MAX)
      break;
    F1Race *r = &to->race[to->n];
    memset(r, 0, sizeof *r);
    const cJSON *track = js_obj(m, "Circuit"), *at = js_obj(track, "Location");
    text(r->name, sizeof r->name, js_str(m, "raceName", ""));
    text(r->circuit, sizeof r->circuit, js_str(track, "circuitName", ""));
    const char *town = js_str(at, "locality", ""), *country = js_str(at, "country", "");
    char place[200];
    snprintf(place, sizeof place, "%.90s%s%.90s", town, *town && *country ? ", " : "", country);
    text(r->place, sizeof r->place, place);
    r->season = (int)js_numstr(m, "season", to->season);
    r->round = (int)js_numstr(m, "round", 0);
    for (int k = 0; k < F1_RACE; k++)
      add(r, cJSON_GetObjectItemCaseSensitive(m, KINDS[k].key), k);
    if (r->n < F1_KINDS && !cJSON_GetObjectItemCaseSensitive(m, "SprintQualifying"))
      add(r, cJSON_GetObjectItemCaseSensitive(m, "SprintShootout"), F1_SPRINT_QUALIFYING); /* its name in 2023 */
    add(r, m, F1_RACE);
    if (!*r->name || !r->n)
      continue;
    int i = to->n++; /* by date, whatever the order of the reply */
    F1Race moved = *r;
    for (; i && to->race[i - 1].session[0].start > moved.session[0].start; i--)
      to->race[i] = to->race[i - 1];
    to->race[i] = moved;
  }
  to->loaded = 1;
  version++;
  return 1;
}

static const char *key_of(const Season *s) {
  return s == seasons ? "f1cal:current" : "f1cal:next";
}
static int year_after(time_t now) {
  struct tm tm;
  if (seasons[0].season > 1950)
    return seasons[0].season + (seasons[0].n > 0);
  return gmtime_r(&now, &tm) ? tm.tm_year + 1901 : 0;
}
static int over(const Season *s, time_t now) {
  for (int i = 0; i < s->n; i++)
    if (s->race[i].session[s->race[i].n - 1].end > now)
      return 0;
  return 1;
}
static void on_answer(int status, const unsigned char *body, size_t len, void *ud) {
  unsigned tag = (unsigned)(uintptr_t)ud;
  Season *s = &seasons[tag & 1];
  if (tag >> 1 != serial)
    return;
  s->request = 0;
  cJSON *json = status == 200 && body && len ? net_json(body) : NULL;
  if (parse(s, json)) {
    s->fresh = s->asked;
    s->failed = s->copied = 0;
    cache_write(key_of(s), body, len);
  } else {
    s->failed = 1; /* an older copy stays in use */
    version++;
  }
  fprintf(stderr, "[f1cal] http=%d races=%d\n", status, s->n);
  net_json_free(json);
}
static void on_disk(int status, const unsigned char *body, size_t len, void *ud) {
  unsigned tag = (unsigned)(uintptr_t)ud;
  Season *s = &seasons[tag & 1];
  if (tag >> 1 != serial)
    return;
  s->request = 0;
  cJSON *json = status == 200 && body && len ? net_json(body) : NULL;
  char path[1200];
  if (parse(s, json)) {
    s->copied = 1;
    if (cache_file(key_of(s), FRESH, path, sizeof path))
      s->fresh = s->asked;
  }
  net_json_free(json);
}
static void load(int i, time_t now) {
  Season *s = &seasons[i];
  if (s->request)
    return;
  void *tag = (void *)(uintptr_t)(serial << 1 | (unsigned)i);
  if (!s->disk) {
    char path[1200];
    s->disk = 1;
    s->asked = now;
    if (cache_file(key_of(s), 0, path, sizeof path) && (s->request = net_file(path, on_disk, tag)) != 0)
      return;
    s->asked = 0;
  }
  if (s->copied && s->fresh && now - s->fresh >= 60) {
    char path[1200];
    s->fresh = cache_file(key_of(s), FRESH, path, sizeof path) ? now : 0;
  }
  if ((s->fresh && now >= s->fresh && now - s->fresh < FRESH) ||
      (s->failed && now >= s->asked && now - s->asked < RETRY))
    return;
  const char *base = getenv("SB_F1CAL"); /* tests only */
  char url[300];
  if (i)
    snprintf(url, sizeof url, "%s/%d/races.json", base && *base ? base : "https://api.jolpi.ca/ergast/f1", year_after(now));
  else
    snprintf(url, sizeof url, "%s/current/races.json", base && *base ? base : "https://api.jolpi.ca/ergast/f1");
  s->asked = now;
  s->request = net_get_bg_max(url, 15000, BODY_MAX, on_answer, tag);
  if (!s->request) {
    s->failed = 1;
    version++;
  }
}
void f1cal_want(time_t now) {
  if (now <= 0)
    return;
  load(0, now);
  /* The next season is only of use once this one is over. An empty "current" already is the next one. */
  if (seasons[0].loaded && !seasons[0].request && seasons[0].n && over(&seasons[0], now)) {
    if (seasons[1].loaded && seasons[1].season && seasons[1].season != year_after(now)) {
      memset(&seasons[1], 0, sizeof seasons[1]); /* a copy from the year before */
      seasons[1].disk = 1;
    }
    load(1, now);
  }
}
const F1Race *f1cal_next(time_t now) {
  for (int k = 0; k < 2; k++)
    for (int i = 0; i < seasons[k].n; i++) {
      const F1Race *r = &seasons[k].race[i];
      if (r->session[r->n - 1].end > now)
        return r;
    }
  return NULL;
}
const F1Session *f1cal_session(const F1Race *race, time_t now) {
  for (int i = 0; race && i < race->n; i++)
    if (race->session[i].end > now)
      return &race->session[i];
  return NULL;
}
int f1cal_state(time_t now) {
  const Season *a = &seasons[0], *b = &seasons[1];
  if (f1cal_next(now))
    return F1CAL_READY;
  if (!a->loaded)
    return a->failed && !a->request ? F1CAL_FAILED : F1CAL_LOADING;
  if (a->n && !b->loaded && !b->failed)
    return F1CAL_LOADING;
  /* An old copy that says the season is over proves nothing about the next one. */
  if ((a->failed && !a->fresh) || (a->n && b->failed && !b->loaded))
    return F1CAL_FAILED;
  return F1CAL_BREAK;
}
int f1cal_season(time_t now) {
  return year_after(now);
}
void f1cal_retry(void) {
  for (int i = 0; i < 2; i++)
    if (seasons[i].failed && !seasons[i].request) {
      seasons[i].failed = 0;
      seasons[i].asked = 0;
    }
  version++;
}
unsigned f1cal_version(void) {
  return version;
}
void f1cal_reset(void) {
  serial = (serial + 1) & 0x3fffffff;
  for (int i = 0; i < 2; i++)
    if (seasons[i].request)
      net_cancel(seasons[i].request);
  memset(seasons, 0, sizeof seasons);
  version++;
}
