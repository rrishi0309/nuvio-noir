/* The best-stream scoring on captured addon answers: prints every stream's score and the pick as JSON, for
   tests/best/compare.js to hold against the web app's own functions.
   best_test <fixture.json> <maxRes> <hdr> <dv> <av1> <dts> <truehd> <mbps> */
#include "core/best.h"
#include "core/soundpath.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* what the scoring needs from the rest of the app */
static char tbuf[4][256]; static int tn;
const char *T(const char *en) { return en; }
const char *T1(const char *en, const char *k, const char *v) {
  char *o = tbuf[tn++ & 3], key[40]; snprintf(key, sizeof key, "{%s}", k); const char *p = strstr(en, key);
  if (!p) snprintf(o, 256, "%s", en); else snprintf(o, 256, "%.*s%s%s", (int)(p - en), en, v, p + strlen(key)); return o; }
const TvCaps *best_caps(void) { return NULL; }
double best_net_mbps(void) { return 0; }
static int prefer;
int best_prefer_dolby(void) { return prefer; }

static void dolby_test(void) {
  TvCaps tv = { .maxRes = 2160, .hdr = 1, .dv = 1, .av1 = 1 };
  Stream sdr = { .title = "2160p SDR AC3 5.1 12 GB", .url = "https://example.com/sdr" };
  Stream hdr = { .title = "2160p HDR10+ BluRay AC3 5.1 12 GB", .url = "https://example.com/hdr" };
  Stream hdr10 = { .title = "2160p HDR10 BluRay AC3 5.1 12 GB", .url = "https://example.com/hdr10" };
  Stream dv = { .title = "2160p DolbyVision DDP 5.1 12 GB", .url = "https://example.com/dv" };
  Stream ddp = { .title = "2160p DV E-AC-3 JOC 5.1 12 GB", .url = "https://example.com/ddp" };
  Stream thd = { .title = "2160p DV HDR10 TrueHD Atmos 7.1 12 GB", .url = "https://example.com/thd" };
  Stream both = { .title = "2160p DV TrueHD Atmos 7.1 / DDP 5.1 12 GB", .url = "https://example.com/both" };
  Stream remux = { .title = "2160p DV HDR10 REMUX TrueHD Atmos 7.1 / DD 5.1 46 GB", .url = "https://example.com/remux" };
  Stream dts = { .title = "2160p HDR10 DTS-HD MA 5.1 12 GB", .url = "https://example.com/dts" };
  Stream heavy = { .title = "2160p DV TrueHD Atmos 7.1", .size = 80.0 * 1024 * 1048576, .url = "https://example.com/heavy" };
  BestRate r, plain; BestFacts f;
  prefer = 1;
  assert(best_rate(&hdr10, &tv, 80, 100, &plain));
  assert(best_rate(&hdr, &tv, 80, 100, &r) && r.sc == plain.sc);
  const Stream *hdrs[] = { &hdr10, &hdr };
  assert(best_pick(hdrs, 2, 100, &tv, 80, &r) == &hdr10);
  const Stream *pics[] = { &sdr, &hdr, &dv };
  assert(best_pick(pics, 3, 100, &tv, 80, &r) == &dv);
  tv.dv = 0;
  assert(best_pick(pics, 3, 100, &tv, 80, &r) == &hdr);
  assert(!strstr(r.sum, "DV"));
  tv.dv = 1;
  const Stream *sounds[] = { &dv, &thd, &both, &ddp };
  assert(best_pick(sounds, 4, 100, &tv, 80, &r) == &ddp);
  assert(strstr(r.sum, "EAC3 Atmos"));
  assert(best_rate(&both, &tv, 80, 100, &r) && !r.mute && strstr(r.sum, "EAC3") && strstr(r.sum, "Plays as DD+ 5.1 here"));
  assert(best_rate(&thd, &tv, 80, 100, &r) && r.mute && strstr(r.sum, "Plays as DD 5.1 here"));
  const Stream *flexconnect[] = { &remux, &ddp };
  assert(best_pick(flexconnect, 2, 100, &tv, 120, &r) == &ddp);
  assert(best_rate(&remux, &tv, 120, 100, &r) && !r.mute && strstr(r.sum, "DD 5.1 here"));
  best_facts(&remux, &tv, 120, 100, &f);
  assert(!strcmp(f.warn, "Plays as DD 5.1 here") && !strstr(f.facts, "Atmos"));
  best_facts(&both, &tv, 80, 100, &f); assert(!strcmp(f.warn, "Plays as DD+ 5.1 here"));
  best_facts(&thd, &tv, 80, 100, &f);
  assert(!strcmp(f.warn, "Plays as DD 5.1 here") && strstr(f.facts, "AC3 5.1") && !strstr(f.facts, "TrueHD"));
  tv.truehd = 1; tv.pass = SOUND_PASS_TRUEHD | SOUND_PASS_DTS | SOUND_PASS_DTSHD;
  assert(best_pick(sounds, 4, 100, &tv, 80, &r) == &thd);
  assert(strstr(r.sum, "TrueHD Atmos"));
  best_facts(&thd, &tv, 80, 100, &f); assert(!f.warn[0]);
  assert(best_rate(&dts, &tv, 80, 100, &r) && !r.mute);
  best_facts(&dts, &tv, 80, 100, &f); assert(!f.warn[0]);
  tv.pass &= ~SOUND_PASS_DTSHD;
  assert(best_rate(&dts, &tv, 80, 100, &r) && r.mute);
  const Stream *limits[] = { &heavy, &ddp };
  assert(best_pick(limits, 2, 100, &tv, 80, &r) == &ddp);
  assert(!best_pick(limits, 1, 100, &tv, 80, &r));
  ddp.p2p = 1; snprintf(ddp.title, sizeof ddp.title, "2160p DV DDP Atmos 5.1 12 GB · 100 seeds");
  assert(best_pick(limits, 2, 100, &tv, 80, &r) == &ddp);
  prefer = 0;
  assert(best_pick(limits, 1, 100, &tv, 80, &r) == &heavy);
  puts("Dolby Vision and Atmos ranking passed");
}

static char *read_all(const char *p) { FILE *f = fopen(p, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); char *b = malloc(n + 1); b[fread(b, 1, n, f)] = 0; fclose(f); return b; }
static const char *jstr(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static void jout(const char *s) { putchar('"'); for (; *s; s++) { if (*s == '"' || *s == '\\') printf("\\%c", *s); else if ((unsigned char)*s < 0x20) printf("\\u%04x", *s); else putchar(*s); } putchar('"'); }

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--dolby-test")) { dolby_test(); return 0; }
  if (argc < 9) { fprintf(stderr, "usage: best_test fixture maxRes hdr dv av1 dts truehd mbps\n"); return 2; }
  char *txt = read_all(argv[1]); cJSON *j = txt ? cJSON_Parse(txt) : NULL; if (!j) { fprintf(stderr, "bad fixture\n"); return 2; }
  TvCaps c = { atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), atoi(argv[6]), atoi(argv[7]), 0 }; double mbps = atof(argv[8]);
  double dur = cJSON_GetObjectItemCaseSensitive(j, "dur")->valuedouble;
  Stream *all = calloc(2000, sizeof *all); int n = 0; const cJSON *ad, *s;
  /* the streams as the app reads an addon's answer (stremio.c on_streams), without its 40-per-addon cap */
  cJSON_ArrayForEach(ad, cJSON_GetObjectItemCaseSensitive(j, "addons")) cJSON_ArrayForEach(s, cJSON_GetObjectItemCaseSensitive(ad, "streams")) {
    Stream *o = &all[n]; const char *url = jstr(s, "url"), *ih = jstr(s, "infoHash");
    if (url) snprintf(o->url, sizeof o->url, "%s", url); else if (ih) { snprintf(o->url, sizeof o->url, "p2p://%s/0?", ih); o->p2p = 1; } else continue;
    snprintf(o->addon, sizeof o->addon, "%s", jstr(ad, "name")); snprintf(o->name, sizeof o->name, "%s", jstr(s, "name") ? jstr(s, "name") : "");
    const char *t = jstr(s, "title") ? jstr(s, "title") : jstr(s, "description"); snprintf(o->title, sizeof o->title, "%s", t ? t : "");
    const cJSON *bh = cJSON_GetObjectItemCaseSensitive(s, "behaviorHints"); const char *fn = bh ? jstr(bh, "filename") : NULL; snprintf(o->filename, sizeof o->filename, "%s", fn ? fn : "");
    n++; }
  printf("{\"rates\":[");
  for (int i = 0; i < n; i++) { BestRate r; if (i) putchar(',');
    if (!best_rate(&all[i], &c, mbps, dur, &r)) { printf("null"); continue; }
    printf("[%.6f,%.6f,%.6f,", r.sc, r.need, r.cap); jout(r.sum); putchar(']'); }
  const Stream **l = malloc(n * sizeof *l); for (int i = 0; i < n; i++) l[i] = &all[i];
  BestRate r; const Stream *b = best_pick(l, n, dur, &c, mbps, &r);
  printf("],\"pick\":%d", b ? (int)(b - all) : -1);
  if (b) { printf(",\"sum\":"); jout(r.sum); char info[2048]; best_stream_info(b, info, sizeof info); printf(",\"info\":"); jout(info); }
  printf("}\n");
  free(l); free(all); cJSON_Delete(j); free(txt); return 0;
}
