/* Channels and programme times of every Live TV addon, for finding a match or a channel by name.
   Two requests at a time on the previews' lane. Sport categories load first, so a race is found long before a list of
   thousands is through. */
#include "core/livefind.h"
#include "core/addons.h"
#include "core/json.h"
#include "core/net.h"
#include "core/store.h"
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef SB_LIVEFIND_TEST
time_t test_now(void);
#define CLOCK() test_now()
#else
#define CLOCK() time(NULL)
#endif
#define CHANNELS_MAX 4000
#define SLOTS 8192 /* a power of two, twice the channels */
#define SHOWS_SPORT 32
#define SHOWS_OTHER 12
#define JOBS_MAX 96
#define GENRES_MAX 24 /* categories of one catalogue that cannot be asked for as a whole */
#define PAGES_MAX 40
#define ASKS_MAX 160 /* requests in one pass over the addons */
#define LANES 2
#define GIVE_UP 4 /* failures in a row before an addon is left alone */
#define FRESH 1800
#define HORIZON 86400
#define SLICE_CHANNELS 40 /* read from a page in one frame at most */
#define SLICE_MS 2
#define REST_MS 1500
#define FORGET_MS 600000

typedef struct {
  uint32_t start, end;
  uint16_t title, fold; /* from the start of the block */
  uint16_t sports, maybe;
} Show;
typedef struct {
  char *text; /* one block: id, name, folded name, pictures, description */
  Show *shows; /* one block: the shows by start time, then their titles */
  unsigned textSize, showSize, pass;
  uint16_t name, fold, logo, poster, background, about;
  uint16_t sports; /* its name and categories are for these */
  unsigned char count, sporty, addon, gone;
} Channel;
enum { FIRST_F1, FIRST_SPORT, SPORT_TOMORROW, WHOLE_LIST, LIST_TOMORROW, OTHER_CATEGORY };
typedef struct {
  char *path, *extra; /* one block */
  unsigned sports, last; /* last: the page before, to notice an addon that ignores "skip" */
  int seq, skip, pages, tries;
  Uint32 retry;
  unsigned char order, addon, sporty, epg, paged, day;
  unsigned char plain; /* asked without a day: the times did not come */
  unsigned char busy, done, failed;
} Job;
typedef struct {
  unsigned request, serial, hash;
  int job, rows;
  cJSON *json;
  const cJSON *row;
} Lane;
typedef struct {
  char name[64];
  int failures; /* in a row */
  Uint32 pause; /* not asked again before this, while it does not answer */
} Addon;

static Channel *channels;
static int nChannels, channelsCap;
static int16_t *slots;
static Job jobs[JOBS_MAX];
static int nJobs, asks, cut;
static Addon addons[ADDONS_MAX];
static int nAddons;
static Lane lanes[LANES];
static size_t bytes, bytesMax;
static unsigned pass, scope, planned, signature, version = 1;
static time_t passAt;
static Uint32 wanted, bumped;
static int awake, held, changed;

/* ---- channels ---- */
static unsigned hash_str(const char *s) {
  unsigned h = 2166136261u;
  for (; *s; s++)
    h = (h ^ (unsigned char)*s) * 16777619u;
  return h;
}
static int slot_of(const char *id) {
  unsigned i = hash_str(id) & (SLOTS - 1);
  while (slots[i] && strcmp(channels[slots[i] - 1].text, id))
    i = (i + 1) & (SLOTS - 1);
  return (int)i;
}
static const Channel *channel_at(int i) {
  return i >= 0 && i < nChannels && !channels[i].gone ? &channels[i] : NULL;
}
static size_t whole(const char *s, size_t max) { /* a length that ends between characters */
  size_t n = strlen(s);
  if (n > max)
    for (n = max; n && ((unsigned char)s[n] & 0xc0) == 0x80;)
      n--;
  return n;
}
static const char *picture(const cJSON *m, const char *key, const char *old) {
  const char *s = js_str(m, key, "");
  return *s && strlen(s) < sizeof((Item *)0)->poster ? s : old;
}
/* Writes the channel's text. What this reply leaves out stays as it was. */
static int describe(Channel *c, const cJSON *m, const char *id) {
  const char *old = c->text;
  const char *part[7] = { id, js_str(m, "name", old ? old + c->name : id), "", picture(m, "logo", old ? old + c->logo : ""),
                          picture(m, "poster", old ? old + c->poster : ""),
                          picture(m, "background", old ? old + c->background : ""),
                          js_str(m, "description", old ? old + c->about : "") };
  static const short LIMIT[7] = { 63, 200, 0, 511, 511, 511, 300 };
  char fold[300], all[3000];
  uint16_t at[7];
  size_t used = 0;
  livewords_fold(part[1], fold, sizeof fold);
  part[2] = fold;
  for (int i = 0; i < 7; i++) {
    int same = i > 3 && i < 6 && !strcmp(part[i], part[i - 1]) ? i - 1 : i == 5 && !strcmp(part[5], part[3]) ? 3 : -1;
    if (same >= 0) {
      at[i] = at[same];
      continue;
    }
    size_t n = i == 2 ? strlen(fold) : whole(part[i], (size_t)LIMIT[i]);
    at[i] = (uint16_t)used;
    memcpy(all + used, part[i], n);
    all[used + n] = 0;
    used += n + 1;
  }
  if (old && used == c->textSize && !memcmp(old, all, used))
    return 1;
  char *text = malloc(used);
  if (!text)
    return 0;
  memcpy(text, all, used);
  bytes += used - c->textSize;
  free(c->text);
  c->text = text;
  c->textSize = (unsigned)used;
  c->name = at[1];
  c->fold = at[2];
  c->logo = at[3];
  c->poster = at[4];
  c->background = at[5];
  c->about = at[6];
  changed = 1;
  return 1;
}
typedef struct {
  uint32_t start, end;
  const char *title;
} Entry;
/* Replaces what the channel had for the hours these shows cover, and keeps the rest. */
static void schedule(Channel *c, const TvShow *shows, int n, time_t now, int max) {
  Entry all[SHOWS_SPORT + 1];
  uint32_t from = (uint32_t)shows[0].start, to = 0;
  int total = 0, i = 0;
  for (int k = 0; k < n; k++)
    if ((uint32_t)shows[k].end > to)
      to = (uint32_t)shows[k].end;
  const char *block = (const char *)c->shows;
  for (int k = 0; k < c->count && total < max; k++) {
    const Show *s = &c->shows[k];
    if (s->end <= (uint32_t)now || (s->start < to && s->end > from))
      continue;
    while (i < n && total < max && (uint32_t)shows[i].start < s->start) {
      all[total++] = (Entry){ (uint32_t)shows[i].start, (uint32_t)shows[i].end, shows[i].title };
      i++;
    }
    if (total < max)
      all[total++] = (Entry){ s->start, s->end, block + s->title };
  }
  while (i < n && total < max) {
    all[total++] = (Entry){ (uint32_t)shows[i].start, (uint32_t)shows[i].end, shows[i].title };
    i++;
  }
  static char text[(SHOWS_SPORT + 1) * 420];
  Show made[SHOWS_SPORT + 1];
  size_t head = (size_t)total * sizeof(Show), used = 0;
  for (i = 0; i < total; i++) {
    Show *s = &made[i];
    unsigned maybe;
    size_t len = strlen(all[i].title) + 1;
    s->start = all[i].start;
    s->end = all[i].end;
    s->title = (uint16_t)(head + used);
    memcpy(text + used, all[i].title, len);
    used += len;
    s->fold = (uint16_t)(head + used);
    used += livewords_fold(all[i].title, text + used, 240) + 1;
    s->sports = (uint16_t)livewords_sports(text + s->fold - head, &maybe);
    s->maybe = (uint16_t)maybe;
  }
  if (!total || (c->showSize == head + used && !memcmp(c->shows, made, head) &&
                 !memcmp((char *)c->shows + head, text, used)))
    return;
  Show *fresh = malloc(head + used);
  if (!fresh)
    return;
  memcpy(fresh, made, head);
  memcpy((char *)fresh + head, text, used);
  bytes += head + used - c->showSize;
  free(c->shows);
  c->shows = fresh;
  c->showSize = (unsigned)(head + used);
  c->count = (unsigned char)total;
  changed = 1;
}
/* One channel of a reply */
static void take(Job *job, const cJSON *m, time_t now) {
  const char *id = js_str(m, "id", js_str(m, "_id", ""));
  if (!*id || strlen(id) >= sizeof((Item *)0)->id || strcmp(js_str(m, "type", "tv"), "tv"))
    return;
  int slot = slot_of(id);
  Channel *c = slots[slot] ? &channels[slots[slot] - 1] : NULL;
  if (!c) {
    if (nChannels >= channelsCap || bytes >= bytesMax) {
      cut = 1;
      return;
    }
    c = &channels[nChannels];
    memset(c, 0, sizeof *c);
    if (!describe(c, m, id))
      return;
    slots[slot] = (int16_t)++nChannels;
  } else if (c->pass != pass || !c->text[c->logo] || !c->text[c->poster])
    describe(c, m, id);
  unsigned maybe, had = c->sports;
  if (c->pass != pass) {
    c->sports = (uint16_t)livewords_sports(c->text + c->fold, &maybe);
    c->sporty = (unsigned char)livewords_sporty(c->text + c->fold);
    if (c->sporty)
      c->sports |= (uint16_t)maybe;
    c->addon = job->addon;
    c->pass = pass;
    c->gone = 0;
  }
  c->sports |= (uint16_t)job->sports;
  c->sporty |= job->sporty;
  changed |= had != c->sports;
  static TvShow shows[SHOWS_SPORT];
  int n = 0, max = c->sporty ? SHOWS_SPORT : SHOWS_OTHER;
  if (bytes > bytesMax) {
    cut = 1;
    return;
  }
  if (bytes > bytesMax / 4 * 3 && !c->sporty)
    max = 4; /* what is on now matters more than tonight when room runs out */
  const cJSON *v;
  TvShow show;
  cJSON_ArrayForEach(v, js_arr(m, "videos")) {
    if (!tvguide_show(v, now, &show) || show.start >= now + HORIZON || show.end - show.start > 2 * HORIZON)
      continue;
    int i = n;
    while (i && shows[i - 1].start > show.start)
      i--;
    if (i == max || (i && shows[i - 1].start == show.start))
      continue;
    if (n == max)
      n--;
    memmove(&shows[i + 1], &shows[i], (size_t)(n - i) * sizeof *shows);
    shows[i] = show;
    n++;
  }
  if (n)
    schedule(c, shows, n, now, max);
}

/* ---- what to ask for ---- */
static int by_order(const void *a, const void *b) {
  const Job *x = a, *y = b;
  return x->order != y->order ? x->order - y->order : x->seq - y->seq;
}
static void jobs_clear(void) {
  for (int i = 0; i < nJobs; i++)
    free(jobs[i].path);
  memset(jobs, 0, sizeof jobs);
  nJobs = 0;
}
static void job_add(const Job *like, const char *path, const char *extra, int order, int day) {
  if (nJobs >= JOBS_MAX) {
    cut = 1;
    return;
  }
  size_t a = strlen(path) + 1, b = strlen(extra) + 1;
  char *text = malloc(a + b);
  if (!text)
    return;
  memcpy(text, path, a);
  memcpy(text + a, extra, b);
  Job *j = &jobs[nJobs];
  *j = *like;
  j->path = text;
  j->extra = text + a;
  j->order = (unsigned char)order;
  j->day = (unsigned char)day;
  j->seq = nJobs++;
}
static void plan_catalog(const cJSON *ad, const cJSON *cat, int addon) {
  char extra[CATALOG_EXTRA_CAP], one[CATALOG_EXTRA_CAP], base[ADDON_URL_MAX], path[ADDON_URL_MAX], id[300], tail[420];
  char fold[300];
  const char *cid = js_str(cat, "id", "");
  if (strcmp(js_str(cat, "type", ""), "tv") || !*cid || addon_cat_default_extra(cat, extra, sizeof extra) < 0)
    return;
  addon_base(ad, base, sizeof base);
  addon_urlenc(cid, id, sizeof id);
  snprintf(tail, sizeof tail, "/catalog/tv/%s", id);
  addon_join(path, sizeof path, base, tail);
  unsigned maybe;
  livewords_fold(js_str(cat, "name", ""), fold, sizeof fold);
  Job j = { .addon = (unsigned char)addon };
  j.sports = livewords_sports(fold, &maybe) | maybe;
  j.sporty = (unsigned char)(j.sports || livewords_sporty(fold));
  j.paged = (unsigned char)addon_cat_extra(cat, "skip", NULL, NULL, NULL);
  j.epg = js_bool(js_obj(js_obj(ad, "manifest"), "behaviorHints"), "epgProvider", 0) &&
          addon_cat_extra(cat, "date", NULL, NULL, NULL);
  int required, others = 0;
  const cJSON *options, *g;
  addon_cat_extra(cat, "genre", &required, &options, NULL);
  if (!required || !options) {
    int f1 = j.sports >> SPORT_F1 & 1;
    job_add(&j, path, extra, j.sporty ? (f1 ? FIRST_F1 : FIRST_SPORT) : WHOLE_LIST, 0);
    if (j.epg)
      job_add(&j, path, extra, j.sporty ? SPORT_TOMORROW : LIST_TOMORROW, 1);
  }
  cJSON_ArrayForEach(g, options) {
    if (!cJSON_IsString(g) || !*g->valuestring)
      continue;
    Job k = j;
    livewords_fold(g->valuestring, fold, sizeof fold);
    unsigned named = livewords_sports(fold, &maybe) | maybe;
    k.sports |= named;
    k.sporty |= named || livewords_sporty(fold);
    snprintf(one, sizeof one, "%s", extra);
    if ((!named && !livewords_sporty(fold) && (!required || ++others > GENRES_MAX)) ||
        !catalog_extra_replace(one, "genre", g->valuestring))
      continue;
    job_add(&k, path, one, !k.sporty ? OTHER_CATEGORY : named >> SPORT_F1 & 1 ? FIRST_F1 : FIRST_SPORT, 0);
    if (k.epg && k.sporty)
      job_add(&k, path, one, SPORT_TOMORROW, 1);
  }
}
static int has_channels(const cJSON *ad) {
  const cJSON *cat;
  char extra[CATALOG_EXTRA_CAP];
  if (!sb_addon_on(ad))
    return 0;
  cJSON_ArrayForEach(cat, js_arr(js_obj(ad, "manifest"), "catalogs"))
    if (!strcmp(js_str(cat, "type", ""), "tv") && *js_str(cat, "id", "") &&
        addon_cat_default_extra(cat, extra, sizeof extra) >= 0)
      return 1;
  return 0;
}
int livefind_available(void) {
  static unsigned seen;
  static int available;
  if (seen != store_serial()) {
    const cJSON *ad;
    seen = store_serial();
    available = 0;
    cJSON_ArrayForEach(ad, sb_addons())
      if (has_channels(ad)) {
        available = 1;
        break;
      }
  }
  return available;
}
static void lanes_stop(void) {
  for (int i = 0; i < LANES; i++) {
    Lane *l = &lanes[i];
    l->serial++;
    if (l->request)
      net_cancel(l->request);
    if (l->json)
      net_json_free(l->json);
    if (l->request || l->json)
      jobs[l->job].busy = 0; /* its page is asked for again */
    l->request = 0;
    l->json = NULL;
  }
}
static void forget(void) {
  lanes_stop();
  for (int i = 0; i < nChannels; i++) {
    free(channels[i].text);
    free(channels[i].shows);
  }
  free(channels);
  free(slots);
  channels = NULL;
  slots = NULL;
  nChannels = 0;
  bytes = 0;
  passAt = 0;
  held = changed = 0;
  jobs_clear();
  nAddons = 0;
  signature = planned = 0;
  version++;
}
void livefind_reset(void) {
  forget();
}
/* The list of requests follows the addons that are on. Returns 0 when there is nothing to ask. */
static int plan(void) {
  if (scope != store_scope_serial()) {
    forget();
    scope = store_scope_serial();
  }
  if (planned == store_serial() && held)
    return nJobs > 0;
  planned = store_serial();
  unsigned now = 2166136261u;
  const cJSON *ad, *cat;
  /* What the plan is made from, without making it: most writes to the store change none of it. */
  cJSON_ArrayForEach(ad, sb_addons()) {
    if (!has_channels(ad))
      continue;
    now = (now ^ hash_str(js_str(ad, "transportUrl", ""))) * 16777619u;
    cJSON_ArrayForEach(cat, js_arr(js_obj(ad, "manifest"), "catalogs")) {
      if (strcmp(js_str(cat, "type", ""), "tv"))
        continue;
      const cJSON *options = NULL, *g;
      now = (now ^ hash_str(js_str(cat, "id", ""))) * 16777619u +
            (unsigned)addon_cat_extra(cat, "date", NULL, NULL, NULL) * 2 +
            (unsigned)addon_cat_extra(cat, "skip", NULL, NULL, NULL);
      addon_cat_extra(cat, "genre", NULL, &options, NULL);
      cJSON_ArrayForEach(g, options)
        if (cJSON_IsString(g))
          now = (now ^ hash_str(g->valuestring)) * 16777619u;
    }
  }
  if (held && now == signature)
    return nJobs > 0;
  unsigned serial = planned;
  forget();
  planned = serial;
  signature = now;
  int mb = plat_mem_total_mb();
  int small = mb > 0 && mb <= 2100;
  channelsCap = small ? CHANNELS_MAX * 3 / 4 : CHANNELS_MAX;
  bytesMax = (size_t)(small ? 6 : 10) * 1024 * 1024;
  channels = calloc((size_t)channelsCap, sizeof *channels);
  slots = calloc(SLOTS, sizeof *slots);
  if (!channels || !slots) {
    forget();
    planned = serial; /* not again until something changes */
    held = 1;
    return 0;
  }
  held = 1;
  cut = 0;
  cJSON_ArrayForEach(ad, sb_addons()) {
    if (!has_channels(ad) || nAddons >= ADDONS_MAX)
      continue;
    Addon *a = &addons[nAddons];
    memset(a, 0, sizeof *a);
    const char *name = addon_name(ad);
    size_t n = whole(name, sizeof a->name - 1);
    memcpy(a->name, name, n);
    a->name[n] = 0;
    cJSON_ArrayForEach(cat, js_arr(js_obj(ad, "manifest"), "catalogs"))
      plan_catalog(ad, cat, nAddons);
    nAddons++;
  }
  qsort(jobs, (size_t)nJobs, sizeof *jobs, by_order);
  return nJobs > 0;
}

/* ---- loading ---- */
static void begin_pass(time_t now) {
  lanes_stop();
  pass++;
  passAt = now;
  asks = 0;
  cut = nJobs >= JOBS_MAX;
  for (int i = 0; i < nJobs; i++) {
    Job *j = &jobs[i];
    j->skip = j->pages = j->tries = j->plain = j->busy = j->done = j->failed = 0;
    j->last = 0;
    j->retry = 0;
    /* The rest of the evening is in today's list for most of the day. */
    if (j->order == LIST_TOMORROW && now % 86400 < 16 * 3600)
      j->done = 1;
  }
  for (int i = 0; i < nAddons; i++)
    addons[i].failures = 0;
}
static void job_failed(Job *j, int status) {
  Addon *a = &addons[j->addon];
  j->busy = 0;
  if (j->epg && !j->plain && !j->day && !j->pages && (status || j->tries)) {
    j->plain = 1; /* the channels are still worth having without their times */
    return;
  }
  j->tries++;
  if (status != 200 && !j->day && !a->failures++)
    changed = 1;
  if (!j->day && (status == 0 || status >= 500) && j->tries < 3) {
    /* The addon itself may be down for a moment: its other lists wait as well, so that does not use up its chances. */
    a->pause = SDL_GetTicks() + 5000u;
    j->retry = SDL_GetTicks() + 5000u * (unsigned)(j->tries * j->tries);
    if (!j->pages)
      j->plain = 0;
    return;
  }
  j->done = 1;
  j->failed = !j->day;
  changed |= j->failed;
}
/* Asked and answering. An addon that did not answer is asked again by itself, but nobody waits for it. */
static int answers(const Job *j) {
  return !addons[j->addon].failures;
}
static void on_page(int status, const unsigned char *body, size_t len, void *ud) {
  unsigned tag = (unsigned)(uintptr_t)ud;
  Lane *l = &lanes[tag % LANES];
  if (l->serial != tag / LANES)
    return;
  l->request = 0;
  Job *j = &jobs[l->job];
  cJSON *json = status == 200 && body && len ? net_json(body) : NULL;
  const cJSON *rows = js_arr(json, "metasDetailed");
  if (!rows)
    rows = js_arr(json, "metas");
  if (!rows || (!rows->child && j->epg && !j->plain && !j->pages && !j->day)) {
    fprintf(stderr, "[livefind] page http=%d bytes=%zu unusable\n", status, len);
    net_json_free(json);
    job_failed(j, status);
    return;
  }
  changed |= !answers(j);
  addons[j->addon].failures = 0;
  l->json = json;
  l->row = rows->child;
  l->rows = 0;
  l->hash = 1;
}
static void page_done(Lane *l) {
  Job *j = &jobs[l->job];
  net_json_free(l->json);
  l->json = NULL;
  j->busy = 0;
  j->tries = 0;
  j->pages++;
  j->skip += l->rows;
  /* A short page is legal. The end is a page with nothing in it, or the same page again. */
  if (!l->rows || !j->paged || l->hash == j->last)
    j->done = 1;
  else if (j->pages >= PAGES_MAX || nChannels >= channelsCap)
    j->done = cut = 1;
  j->last = l->hash;
}
static void read_pages(time_t now) {
  int left = SLICE_CHANNELS;
  Uint64 stop = SDL_GetPerformanceCounter() + SDL_GetPerformanceFrequency() * SLICE_MS / 1000;
  for (int i = 0; i < LANES; i++) {
    Lane *l = &lanes[i];
    if (!l->json)
      continue;
    while (l->row && left > 0) {
      left--;
      take(&jobs[l->job], l->row, now);
      l->hash = l->hash * 31 + hash_str(js_str(l->row, "id", js_str(l->row, "_id", "")));
      l->rows++;
      l->row = l->row->next;
      if (SDL_GetPerformanceCounter() > stop)
        left = 0;
    }
    if (!l->row)
      page_done(l);
  }
}
static Job *next_job(void) {
  Uint32 t = SDL_GetTicks();
  for (int i = 0; i < nJobs && asks < ASKS_MAX; i++) {
    Job *j = &jobs[i];
    const Addon *a = &addons[j->addon];
    if (!j->done && !j->busy && a->failures < GIVE_UP && (!a->failures || (Sint32)(t - a->pause) >= 0) &&
        (!j->retry || (Sint32)(t - j->retry) >= 0))
      return j;
  }
  return NULL;
}
static void ask(time_t now) {
  int most = plat_mem_total_mb();
  most = most > 0 && most < 1200 ? 1 : LANES;
  for (int i = 0; i < most; i++) {
    Lane *l = &lanes[i];
    Job *j = l->request || l->json ? NULL : next_job();
    if (!j)
      continue;
    char url[ADDON_URL_MAX + 256];
    if (!tvguide_url(j->path, j->extra, j->epg && !j->plain ? now + j->day * 86400 : 0, j->skip, url, sizeof url)) {
      j->done = 1;
      continue;
    }
    asks++;
    j->busy = 1;
    j->retry = 0;
    l->job = (int)(j - jobs);
    l->serial = (l->serial + 1) % (UINT32_MAX / LANES);
    l->request = net_addon_get(url, 15000, 1, 4u * 1024 * 1024, on_page, (void *)(uintptr_t)(l->serial * LANES + (unsigned)i));
    if (!l->request)
      job_failed(j, 0);
  }
  if (asks >= ASKS_MAX)
    cut = 1;
}
/* A channel the addons no longer list goes away once everything has been asked again. */
static void settle(void) {
  for (int i = 0; i < nJobs; i++)
    if (!jobs[i].done || jobs[i].failed)
      return;
  if (cut)
    return;
  for (int i = 0; i < nChannels; i++)
    if (!channels[i].gone && channels[i].pass != pass) {
      channels[i].gone = 1;
      changed = 1;
    }
}
void livefind_want(void) {
  wanted = SDL_GetTicks();
  awake = 1;
  if (!plan())
    return;
  time_t now = CLOCK();
  if (now <= 0)
    return;
  if (!passAt || now < passAt || now - passAt >= FRESH || now / 86400 != passAt / 86400)
    begin_pass(now);
  int busy = lanes[0].json || lanes[1].json;
  read_pages(now);
  ask(now);
  if (busy && !lanes[0].json && !lanes[1].json)
    settle();
  if (changed && (wanted - bumped > 600 || !livefind_loading())) {
    changed = 0;
    bumped = wanted;
    version++;
  }
}
int livefind_loading(void) {
  if (!awake)
    return 0;
  for (int i = 0; i < LANES; i++)
    if (lanes[i].json || (lanes[i].request && answers(&jobs[lanes[i].job])))
      return 1;
  const Job *j = passAt ? next_job() : NULL;
  return j && answers(j);
}
unsigned livefind_version(void) {
  if (scope != store_scope_serial() && nChannels)
    forget(); /* never answers with another profile's channels */
  return version;
}
void livefind_retry(void) {
  for (int i = 0; i < nJobs; i++)
    if (jobs[i].failed || jobs[i].retry)
      jobs[i].done = jobs[i].failed = jobs[i].tries = jobs[i].retry = 0;
  for (int i = 0; i < nAddons; i++)
    addons[i].failures = 0;
  changed = 1;
}
void livefind_rest(void) {
  if (!awake && !held)
    return;
  Uint32 idle = SDL_GetTicks() - wanted;
  if (awake && idle > REST_MS) {
    awake = 0;
    lanes_stop();
  }
  if (idle > FORGET_MS || (held && scope != store_scope_serial()))
    forget();
}

/* ---- answers ---- */
static const char *show_text(const Channel *c, uint16_t at) {
  return (const char *)c->shows + at;
}
static void show_out(TvShow *out, const Channel *c, const Show *s) {
  memset(out, 0, sizeof *out);
  if (!s)
    return;
  out->start = (time_t)s->start;
  out->end = (time_t)s->end;
  snprintf(out->title, sizeof out->title, "%s", show_text(c, s->title));
}
static const Show *show_now(const Channel *c, time_t now) {
  const Show *found = NULL;
  for (int i = 0; i < c->count && c->shows[i].start <= (uint32_t)now; i++)
    if (c->shows[i].end > (uint32_t)now)
      found = &c->shows[i];
  return found;
}
static unsigned show_sports(const Channel *c, const Show *s) {
  return s->sports | (c->sporty ? s->maybe : 0);
}
int livefind_find(const char *id) {
  if (!slots || scope != store_scope_serial())
    return -1;
  int i = slots[slot_of(id)] - 1;
  return channel_at(i) ? i : -1;
}
const char *livefind_id(int channel) {
  const Channel *c = channel_at(channel);
  return c ? c->text : "";
}
const char *livefind_name(int channel) {
  const Channel *c = channel_at(channel);
  return c ? c->text + c->name : "";
}
const char *livefind_picture(int channel) {
  const Channel *c = channel_at(channel);
  return !c ? "" : c->text[c->logo] ? c->text + c->logo : c->text + c->poster;
}
const char *livefind_source(int channel) {
  const Channel *c = channel_at(channel);
  return c ? addons[c->addon].name : "";
}
int livefind_item(int channel, Item *out) {
  const Channel *c = channel_at(channel);
  memset(out, 0, sizeof *out);
  if (!c)
    return 0;
  snprintf(out->id, sizeof out->id, "%s", c->text);
  snprintf(out->type, sizeof out->type, "tv");
  snprintf(out->name, sizeof out->name, "%s", c->text + c->name);
  snprintf(out->logo, sizeof out->logo, "%s", c->text + c->logo);
  snprintf(out->poster, sizeof out->poster, "%s", c->text + c->poster);
  snprintf(out->background, sizeof out->background, "%s", c->text + c->background);
  snprintf(out->description, sizeof out->description, "%s", c->text + c->about);
  return 1;
}
typedef struct {
  uint32_t rank; /* what orders it within its group */
  int16_t channel;
  signed char show; /* -1: no times */
  unsigned char group, byShow, live;
} Found;
static int by_rank(const void *a, const void *b) {
  const Found *x = a, *y = b;
  return x->group != y->group ? x->group - y->group : x->rank != y->rank ? (x->rank > y->rank ? 1 : -1)
         : x->channel != y->channel ? x->channel - y->channel : x->show - y->show;
}
enum { ON_NOW, LATER, NAMED };
int livefind_query(const char *q, time_t now, LiveHit *out, int max) {
  LiveQuery lq;
  if (max <= 0 || !livefind_version() || !nChannels || !livewords_query(q, &lq))
    return 0;
  Found *found = malloc((size_t)nChannels * sizeof *found);
  if (!found)
    return 0;
  unsigned all = livewords_all(&lq);
  int n = 0, named = 0;
  for (int i = 0; i < nChannels; i++) {
    const Channel *c = &channels[i];
    if (c->gone)
      continue;
    const char *name = c->text + c->fold;
    unsigned byName = 0;
    for (int t = 0; t < lq.n; t++)
      byName |= livewords_match(&lq, name, c->sports, 1u << t);
    unsigned need = byName == all ? all : all & ~byName; /* what the programme has to bring */
    Found f = { .channel = (int16_t)i, .show = -1, .group = NAMED };
    for (int s = 0; s < c->count; s++) {
      const Show *sh = &c->shows[s];
      if (sh->end <= (uint32_t)now)
        continue;
      if (livewords_match(&lq, show_text(c, sh->fold), show_sports(c, sh), need) == need) {
        f.live = sh->start <= (uint32_t)now;
        f.group = f.live ? ON_NOW : LATER;
        f.rank = f.live ? !c->sporty : sh->start;
        f.show = (signed char)s;
        f.byShow = 1;
        break;
      }
    }
    if (!f.byShow) {
      if (byName != all)
        continue;
      const Show *sh = show_now(c, now);
      f.show = sh ? (signed char)(sh - c->shows) : -1;
      f.live = sh != NULL;
      size_t len = strlen(lq.text);
      f.rank = !strcmp(name, lq.text) ? 0 : !strncmp(name, lq.text, len) ? 1 : 2;
      named++;
    }
    found[n++] = f;
  }
  qsort(found, (size_t)n, sizeof *found, by_rank);
  /* A few channels by name are kept in sight even when tonight's programmes would fill the list. */
  int first = n - named, keep = named < max / 4 ? named : max / 4, written = 0;
  if (first > max - keep)
    first = max - keep;
  for (int i = 0; i < n && written < max; i++) {
    if (i == first)
      i = n - named;
    if (i >= n)
      break;
    LiveHit *h = &out[written++];
    const Channel *c = &channels[found[i].channel];
    livefind_item(found[i].channel, &h->channel);
    show_out(&h->show, c, found[i].show >= 0 ? &c->shows[found[i].show] : NULL);
    h->byShow = found[i].byShow;
    h->live = found[i].live;
    snprintf(h->source, sizeof h->source, "%s", addons[c->addon].name);
  }
  free(found);
  return written;
}
enum { MATCH_NOW, FEW_CHANNELS, MATCH_LATER, MANY_CHANNELS };
#define FEW 6
int livefind_sport(int sport, time_t now, LiveRow *out, int max) {
  if (max <= 0 || !livefind_version() || !nChannels || sport < 0 || sport > SPORT_COUNT)
    return 0;
  int cap = nChannels + 1024, n = 0, others = 0;
  Found *found = malloc((size_t)cap * sizeof *found);
  if (!found)
    return 0;
  unsigned bit = 1u << sport;
  for (int i = 0; i < nChannels; i++) {
    const Channel *c = &channels[i];
    if (c->gone)
      continue;
    int own = sport == SPORT_COUNT ? c->sporty : (c->sports & bit) != 0, shown = 0;
    for (int s = 0; s < c->count && sport < SPORT_COUNT && n < cap; s++) {
      const Show *sh = &c->shows[s];
      unsigned about = show_sports(c, sh);
      /* Formula 1 channels are few, so all they show is worth seeing; a football channel's talk shows are not. */
      int byShow = (about & bit) != 0;
      if (sh->end <= (uint32_t)now || (!byShow && !(own && !about && sport == SPORT_F1)))
        continue;
      int live = sh->start <= (uint32_t)now;
      if (live && !byShow)
        continue; /* with the channels below */
      if (n - others >= 1024 && !live)
        break;
      found[n++] = (Found){ .channel = (int16_t)i, .show = (signed char)s, .byShow = (unsigned char)byShow,
                            .live = (unsigned char)live, .group = live ? MATCH_NOW : MATCH_LATER,
                            .rank = live ? (uint32_t)(own ? 0 : c->sporty ? 1 : 2) : sh->start };
      shown |= live;
    }
    const Show *sh = show_now(c, now);
    unsigned about = sh ? show_sports(c, sh) : 0;
    if (!own || shown || n >= cap || (sport < SPORT_COUNT && about && !(about & bit)))
      continue; /* a football channel showing golf is no answer to football */
    others++;
    found[n++] = (Found){ .channel = (int16_t)i, .show = sh ? (signed char)(sh - c->shows) : -1, .live = sh != NULL,
                          .group = MANY_CHANNELS, .rank = sh == NULL };
  }
  if (others <= FEW)
    for (int i = 0; i < n; i++)
      if (found[i].group == MANY_CHANNELS)
        found[i].group = FEW_CHANNELS;
  qsort(found, (size_t)n, sizeof *found, by_rank);
  if (n > max)
    n = max;
  for (int i = 0; i < n; i++) {
    const Channel *c = &channels[found[i].channel];
    out[i].channel = found[i].channel;
    out[i].live = found[i].live;
    out[i].byShow = found[i].byShow;
    show_out(&out[i].show, c, found[i].show >= 0 ? &c->shows[found[i].show] : NULL);
  }
  free(found);
  return n;
}
unsigned livefind_sports(time_t now) {
  unsigned got = 0;
  if (!livefind_version())
    return 0;
  for (int i = 0; i < nChannels; i++) {
    const Channel *c = &channels[i];
    if (c->gone)
      continue;
    if (c->sporty)
      got |= 1u << SPORT_COUNT;
    for (int s = 0; s < c->count; s++)
      if (c->shows[s].end > (uint32_t)now)
        got |= show_sports(c, &c->shows[s]);
    const Show *sh = show_now(c, now);
    unsigned about = sh ? show_sports(c, sh) : 0;
    got |= about ? c->sports & about : c->sports;
  }
  return got;
}
void livefind_info(LiveInfo *out) {
  memset(out, 0, sizeof *out);
  if (!livefind_version())
    return;
  static int has[ADDONS_MAX], timed[ADDONS_MAX];
  memset(has, 0, sizeof has);
  memset(timed, 0, sizeof timed);
  for (int i = 0; i < nChannels; i++)
    if (!channels[i].gone) {
      out->channels++;
      has[channels[i].addon] = 1;
      timed[channels[i].addon] |= channels[i].count > 0;
    }
  for (int i = 0; i < nAddons; i++) {
    int failed = addons[i].failures > 0;
    for (int k = 0; k < nJobs; k++)
      failed |= jobs[k].addon == i && jobs[k].failed;
    out->addons += has[i];
    out->failed += failed;
    if (has[i] && !timed[i] && !failed) {
      if (!out->silent++)
        snprintf(out->silentName, sizeof out->silentName, "%s", addons[i].name);
    }
  }
  out->partial = cut;
}
