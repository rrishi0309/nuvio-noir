#include "screens/faces.h"
#include "core/app.h"
#include "core/net.h"
#include "core/tmdb.h"
#include "core/json.h"
#include "core/store.h"
#include "core/stremio.h"
#include "ui/img.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdint.h>

#define MAXN 9
#define MEMN 120
#define LATE 1.5 /* s: TMDB has not answered by then: IMDb starts beside it */
typedef struct {
  char key[128], id[16], img[600];
} FaceMem;
static FaceMem mem[MEMN];
static int memN;
typedef struct {
  char name[128], id[16], img[600];
  int state; /* 0 asking, 1 err, 2 found (maybe no photo), 3 settled */
} P;
static struct {
  P p[MAXN];
  int n;
  unsigned gen;
  FaceCb cb;
  void *ud;
  int round, pend, asked; /* asked: IMDb's round has begun */
  double retryAt, lateAt;
  FaceTitle t;
} F;

/* ---- names: lower case, accents folded ("Bagiński" = "baginski") ---- */
static int utf8_next(const unsigned char **s) {
  const unsigned char *p = *s;
  int c = *p;
  if (!c)
    return 0;
  if (c < 0x80) {
    *s = p + 1;
    return c;
  }
  if ((c & 0xe0) == 0xc0 && p[1]) {
    *s = p + 2;
    return ((c & 0x1f) << 6) | (p[1] & 0x3f);
  }
  if ((c & 0xf0) == 0xe0 && p[1] && p[2]) {
    *s = p + 3;
    return ((c & 0x0f) << 12) | ((p[1] & 0x3f) << 6) | (p[2] & 0x3f);
  }
  *s = p + 1;
  return 0xfffd;
}
static int lower_cp(int c) {
  if (c >= 'A' && c <= 'Z')
    return c + 32;
  if (c >= 0xc0 && c <= 0xde && c != 0xd7)
    return c + 32;
  if (c >= 0x100 && c <= 0x17f && !(c >= 0x138 && c <= 0x148) && c != 0x178)
    return (c & 1) ? c : c + 1;
  if (c >= 0x139 && c <= 0x148)
    return (c & 1) ? c + 1 : c;
  if (c == 0x178)
    return 0xff;
  return c;
}
static const char *FOLD[] = { "a\xc3\xa0\xc3\xa1\xc3\xa2\xc3\xa3\xc3\xa4\xc3\xa5\xc4\x81\xc4\x83\xc4\x85",
                              "c\xc3\xa7\xc4\x87\xc4\x8d",
                              "d\xc4\x8f\xc4\x91",
                              "e\xc3\xa8\xc3\xa9\xc3\xaa\xc3\xab\xc4\x93\xc4\x97\xc4\x99\xc4\x9b",
                              "i\xc3\xac\xc3\xad\xc3\xae\xc3\xaf\xc4\xab\xc4\xaf\xc4\xb1",
                              "l\xc5\x82\xc4\xbe\xc4\xba",
                              "n\xc3\xb1\xc5\x84\xc5\x88",
                              "o\xc3\xb2\xc3\xb3\xc3\xb4\xc3\xb5\xc3\xb6\xc3\xb8\xc5\x8d\xc5\x91",
                              "r\xc5\x95\xc5\x99",
                              "s\xc5\x9b\xc5\xa1\xc5\x9f",
                              "t\xc5\xa5\xc5\xa3",
                              "u\xc3\xb9\xc3\xba\xc3\xbb\xc3\xbc\xc5\xab\xc5\xaf\xc5\xb1",
                              "y\xc3\xbd\xc3\xbf",
                              "z\xc5\xba\xc5\xbc\xc5\xbe" };
static int fold_cp(int c) {
  for (size_t k = 0; k < sizeof FOLD / sizeof *FOLD; k++) {
    const unsigned char *s = (const unsigned char *)FOLD[k] + 1;
    int x;
    while ((x = utf8_next(&s)))
      if (x == c)
        return FOLD[k][0];
  }
  return 0;
}
/* normName: lower case, anything but letters (Latin, accents too) and digits as one space; fold = 1 also folds the
 * accents away */
static void norm(const char *in, char *out, size_t cap, int fold) {
  const unsigned char *s = (const unsigned char *)in;
  size_t o = 0;
  int sp = 0, c;
  while ((c = utf8_next(&s)) && o + 4 < cap) {
    c = lower_cp(c);
    int keep = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c >= 0xc0 && c <= 0x24f && c != 0xd7 && c != 0xf7);
    if (!keep) {
      sp = 1;
      continue;
    }
    if (sp && o)
      out[o++] = ' ';
    sp = 0;
    if (c < 0x80)
      out[o++] = (char)c;
    else if (fold) {
      if (c == 0xdf) {
        out[o++] = 's';
        out[o++] = 's';
      } else {
        int f = fold_cp(c);
        if (f)
          out[o++] = (char)f;
      }
    } else if (c < 0x800) {
      out[o++] = (char)(0xc0 | (c >> 6));
      out[o++] = (char)(0x80 | (c & 0x3f));
    }
  }
  out[o] = 0;
}
static const char *last_word(const char *folded) {
  const char *s = strrchr(folded, ' ');
  return s ? s + 1 : folded;
}
static void urlenc(const char *s, char *out, size_t cap) {
  size_t o = 0;
  for (; *s && o + 4 < cap; s++) {
    unsigned char c = *s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
      out[o++] = c;
    else
      o += snprintf(out + o, cap - o, "%%%02X", c);
  }
  out[o] = 0;
}
/* IMDb's own headshot. 185 px on its shorter side is half as much again as the 124 px circle, and a sixth of the bytes
 * of the 400 px one. JPEG: IMDb's WebP is hardly smaller and the TV opens it more slowly. */
static void imdb_img(const cJSON *e, char *out, size_t cap) {
  const cJSON *im = js_obj(e, "i");
  const char *u = js_str(im, "imageUrl", ""), *v = strstr(u, "._V1_");
  size_t l = strlen(u);
  if (v && l >= 4 && !strcmp(u + l - 4, ".jpg"))
    snprintf(out, cap, "%.*s._V1_QL75_U%c185_.jpg", (int)(v - u), u,
             js_num(im, "width", 0) > js_num(im, "height", 0) ? 'Y' : 'X');
  else
    snprintf(out, cap, "%s", u);
}

static FaceMem *mem_find(const char *key) {
  for (int i = 0; i < MEMN && i < memN; i++)
    if (!strcmp(mem[i].key, key))
      return &mem[i];
  return NULL;
}
/* kept in memory and on disk: the next visit has every face at once */
static void keep(const char *name, const char *id, const char *img) {
  char k[128], ck[160], v[700];
  norm(name, k, sizeof k, 1);
  FaceMem *m = mem_find(k);
  if (!m)
    m = &mem[memN++ % MEMN];
  snprintf(m->key, sizeof m->key, "%s", k);
  snprintf(m->id, sizeof m->id, "%s", id);
  snprintf(m->img, sizeof m->img, "%s", img);
  snprintf(ck, sizeof ck, "face:%s", k);
  int n = snprintf(v, sizeof v, "%s\n%s", id, img);
  cache_write(ck, (const unsigned char *)v, (size_t)n);
}
static void settle(int i) {
  P *p = &F.p[i];
  if (p->state == 3)
    return;
  if (p->state != 1) /* no answer at all is not "no photo": the next visit asks again */
    keep(p->name, p->id, p->img);
  p->state = 3;
  if (F.cb)
    F.cb(i, p->id, p->img, F.ud);
}
#define TOK(i) ((void *)(uintptr_t)(((F.gen & 0xffffff) << 4) | (unsigned)(i)))
#define OK_TOK(ud) ((((unsigned)(uintptr_t)(ud)) >> 4) == (F.gen & 0xffffff))
#define IDX(ud) ((int)((uintptr_t)(ud) & 15))
static void stage_free(void);
static void done_one(void) {
  if (--F.pend > 0)
    return;
  stage_free();
}

/* ---- 3: Wikipedia's photo, when the page says they work in film or television ---- */
static int film_job(const char *d) {
  static const char *W[] = { "actor",     "actress",         "director", "writer",     "screenwriter", "producer",
                             "filmmaker", "comedian",        "voice",    "animator",   "manga",        "author",
                             "novelist",  "cinematographer", "composer", "television", "presenter",    "model",
                             "singer",    "musician",        "rapper",   "athlete",    "dancer",       "stunt" };
  char low[512];
  size_t i = 0;
  for (; d[i] && i + 1 < sizeof low; i++)
    low[i] = (d[i] >= 'A' && d[i] <= 'Z') ? d[i] + 32 : d[i];
  low[i] = 0;
  for (size_t k = 0; k < sizeof W / sizeof *W; k++)
    if (strstr(low, W[k]))
      return 1;
  return 0;
}
static void on_wiki(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if (!OK_TOK(ud))
    return;
  int i = IDX(ud);
  P *p = &F.p[i];
  if (p->state == 3) { /* TMDB's late list had them */
    done_one();
    return;
  }
  cJSON *j = st == 200 ? net_json(body) : NULL;
  if (!j && st != 404)
    p->state = 1;
  else if (j && !strcmp(js_str(j, "type", ""), "standard") && film_job(js_str(j, "description", ""))) {
    const char *u = js_str(js_obj(j, "thumbnail"), "source", "");
    char b[600];
    snprintf(b, sizeof b, "%s", u);
    if (js_num(js_obj(j, "originalimage"), "width", 0) >= 250) {
      char *px = strstr(b, "px-");
      if (px) {
        char *q = px;
        while (q > b && q[-1] >= '0' && q[-1] <= '9')
          q--;
        if (q > b && q[-1] == '/') {
          char rest[600];
          snprintf(rest, sizeof rest, "%s", px);
          snprintf(q, sizeof b - (q - b), "250%s", rest);
        }
      }
    }
    if (!strncmp(b, "https://upload.wikimedia.org/", 29))
      snprintf(p->img, sizeof p->img, "%s", b);
  }
  net_json_free(j);
  if (p->state != 1)
    settle(i);
  done_one();
}
static void ask_wiki(int i) {
  char t[128], e[400], u[512];
  snprintf(t, sizeof t, "%s", F.p[i].name);
  for (char *c = t; *c; c++)
    if (*c == ' ')
      *c = '_';
  urlenc(t, e, sizeof e);
  snprintf(u, sizeof u, "https://en.wikipedia.org/api/rest_v1/page/summary/%s", e);
  net_get(u, on_wiki, TOK(i));
}
/* ---- 2: Wikidata's image of the IMDb id ---- */
static void on_commons(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if (!OK_TOK(ud))
    return;
  int i = IDX(ud);
  P *p = &F.p[i];
  if (p->state == 3) {
    done_one();
    return;
  }
  cJSON *j = st == 200 ? net_json(body) : NULL;
  const cJSON *b = js_arr(js_obj(j, "results"), "bindings");
  if (!b)
    p->state = 1;
  else {
    const char *u = js_str(js_obj(cJSON_GetArrayItem(b, 0), "im"), "value", "");
    const char *fp = strstr(u, "commons.wikimedia.org/wiki/Special:FilePath/");
    if (fp && (!strncmp(u, "http://", 7) || !strncmp(u, "https://", 8)))
      snprintf(p->img, sizeof p->img, "https://%s?width=250", fp);
  }
  net_json_free(j);
  if (p->state == 2 && !p->img[0]) {
    ask_wiki(i);
    return;
  }
  if (p->state == 2)
    settle(i);
  done_one();
}
static void ask_commons(int i) {
  char q[300], u[1200] = "https://query.wikidata.org/sparql?format=json&query=";
  snprintf(q, sizeof q,
           "SELECT ?id (SAMPLE(?img) AS ?im) WHERE { VALUES ?id { \"%s\" } ?p wdt:P345 ?id . ?p wdt:P18 ?img } GROUP BY ?id",
           F.p[i].id);
  size_t l = strlen(u);
  urlenc(q, u + l, sizeof u - l);
  net_get(u, on_commons, TOK(i));
}
/* ---- 1: IMDb's name suggestions ---- */
static const cJSON *imdb_pick(const cJSON *d, const char *name) {
  char fn[128];
  norm(name, fn, sizeof fn, 1);
  const cJSON *top = NULL, *exact = NULL, *e;
  cJSON_ArrayForEach(e, d) {
    if (strncmp(js_str(e, "id", ""), "nm", 2))
      continue;
    if (!top)
      top = e;
    char n2[128];
    norm(js_str(e, "l", ""), n2, sizeof n2, 1);
    if (!exact && !strcmp(n2, fn))
      exact = e;
  }
  int same = 0;
  if (top) {
    char tl[128];
    norm(js_str(top, "l", ""), tl, sizeof tl, 1);
    same = !strcmp(last_word(tl), last_word(fn)) && tl[0] == fn[0];
  }
  const cJSON *pick = exact ? exact : same ? top : NULL;
#define HASIMG(x) (*js_str(js_obj(x, "i"), "imageUrl", ""))
  if (pick && !HASIMG(pick) && same && top != pick && HASIMG(top))
    pick = top; /* an exact entry without a photo gives way to the plainly same popular one */
  return pick;
}
static int ask_imdb(const char *name, NetCb cb, void *ud) { /* 0: nothing in the name to ask for */
  char nn[128], enc[400], u[512];
  norm(name, nn, sizeof nn, 0);
  if (!nn[0])
    return 0;
  urlenc(nn, enc, sizeof enc);
  snprintf(u, sizeof u, "https://v3.sg.media-imdb.com/suggestion/x/%s.json", enc);
  net_get(u, cb, ud);
  return 1;
}
static void on_imdb(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if (!OK_TOK(ud))
    return;
  int i = IDX(ud);
  P *p = &F.p[i];
  if (p->state == 3) {
    done_one();
    return;
  }
  cJSON *j = st == 200 ? net_json(body) : NULL;
  const cJSON *d = js_arr(j, "d");
  if (!d)
    p->state = 1;
  else {
    const cJSON *pick = imdb_pick(d, p->name);
    p->id[0] = p->img[0] = 0;
    if (pick) {
      snprintf(p->id, sizeof p->id, "%s", js_str(pick, "id", ""));
      imdb_img(pick, p->img, sizeof p->img);
    }
    p->state = 2;
  }
  net_json_free(j);
  /* each person goes on alone: nobody waits for the slowest name */
  if (p->state == 2 && !p->img[0]) {
    if (p->id[0])
      ask_commons(i);
    else
      ask_wiki(i);
    return;
  }
  if (p->state == 2)
    settle(i);
  done_one();
}
static void round_start(void) {
  F.lateAt = 0;
  F.asked = 1;
  F.pend = 0;
  for (int i = 0; i < F.n; i++)
    if (F.p[i].state == 0)
      F.pend++;
  for (int i = 0; i < F.n; i++) {
    P *p = &F.p[i];
    if (p->state == 0 && !ask_imdb(p->name, on_imdb, TOK(i))) {
      p->state = 2;
      ask_wiki(i);
    }
  }
}

/* ---- 0: with a TMDB key, the title's cast list: every name and photo in one answer ---- */
static const cJSON *tmdb_person(const cJSON *j, const char *name) {
  char want[128], n[128];
  norm(name, want, sizeof want, 1);
  if (!want[0])
    return NULL;
  const char *lists[2] = { "cast", "crew" };
  for (int k = 0; k < 2; k++) {
    const cJSON *e;
    cJSON_ArrayForEach(e, js_arr(j, lists[k])) {
      if (js_str(e, "profile_path", "")[0] != '/' || js_num(e, "id", 0) < 1)
        continue;
      norm(js_str(e, "name", ""), n, sizeof n, 1);
      if (strcmp(n, want))
        norm(js_str(e, "original_name", ""), n, sizeof n, 1);
      if (!strcmp(n, want))
        return e;
    }
  }
  return NULL;
}
static void tmdb_over(void) { /* whoever it did not have goes to IMDb, unless they are already there */
  F.lateAt = 0;
  if (!F.asked)
    round_start();
}
static void on_credits(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if (!OK_TOK(ud))
    return;
  cJSON *j = st == 200 ? net_json(body) : NULL;
  for (int i = 0; j && i < F.n; i++) {
    P *p = &F.p[i];
    const cJSON *e = p->state == 3 ? NULL : tmdb_person(j, p->name);
    if (!e)
      continue;
    if (strncmp(p->id, "nm", 2)) /* IMDb may have told the id already, without a photo */
      snprintf(p->id, sizeof p->id, "tm%d", (int)js_num(e, "id", 0));
    snprintf(p->img, sizeof p->img, "https://image.tmdb.org/t/p/w185%s", js_str(e, "profile_path", ""));
    settle(i);
  }
  net_json_free(j);
  tmdb_over();
}
static int ask_credits(void) {
  char u[120];
  snprintf(u, sizeof u, F.t.tv ? "/tv/%d/aggregate_credits" : "/movie/%d/credits", F.t.tmdb);
  return tmdb_request(u, on_credits, TOK(0)) != 0;
}
static void on_found(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if (!OK_TOK(ud))
    return;
  cJSON *j = st == 200 ? net_json(body) : NULL;
  const cJSON *l = js_arr(j, F.t.tv ? "tv_results" : "movie_results");
  F.t.tmdb = l ? (int)js_num(cJSON_GetArrayItem(l, 0), "id", 0) : 0;
  net_json_free(j);
  if (F.t.tmdb < 1 || !ask_credits())
    tmdb_over();
}
static int ask_tmdb(void) {
  if (F.t.tmdb > 0)
    return ask_credits();
  if (strncmp(F.t.imdb, "tt", 2))
    return 0;
  char u[120];
  snprintf(u, sizeof u, "/find/%s?external_source=imdb_id", F.t.imdb); /* the age rating asks the same: one request */
  return tmdb_request(u, on_found, TOK(0)) != 0;
}
/* the end of a round: what failed is asked again later (2.5 s, 5 s, 7.5 s); after three rounds it rests without a photo
 */
static void stage_free(void) {
  int again = 0;
  for (int i = 0; i < F.n; i++)
    if (F.p[i].state == 1)
      again++;
  if (!again)
    return;
  if (F.round < 3) {
    F.retryAt = app_now() + 2.5 * (F.round + 1);
    return;
  }
  for (int i = 0; i < F.n; i++)
    if (F.p[i].state == 1) {
      F.p[i].img[0] = 0;
      settle(i);
    }
}
void faces_tick(void) {
  if (F.lateAt && app_now() >= F.lateAt)
    round_start();
  if (!F.retryAt || app_now() < F.retryAt)
    return;
  F.retryAt = 0;
  F.round++;
  F.gen++;
  for (int i = 0; i < F.n; i++)
    if (F.p[i].state == 1) {
      F.p[i].state = 0;
      F.p[i].img[0] = 0;
    }
  round_start();
}
static char ahead[64]; /* the title looked up before its page */
void faces_cancel(void) {
  ahead[0] = 0;
  F.gen++;
  F.cb = NULL;
  F.n = 0;
  F.retryAt = F.lateAt = 0;
}
void faces_find(const char *const *names, int n, const FaceTitle *t, FaceCb cb, void *ud) {
  F.gen++;
  F.cb = cb;
  F.ud = ud;
  F.round = F.asked = F.pend = 0;
  F.retryAt = F.lateAt = 0;
  memset(&F.t, 0, sizeof F.t);
  if (t)
    F.t = *t;
  F.n = n > MAXN ? MAXN : n;
  for (int i = 0; i < F.n; i++) {
    P *p = &F.p[i];
    memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", names[i]);
  }
  for (int i = 0; i < F.n; i++) {
    char k[128];
    norm(F.p[i].name, k, sizeof k, 1);
    FaceMem *m = mem_find(k);
    if (m) {
      snprintf(F.p[i].id, sizeof F.p[i].id, "%s", m->id);
      snprintf(F.p[i].img, sizeof F.p[i].img, "%s", m->img);
      F.p[i].state = 3;
      if (cb)
        cb(i, m->id, m->img, ud);
      continue;
    }
    char ck[160];
    snprintf(ck, sizeof ck, "face:%s", k);
    size_t len = 0;
    char *t = (char *)cache_read(ck, 30 * 86400, &len); /* a few hundred bytes each */
    if (t) {
      char *nl = strchr(t, '\n');
      if (nl) {
        *nl = 0;
        snprintf(F.p[i].id, sizeof F.p[i].id, "%s", t);
        snprintf(F.p[i].img, sizeof F.p[i].img, "%s", nl + 1);
        F.p[i].state = 3;
        FaceMem *mm = &mem[memN++ % MEMN];
        snprintf(mm->key, sizeof mm->key, "%s", k);
        snprintf(mm->id, sizeof mm->id, "%s", F.p[i].id);
        snprintf(mm->img, sizeof mm->img, "%s", F.p[i].img);
        if (cb)
          cb(i, F.p[i].id, F.p[i].img, ud);
      }
      free(t);
    }
  }
  int open = 0;
  for (int i = 0; i < F.n; i++)
    open += F.p[i].state == 0;
  if (!open)
    return;
  F.lateAt = app_now() + LATE;
  if (!ask_tmdb())
    round_start();
}

/* ---- ahead of the page: the same lookup for the card the remote rests on, and its photos opened ---- */
static int add_name(char (*names)[128], int n, int cap, const char *s) {
  while (*s == ' ')
    s++;
  int l = (int)strlen(s);
  while (l > 0 && s[l - 1] == ' ')
    l--;
  if (!l || n >= cap)
    return n;
  snprintf(names[n], 128, "%.*s", l > 127 ? 127 : l, s);
  for (int i = 0; i < n; i++)
    if (!strcmp(names[i], names[n]))
      return n;
  return n + 1;
}
int faces_people(const cJSON *meta, char (*names)[128], int cap) {
  static const char *keys[3] = { "director", "writer", "cast" }, *cats[3] = { "Directors", "Writers", "Cast" };
  static const int most[3] = { 2, 2, 8 };
  int all = 0;
  for (int k = 0; k < 3; k++) {
    const cJSON *x = cJSON_GetObjectItem(meta, keys[k]), *e;
    int n = 0;
    if (cJSON_IsArray(x)) {
      cJSON_ArrayForEach(e, x) {
        if (n >= most[k])
          break;
        if (cJSON_IsString(e)) {
          all = add_name(names, all, cap, e->valuestring);
          n++;
        }
      }
    } else if (cJSON_IsString(x)) {
      char buf[512], *sv;
      snprintf(buf, sizeof buf, "%s", x->valuestring);
      for (char *t = strtok_r(buf, ",", &sv); t && n < most[k]; t = strtok_r(NULL, ",", &sv)) {
        all = add_name(names, all, cap, t);
        n++;
      }
    }
  }
  /* the details' links when the old name lists are missing (the protocol's newer form: {name, category, url}) */
  for (int k = 0, old = all; !old && k < 3; k++) {
    const cJSON *l;
    int n = 0;
    cJSON_ArrayForEach(l, js_arr(meta, "links")) {
      if (n >= most[k])
        break;
      const char *c = js_str(l, "category", ""), *nm = js_str(l, "name", "");
      if (strcasecmp(c, cats[k]) && !(k < 2 && !strncasecmp(c, cats[k], strlen(cats[k]) - 1)))
        continue;
      if (*nm) {
        all = add_name(names, all, cap, nm);
        n++;
      }
    }
  }
  return all;
}
void faces_title(const cJSON *meta, int tv, const char *id, FaceTitle *t) {
  const char *imdb = js_str(meta, "imdb_id", "");
  memset(t, 0, sizeof *t);
  t->tv = tv;
  t->tmdb = (int)js_num(meta, "moviedb_id", 0);
  snprintf(t->imdb, sizeof t->imdb, "%s", tmdb_imdb_id(imdb) ? imdb : tmdb_imdb_id(id) ? id : "");
}
static void on_ahead(int i, const char *id, const char *img, void *ud) {
  (void)i, (void)id, (void)ud;
  if (!img[0])
    return;
  img_prefetch_mode(1);
  img_ahead_shaped(img, 124, 124, 62, IMG_FIT_FACE); /* as the strip draws it */
  img_prefetch_mode(0);
}
void faces_ahead(const char *type, const char *id) {
  if (F.cb && F.cb != on_ahead)
    return;
  if (!strcmp(ahead, id)) {
    if (F.cb)
      faces_tick();
    return;
  }
  const cJSON *m = sb_meta_cached(type, id);
  if (!m)
    return;
  char who[MAXN][128];
  const char *names[MAXN];
  int n = faces_people(m, who, MAXN);
  for (int i = 0; i < n; i++)
    names[i] = who[i];
  FaceTitle t;
  faces_title(m, !strcmp(type, "series"), id, &t);
  snprintf(ahead, sizeof ahead, "%s", id);
  faces_find(names, n, &t, on_ahead, NULL);
}
void faces_forget(void) { /* the timing run's */
  faces_cancel();
  memN = 0;
  memset(mem, 0, sizeof mem);
}

/* ---- the IMDb id of a person TMDB gave ("tm123"), for their page ---- */
static struct {
  char name[128];
  unsigned gen;
  FaceIdCb cb;
  void *ud;
} I;
static void id_done(const char *id) {
  char k[128];
  norm(I.name, k, sizeof k, 1);
  FaceMem *m = mem_find(k);
  if (m && id[0]) {
    char img[600];
    snprintf(img, sizeof img, "%s", m->img);
    keep(I.name, id, img);
  }
  if (I.cb)
    I.cb(id, I.ud);
}
static void on_id_imdb(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((unsigned)(uintptr_t)ud != I.gen)
    return;
  cJSON *j = st == 200 ? net_json(body) : NULL;
  const cJSON *pick = imdb_pick(js_arr(j, "d"), I.name);
  char id[16];
  snprintf(id, sizeof id, "%s", js_str(pick, "id", ""));
  net_json_free(j);
  id_done(id);
}
static void on_id_tmdb(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((unsigned)(uintptr_t)ud != I.gen)
    return;
  cJSON *j = st == 200 ? net_json(body) : NULL;
  char id[16];
  snprintf(id, sizeof id, "%s", js_str(j, "imdb_id", ""));
  net_json_free(j);
  if (!strncmp(id, "nm", 2))
    id_done(id);
  else if (!ask_imdb(I.name, on_id_imdb, ud))
    id_done("");
}
void faces_id(const char *name, const char *tm, FaceIdCb cb, void *ud) {
  I.gen++;
  I.cb = cb;
  I.ud = ud;
  snprintf(I.name, sizeof I.name, "%s", name);
  char u[64];
  snprintf(u, sizeof u, "/person/%d/external_ids", atoi(tm + 2));
  void *tok = (void *)(uintptr_t)I.gen;
  if (!tmdb_request(u, on_id_tmdb, tok) && !ask_imdb(name, on_id_imdb, tok))
    id_done("");
}
