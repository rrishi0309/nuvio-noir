/* The people strip: one TMDB request when there is a key, IMDb name by name when there is not. */
#include "../../src/screens/faces.c"
#include <stdio.h>

static int fails, checks;
#define CHECK(c, what) \
  do { \
    checks++; \
    if (!(c)) { \
      fails++; \
      printf("FAIL line %d: %s\n", __LINE__, what); \
    } \
  } while (0)

static cJSON *meta;
static int nimg;
cJSON *sb_meta_cached(const char *type, const char *id) { return meta; }
void img_prefetch_mode(int on) {}
void img_ahead_shaped(const char *u, int w, int h, float r, int fit) { nimg += w == 124 && h == 124 && r == 62 && fit == IMG_FIT_FACE; }
static double clock_;
static int hasKey, nreq;
static struct {
  char url[3300];
  NetCb cb;
  void *ud;
  int tmdb, done;
} req[200];
static char disk[64][2][800];
static int ndisk;
static struct {
  char id[16], img[600];
  int calls;
} got[9];
static char gotId[16];
static int idCalls;

double app_now(void) { return clock_; }
cJSON *net_json(const unsigned char *b) { return cJSON_Parse((const char *)b); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
static unsigned ask(const char *u, NetCb cb, void *ud, int tmdb) {
  snprintf(req[nreq].url, sizeof req[nreq].url, "%s", u);
  req[nreq].cb = cb;
  req[nreq].ud = ud;
  req[nreq].tmdb = tmdb;
  req[nreq].done = 0;
  return (unsigned)++nreq;
}
unsigned net_get(const char *u, NetCb cb, void *ud) { return ask(u, cb, ud, 0); }
unsigned tmdb_request(const char *p, NetCb cb, void *ud) { return hasKey ? ask(p, cb, ud, 1) : 0; }
unsigned char *cache_read(const char *k, long age, size_t *len) {
  for (int i = 0; i < ndisk; i++)
    if (!strcmp(disk[i][0], k)) {
      *len = strlen(disk[i][1]);
      return (unsigned char *)strdup(disk[i][1]);
    }
  return NULL;
}
void cache_write(const char *k, const unsigned char *d, size_t n) {
  int i = 0;
  while (i < ndisk && strcmp(disk[i][0], k))
    i++;
  if (i == ndisk)
    ndisk++;
  snprintf(disk[i][0], sizeof disk[i][0], "%s", k);
  snprintf(disk[i][1], sizeof disk[i][1], "%.*s", (int)n, (const char *)d);
}
static void on_got(int i, const char *id, const char *img, void *ud) {
  snprintf(got[i].id, sizeof got[i].id, "%s", id);
  snprintf(got[i].img, sizeof got[i].img, "%s", img);
  got[i].calls++;
}
static void on_id(const char *id, void *ud) {
  snprintf(gotId, sizeof gotId, "%s", id);
  idCalls++;
}
static void start(int key, int forget) {
  hasKey = key;
  nreq = 0;
  memset(got, 0, sizeof got);
  if (forget) {
    ndisk = 0;
    memN = 0;
    memset(mem, 0, sizeof mem);
  }
}
static int find_req(const char *part) {
  for (int i = 0; i < nreq; i++)
    if (!req[i].done && strstr(req[i].url, part))
      return i;
  return -1;
}
static int answer(const char *part, int st, const char *body) {
  int i = find_req(part);
  if (i < 0)
    return 0;
  req[i].done = 1;
  req[i].cb(st, (const unsigned char *)body, strlen(body), req[i].ud);
  return 1;
}
static int count(const char *part) {
  int n = 0;
  for (int i = 0; i < nreq; i++)
    n += strstr(req[i].url, part) != NULL;
  return n;
}
#define IMDB(id, name, w, h) \
  "{\"d\":[{\"id\":\"" id "\",\"l\":\"" name "\",\"i\":{\"imageUrl\":\"https://m.media-amazon.com/images/M/" id \
  "._V1_.jpg\",\"width\":" #w ",\"height\":" #h "}}]}"
static const char *CREDITS =
    "{\"cast\":[{\"id\":11,\"name\":\"Ana Actor\",\"profile_path\":\"/ana.jpg\"},"
    "{\"id\":12,\"name\":\"Zo\xc3\xab Accent\",\"profile_path\":\"/zoe.jpg\"},"
    "{\"id\":13,\"name\":\"No Photo\",\"profile_path\":null},{\"name\":5},null],"
    "\"crew\":[{\"id\":14,\"name\":\"Dee Rector\",\"profile_path\":\"/dee.jpg\"}]}";
static const char *N4[] = { "Dee Rector", "Ana Actor", "Zoe Accent", "No Photo" };

int main(void) {
  FaceTitle film = { 0, "tt1", 77 }, show = { 1, "tt2", 88 }, unknown = { 0, "tt3", 0 }, none = { 0, "", 0 };

  /* a key: one request has everyone, and only the one without a photo goes to IMDb */
  start(1, 1);
  faces_find(N4, 4, &film, on_got, NULL);
  CHECK(nreq == 1 && !strcmp(req[0].url, "/movie/77/credits"), "one TMDB request, nothing else");
  answer("/credits", 200, CREDITS);
  CHECK(!strcmp(got[0].img, "https://image.tmdb.org/t/p/w185/dee.jpg"), "a director from the crew, small photo");
  CHECK(!strcmp(got[1].img, "https://image.tmdb.org/t/p/w185/ana.jpg") && !strcmp(got[1].id, "tm11"), "an actor");
  CHECK(!strcmp(got[2].id, "tm12"), "accents do not matter");
  CHECK(nreq == 2 && count("suggestion/x/no%20photo") == 1, "only the missing one is asked of IMDb");
  answer("no%20photo", 200, IMDB("nm9", "No Photo", 400, 600));
  CHECK(!strcmp(got[3].id, "nm9") && strstr(got[3].img, "._V1_QL75_UX185_.jpg"), "IMDb fills the gap, small");

  /* seen before: nothing is asked */
  start(1, 0);
  faces_find(N4, 4, &film, on_got, NULL);
  CHECK(nreq == 0 && got[0].calls == 1 && got[3].calls == 1, "a second visit needs no request");

  /* a series, and a title whose TMDB number is not known */
  start(1, 1);
  faces_find(N4, 4, &show, on_got, NULL);
  CHECK(nreq == 1 && !strcmp(req[0].url, "/tv/88/aggregate_credits"), "a series asks for the whole run's cast");
  start(1, 1);
  faces_find(N4, 4, &unknown, on_got, NULL);
  CHECK(nreq == 1 && !strcmp(req[0].url, "/find/tt3?external_source=imdb_id"), "looked up by IMDb id first");
  answer("/find/", 200, "{\"movie_results\":[{\"id\":5}],\"tv_results\":[]}");
  CHECK(count("/movie/5/credits") == 1 && nreq == 2, "then its credits");
  start(1, 1);
  faces_find(N4, 4, &unknown, on_got, NULL);
  answer("/find/", 200, "{\"movie_results\":[],\"tv_results\":[]}");
  CHECK(count("suggestion/x/") == 4, "TMDB does not know it: IMDb");

  /* no key, no title id: IMDb for everyone, as before */
  start(0, 1);
  faces_find(N4, 4, &film, on_got, NULL);
  CHECK(nreq == 4 && count("suggestion/x/") == 4, "without a key every name goes to IMDb at once");
  start(1, 1);
  faces_find(N4, 4, &none, on_got, NULL);
  CHECK(count("suggestion/x/") == 4, "a title without an IMDb id: IMDb");
  start(1, 1);
  faces_find(N4, 4, NULL, on_got, NULL);
  CHECK(count("suggestion/x/") == 4, "no title given: IMDb");

  /* TMDB fails, or is slow */
  const char *bad[] = { "", "{}", "[]", "{\"cast\":7,\"crew\":null}" };
  for (int b = 0; b < 4; b++) {
    start(1, 1);
    faces_find(N4, 4, &film, on_got, NULL);
    answer("/credits", b ? 200 : 0, bad[b]);
    CHECK(count("suggestion/x/") == 4, "an unusable TMDB answer: IMDb");
  }
  start(1, 1);
  clock_ = 100;
  faces_find(N4, 4, &film, on_got, NULL);
  clock_ = 101;
  faces_tick();
  CHECK(nreq == 1, "a second is not late yet");
  clock_ = 101.6;
  faces_tick();
  CHECK(count("suggestion/x/") == 4, "a slow TMDB: IMDb starts beside it");
  answer("ana%20actor", 200, IMDB("nm1", "Ana Actor", 400, 600));
  answer("/credits", 200, CREDITS);
  CHECK(got[1].calls == 1 && !strcmp(got[1].id, "nm1"), "who was there first stays");
  CHECK(!strcmp(got[0].id, "tm14"), "the late list still fills the others");
  answer("dee%20rector", 200, IMDB("nm2", "Dee Rector", 400, 600));
  CHECK(got[0].calls == 1, "and IMDb's later answer changes nothing");
  CHECK(count("suggestion/x/") == 4, "nobody is asked twice");

  /* IMDb alone: each person goes on by themselves, not after the slowest name */
  start(0, 1);
  faces_find(N4, 4, &film, on_got, NULL);
  answer("no%20photo", 200, "{\"d\":[{\"id\":\"nm9\",\"l\":\"No Photo\"}]}");
  CHECK(count("query.wikidata.org") == 1, "no photo: Wikidata at once, three names still waiting");
  answer("query.wikidata.org", 200,
         "{\"results\":{\"bindings\":[{\"id\":{\"value\":\"nm9\"},\"im\":{\"value\":"
         "\"http://commons.wikimedia.org/wiki/Special:FilePath/X.jpg\"}}]}}");
  CHECK(!strcmp(got[3].img, "https://commons.wikimedia.org/wiki/Special:FilePath/X.jpg?width=250"), "small as well");
  answer("zoe%20accent", 200, "{\"d\":[]}");
  CHECK(count("wikipedia.org") == 1, "unknown to IMDb: Wikipedia at once");
  answer("wikipedia.org", 404, "{}");
  CHECK(got[2].calls == 1 && !got[2].img[0], "no photo anywhere");
  answer("dee%20rector", 200, IMDB("nm2", "Dee Rector", 900, 600));
  CHECK(strstr(got[0].img, "._V1_QL75_UY185_.jpg") != NULL, "a wide photo is measured by its height");
  clock_ = 200;
  answer("ana%20actor", 0, "");
  faces_tick();
  CHECK(count("ana%20actor") == 1, "a failed one waits");
  clock_ = 203;
  faces_tick();
  CHECK(count("ana%20actor") == 2 && count("suggestion/x/") == 5, "then only that one is asked again");
  answer("ana%20actor", 200, IMDB("nm1", "Ana Actor", 400, 600));
  CHECK(got[1].calls == 1, "and settles");

  /* leaving the page */
  start(1, 1);
  faces_find(N4, 4, &film, on_got, NULL);
  faces_cancel();
  answer("/credits", 200, CREDITS);
  clock_ = 300;
  faces_tick();
  CHECK(!got[0].calls && nreq == 1, "nothing happens after the page is left");

  /* the person page needs the IMDb id */
  start(1, 1);
  faces_find(N4, 4, &film, on_got, NULL);
  answer("/credits", 200, CREDITS);
  faces_cancel();
  faces_id("Ana Actor", "tm11", on_id, NULL);
  CHECK(count("/person/11/external_ids") == 1, "asked by TMDB number, also after the strip is done");
  answer("external_ids", 200, "{\"imdb_id\":\"nm1\"}");
  CHECK(idCalls == 1 && !strcmp(gotId, "nm1"), "the IMDb id");
  start(1, 0);
  faces_find(N4, 4, &film, on_got, NULL);
  CHECK(!strcmp(got[1].id, "nm1") && strstr(got[1].img, "/ana.jpg"), "kept with the photo for the next visit");
  faces_id("Dee Rector", "tm14", on_id, NULL);
  answer("external_ids", 200, "{\"imdb_id\":null}");
  answer("dee%20rector", 200, IMDB("nm2", "Dee Rector", 400, 600));
  CHECK(idCalls == 2 && !strcmp(gotId, "nm2"), "TMDB has no IMDb id: by name");
  start(0, 0);
  faces_id("Zoe Accent", "tm12", on_id, NULL);
  answer("zoe%20accent", 200, "{\"d\":[]}");
  CHECK(idCalls == 3 && !gotId[0], "nobody knows them: an empty answer, never silence");
  faces_id("Ana Actor", "tm11", on_id, NULL);
  faces_id("Zoe Accent", "tm12", on_id, NULL);
  answer("ana%20actor", 200, IMDB("nm1", "Ana Actor", 400, 600));
  CHECK(idCalls == 3, "only the newest question is answered");

  /* ahead of the page */
  start(1, 1);
  faces_cancel();
  faces_ahead("movie", "tt0000077");
  CHECK(!nreq, "nothing before the title's details are in");
  meta = cJSON_Parse("{\"moviedb_id\":77,\"director\":\"Dee Rector, Ana Actor\",\"writer\":[\"Dee Rector\"],\"cast\":[\" Ana Actor \",\"Zoe Accent\",\"No Photo\"]}");
  char who[9][128];
  CHECK(faces_people(meta, who, 9) == 4 && !strcmp(who[1], "Ana Actor") && !strcmp(who[3], "No Photo"), "people once each, trimmed");
  CHECK(faces_people(meta, who, 2) == 2 && faces_people(NULL, who, 9) == 0, "never more than there is room for");
  for (int i = 0; i < 5; i++)
    faces_ahead("movie", "tt0000077");
  CHECK(nreq == 1 && count("/movie/77/credits") == 1, "one request however long the remote rests");
  answer("/credits", 200, CREDITS);
  CHECK(nimg == 3, "the photos are opened as the strip draws them");
  faces_cancel();
  int before = nreq;
  faces_find(N4, 3, &film, on_got, NULL);
  CHECK(got[0].calls && got[1].calls && got[2].calls && nreq == before, "the page has them at once, without a request");
  start(1, 1);
  faces_find(N4, 4, &film, on_got, NULL);
  faces_ahead("movie", "tt0000078");
  answer("/credits", 200, CREDITS);
  CHECK(got[1].calls == 1, "a page's own lookup is never taken over");
  start(0, 1);
  faces_cancel();
  faces_ahead("movie", "tt0000077");
  CHECK(count("suggestion/x/") == 4, "without a key: IMDb, name by name");
  faces_ahead("movie", "tt0000079");
  nimg = 0;
  answer("ana%20actor", 200, IMDB("nm1", "Ana Actor", 400, 600));
  CHECK(!nimg, "the card left behind stops answering");
  cJSON_Delete(meta);
  meta = cJSON_Parse("{\"links\":[{\"name\":\"Dee Rector\",\"category\":\"director\"},{\"name\":\"Ana Actor\",\"category\":\"Cast\"}]}");
  CHECK(faces_people(meta, who, 9) == 2 && !strcmp(who[0], "Dee Rector"), "people from the newer links");

  /* no answer is not "no photo" */
  start(0, 1);
  faces_cancel();
  faces_find(N4 + 1, 1, NULL, on_got, NULL);
  for (int i = 0; i < 4; i++) {
    answer("ana%20actor", 0, "");
    clock_ += 20;
    faces_tick();
  }
  CHECK(got[0].calls == 1 && !got[0].img[0], "offline: it rests without a photo");
  CHECK(!ndisk && !memN, "and is asked again next time");

  /* a 2:3 portrait in a square of 124: 62 spare, a quarter of it off the top; the other crops as they were */
  CHECK(img_crop_top(IMG_FIT_FACE, 62) == 15.5f, "a face sits in the middle of its circle");
  CHECK(img_crop_top(2, 62) == 0 && img_crop_top(1, 62) == 31, "a banner keeps its top, a cover its middle");

  printf("faces: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}
