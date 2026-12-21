/* Drives the channel and programme index with simulated addons, and checks what a viewer's words match. */
#include "core/livefind.h"
#include "core/net.h"
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- what the app gives ---- */
static time_t now;
static Uint32 ticks = 1000;
static unsigned scope = 1, serial = 1;
static cJSON *installed;
static int memory = 4096;
time_t test_now(void) { return now; }
Uint32 SDL_GetTicks(void) { return ticks; }
Uint64 SDL_GetPerformanceCounter(void) { return 0; }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000; }
unsigned store_scope_serial(void) { return scope; }
unsigned store_serial(void) { return serial; }
unsigned store_stream_scope(void) { return scope; }
cJSON *sb_addons(void) { return installed; }
int sb_addon_on(const cJSON *ad) { return !cJSON_GetObjectItem(ad, "off"); }
int plat_mem_total_mb(void) { return memory; }
cJSON *net_json(const unsigned char *s) { return cJSON_Parse((const char *)s); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
typedef struct { unsigned id; char url[2400]; NetCb cb; void *ud; } Request;
static Request open[8];
static unsigned calls;
static int nOpen, most, cancelled;
static char asked[400][160];
unsigned net_addon_get(const char *url, int timeout, int bg, size_t limit, NetCb cb, void *ud) {
  assert(timeout == 15000 && bg == 1 && limit == 4u * 1024 * 1024 && nOpen < 8 && calls < 400);
  snprintf(asked[calls], sizeof asked[0], "%s", url);
  open[nOpen] = (Request){ .id = ++calls, .cb = cb, .ud = ud };
  snprintf(open[nOpen++].url, sizeof open[0].url, "%s", url);
  if (nOpen > most)
    most = nOpen;
  return calls;
}
void net_cancel(unsigned id) {
  for (int i = 0; i < nOpen; i++)
    if (open[i].id == id) {
      Request r = open[i];
      open[i] = open[--nOpen];
      cancelled++;
      r.cb(-1, NULL, 0, r.ud);
      return;
    }
}

/* ---- addons ---- */
static void (*serve)(const char *url, int *status, cJSON **out);
static void answer_all(void) {
  Request r[8];
  int n = nOpen;
  memcpy(r, open, sizeof r);
  nOpen = 0;
  for (int i = 0; i < n; i++) {
    int status = 200;
    cJSON *j = NULL;
    serve(r[i].url, &status, &j);
    char *s = j ? cJSON_PrintUnformatted(j) : NULL;
    r[i].cb(status, (unsigned char *)s, s ? strlen(s) : 0, r[i].ud);
    free(s);
    cJSON_Delete(j);
  }
}
static int run(int steps) {
  int i = 0;
  for (; i < steps; i++) {
    livefind_want();
    livefind_rest();
    if (!livefind_loading() && !nOpen)
      break;
    answer_all();
    ticks += 16;
  }
  return i;
}
static void install(const char *json) {
  cJSON_Delete(installed);
  installed = cJSON_Parse(json);
  assert(installed);
  serial++;
}
static void fresh(void) {
  livefind_reset();
  nOpen = most = cancelled = 0;
  calls = 0;
  memset(asked, 0, sizeof asked);
}
static char *iso(time_t t, char out[32]) {
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(out, 32, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return out;
}
static cJSON *channel(cJSON *metas, const char *id, const char *name) {
  cJSON *m = cJSON_CreateObject();
  cJSON_AddStringToObject(m, "id", id);
  cJSON_AddStringToObject(m, "type", "tv");
  cJSON_AddStringToObject(m, "name", name);
  cJSON_AddItemToArray(metas, m);
  return m;
}
static int times = 1;
static void show(cJSON *m, int from, int to, const char *title) { /* minutes from now */
  if (!times)
    return;
  cJSON *v = cJSON_GetObjectItem(m, "videos"), *s = cJSON_CreateObject();
  char a[32], b[32];
  if (!v)
    v = cJSON_AddArrayToObject(m, "videos");
  cJSON_AddStringToObject(s, "title", title);
  cJSON_AddStringToObject(s, "startTime", iso(now + from * 60, a));
  cJSON_AddStringToObject(s, "endTime", iso(now + to * 60, b));
  cJSON_AddItemToArray(v, s);
}
static int was_asked(const char *part) {
  for (unsigned i = 0; i < calls; i++)
    if (strstr(asked[i], part))
      return (int)i + 1;
  return 0;
}

/* ---- words ---- */
static unsigned sports_of(const char *text) {
  char fold[400];
  livewords_fold(text, fold, sizeof fold);
  return livewords_sports(fold, NULL);
}
static int finds(const char *typed, const char *text) {
  LiveQuery q;
  char fold[400];
  int n = livewords_query(typed, &q);
  livewords_fold(text, fold, sizeof fold);
  return n && livewords_match(&q, fold, livewords_sports(fold, NULL), ~0u) == livewords_all(&q);
}
static void folds(const char *text, const char *want) {
  char out[400];
  size_t n = livewords_fold(text, out, sizeof out);
  if (strcmp(out, want) || n != strlen(want)) {
    fprintf(stderr, "fold \"%s\": \"%s\", wanted \"%s\"\n", text, out, want);
    abort();
  }
}
static void words(void) {
  folds("", "");
  folds(" -- ", "");
  folds("UK| Sky Sports F1 \xe1\xb4\xb4\xe1\xb4\xb0", " uk sky sports f1 \xe1\xb4\xb4\xe1\xb4\xb0 ");
  folds("São Paulo: Grande Prêmio", " sao paulo grande premio ");
  folds("Großer Preis, Łódź Ærø Œuvre", " grosser preis lodz aero oeuvre ");
  folds("e\xcc\x81t\xc3\xa9", " ete ");
  folds("Ted's Ted\xe2\x80\x99s", " teds teds ");
  folds("ФУТБОЛ Ёлка Йод", " футбол елка иод ");
  folds("كُرَة القَدَم ١٢", " كره القدم 12 ");
  folds("ΆΛΦΑ", " αλφα ");
  folds("日本GP", " 日 本 gp ");
  folds("Ｆ１", " f1 ");
  folds("bad \xff\xc3 bytes\xe2\x82", " bad bytes ");
  char small[12];
  assert(livewords_fold("ééééé ééééé ééééé", small, sizeof small) < sizeof small);
  assert(livewords_fold("abc", small, 4) == 0);

  static const char *const F1[] = { "F1", "f1", "Formula 1", "formula one", "Formula1", "Grand Prix", "GRAND PRIX",
                                    "Formel 1", "Formule 1", "Fórmula 1", "Формула 1", "فورمولا ١" };
  static const char *const YES[] = { "F1: Practice 1", "Sky Sports F1 HD", "Formula 1 Qualifying", "FORMULA ONE",
                                     "Formula1 Live", "Monaco Grand Prix", "Fórmula 1: Corrida", "Live: F1!",
                                     "Formula 1 and Formula 2 Preview" };
  static const char *const NO[] = { "TF1", "TF1 HD", "F10", "F100 Truck", "Formula 2: Sprint", "Formula 3 Feature Race",
                                    "FIA Formula 2: Monaco Grand Prix", "MotoGP: Japanese Grand Prix",
                                    "Moto2 Grand Prix of Qatar", "Snooker: World Grand Prix", "ISU Grand Prix of Figure Skating",
                                    "Dansk Melodi Grand Prix", "Formula Milk", "Formula 10", "UF1", "Snapdragon 1", "" };
  for (size_t i = 0; i < sizeof F1 / sizeof *F1; i++) {
    for (size_t k = 0; k < sizeof YES / sizeof *YES; k++)
      if (!finds(F1[i], YES[k])) {
        fprintf(stderr, "\"%s\" should find \"%s\"\n", F1[i], YES[k]);
        abort();
      }
    for (size_t k = 0; k < sizeof NO / sizeof *NO; k++)
      if (finds(F1[i], NO[k]) && !((i == 5 || i == 6) && strstr(NO[k], "Grand Prix"))) {
        fprintf(stderr, "\"%s\" should not find \"%s\"\n", F1[i], NO[k]);
        abort();
      }
  }
  assert(finds("grand prix", "MotoGP: Japanese Grand Prix")); /* the words themselves always count */
  assert(finds("f1 monaco", "Formula 1: Monaco Grand Prix") && !finds("f1 monaco", "Formula 1: Italian Grand Prix"));
  assert(finds("hd", "News HD") && !finds("h", "H") && !finds("  ", "x") && !finds("", "x") && !finds("ne", "News"));
  assert(finds("é1", "E1") && finds("日", "日本") == 0 && finds("日本", "NHK 日本語"));
  assert(finds("football", "Premier League: Leeds v Hull") && finds("soccer", "Football Focus"));
  assert(finds("fussball", "Fußball: Bundesliga") && finds("Fútbol", "Futbol total"));
  assert(!finds("football", "Premier League Darts") && !finds("football", "NBA: Heat v Bulls"));
  assert(finds("football", "NFL Football") && !(sports_of("NFL Football") >> SPORT_FOOTBALL & 1));
  assert(sports_of("American Football: Final") == 1u << SPORT_NFL);
  assert(sports_of("Fútbol Americano") == 1u << SPORT_NFL && sports_of("Fútbol: Final") == 1u << SPORT_FOOTBALL);
  assert(sports_of("Indian Premier League") == 1u << SPORT_CRICKET);
  assert(sports_of("Rugby Union: Vale v Kestrels") == 1u << SPORT_RUGBY && sports_of("The Great Escape") == 0);
  assert(sports_of("Formula 2: Sprint Race") == 1u << SPORT_MOTOR && sports_of("Eurovision Song Contest") == 0);
  assert(!finds("snooker", "Darts: Final") && finds("tenis", "Tennis: Open"));
  char fold[100];
  unsigned maybe;
  livewords_fold("Basket Weaving", fold, sizeof fold);
  assert(!livewords_sports(fold, &maybe) && maybe == 1u << SPORT_BASKETBALL);
  static const char *const SPORTY[] = { "Sky Sports", "Eurosport 1", "رياضة", "Spor TV", "Motorsport", "ESPN", "Golf TV" };
  for (size_t i = 0; i < sizeof SPORTY / sizeof *SPORTY; i++) {
    livewords_fold(SPORTY[i], fold, sizeof fold);
    assert(livewords_sporty(fold));
  }
  livewords_fold("Transport Channel", fold, sizeof fold);
  assert(!livewords_sporty(fold));
  for (int i = 0; i < SPORT_COUNT; i++)
    assert(*livewords_sport(i));
  assert(!*livewords_sport(-1) && !*livewords_sport(SPORT_COUNT));
  char longest[2000];
  memset(longest, 'a', sizeof longest - 1);
  longest[sizeof longest - 1] = 0;
  assert(!finds(longest, "a"));
  assert(finds("a1 a2 a3 a4 a5 a6 a7 a8 a9", "a1 a2 a3 a4 a5 a6 a7 a8 a9"));
}

/* ---- the index ---- */
#define EPG "\"behaviorHints\":{\"epgProvider\":true},"
static const char *TWO =
  "[{\"transportUrl\":\"https://one.invalid/manifest.json\",\"manifest\":{\"id\":\"one\",\"name\":\"One\"," EPG
  "\"catalogs\":[{\"type\":\"movie\",\"id\":\"m\"},{\"type\":\"tv\",\"id\":\"live\",\"name\":\"Live\",\"extra\":["
  "{\"name\":\"genre\",\"options\":[\"News\",\"Football\",\"Formula 1\"]},{\"name\":\"skip\"},{\"name\":\"date\"}]}]}},"
  "{\"transportUrl\":\"https://two.invalid/manifest.json?k=v\",\"manifest\":{\"id\":\"two\",\"name\":\"Two\","
  "\"catalogs\":[{\"type\":\"tv\",\"id\":\"local\",\"name\":\"Local\"},{\"type\":\"tv\",\"id\":\"find\",\"name\":\"Find\","
  "\"extra\":[{\"name\":\"search\",\"isRequired\":true}]}]}}]";
static void two(const char *url, int *status, cJSON **out) {
  (void)status;
  cJSON *j = *out = cJSON_CreateObject();
  if (strstr(url, "two.invalid")) {
    assert(!strcmp(url, "https://two.invalid/catalog/tv/local.json?k=v")); /* and never the search-only one */
    cJSON *m = cJSON_AddArrayToObject(j, "metas");
    channel(m, "two:tf1", "TF1");
    channel(m, "two:race", "Race F1 Extra");
    channel(m, "one:news", "News again"); /* the same channel as addon one's */
    return;
  }
  cJSON *m = cJSON_AddArrayToObject(j, strstr(url, "date=") ? "metasDetailed" : "metas"), *c;
  times = strstr(url, "date=") != NULL;
  if (strstr(url, "skip="))
    return;
  int f1 = strstr(url, "Formula") != NULL, foot = strstr(url, "Football") != NULL;
  if (!foot) {
    c = channel(m, "one:apex", "Apex Racing");
    show(c, -120, -10, "F1: Over already");
    show(c, 60, 180, "Formula 1: Monaco Grand Prix, Practice 2");
    show(c, -10, 60, "Paddock Pass");
    show(c, 180, 240, "Formula 2: Sprint");
  }
  if (!f1) {
    c = channel(m, "one:pitch", "The Pitch");
    show(c, -30, 60, "Golf: Open Day");
    show(c, 90, 200, "Premier League: Leeds v Hull");
  }
  if (!f1 && !foot) {
    c = channel(m, "one:news", "News One");
    show(c, -30, 30, "The Hour");
    show(c, 30, 60, "F1 in Five Minutes");
    c = channel(m, "one:big", "The Big Channel");
    show(c, -30, 30, "Formula 1: Highlights");
  }
}
static LiveHit hits[40];
static LiveRow rows[200];
static void basics(void) {
  now = 1798000000 / 86400 * 86400 + 10 * 3600; /* 10:00 UTC */
  serve = two;
  install(TWO);
  fresh();
  assert(livefind_available() && !calls && !livefind_loading() && !livefind_query("f1", now, hits, 40));
  unsigned v = livefind_version();
  livefind_want();
  assert(livefind_loading() && calls == 2 && nOpen == 2);
  assert(strstr(asked[0], "genre=Formula%201&date=") && strstr(asked[1], "genre=Football&date=")); /* sport first */
  assert(run(100) < 100);
  assert(livefind_version() != v && !livefind_loading() && most == 2);
  assert(was_asked("two.invalid") && was_asked("tv/live/date=") && !was_asked("genre=News") && !was_asked("search"));

  int n = livefind_query("f1", now, hits, 40);
  /* on now, soonest, then names; one hit for each channel */
  assert(n == 4);
  assert(!strcmp(hits[0].channel.id, "one:big") && hits[0].live && hits[0].byShow && !strcmp(hits[0].source, "One"));
  assert(!strcmp(hits[1].channel.id, "one:news") && !hits[1].live && hits[1].byShow);
  assert(!strcmp(hits[1].show.title, "F1 in Five Minutes") && hits[1].show.start == now + 1800);
  assert(!strcmp(hits[2].channel.id, "one:apex") && strstr(hits[2].show.title, "Practice 2"));
  assert(!strcmp(hits[3].channel.id, "two:race") && !hits[3].byShow && !hits[3].live && !hits[3].show.title[0]);
  assert(!strcmp(hits[3].source, "Two") && !strcmp(hits[3].channel.type, "tv"));
  assert(!strcmp(hits[1].channel.name, "News again") || !strcmp(hits[1].channel.name, "News One"));
  assert(livefind_query("f1", now, hits, 2) == 2 && livefind_query("f1", now, hits, 0) == 0);
  assert(livefind_query("f1", now, hits, 1) == 1 && livefind_query("tf1", now, hits, 40) == 1);
  n = livefind_query("apex", now, hits, 40);
  assert(n == 1 && !hits[0].byShow && hits[0].live && !strcmp(hits[0].show.title, "Paddock Pass"));
  n = livefind_query("apex monaco", now, hits, 40); /* the channel and the programme together */
  assert(n == 1 && hits[0].byShow && strstr(hits[0].show.title, "Monaco"));
  /* time passes without a request */
  assert(livefind_query("over already", now, hits, 40) == 0);
  n = livefind_query("monaco", now + 4000, hits, 40);
  assert(n == 1 && hits[0].live);

  n = livefind_sport(SPORT_F1, now, rows, 200);
  assert(n == 5);
  assert(!strcmp(livefind_name(rows[0].channel), "The Big Channel") && rows[0].live && rows[0].byShow);
  assert(!strcmp(rows[1].show.title, "Paddock Pass") && rows[1].live && !rows[1].byShow); /* a Formula 1 channel */
  assert(!strcmp(livefind_name(rows[2].channel), "Race F1 Extra") && !rows[2].show.title[0]);
  assert(rows[3].show.start == now + 1800 && strstr(rows[4].show.title, "Practice 2")); /* Formula 2 is not among them */
  n = livefind_sport(SPORT_FOOTBALL, now, rows, 200);
  assert(n == 1 && strstr(rows[0].show.title, "Leeds")); /* golf on a football channel is not football */
  n = livefind_sport(SPORT_GOLF, now, rows, 200);
  assert(n == 1 && rows[0].live);
  n = livefind_sport(SPORT_COUNT, now, rows, 200);
  assert(n == 3);
  unsigned got = livefind_sports(now);
  assert(got == (1u << SPORT_F1 | 1u << SPORT_FOOTBALL | 1u << SPORT_GOLF | 1u << SPORT_MOTOR | 1u << SPORT_COUNT));
  assert(!livefind_sport(-1, now, rows, 200) && !livefind_sport(99, now, rows, 200));
  LiveInfo info;
  livefind_info(&info);
  assert(info.channels == 6 && info.addons == 2 && info.silent == 1 && !strcmp(info.silentName, "Two") && !info.failed &&
         !info.partial);
  Item it;
  int ch = livefind_find("one:apex");
  assert(ch >= 0 && livefind_item(ch, &it) && !strcmp(it.name, "Apex Racing") && !strcmp(livefind_source(ch), "One"));
  assert(livefind_find("nope") < 0 && !livefind_item(-1, &it) && !*livefind_name(9999) && !*livefind_picture(-1));

  /* nothing more is asked for until the times are old, and the old answers stay while they are renewed */
  unsigned before = calls;
  run(50);
  assert(calls == before);
  ticks += 5000;
  now += 1900;
  livefind_want();
  assert(calls > before && livefind_loading() && livefind_query("apex", now, hits, 40) == 1);
  run(100);
  assert(livefind_query("apex", now, hits, 40) == 1);

  /* nobody looking: the load stops, its pages are asked for again later */
  now += 1900;
  livefind_want();
  assert(nOpen == 2);
  ticks += 2000;
  livefind_rest();
  assert(nOpen == 0 && cancelled == 2 && !livefind_loading() && livefind_query("apex", now, hits, 40) == 1);
  before = calls;
  livefind_want();
  assert(calls == before + 2 && !strcmp(asked[before], asked[before - 2]));
  run(100);
  /* later its memory goes as well */
  ticks += 700000;
  livefind_rest();
  assert(livefind_query("apex", now, hits, 40) == 0 && livefind_find("one:apex") < 0);

  /* another profile sees nothing of this one, not even a reply on its way */
  run(100);
  assert(livefind_query("apex", now, hits, 40) == 1);
  now += 1900;
  livefind_want();
  assert(nOpen == 2);
  scope++;
  assert(livefind_query("apex", now, hits, 40) == 0 && livefind_sports(now) == 0 && livefind_find("one:apex") < 0);
  assert(nOpen == 0);
  /* an addon switched off takes its channels with it; an unrelated change to the store does not */
  run(100);
  assert(livefind_query("race", now, hits, 40) == 1);
  before = calls;
  serial++;
  run(100);
  assert(calls == before && livefind_query("race", now, hits, 40) == 1);
  cJSON_AddTrueToObject(cJSON_GetArrayItem(installed, 1), "off");
  serial++;
  run(100);
  assert(livefind_query("race", now, hits, 40) == 0 && livefind_query("apex", now, hits, 40) == 1);
  install("[]");
  assert(!livefind_available());
  run(10);
  assert(!livefind_loading() && livefind_query("apex", now, hits, 40) == 0);
}

/* ---- a provider with thousands of channels ---- */
static int huge = 5000, ignoreSkip;
static const char *MANY = "[{\"transportUrl\":\"https://big.invalid/manifest.json\",\"manifest\":{\"id\":\"b\",\"name\":\"Big\"," EPG
  "\"catalogs\":[{\"type\":\"tv\",\"id\":\"all\",\"name\":\"All\",\"extra\":[{\"name\":\"skip\"},{\"name\":\"date\"}]}]}}]";
static void big(const char *url, int *status, cJSON **out) {
  times = 1;
  (void)status;
  const char *s = strstr(url, "skip=");
  int skip = s && !ignoreSkip ? atoi(s + 5) : 0;
  cJSON *m = cJSON_AddArrayToObject(*out = cJSON_CreateObject(), "metasDetailed");
  for (int i = skip; i < skip + 150 && i < huge; i++) {
    char id[32], name[40];
    snprintf(id, sizeof id, "b:%d", i);
    snprintf(name, sizeof name, "Channel %d", i);
    cJSON *c = channel(m, id, name);
    for (int k = 0; k < 48; k++)
      show(c, k * 30 - 20, k * 30 + 10, k == 47 ? "Formula 1: Late" : "An evening programme with a title of usual length");
  }
}
static void bounds(void) {
  serve = big;
  install(MANY);
  fresh();
  assert(run(4000) < 4000);
  LiveInfo info;
  livefind_info(&info);
  assert(info.channels == 4000 && info.partial && most <= 2);
  assert(livefind_query("channel 3999", now, hits, 40) == 1 && livefind_query("programme", now, hits, 40) == 40);
  assert(livefind_sport(SPORT_COUNT, now, rows, 200) == 0);
  fresh();
  memory = 2048;
  assert(run(4000) < 4000);
  livefind_info(&info);
  assert(info.channels == 3000 && info.partial);
  memory = 900; /* one at a time on the smallest */
  fresh();
  huge = 200;
  assert(run(4000) < 4000 && most == 1);
  livefind_info(&info);
  assert(info.channels == 200 && !info.partial);
  memory = 4096;
  fresh();
  ignoreSkip = 1;
  assert(run(4000) < 4000);
  assert(calls <= 4); /* the same page again is the end */
  livefind_info(&info);
  assert(info.channels == 150 && !info.partial);
  ignoreSkip = 0;
}

/* ---- failures ---- */
static int down, noTimes;
static void broken(const char *url, int *status, cJSON **out) {
  if (down)
    *status = down > 1 ? down : 0;
  else if (noTimes && strstr(url, "date="))
    *status = noTimes;
  else
    two(url, status, out);
}
static void failures(void) {
  serve = broken;
  install(TWO);
  fresh();
  down = 1;
  for (int i = 0; i < 400; i++) {
    run(1);
    ticks += 300;
  }
  LiveInfo info;
  livefind_info(&info);
  assert(!livefind_loading() && calls <= 12 && info.failed == 2 && !info.channels);
  unsigned before = calls;
  down = 0;
  run(100);
  assert(calls == before);
  livefind_retry();
  run(100);
  livefind_info(&info);
  assert(!info.failed && info.channels == 6);
  /* Down for a moment: it says so at once instead of "no channels", asks again by itself and then has them. */
  fresh();
  down = 503;
  livefind_want();
  unsigned seen = livefind_version();
  assert(livefind_loading());
  run(20);
  livefind_info(&info);
  assert(!livefind_loading() && info.failed == 2 && !info.channels && livefind_version() != seen);
  seen = livefind_version();
  before = calls;
  ticks += 5200; /* past the first wait */
  livefind_want();
  assert(calls > before && nOpen && !livefind_loading()); /* asking again is not a new start: the list stays as it was */
  down = 0;
  answer_all();
  ticks += 16;
  run(100);
  livefind_info(&info);
  assert(!info.failed && info.channels == 6 && info.silent == 1 && livefind_version() != seen); /* with their times */
  /* a guide that fails still leaves the channels */
  static const int STATUS[] = { 404, 500, 200 };
  for (int k = 0; k < 3; k++) {
    fresh();
    noTimes = STATUS[k];
    for (int i = 0; i < 200; i++) {
      run(1);
      ticks += 300;
    }
    livefind_info(&info);
    assert(info.channels == 6 && info.silent == 2 && !info.failed);
    assert(livefind_query("apex", now, hits, 40) == 1 && !hits[0].show.title[0]);
  }
  noTimes = 0;
}

/* ---- midnight ---- */
static void midnight(void) {
  serve = two;
  install(TWO);
  fresh();
  now = now / 86400 * 86400 + 86400 - 600; /* 23:50 UTC */
  run(100);
  char today[32], tomorrow[32];
  iso(now, today);
  iso(now + 86400, tomorrow);
  today[10] = tomorrow[10] = 0;
  assert(was_asked(today) && was_asked(tomorrow));
  int n = livefind_query("monaco", now, hits, 40);
  assert(n == 1 && !hits[0].live && hits[0].show.start == now + 3600);
  unsigned before = calls;
  now += 700; /* another day: asked again, with nothing lost meanwhile */
  livefind_want();
  assert(calls > before && livefind_query("monaco", now, hits, 40) == 1);
  run(100);
  now -= 7200; /* the clock was put right */
  livefind_want();
  assert(livefind_loading());
  run(100);
}

int main(void) {
  words();
  basics();
  bounds();
  failures();
  midnight();
  livefind_reset();
  cJSON_Delete(installed);
  puts("Live channel search: words, sports, order, paging, limits, failures, midnight and profile isolation passed");
  return 0;
}
