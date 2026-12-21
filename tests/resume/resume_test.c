/* Play's words, what OK does, the player's start and Continue Watching all follow one rule. Real library code against
   a store in memory. */
#include "core/stremio.c"
#include "resume.h"
#include <assert.h>

static cJSON *root;
static int bestOn = 1, remembered;
static char listOrder[16];
static double now = 20;
Pressed pressed;

const char *store_get(const char *key, const char *def) {
  return !strcmp(key, "acctKind") ? "nuvio" : !strcmp(key, "libSort") && listOrder[0] ? listOrder : def;
}
void store_set(const char *key, const char *v) {
  if (!strcmp(key, "libSort"))
    snprintf(listOrder, sizeof listOrder, "%s", v);
}
cJSON *store_node(const char *key) { return cJSON_GetObjectItemCaseSensitive(root, key); }
cJSON *store_branch(const char *key, int array) {
  cJSON *n = store_node(key);
  if (!n)
    cJSON_AddItemToObject(root, key, n = array ? cJSON_CreateArray() : cJSON_CreateObject());
  return n;
}
int store_set_node(const char *key, cJSON *node) {
  assert(store_node(key) == node);
  return 1;
}
void nv_push_soon(void) {}
/* GCC can retain the Stremio fallback alongside this fixture's Nuvio profile. */
int sp_current(void) { return 0; }
int sp_local_only(void) { return 0; }
void sp_scope(int id, char *out, size_t cap) {
  if (cap)
    out[0] = 0;
}
unsigned net_post_json(const char *url, const char *body, NetCb cb, void *ud) {
  assert(0 && "The resume fixture must not post to the network");
  return 0;
}
void app_cw_stale(void) {}
Uint32 SDL_GetTicks(void) { return 1000; }
double app_now(void) { return now; }
Screen *app_overlay;
Scr SCR;
int best_on(void) { return bestOn; }
static const char *subst2(const char *en, const char *k1, const char *v1, const char *k2, const char *v2) {
  static char bufs[8][300];
  static int at;
  char *b = bufs[at++ & 7], *o = b;
  while (*en) {
    size_t n = 0;
    const char *v = *en != '{' ? NULL
                    : !strncmp(en + 1, k1, strlen(k1)) && en[1 + strlen(k1)] == '}' ? (n = strlen(k1), v1)
                    : k2 && !strncmp(en + 1, k2, strlen(k2)) && en[1 + strlen(k2)] == '}' ? (n = strlen(k2), v2)
                                                                                          : NULL;
    if (v) {
      o += sprintf(o, "%s", v);
      en += n + 2;
    } else
      *o++ = *en++;
  }
  *o = 0;
  return b;
}
const char *T(const char *en) { return en; }
const char *T1(const char *en, const char *k, const char *v) { return subst2(en, k, v, NULL, NULL); }
const char *T2(const char *en, const char *k, const char *v, const char *k2, const char *v2) {
  return subst2(en, k, v, k2, v2);
}
static void went(const char *how, const char *vid) {
  snprintf(pressed.how, sizeof pressed.how, "%s", how);
  snprintf(pressed.vid, sizeof pressed.vid, "%s", vid);
}
void test_choose_best(const char *type, const char *id, const char *vid) { went("best", vid); }
int test_resume_stream(const char *id, const char *vid, Stream *out) { return remembered; }
void app_play_auto(const Stream *s, const char *type, const char *id, const char *vid, int fromStart) {
  assert(!fromStart);
  went("remembered", vid);
}
void streams_show(const char *type, const char *id, const char *vid, const char *name, const char *label) {
  went("sources", vid);
}
void app_go(Scr s, const void *params, int back) {
  const DetailParams *p = params;
  went(p->play ? "page-play" : p->openStreams ? "page-sources" : "page", p->it.videoId);
}

static cJSON *item(const char *id, const char *type, const char *vid, double at, double dur) {
  Item it = { 0 };
  snprintf(it.id, sizeof it.id, "%s", id);
  snprintf(it.type, sizeof it.type, "%s", type);
  snprintf(it.name, sizeof it.name, "Title %s", id);
  cJSON_DeleteItemFromObjectCaseSensitive(store_node("lib"), id);
  cJSON *l = lib_new_item(&it), *s = js_obj(l, "state");
  cJSON_SetNumberHelper(cJSON_GetObjectItem(s, "timeOffset"), at);
  cJSON_SetNumberHelper(cJSON_GetObjectItem(s, "duration"), dur);
  cJSON_DeleteItemFromObject(s, "video_id");
  cJSON_AddStringToObject(s, "video_id", vid);
  libVer++;
  return l;
}
static Item card(const char *id, const char *type) {
  Item it = { 0 };
  snprintf(it.id, sizeof it.id, "%s", id);
  snprintf(it.type, sizeof it.type, "%s", type);
  return it;
}
/* its card in Continue Watching; 0 when it is not there */
static int cw_card(const char *id, Item *out) {
  ItemList l;
  int found = 0;
  lib_cw_items(&l);
  for (int i = 0; i < l.n; i++)
    if (!strcmp(l.items[i].id, id)) {
      assert(!found);
      *out = l.items[i];
      found = 1;
    }
  free(l.items);
  return found;
}
#define SAYS(want) \
  do { \
    if (strcmp(page_label(), want)) { \
      fprintf(stderr, "line %d: \"%s\", expected \"%s\"\n", __LINE__, page_label(), want); \
      abort(); \
    } \
  } while (0)
#define MIN 60000.0
#define DOT " \xC2\xB7 "

static const char *SHOW = "{\"id\":\"tt9\",\"videos\":["
                          "{\"id\":\"tt9:0:1\",\"season\":0,\"episode\":1,\"released\":\"2019-01-01\"},"
                          "{\"id\":\"tt9:1:1\",\"season\":1,\"episode\":1,\"released\":\"2020-01-01\"},"
                          "{\"id\":\"tt9:1:2\",\"season\":1,\"episode\":2,\"released\":\"2020-01-08\"},"
                          "{\"id\":\"tt9:2:3\",\"season\":2,\"episode\":3,\"released\":\"2021-01-01\"},"
                          "{\"id\":\"tt9:2:4\",\"season\":2,\"episode\":4,\"released\":\"2021-01-08\"},"
                          "{\"id\":\"tt9:2:5\",\"season\":2,\"episode\":5,\"released\":\"2021-01-15\"},"
                          "{\"id\":\"tt9:3:1\",\"season\":3,\"episode\":1,\"released\":\"2099-03-05\"}]}";

/* The words, OK, the restart button, the menu and the player, over every kind of place that can be kept. */
static void one_rule(void) {
  static const double lengths[] = { 0, 40e3, 5 * MIN, 22 * MIN, 48 * MIN, 180 * MIN };
  static const double at[] = { 0, 1, 4999, 5000, 5001, 30e3, 59e3, 61e3, 600e3, -1, 8 * 86400e3 };
  static const double part[] = { 0.5, 0.94, 0.951, 0.955, 0.96, 0.961, 0.99, 1, 1.2 };
  int resumes = 0, starts = 0;
  for (int film = 0; film < 2; film++)
    for (int marked = 0; marked < 2; marked++)
      for (size_t d = 0; d < sizeof lengths / sizeof *lengths; d++)
        for (size_t i = 0; i < sizeof at / sizeof *at + sizeof part / sizeof *part; i++) {
          size_t n = sizeof at / sizeof *at;
          double to = i < n ? at[i] : part[i - n] * lengths[d];
          const char *id = film ? "tt1" : "tt9", *type = film ? "movie" : "series", *vid = film ? "tt1" : "tt9:2:4";
          cJSON *l = item(id, type, vid, to, lengths[d]), *s = js_obj(l, "state");
          if (marked && film)
            cJSON_SetNumberHelper(cJSON_GetObjectItem(s, "timesWatched"), 1);
          else if (marked)
            cJSON_AddItemToArray(cJSON_AddArrayToObject(s, "nvEps"), cJSON_CreateString("2:4"));
          Item it = card(id, type);
          page_open(&it, film ? "{\"id\":\"tt1\"}" : SHOW);
          if (!film)
            assert(page_select("tt9:2:4"));
          char label[PLAY_LABEL_CAP];
          snprintf(label, sizeof label, "%s", page_label());
          int says = !strncmp(label, "Resume", 6);
          double sec = player_starts_at(type, id, vid);
          assert(says == (sec > 0) && (!says || fabs(sec * 1000 - to) < 1));
          remembered = 1;
          page_press();
          assert(!strcmp(pressed.how, says && to > 60000 ? "remembered" : "best") && !strcmp(pressed.vid, vid));
          assert(page_restart() == (says && to > 60000));
          remembered = 0;
          Item c;
          int row = cw_card(id, &c) && !c.up;
          assert(!says || row);
          assert(row == (to > 0 && !(lengths[d] > 0 && saved_done(l))));
          it.cw = row;
          snprintf(it.videoId, sizeof it.videoId, "%s", vid);
          menu_open(&it);
          assert(!strcmp(menu_label(), label));
          menu_press();
          assert(!strcmp(pressed.how, "best") && !strcmp(pressed.vid, vid));
          /* every other episode plays from its start and says so */
          if (!film) {
            assert(page_select("tt9:1:2"));
            SAYS("Play S1 E2");
            assert(!page_restart() && !player_starts_at(type, id, "tt9:1:2"));
          }
          resumes += says;
          starts += !says;
        }
  assert(resumes > 60 && starts > 60);
  page_close();
}

static void words(void) {
  Item it = card("tt1", "movie");
  item("tt1", "movie", "tt1", 56 * MIN, 128 * MIN);
  page_open(&it, "{\"id\":\"tt1\"}");
  SAYS("Resume" DOT "1h 12min left");
  item("tt1", "movie", "", 56 * MIN, 0); /* no length, no video id: a film's place all the same */
  SAYS("Resume");
  item("tt1", "movie", "tt1", 9.5 * MIN, 10.02 * MIN); /* 31 s from the end: never "0min" */
  SAYS("Resume" DOT "1min left");
  cJSON_DeleteItemFromObject(store_node("lib"), "tt1");
  libVer++;
  SAYS("Play");

  it = card("tt9", "series");
  item("tt9", "series", "tt9:2:4", 25 * MIN, 48 * MIN);
  page_open(&it, SHOW);
  assert(!strcmp(page_video(), "tt9:2:4"));
  SAYS("Resume S2 E4" DOT "23min left");
  assert(page_select("tt9:2:5"));
  SAYS("Play S2 E5");
  assert(page_select("tt9:0:1"));
  SAYS("Play Special 1");
  item("tt9", "series", "tt9:2:4", 25 * MIN, 0);
  assert(page_select("tt9:2:4"));
  SAYS("Resume S2 E4");
  /* an episode still to air: said, and OK takes the way OK on that episode does */
  assert(page_select("tt9:3:1"));
  SAYS("S3 E1" DOT "Upcoming" DOT "Mar 5, 2099");
  page_press();
  assert(!strcmp(pressed.how, "sources") && !strcmp(pressed.vid, "tt9:3:1"));

  /* before the details: what the library and the card know */
  item("tt9", "series", "tt9:2:4", 25 * MIN, 48 * MIN);
  page_open(&it, NULL);
  SAYS("Resume S2 E4" DOT "23min left");
  item("tt9", "series", "tt9:2:4", 47.5 * MIN, 48 * MIN);
  SAYS("Play"); /* finished, and what follows is not known yet: OK waits for it rather than playing it again */
  page_press();
  assert(!strcmp(pressed.how, "wait"));
  Item next = it;
  next.cw = next.up = 1;
  next.upSe = 2;
  next.upEp = 5;
  strcpy(next.videoId, "tt9:2:5");
  page_open(&next, NULL);
  SAYS("Play S2 E5");
  menu_open(&next);
  assert(!strcmp(menu_label(), "Play S2 E5") && !strcmp(menu_subtitle(), "Season 2 \xC2\xB7 Episode 5"));
  menu_press();
  assert(!strcmp(pressed.how, "best") && !strcmp(pressed.vid, "tt9:2:5"));

  /* a show numbered without seasons: neither "Season 7442" nor "S7442" */
  Item anime = card("kitsu:7442", "series");
  item("kitsu:7442", "series", "kitsu:7442:5", 9 * MIN, 24 * MIN);
  page_open(&anime, "{\"videos\":[{\"id\":\"kitsu:7442:4\",\"season\":1,\"episode\":4,\"released\":\"2020-01-01\"},"
                    "{\"id\":\"kitsu:7442:5\",\"season\":1,\"episode\":5,\"released\":\"2020-01-08\"}]}");
  SAYS("Resume E5" DOT "15min left");
  anime.cw = 1;
  strcpy(anime.videoId, "kitsu:7442:5");
  menu_open(&anime);
  assert(!strcmp(menu_label(), "Resume E5" DOT "15min left") && !strcmp(menu_subtitle(), "Episode 5"));

  /* a card that knows nothing: a film plays, a show is found out by its page, which then plays */
  Item film = card("tt5", "movie"), show = card("tt6", "series");
  menu_open(&film);
  assert(!strcmp(menu_label(), "Play"));
  menu_press();
  assert(!strcmp(pressed.how, "best") && !strcmp(pressed.vid, "tt5"));
  menu_open(&show);
  assert(!strcmp(menu_label(), "Play"));
  menu_press();
  assert(!strcmp(pressed.how, "page-play"));
  bestOn = 0;
  menu_open(&film);
  menu_press();
  assert(!strcmp(pressed.how, "page-sources") && !strcmp(pressed.vid, "tt5"));
  bestOn = 1;
  page_close();
}

/* where the page opens and where it rests after playing */
static void right_episode(void) {
  Item it = card("tt9", "series");
  cJSON *l = item("tt9", "series", "tt9:2:4", 47 * MIN, 48 * MIN);
  page_open(&it, SHOW);
  assert(!strcmp(page_video(), "tt9:2:5")); /* finished: the next one, not the first ever missed */
  item("tt9", "series", "tt9:2:4", 3000, 48 * MIN);
  l = lib_get("tt9");
  cJSON *eps = cJSON_AddArrayToObject(js_obj(l, "state"), "nvEps");
  cJSON_AddItemToArray(eps, cJSON_CreateString("2:3"));
  page_open(&it, SHOW);
  assert(!strcmp(page_video(), "tt9:2:4")); /* joined in its second season */
  cJSON_AddItemToArray(eps, cJSON_CreateString("2:4"));
  cJSON_AddItemToArray(eps, cJSON_CreateString("2:5"));
  page_open(&it, SHOW);
  assert(!strcmp(page_video(), "tt9:3:1"));
  SAYS("S3 E1" DOT "Upcoming" DOT "Mar 5, 2099");
  /* the place is kept under another addon's id: the same episode here, played from its start and saying so */
  l = item("tt9", "series", "tmdb:77:1:2", 20 * MIN, 48 * MIN);
  page_open(&it, SHOW);
  assert(!strcmp(page_video(), "tt9:1:2"));
  SAYS("Play S1 E2");
  /* asked for by the card */
  strcpy(it.videoId, "tt9:1:1");
  page_open(&it, SHOW);
  assert(!strcmp(page_video(), "tt9:1:1"));
  it.videoId[0] = 0;
  /* a finished special leads nowhere: the story goes on where it was */
  l = item("tt9", "series", "tt9:0:1", 47 * MIN, 48 * MIN);
  cJSON_AddItemToArray(cJSON_AddArrayToObject(js_obj(l, "state"), "nvEps"), cJSON_CreateString("1:1"));
  page_open(&it, SHOW);
  assert(!strcmp(page_video(), "tt9:1:2"));

  /* back from the player: two episodes on, stopped in the middle; then to its end; a mark made here moves nothing */
  item("tt9", "series", "tt9:1:1", 10 * MIN, 48 * MIN);
  page_open(&it, SHOW);
  assert(!strcmp(page_video(), "tt9:1:1"));
  item("tt9", "series", "tt9:2:3", 10 * MIN, 48 * MIN);
  page_back_from_player();
  assert(!strcmp(page_video(), "tt9:2:3"));
  item("tt9", "series", "tt9:2:3", 47.9 * MIN, 48 * MIN);
  page_back_from_player();
  assert(!strcmp(page_video(), "tt9:2:4"));
  assert(page_select("tt9:1:2"));
  page_back_from_player(); /* (nothing was played since) */
  assert(!strcmp(page_video(), "tt9:1:2"));
  l = item("tt9", "series", "tt9:2:3", 0, 48 * MIN);
  page_back_from_player();
  assert(!strcmp(page_video(), "tt9:1:2"));
  page_close();
}

static void ids(void) {
  static const struct {
    const char *id, *vid;
    int ok, s, e;
  } c[] = { { "tt1", "tt1:2:4", 1, 2, 4 },          { "kitsu:7442", "kitsu:7442:5", 1, -1, 5 },
            { "tt1", "kitsu:7442:5", 1, -1, 5 },    { "tt1", "tmdb:9:2:4", 1, 2, 4 },
            { "tmdb:9", "tt1:0:3", 1, 0, 3 },       { "tt1", "tt1", 0, -1, -1 },
            { "kitsu:7442", "kitsu:7442", 0, -1, -1 }, { "x", "yt:chan:abc", 0, -1, -1 },
            { "tt1", "tt1:2:", 0, -1, -1 },         { "tt1", "tt1:2:4:6", 0, -1, -1 },
            { "tt1", "tt1:99999999999:1", 0, -1, -1 }, { "tt1", "", 0, -1, -1 } };
  for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
    int s, e;
    assert(sb_vid_episode(c[i].id, c[i].vid, &s, &e) == c[i].ok && s == c[i].s && e == c[i].e);
  }
}
static const char *next_of(const char *id) {
  static Item c;
  return cw_card(id, &c) && c.up ? c.videoId : "";
}
static void watched_ep(cJSON *l, const char *key) {
  cJSON *s = js_obj(l, "state"), *a = js_arr(s, "nvEps");
  cJSON_AddItemToArray(a ? a : cJSON_AddArrayToObject(s, "nvEps"), cJSON_CreateString(key));
}
static void continue_watching(void) {
  Item c;
  meta_put("series_tt9", "tt9", cJSON_Parse(SHOW), 0, 0);
  /* finished: the next one takes its place; the player marks at 95 percent and goes on saving */
  item("tt9", "series", "tt9:1:1", 47.5 * MIN, 48 * MIN);
  assert(!strcmp(next_of("tt9"), "tt9:1:2"));
  cJSON *l = item("tt9", "series", "tt9:1:1", 0.955 * 48 * MIN, 48 * MIN);
  assert(cw_card("tt9", &c) && !c.up);
  watched_ep(l, "1:1");
  libVer++;
  assert(!strcmp(next_of("tt9"), "tt9:1:2"));
  l = item("tt1", "movie", "tt1", 0.955 * 128 * MIN, 128 * MIN);
  assert(cw_card("tt1", &c));
  cJSON_SetNumberHelper(cJSON_GetObjectItem(js_obj(l, "state"), "timesWatched"), 1);
  libVer++;
  assert(!cw_card("tt1", &c)); /* a film seen to its end leaves */

  /* a special: back to where the story was, or nowhere */
  l = item("tt9", "series", "tt9:0:1", 47.5 * MIN, 48 * MIN);
  assert(!cw_card("tt9", &c));
  watched_ep(l, "1:1");
  watched_ep(l, "2:3");
  libVer++;
  assert(!strcmp(next_of("tt9"), "tt9:2:4"));
  /* the phone kept it under its own id: the same episode in this list */
  item("tt9", "series", "tmdb:77:2:4", 47.5 * MIN, 48 * MIN);
  assert(!strcmp(next_of("tt9"), "tt9:2:5"));
  /* nothing left to air yet */
  item("tt9", "series", "tt9:2:5", 47.5 * MIN, 48 * MIN);
  assert(!cw_card("tt9", &c));

  /* the row does not drop a finished show while its list is read again: every save moves the library */
  item("tt9", "series", "tt9:1:1", 47.5 * MIN, 48 * MIN);
  assert(!strcmp(next_of("tt9"), "tt9:1:2"));
  libVer++;
  for (int i = 0; i < 40; i++)
    if (metaMem[i].meta && !strcmp(metaMem[i].key, "series_tt9")) {
      cJSON_Delete(metaMem[i].meta);
      memset(&metaMem[i], 0, sizeof metaMem[i]);
    }
  assert(!strcmp(next_of("tt9"), "tt9:1:2"));
  watched_ep(lib_get("tt9"), "1:2"); /* but never one seen since */
  libVer++;
  assert(!cw_card("tt9", &c));
  meta_put("series_tt9", "tt9", cJSON_Parse(SHOW), 0, 0);

  /* taken out of the row: it stays out until something is played, whatever is marked or saved meanwhile */
  Item show = card("tt9", "series");
  strcpy(show.name, "Title tt9");
  l = item("tt9", "series", "tt9:1:1", 47.5 * MIN, 48 * MIN);
  assert(cw_card("tt9", &c) && lib_cw_remove("tt9") && !cw_card("tt9", &c));
  const char *seen[] = { "tt9:1:1", "tt9:1:2" };
  cJSON *videos = cJSON_Parse(SHOW);
  lib_set_eps_watched(l, js_arr(videos, "videos"), seen, 2, 1);
  cJSON_DeleteItemFromObject(js_obj(l, "state"), "lastWatched"); /* (a later second than the removal's) */
  char later[40];
  nm_ms_iso(((double)time(NULL) + 60) * 1000, later, sizeof later);
  cJSON_AddStringToObject(js_obj(l, "state"), "lastWatched", later);
  libVer++;
  assert(!cw_card("tt9", &c));
  lib_set_progress("tt9", &show, "tt9:2:3", 10 * MIN, 48 * MIN, 1, 2, 3);
  assert(cw_card("tt9", &c) && !c.up);
  cJSON_Delete(videos);
  for (int i = 0; i < 700; i++) {
    char id[16];
    snprintf(id, sizeof id, "x%d", i);
    item(id, "movie", id, 10 * MIN, 100 * MIN);
    assert(lib_cw_remove(id));
    cJSON_DeleteItemFromObjectCaseSensitive(store_node("lib"), id);
  }
  assert(cJSON_GetArraySize(store_node("cwDismissed")) == 500);
}
/* one title under two providers' ids is one card, the later one; a remake is not the original */
static void one_card_each(void) {
  ItemList l;
  cJSON_DeleteItemFromObject(root, "lib");
  cJSON_AddItemToObject(root, "lib", cJSON_CreateObject());
  static const struct {
    const char *id, *type, *vid, *name;
    double at, dur;
    const char *when;
  } t[] = { { "tt1", "series", "tt1:1:2", "Harbour", 10, 48, "2026-01-02T00:00:00.000Z" },
            { "tmdb:1", "series", "tmdb:1:1:2", "harbour", 20, 48, "2026-01-03T00:00:00.000Z" },
            { "tt2", "series", "tt2:1:3", "Harbour", 10, 48, "2026-01-01T00:00:00.000Z" },
            { "tmdb:3", "movie", "tmdb:3", "Tide", 10, 100, "2026-01-05T00:00:00.000Z" },
            { "tt3", "movie", "tt3", "Tide", 10, 100.5, "2026-01-04T00:00:00.000Z" },
            { "tt4", "movie", "tt4", "Tide", 10, 131, "2026-01-01T00:00:00.000Z" },
            { "kitsu:5", "anime", "kitsu:5:3", "North", 10, 24, "2026-01-07T00:00:00.000Z" },
            { "tt5", "series", "kitsu:5:3", "Kita", 12, 24, "2026-01-06T00:00:00.000Z" } };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
    cJSON *it = item(t[i].id, t[i].type, t[i].vid, t[i].at * MIN, t[i].dur * MIN), *s = js_obj(it, "state");
    cJSON_ReplaceItemInObject(it, "name", cJSON_CreateString(t[i].name));
    cJSON_ReplaceItemInObject(s, "lastWatched", cJSON_CreateString(t[i].when));
  }
  libVer++;
  lib_cw_items(&l);
  char ids[200] = "";
  for (int i = 0; i < l.n; i++)
    snprintf(ids + strlen(ids), sizeof ids - strlen(ids), "%s ", l.items[i].id);
  free(l.items);
  /* tt2 is somewhere else in its story, so another show; tt4 runs half an hour longer */
  if (strcmp(ids, "kitsu:5 tmdb:3 tmdb:1 tt2 tt4 ") && strcmp(ids, "kitsu:5 tmdb:3 tmdb:1 tt4 tt2 "))
    fprintf(stderr, "%s\n", ids), abort();
}
/* ---- the viewing history in My List ---- */
enum { ALL, MOVIES, SHOWS, IN_PROGRESS, WATCHED, NOT_WATCHED, CHANNELS };
/* a title of the library: saved or not, where it was left, whether it was watched, when it was last */
static cJSON *kept(const char *id, const char *type, int saved, double at, double dur, int watched, const char *when) {
  char vid[40];
  snprintf(vid, sizeof vid, !strcmp(type, "series") ? "%s:1:2" : "%s", id);
  cJSON *l = item(id, type, at > 0 ? vid : "", at * MIN, dur * MIN), *s = js_obj(l, "state");
  set_bool(l, "removed", !saved);
  set_bool(l, "temp", !saved);
  cJSON_ReplaceItemInObject(l, "_ctime", cJSON_CreateString("2026-01-01T00:00:00.000Z"));
  cJSON_ReplaceItemInObject(l, "_mtime", cJSON_CreateString(when));
  cJSON_ReplaceItemInObject(s, "lastWatched", cJSON_CreateString(when));
  if (watched && !strcmp(type, "movie"))
    cJSON_ReplaceItemInObject(s, "timesWatched", cJSON_CreateNumber(1));
  else if (watched) {
    cJSON *e = cJSON_AddArrayToObject(s, "nvEps");
    cJSON_AddItemToArray(e, cJSON_CreateString("1:1"));
  }
  return l;
}
/* a sync with these rows from the phone; what it would send back is counted */
static int sync_with(const char *progress, const char *marks) {
  cJSON *none = cJSON_CreateArray(), *p = cJSON_Parse(progress), *w = cJSON_Parse(marks);
  NmIn in = { .lib = store_node("lib"), .rLib = none, .rProg = p, .rWat = w, .now = 1.9e12, .profile = 1,
              .client = "tv", .prevIds = none, .prevP = none, .prevW = none };
  NmOut o;
  int sent = 0;
  nm_merge(&in, &o);
  for (const NmWrite *x = o.writes; x; x = x->next)
    sent++;
  nm_out_free(&o);
  cJSON_Delete(none);
  cJSON_Delete(p);
  cJSON_Delete(w);
  lib_invalidate();
  return sent;
}
#define LIST(tab, want) \
  do { \
    list_open(tab); \
    if (strcmp(list_ids(), want) || list_count(tab) != list_size()) { \
      fprintf(stderr, "line %d: list %d is \"%s\" (%d), expected \"%s\"\n", __LINE__, tab, list_ids(), \
              list_count(tab), want); \
      abort(); \
    } \
  } while (0)
static void history_fixture(void) {
  cJSON_DeleteItemFromObject(root, "lib");
  cJSON_DeleteItemFromObject(root, "historyHidden");
  cJSON_DeleteItemFromObject(root, "cwDismissed");
  cJSON_AddItemToObject(root, "lib", cJSON_CreateObject());
  kept("saved", "movie", 1, 0, 0, 0, "2026-01-09T00:00:00.000Z");
  kept("half", "movie", 1, 20, 100, 0, "2026-01-02T00:00:00.000Z");
  kept("show", "series", 1, 0, 0, 1, "2026-01-03T00:00:00.000Z");
  kept("h-half", "movie", 0, 20, 100, 0, "2026-01-05T00:00:00.000Z");
  kept("h-seen", "movie", 0, 0, 0, 1, "2026-01-04T00:00:00.000Z");
  kept("h-show", "series", 0, 0, 0, 1, "2026-01-01T00:00:00.000Z");
  kept("h-end", "movie", 0, 98, 100, 0, "2026-01-06T00:00:00.000Z"); /* left in its credits, never marked */
  kept("h-none", "movie", 0, 0, 0, 0, "2026-01-07T00:00:00.000Z"); /* only looked at */
  kept("h-tv", "tv", 0, 30, 0, 0, "2026-01-08T00:00:00.000Z");
  set_bool(kept("gone", "movie", 0, 20, 100, 1, "2026-01-08T00:00:00.000Z"), "temp", 0); /* taken out of the Library */
  cJSON_ReplaceItemInObject(kept("h-bare", "movie", 0, 20, 100, 1, "2026-01-08T00:00:00.000Z"), "name",
                            cJSON_CreateString(""));
  lib_invalidate();
}
static void history(void) {
  SCR = SCR_LIB;
  history_fixture();
  char *before = cJSON_PrintUnformatted(store_node("lib"));
  /* played titles are under In progress and Watched, by when they were seen; everywhere else only saved ones */
  LIST(ALL, "saved half show");
  LIST(MOVIES, "saved half");
  LIST(SHOWS, "show");
  LIST(NOT_WATCHED, "saved");
  LIST(CHANNELS, "");
  LIST(IN_PROGRESS, "h-half show half h-show");
  LIST(WATCHED, "h-end h-seen");
  list_open(ALL);
  assert(list_order() == 0);
  list_open(WATCHED);
  assert(list_order() == 1);
  store_set("libSort", "az"); /* an order the viewer chose holds everywhere */
  LIST(IN_PROGRESS, "h-half h-show half show");
  store_set("libSort", "watched"); /* never watched: after those that were, though saving them left a date */
  LIST(ALL, "show half saved");
  listOrder[0] = 0;
  /* looking at it changes nothing and sends nothing */
  char *after = cJSON_PrintUnformatted(store_node("lib"));
  assert(!strcmp(before, after) && !store_node("historyHidden"));
  free(before);
  free(after);
  assert(!sync_with("[]", "[{\"content_id\":\"h-seen\",\"content_type\":\"movie\",\"watched_at\":1767500000000}]"));

  /* the hold menu: save it, or take it out; a saved title and a card elsewhere have no history to leave */
  Item h = card("h-half", "movie"), s = card("half", "movie");
  menu_open(&h);
  assert(menu_has("Add to Library") && menu_has("Remove from history") && !menu_has("Remove from Library"));
  menu_open(&s);
  assert(!menu_has("Remove from history") && menu_has("Remove from Library"));
  SCR = SCR_HOME;
  menu_open(&h);
  assert(!menu_has("Remove from history"));
  SCR = SCR_LIB;
}
/* out of the history: it stays out whatever the phone sends, and its place and marks are left as they were */
static void history_removed(void) {
  Item c;
  history_fixture();
  assert(cw_card("h-half", &c));
  char *before = cJSON_PrintUnformatted(store_node("lib"));
  assert(lib_history_remove("h-half") && lib_history_remove("h-seen") && !lib_history_remove("h-seen"));
  assert(!lib_history_remove("half") && !lib_history_remove("h-none") && !lib_history_remove("unknown"));
  char *after = cJSON_PrintUnformatted(store_node("lib"));
  assert(!strcmp(before, after));
  free(before);
  free(after);
  LIST(IN_PROGRESS, "show half h-show");
  LIST(WATCHED, "h-end");
  assert(!cw_card("h-half", &c));
  /* the phone plays and marks them later on: nothing is sent, and neither comes back */
  assert(!sync_with("[{\"content_id\":\"h-half\",\"content_type\":\"movie\",\"video_id\":\"h-half\",\"position\":2400000,"
                    "\"duration\":6000000,\"last_watched\":1890000000000,\"progress_key\":\"h-half\"}]",
                    "[{\"content_id\":\"h-seen\",\"content_type\":\"movie\",\"watched_at\":1890000000000}]"));
  LIST(IN_PROGRESS, "show half h-show");
  LIST(WATCHED, "h-end");
  /* played here, marked here, saved here: each is the viewer's own, and shows again */
  Item h = card("h-half", "movie");
  strcpy(h.name, "Title h-half");
  lib_set_progress("h-half", &h, "h-half", 50 * MIN, 100 * MIN, 1, -1, -1);
  LIST(IN_PROGRESS, "h-half show half h-show");
  lib_set_movie_watched(lib_get("h-seen"), 1);
  LIST(WATCHED, "h-seen h-end");
  assert(lib_history_remove("h-end"));
  Item e = card("h-end", "movie");
  strcpy(e.name, "Title h-end");
  lib_toggle(&e);
  assert(lib_has("h-end") && !lib_in_history("h-end") && !cJSON_GetArraySize(store_node("historyHidden")));
  LIST(WATCHED, "h-seen h-end");
  LIST(MOVIES, "h-end saved half");
  /* taken out of the Library again: that is a removal too */
  lib_toggle(&e);
  LIST(WATCHED, "h-seen");
}
/* watched on the phone: by when that was, though the progress clock knows nothing of it */
static void history_from_phone(void) {
  history_fixture();
  assert(!sync_with("[]", "[{\"content_id\":\"p1\",\"content_type\":\"movie\",\"title\":\"One\",\"watched_at\":1767400000000},"
                          "{\"content_id\":\"p2\",\"content_type\":\"movie\",\"title\":\"Two\",\"watched_at\":1767900000000},"
                          "{\"content_id\":\"p3\",\"content_type\":\"series\",\"title\":\"Three\",\"season\":1,"
                          "\"episode\":1,\"watched_at\":1767800000000}]"));
  assert(tms(cJSON_GetObjectItem(js_obj(lib_get("p2"), "state"), "lastWatched")) == 0);
  LIST(WATCHED, "p2 h-end h-seen p1"); /* (Jan 8, 6, 4 and 3) */
  LIST(IN_PROGRESS, "p3 h-half show half h-show");
  LIST(ALL, "saved half show");
}
/* the focus stays with its title when the list is made again, or goes to the next one along */
static void history_focus(void) {
  history_fixture();
  LIST(IN_PROGRESS, "h-half show half h-show");
  list_select("half");
  Item x = card("h-show", "series");
  strcpy(x.name, "Title h-show");
  lib_set_progress("h-show", &x, "h-show:1:3", 5 * MIN, 48 * MIN, 1, 1, 3);
  list_tick();
  assert(!strcmp(list_ids(), "h-show h-half show half") && !strcmp(list_focused()->id, "half"));
  list_select("h-half");
  assert(lib_history_remove("h-half"));
  list_tick();
  assert(!strcmp(list_focused()->id, "show") && list_leaving() == 1);
  list_select("half"); /* the last one, watched to the end: the one before it */
  lib_set_movie_watched(lib_get("half"), 1);
  list_open(IN_PROGRESS);
  list_select("show");
  lib_toggle_watched(&(Item){ .id = "h-seen", .type = "movie" }, NULL);
  list_tick();
  assert(!strcmp(list_focused()->id, "show"));
}
/* the last titles seen, not every one there ever was; and removals are kept up to a number too */
static void history_bounds(void) {
  history_fixture();
  for (int i = 0; i < 700; i++) {
    char id[16], when[40];
    snprintf(id, sizeof id, "m%03d", i);
    nm_ms_iso(1.77e12 + i * 60000.0, when, sizeof when);
    kept(id, "movie", 0, 0, 0, 1, when);
  }
  lib_invalidate();
  list_open(WATCHED);
  assert(list_count(WATCHED) == 600 && !strncmp(list_ids(), "m699 m698", 9));
  list_open(IN_PROGRESS);
  assert(list_count(IN_PROGRESS) == 2 && list_count(ALL) == 3); /* (the older ones made room; what is saved stays) */
  cJSON *hidden = store_branch("historyHidden", 0);
  for (int i = 0; i < 2000; i++) {
    char id[16];
    snprintf(id, sizeof id, "old%d", i);
    cJSON_AddNumberToObject(hidden, id, 1);
  }
  assert(lib_history_remove("m001") && cJSON_GetArraySize(hidden) == 2000 && !cJSON_GetObjectItem(hidden, "old0") &&
         !lib_in_history("m001"));
}
/* the line while the player opens: an anime's own id has no season in it, so none is made up from its number */
static void player_line(void) {
  Item it = card("kitsu:7442", "series");
  page_open(&it, "{\"id\":\"kitsu:7442\",\"videos\":[{\"id\":\"kitsu:7442:5\",\"season\":1,\"episode\":5},"
                 "{\"id\":\"kitsu:7442:6\"}]}");
  assert(!strcmp(page_player_label("kitsu:7442:5"), "E5") && !strcmp(page_player_label("kitsu:7442:6"), "E6"));
  assert(!strcmp(page_player_label("kitsu:7442:900"), "E900")); /* (one its list does not have yet) */
  assert(!*page_player_label("kitsu:7442"));
  it = card("tt1", "series");
  page_open(&it, SHOW);
  assert(!strncmp(page_player_label("tt1:2:4"), "S2 · E4", strlen("S2 · E4")));
  assert(!strcmp(page_player_label("tt1:9:9"), "S9 · E9"));
  page_close();
}
/* a talk show's seventieth season is there, and is where its page opens */
static void many_seasons(void) {
  enum { SEASONS = 80, EPISODES = 13 };
  static char meta[SEASONS * EPISODES * 80];
  size_t n = snprintf(meta, sizeof meta, "{\"id\":\"talk\",\"videos\":[");
  for (int i = 0; i < SEASONS * EPISODES; i++)
    n += snprintf(meta + n, sizeof meta - n, "%s{\"id\":\"talk:%d:%d\",\"season\":%d,\"episode\":%d}", i ? "," : "",
                  i / EPISODES + 1, i % EPISODES + 1, i / EPISODES + 1, i % EPISODES + 1);
  snprintf(meta + n, sizeof meta - n, "]}");
  item("talk", "series", "talk:70:4", 9 * MIN, 40 * MIN);
  Item it = card("talk", "series");
  page_open(&it, meta);
  assert(page_seasons() == SEASONS && page_season() == 70 && !strcmp(page_video(), "talk:70:4"));
  page_close();
}
/* the end of a focused episode's text stays on the screen whatever stands above it: the episodes rise over the awards,
   then the formats, never over the facts line; with the buttons back, everything is where it was */
static void tall_head(void) {
  float formats, awards;
  assert(page_rise(230, 54, 42, 0, &formats, &awards) == 0 && formats == 1 && awards == 1); /* a name on one line */
  float up = page_rise(345, 54, 42, 0, &formats, &awards); /* on two */
  assert(up > 42 && up <= 96 && formats == 0 && awards == 0);
  assert(345 + 54 + 42 - up >= 345);
  up = page_rise(290, 54, 42, 0, &formats, &awards); /* a tall logo: only the awards make way */
  assert(up > 0 && up <= 42 && formats == 1 && awards == 0);
  assert(page_rise(500, 0, 42, 0, &formats, &awards) == 42);
  assert(page_rise(345, 54, 42, 1, &formats, &awards) == 0 && formats == 1 && awards == 1);
}
int main(void) {
  root = cJSON_CreateObject();
  cJSON_AddItemToObject(root, "lib", cJSON_CreateObject());
  ids();
  one_rule();
  words();
  right_episode();
  continue_watching();
  one_card_each();
  history();
  history_removed();
  history_from_phone();
  history_focus();
  history_bounds();
  player_line();
  many_seasons();
  tall_head();
  cJSON_Delete(root);
  puts("Play says what it does");
  return 0;
}
