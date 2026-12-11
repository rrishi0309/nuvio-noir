/* Nuvio Noir's Sources (homeStyle 4; docs/design/SPEC.md 3.3). #included once by streams.c, after its own drawing (it
   needs the sheet's statics; a .c would be built twice by tools/build.sh). Under Noir streams.c hands it the keys, the
   tick and the drawing; the data (each addon's answer, the 600 s reuse, the resumed stream) stay streams.c's. What it has:
   - a page of its own on black, the title's backdrop at 12% behind the left column only (the page under it is not
     drawn once it is all in: streams_covers);
   - the left column (104-664): the title's art, the episode line on 228, the Your setup card on 290 (the picture this
     TV shows, the sound path in section 5's words, the measured line or a Measure button), each addon's state from 600;
   - the right column (704-1824): "Sources" and how many came, the filter chips with their counts on 136, the Best for
     this TV card on 208 (its chips and why), then a row a source in fixed columns (a resumed one first); the ones that
     need a download folded at the end ("Needs download (N)", OK opens them). Cams are left out;
   - OK plays a row, held its details; Yellow sorts (best, size, resolution), Blue keeps the Instant ones.
   Each stream's facts are worked out once (core/fmtfacts.c, core/best.c), a few a frame within a time budget, so a
   big answer never costs a frame; the list is made again only when they or the filter change. */
#include "ui/noirkit.h"
#include "ui/fmtchips.h"
#include "ui/strip.h"
#include "ui/img.h"
#include "ui/motion.h"
#include "core/soundpath.h"
#include "screens/board.h"
#include "screens/detail.h"

#define SN_LW 560.0f      /* the left column, from the gutter */
#define SN_LOGO_W 480.0f
#define SN_LOGO_H 140.0f
#define SN_LOGO_FOOT 214.0f
#define SN_EP_Y 228.0f
#define SN_SET_Y 290.0f   /* Your setup */
#define SN_SET_H 260.0f
#define SN_ADD_Y 600.0f   /* the addons */
#define SN_ADD_LH 36.0f
#define SN_RX 704.0f      /* the right column */
#define SN_RW 1120.0f
#define SN_HEAD_Y 72.0f
#define SN_CHIP_Y 136.0f
#define SN_CHIP_H 48.0f
#define SN_LIST_Y 208.0f  /* the list's top (the Best card's) and its foot */
#define SN_LIST_B 1040.0f
#define SN_BEST_H 160.0f
#define SN_ROW_H 96.0f
#define SN_FOLD_H 72.0f
#define SN_GAP 12.0f
#define SN_PAD 24.0f      /* inside a row */
#define SN_RCHIP 36.0f    /* a row's chips */
#define SN_MAXR 400       /* rows listed, the folded ones too */
#define SN_BUDGET 0.002   /* seconds a frame for new streams' facts */
#define SN_IPAD 36.0f     /* the details panel */
/* a row's fixed columns, from its inner left: resolution (88), range (240), sound (300), size and Mb/s (112 each,
   right-aligned: these are right edges), the service chip */
#define SN_C_RES 0.0f
#define SN_C_RANGE 104.0f
#define SN_C_AUDIO 360.0f
#define SN_C_SIZE 788.0f
#define SN_C_RATE 916.0f
#define SN_C_SVC 940.0f

enum { SK_RESUME, SK_BEST, SK_ROW, SK_FOLD, SK_DL };
enum { SF_ALL, SF_4K, SF_DV, SF_ATMOS, SF_INSTANT, SF_25GB, SF_ADDON }; /* the filters; an addon's is SF_ADDON + its group */
enum { FL_4K = 1, FL_DV = 2, FL_ATMOS = 4, FL_INST = 8, FL_25 = 16, FL_DL = 32, FL_OUT = 64, FL_CAM = 128 };
enum { SO_BEST, SO_SIZE, SO_RES, SO_N };
/* a stream's facts as its row shows them, worked out once */
typedef struct { char res[24], range[64], audio[80], svc[24], size[24], rate[24], rel[256], why[160];
  NkChip resS, rangeS, audioS; NxInk rangeI, audioI, svcI; double sc, mb, born; int resN; unsigned fl; } SnFact;
#define SN_CHIPS (SF_ADDON + MAXG)
static struct {
  unsigned tok; int capsK; double mbpsK; SnFact *fc[MAXG]; int nf[MAXG], nv[MAXG], cap[MAXG]; int dirty; /* the facts, per group in its order (nv: still good) */
  int kind[SN_MAXR], g[SN_MAXR], i[SN_MAXR]; float iy[SN_MAXR], ih[SN_MAXR]; int n, idx, zone, moved; /* zone: 0 the list, 1 the chips, 2 Measure */
  int bestG, bestI, ndl, fold, found, flt, sort; double enterAt; Tween scroll, chipOff;
  int chip[SN_CHIPS], chipN[SN_CHIPS], nchip, ci; char chipL[SN_CHIPS][100], chipC[SN_CHIPS][12]; float chipW[SN_CHIPS], chipX[SN_CHIPS], chipsW;
  char head[160]; int hFound, hPend, hLoad, hSort; unsigned hLg;                       /* "38 found · 2 add-ons still looking" */
  char setPic[96], setSnd[2][64], setLine[64]; int setK; double setM; unsigned setLg;  /* Your setup's words */
  int nad; char adName[WARM_GROUPS][96]; char adNote[WARM_GROUPS][24]; int adSt[WARM_GROUPS]; /* each addon: 0 answered, 1 looking, 2 no answer */
  char logo[512], bg[512];
  int hold, swell; double holdAt;                                                         /* OK held on a row: its details */
  int info, infoG, infoI, infoKind; Tween infoK, infoY; float infoFrom[4], infoTo[4], infoH; char infoT[120], infoSub[320], infoLbl[3][32];
} SN;
static int sn_on(void) { return board_noir() && !overP; } /* (over the playing picture, held in All channels: Origin's sheet, a little smaller) */
int streams_covers(void) { return sn_on() && S.open && !S.closing && S.op.v >= 0.999f && app_overlay == &sheet; } /* (something over it: the page drawn as usual) */
static float sn_mx(float x, float w) { return app_rtl() ? SB_W - x - w : x; }
/* text at x (its left, or its right edge when right), mirrored for a right-to-left language */
static float sn_text(const char *t, float x, float y, NxType ty, int wt, uint32_t c, float maxW, int right) {
  int rtl = app_rtl(); return text_draw(t, rtl ? SB_W - x : x, y, ty.px, wt, c, ty.track, maxW, (right ^ rtl) ? ALIGN_RIGHT : ALIGN_LEFT); }
static float sn_chip(float x, float y, float h, const char *t, NxInk ink, NkChip st, float a) {
  if (!t[0]) return 0; float w = app_rtl() ? nk_chip_w(t, h) : 0; return nk_chip(app_rtl() ? SB_W - x - w : x, y, h, t, ink, st, a); }
static const Stream *sn_stream(int g, int i) { return g >= 0 && g < S.ng && i >= 0 && i < S.groups[g].n ? &S.groups[g].items[i] : NULL; }
static const SnFact *sn_fact_of(int g, int i) { return g >= 0 && g < MAXG && i >= 0 && i < SN.nf[g] ? &SN.fc[g][i] : NULL; }
static double sn_dur(void) { return best_dur(sb_meta_cached(S.type, S.id), S.type); }
static void sn_reset(void) { for (int g = 0; g < MAXG; g++) { free(SN.fc[g]); SN.fc[g] = NULL; SN.nf[g] = SN.nv[g] = SN.cap[g] = 0; }
  SN.tok = S.tok; SN.n = SN.idx = 0; SN.flt = SF_ALL; SN.sort = SO_BEST; SN.fold = 0; SN.moved = 0; SN.ci = 0; SN.dirty = 1; SN.bestG = -1; }
/* opened (streams_show): the focus on the best, the list from its top; the title's art and backdrop */
static void sn_open(const char *type, const char *id) {
  SN.zone = 0; SN.moved = 0; SN.hold = 0; SN.info = 0; tween_set(&SN.infoK, 0); tween_set(&SN.scroll, 0); SN.enterAt = app_now() + 0.06; SN.dirty = 1;
  const char *dl = detail_logo_url(id); const cJSON *m = sb_meta_cached(type, id);
  if (dl) snprintf(SN.logo, sizeof SN.logo, "%s", dl);
  else { Item it; memset(&it, 0, sizeof it); snprintf(it.id, sizeof it.id, "%s", id); snprintf(it.logo, sizeof it.logo, "%s", js_str(m, "logo", "")); sb_logo_of(&it, SN.logo, sizeof SN.logo); }
  const char *bc = SCR == SCR_DETAIL ? bg_current() : NULL; snprintf(SN.bg, sizeof SN.bg, "%s", bc && *bc ? bc : js_str(m, "background", "")); }
static void sn_rebuild(void) { SN.dirty = 1; } /* (an answer came: the list again on the next tick, once however many came) */

/* ---- the facts ---- */
static void sn_fact(const Stream *s, double dur, SnFact *o) {
  double born = o->born; memset(o, 0, sizeof *o); o->born = born;
  FmtFactsInput in; fc_input(&in, dur); FmtFacts f; fmtfacts(s, &in, &f);
  char label[2048]; BestSource b; best_stream_info(s, label, sizeof label); best_source(s, label, in.audioLang, &b);
  BestRate r; o->sc = best_rate(s, NULL, -1, dur, &r) ? r.sc : -1e9; o->mb = b.mb;
  if (f.res.text[0] && strcmp(f.res.text, "?")) snprintf(o->res, sizeof o->res, "%s", f.res.text);
  if (f.range.text[0]) fc_words(f.range.text, o->range, sizeof o->range);
  if (f.audio.text[0]) fc_words(f.audio.text, o->audio, sizeof o->audio);
  o->resS = fc_state(&f.res); o->rangeS = fc_state(&f.range); o->audioS = fc_state(&f.audio); o->rangeI = fc_range_ink(&f.range); o->audioI = fc_audio_ink(&f.audio);
  snprintf(o->svc, sizeof o->svc, "%s", f.service); o->svcI = f.instant || (f.service[0] && !f.needsDownload) ? INK_INSTANT : INK_NEUTRAL; /* (cached, or a healthy swarm) */
  snprintf(o->size, sizeof o->size, "%s", f.size); snprintf(o->rate, sizeof o->rate, "%s", f.bitrate);
  if (f.release[0]) snprintf(o->rel, sizeof o->rel, "%s", f.release);
  else { const char *t = s->title[0] ? s->title : s->name; size_t l = strcspn(t, "\n"); snprintf(o->rel, sizeof o->rel, "%.*s", (int)l, t); }
  if (f.why[0]) snprintf(o->why, sizeof o->why, "%s", f.why);
  o->resN = !strcmp(o->res, "4K") ? 2160 : !strcmp(o->res, "SD") ? 480 : atoi(o->res);
  o->fl = (o->resN >= 2160 ? FL_4K : 0) | (!strncmp(f.range.text, "DV", 2) ? FL_DV : 0) | (strstr(f.audio.text, "Atmos") ? FL_ATMOS : 0) | (f.instant ? FL_INST : 0) |
    (b.mb > 0 && b.mb <= 25 * 1024 ? FL_25 : 0) | (f.needsDownload ? FL_DL : 0) | (f.out ? FL_OUT : 0) | (b.cam ? FL_CAM : 0); }
/* new streams' facts, a few a frame; all of them again when what they depend on moved (the TV's answers, the line) */
static void sn_facts_tick(void) {
  const TvCaps *c = best_caps(); int ck = (c ? 1 : 0) | (int)(best_audio_passthrough() << 1); double mb = best_net_mbps();
  if (ck != SN.capsK || mb != SN.mbpsK) { SN.capsK = ck; SN.mbpsK = mb; for (int g = 0; g < MAXG; g++) SN.nv[g] = 0; }
  Uint64 t0 = SDL_GetPerformanceCounter(), lim = (Uint64)(SN_BUDGET * SDL_GetPerformanceFrequency()); double dur = sn_dur(); int any = 0;
  for (int g = 0; g < S.ng && g < MAXG; g++) { Group *gr = &S.groups[g];
    if (gr->n > SN.cap[g]) { int nc = gr->n + 16; SnFact *p = realloc(SN.fc[g], nc * sizeof *p); if (!p) continue; memset(p + SN.cap[g], 0, (nc - SN.cap[g]) * sizeof *p); SN.fc[g] = p; SN.cap[g] = nc; }
    while (SN.nv[g] < gr->n) { sn_fact(&gr->items[SN.nv[g]], dur, &SN.fc[g][SN.nv[g]]); SN.nv[g]++; if (SN.nv[g] > SN.nf[g]) SN.nf[g] = SN.nv[g]; any = 1;
      if (SDL_GetPerformanceCounter() - t0 > lim) { SN.dirty |= any; return; } } }
  SN.dirty |= any; }

/* ---- the list ---- */
static int sn_match(const SnFact *f, int g) {
  switch (SN.flt) { case SF_ALL: return 1; case SF_4K: return !!(f->fl & FL_4K); case SF_DV: return !!(f->fl & FL_DV); case SF_ATMOS: return !!(f->fl & FL_ATMOS);
    case SF_INSTANT: return !!(f->fl & FL_INST); case SF_25GB: return !!(f->fl & FL_25); default: return g == SN.flt - SF_ADDON; } }
static int sn_cmp(const void *a, const void *b) {
  int ga = ((const int *)a)[0], ia = ((const int *)a)[1], gb = ((const int *)b)[0], ib = ((const int *)b)[1]; const SnFact *x = &SN.fc[ga][ia], *y = &SN.fc[gb][ib];
  double d = 0; if (SN.sort == SO_SIZE) d = y->mb - x->mb; else if (SN.sort == SO_RES) d = y->resN - x->resN; if (d == 0) d = y->sc - x->sc;
  return d > 0 ? 1 : d < 0 ? -1 : ga != gb ? ga - gb : ia - ib; } /* (ties: the addons' own order) */
static float sn_item_h(int kind) { return kind == SK_BEST ? SN_BEST_H : kind == SK_FOLD ? SN_FOLD_H : SN_ROW_H; }
static void sn_add_item(int kind, int g, int i) { if (SN.n >= SN_MAXR) return; SN.kind[SN.n] = kind; SN.g[SN.n] = g; SN.i[SN.n] = i; SN.n++; }
static void sn_list(void) {
  SN.dirty = 0; double now = app_now();
  int k0 = SN.idx < SN.n ? SN.kind[SN.idx] : -1, g0 = SN.idx < SN.n ? SN.g[SN.idx] : -1, i0 = SN.idx < SN.n ? SN.i[SN.idx] : -1;
  /* everything found but the resumed one and cams; the pick for this TV among it */
  static int all[WARM_STREAMS + 8][2]; static const Stream *lp[WARM_STREAMS + 8]; int m = 0;
  for (int g = 0; g < S.ng && g < MAXG; g++) { if (S.groups[g].resume) continue; for (int i = 0; i < SN.nf[g] && i < S.groups[g].n && m < WARM_STREAMS + 8; i++) { if (SN.fc[g][i].fl & FL_CAM) continue; all[m][0] = g; all[m][1] = i; lp[m] = &S.groups[g].items[i]; m++; } }
  BestRate r; const Stream *b = m ? best_pick(lp, m, sn_dur(), NULL, -1, &r) : NULL; SN.bestG = SN.bestI = -1;
  for (int k = 0; b && k < m; k++) if (lp[k] == b) { SN.bestG = all[k][0]; SN.bestI = all[k][1]; break; }
  /* the chips: All, the formats any source has, then each addon that answered */
  { int cnt[SF_ADDON] = { 0 }, per[MAXG] = { 0 }; for (int k = 0; k < m; k++) { const SnFact *f = &SN.fc[all[k][0]][all[k][1]]; cnt[SF_ALL]++; per[all[k][0]]++;
      if (f->fl & FL_4K) cnt[SF_4K]++; if (f->fl & FL_DV) cnt[SF_DV]++; if (f->fl & FL_ATMOS) cnt[SF_ATMOS]++; if (f->fl & FL_INST) cnt[SF_INSTANT]++; if (f->fl & FL_25) cnt[SF_25GB]++; }
    SN.found = m; int cur = SN.flt; SN.nchip = 0; static const char *NM[SF_ADDON] = { "All", "4K", "DV", "Atmos", "Instant", "\xe2\x89\xa4 25 GB" };
    for (int f = 0; f < SF_ADDON; f++) if (f == SF_ALL || cnt[f] || f == cur) { SN.chip[SN.nchip] = f; SN.chipN[SN.nchip] = cnt[f]; snprintf(SN.chipL[SN.nchip], sizeof SN.chipL[0], "%s", T(NM[f])); SN.nchip++; }
    for (int g = 0; g < S.ng && g < MAXG; g++) if (!S.groups[g].resume && (per[g] || SF_ADDON + g == cur)) { SN.chip[SN.nchip] = SF_ADDON + g; SN.chipN[SN.nchip] = per[g]; snprintf(SN.chipL[SN.nchip], sizeof SN.chipL[0], "%s", S.groups[g].name); SN.nchip++; }
    SN.chipsW = 0; for (int c = 0; c < SN.nchip; c++) { snprintf(SN.chipC[c], sizeof SN.chipC[0], "%d", SN.chipN[c]);
      SN.chipW[c] = 2 * 20 + text_width(SN.chipL[c], T_LABEL.px, T_LABEL.weight, 0) + 10 + text_width(SN.chipC[c], T_LABEL.px, T_LABEL.weight | TEXT_TNUM, 0);
      SN.chipX[c] = SN.chipsW; SN.chipsW += SN.chipW[c] + SP_12; if (SN.chip[c] == cur) SN.ci = c; }
    if (SN.chipsW > 0) SN.chipsW -= SP_12; }
  /* the rows the filter keeps, sorted; the ones needing a download apart, at the end */
  static int rows[WARM_STREAMS + 8][2]; int nr = 0, nd = 0;
  for (int k = 0; k < m; k++) { int g = all[k][0], i = all[k][1]; const SnFact *f = &SN.fc[g][i]; if (!sn_match(f, g)) continue; if (SN.flt == SF_ALL && g == SN.bestG && i == SN.bestI) continue; rows[nr][0] = g; rows[nr][1] = i; nr++; }
  qsort(rows, nr, sizeof rows[0], sn_cmp);
  SN.n = 0; if (S.ng && S.groups[0].resume && S.groups[0].n) sn_add_item(SK_RESUME, 0, 0);
  if (SN.flt == SF_ALL && SN.bestG >= 0) sn_add_item(SK_BEST, SN.bestG, SN.bestI);
  for (int k = 0; k < nr; k++) if (!(SN.fc[rows[k][0]][rows[k][1]].fl & FL_DL)) sn_add_item(SK_ROW, rows[k][0], rows[k][1]);
  for (int k = 0; k < nr; k++) if (SN.fc[rows[k][0]][rows[k][1]].fl & FL_DL) nd++;
  SN.ndl = nd; if (nd) { sn_add_item(SK_FOLD, -1, -1); if (SN.fold) for (int k = 0; k < nr; k++) if (SN.fc[rows[k][0]][rows[k][1]].fl & FL_DL) sn_add_item(SK_DL, rows[k][0], rows[k][1]); }
  /* laid out once; a row new to the list fades in (never pops) */
  float y = 0; for (int k = 0; k < SN.n; k++) { SN.iy[k] = y; SN.ih[k] = sn_item_h(SN.kind[k]); y += SN.ih[k] + SN_GAP;
    if (SN.kind[k] != SK_FOLD) { SnFact *f = SN.g[k] >= 0 ? &SN.fc[SN.g[k]][SN.i[k]] : NULL; if (f && SN.kind[k] != SK_RESUME && !f->born) f->born = now; } }
  /* the focus: the same source as before; untouched, the best (else the first) */
  int at = -1; if (SN.moved) for (int k = 0; k < SN.n; k++) if (SN.kind[k] == k0 && SN.g[k] == g0 && SN.i[k] == i0) { at = k; break; }
  if (at < 0 && SN.moved && k0 >= 0) { if (k0 == SK_BEST || k0 == SK_FOLD) for (int k = 0; k < SN.n; k++) if (SN.kind[k] == k0) { at = k; break; } if (at < 0) at = SN.idx < SN.n ? SN.idx : SN.n - 1; }
  if (at < 0) { at = 0; for (int k = 0; k < SN.n; k++) if (SN.kind[k] == SK_BEST) { at = k; break; } if (SN.n && SN.kind[at] == SK_RESUME && SN.n > 1 && SN.kind[1] != SK_FOLD) at = 1; }
  SN.idx = at < 0 ? 0 : at; }
static void sn_filter(int c) {
  if (c < 0 || c >= SN.nchip) return; SN.ci = c; if (SN.flt == SN.chip[c]) return;
  SN.flt = SN.chip[c]; SN.moved = 0; SN.idx = 0; SN.enterAt = app_now(); tween_set(&SN.scroll, 0); SN.dirty = 1; }

/* ---- the words, made again only when they change ---- */
static void sn_words(void) {
  int found = SN.found, pend = S.loading ? S.pend : 0, load = S.loading;
  if (found != SN.hFound || pend != SN.hPend || load != SN.hLoad || SN.sort != SN.hSort || SN.hLg != i18n_gen()) {
    SN.hFound = found; SN.hPend = pend; SN.hLoad = load; SN.hSort = SN.sort; SN.hLg = i18n_gen(); char a[16], b[16]; snprintf(a, sizeof a, "%d", found); snprintf(b, sizeof b, "%d", pend); size_t k = 0; SN.head[0] = 0;
    if (found || !load) k += snprintf(SN.head, sizeof SN.head, "%s", T1("{n} found", "n", a));
    if (load && pend > 0 && k < sizeof SN.head) k += snprintf(SN.head + k, sizeof SN.head - k, "%s%s", k ? "  \xc2\xb7  " : "", pend == 1 ? T("1 add-on still looking") : T1("{n} add-ons still looking", "n", b));
    else if (load && k < sizeof SN.head) k += snprintf(SN.head + k, sizeof SN.head - k, "%s%s", k ? "  \xc2\xb7  " : "", T("Looking\xe2\x80\xa6"));
    if (SN.sort != SO_BEST && k < sizeof SN.head) snprintf(SN.head + k, sizeof SN.head - k, "  \xc2\xb7  %s", T(SN.sort == SO_SIZE ? "Largest first" : "Sharpest first")); }
  /* Your setup: the picture from the TV's answers, the sound path in section 5's words, the line */
  const TvCaps *c = best_caps(); unsigned pass = best_audio_passthrough(); int busy = best_speed_busy(); double mb = busy ? best_speed_live() : best_net_mbps();
  int sk = (c ? 1 : 0) | (c && c->dv ? 2 : 0) | (c && c->hdr ? 4 : 0) | (c ? c->maxRes << 4 : 0) | (int)(pass & SOUND_PASS_TRUEHD) << 30 | busy << 29;
  if (sk != SN.setK || mb != SN.setM || SN.setLg != i18n_gen()) { SN.setK = sk; SN.setM = mb; SN.setLg = i18n_gen();
    if (!c) snprintf(SN.setPic, sizeof SN.setPic, "%s", T("Not checked yet"));
    else { const char *p[4] = { c->dv ? "DV" : "", c->hdr ? "HDR10" : "", c->maxRes >= 2160 ? "4K" : c->maxRes >= 1080 ? "1080p" : "720p", NULL }; size_t k = 0; SN.setPic[0] = 0;
      if (!c->dv && !c->hdr) k += snprintf(SN.setPic, sizeof SN.setPic, "SDR");
      for (int i = 0; p[i]; i++) if (p[i][0] && k < sizeof SN.setPic) k += snprintf(SN.setPic + k, sizeof SN.setPic - k, "%s%s", k ? "  \xc2\xb7  " : "", p[i]); }
    int earc = !!(pass & SOUND_PASS_TRUEHD);
    snprintf(SN.setSnd[0], sizeof SN.setSnd[0], "%s", T(earc ? "eARC receiver" : "TV decodes")); snprintf(SN.setSnd[1], sizeof SN.setSnd[1], "%s", T(earc ? "TrueHD Atmos passes" : "DD+ Atmos plays"));
    char n[24]; snprintf(n, sizeof n, "%.0f", mb);
    if (busy) snprintf(SN.setLine, sizeof SN.setLine, "%s%s%s", T("Measuring\xe2\x80\xa6"), mb > 0 ? " " : "", mb > 0 ? T1("{n} Mb/s", "n", n) : "");
    else if (mb > 0) snprintf(SN.setLine, sizeof SN.setLine, "%s", T1("{n} Mb/s, measured", "n", n)); else snprintf(SN.setLine, sizeof SN.setLine, "%s", T("Not measured")); } }
/* each addon serving this video: its answer's count, still looking, or no answer (made when an answer comes) */
static void sn_addons(void) {
  char names[WARM_GROUPS][96]; int na = sb_stream_addons(S.type, S.vid, names, WARM_GROUPS), n = na > S.ng - 1 ? na : S.ng - 1; if (n > WARM_GROUPS) n = WARM_GROUPS; if (n < 0) n = 0; SN.nad = n;
  for (int a = 0; a < n; a++) { int g = a + 1; const Group *gr = g < S.ng ? &S.groups[g] : NULL; int heard = gr && gr->name[0];
    snprintf(SN.adName[a], sizeof SN.adName[a], "%s", heard ? gr->name : a < na ? names[a] : "");
    if (heard && gr->n) { SN.adSt[a] = 0; snprintf(SN.adNote[a], sizeof SN.adNote[a], "%d", gr->n); }
    else if (heard) { SN.adSt[a] = 0; snprintf(SN.adNote[a], sizeof SN.adNote[a], "%s", T("none")); }
    else if (S.loading) { SN.adSt[a] = 1; snprintf(SN.adNote[a], sizeof SN.adNote[a], "%s", T("looking")); }
    else { SN.adSt[a] = 2; snprintf(SN.adNote[a], sizeof SN.adNote[a], "%s", T("no answer")); } } }
static int sn_measure_shown(void) { return best_net_mbps() <= 0 && !best_speed_busy(); }
static void sn_measured(int ok, double mbps, void *ud) { (void)mbps; (void)ud; if (!ok) toast(T("The line couldn't be measured"), 2500, NULL); }

/* ---- what OK does ---- */
static void sn_play(int k) { const Stream *s = k < SN.n ? sn_stream(SN.g[k], SN.i[k]) : NULL; if (!s) return; Stream x = *s; app_play(&x, S.type, S.id, S.vid, 0); }
static void sn_info_open(void) {
  int k = SN.idx; if (k >= SN.n || SN.kind[k] == SK_FOLD) return; const Stream *s = sn_stream(SN.g[k], SN.i[k]); if (!s) return;
  SN.info = 1; SN.infoG = SN.g[k]; SN.infoI = SN.i[k]; SN.infoKind = SN.kind[k]; tween_set(&SN.infoY, 0);
  snprintf(SN.infoT, sizeof SN.infoT, "%s", SN.kind[k] == SK_BEST ? T("Best for this TV") : SN.kind[k] == SK_RESUME ? T("Resume last stream") : S.groups[SN.g[k]].name);
  { FmtFactsInput in; FmtFacts f; fc_input(&in, sn_dur()); fmtfacts(s, &in, &f); fc_line(&f, SN.infoSub, sizeof SN.infoSub); }
  for (int i = 0; i < 3; i++) nk_upper(T(INFO_LBL[i]), SN.infoLbl[i], sizeof SN.infoLbl[i]);
  float cw = SN_RW - 2 * SN_IPAD, h = T_ROW.lh + 6 + (SN.infoSub[0] ? T_CAPTION.lh : 0);
  for (int i = 0; i < 3; i++) { const char *t = info_text(s, i); if (t[0]) h += SP_24 + T_LABEL.lh + 6 + text_wrap_count(t, cw, 80, T_BODY.px, T_BODY.weight, T_BODY.track) * T_BODY.lh; }
  SN.infoH = h; float ph = clampf(h + 2 * SN_IPAD, 200, SB_H - 128), ry = SN_LIST_Y + SN.iy[k] - SN.scroll.v, py = clampf(ry + SN.ih[k] / 2 - ph / 2, 64, SB_H - 64 - ph);
  float fr[4] = { SN_RX, ry, SN_RW, SN.ih[k] }, to[4] = { SN_RX, py, SN_RW, ph }; memcpy(SN.infoFrom, fr, sizeof fr); memcpy(SN.infoTo, to, sizeof to);
  tween_to(&SN.infoK, 1, ui_motion_dur(M_SHEET_IN), EASE_STD); }
static void sn_info_close(void) { SN.info = 0; tween_to(&SN.infoK, 0, ui_motion_dur(M_SHEET_OUT), EASE_STD); }
static void sn_ok(void) {
  if (SN.idx >= SN.n) return;
  if (SN.kind[SN.idx] == SK_FOLD) { SN.fold = !SN.fold; sound_play(SND_TOGGLE); SN.moved = 1; SN.dirty = 1; return; }
  if (!SN.hold) { SN.hold = 1; SN.swell = 0; SN.holdAt = app_now(); } } /* a tap plays, held: its details */
static void sn_item_focus(int k, int b) { (void)b; if (SN.zone != 0 || SN.idx != k) { SN.zone = 0; SN.idx = k; SN.moved = 1; } }
static void sn_item_act(int k, int b) { sn_item_focus(k, b); if (k < SN.n && SN.kind[k] == SK_FOLD) sn_ok(); else sn_play(k); }
static void sn_chip_focus(int c, int b) { (void)b; SN.zone = 1; SN.ci = c; }
static void sn_chip_act(int c, int b) { (void)b; SN.zone = 1; sn_filter(c); }
static void sn_measure_act(int a, int b) { (void)a; (void)b; if (sn_measure_shown()) { sound_play(SND_TOGGLE); best_speed_run(sn_measured, NULL); } }

/* ---- keys ---- */
static int sn_key(int k) {
  if (SN.info) { float mx = fmaxf(0, SN.infoH - (SN.infoTo[3] - 2 * SN_IPAD));
    if (k == K_DOWN || k == K_UP) { float to = SN.infoY.to + (k == K_DOWN ? 160 : -160); to = clampf(to, 0, mx); if (to == SN.infoY.to) sn_info_close(); else tween_to(&SN.infoY, to, ui_motion_dur(M_GLIDE), EASE_ROW); }
    else sn_info_close(); /* (any other way out: it shrinks back into its row) */
    return 1; }
  if (k == K_BACK) { streams_close(0); return 1; }
  if (k == K_YELLOW) { SN.sort = (SN.sort + 1) % SO_N; sound_play(SND_TOGGLE); SN.moved = 0; SN.enterAt = app_now(); tween_set(&SN.scroll, 0); SN.dirty = 1; return 1; }
  if (k == K_BLUE) { int want = SN.flt == SF_INSTANT ? SF_ALL : SF_INSTANT, c = -1; for (int i = 0; i < SN.nchip; i++) if (SN.chip[i] == want) c = i;
    if (c < 0) { nudge_start(&S.nudge, K_RIGHT); return 1; } sound_play(SND_TOGGLE); sn_filter(c); return 1; }
  int z0 = SN.zone, i0 = SN.idx, c0 = SN.ci;
  if (SN.zone == 2) { /* Measure */
    if (k == K_OK) sn_measure_act(0, 0); else if (k == K_RIGHT) SN.zone = SN.n ? 0 : SN.nchip > 1 ? 1 : 2; else if (k == K_UP && SN.nchip > 1) SN.zone = 1; else nudge_start(&S.nudge, k); }
  else if (SN.zone == 1) { /* the chips: a move chooses */
    if (k == K_RIGHT) { if (SN.ci < SN.nchip - 1) sn_filter(SN.ci + 1); else nudge_start(&S.nudge, k); }
    else if (k == K_LEFT) { if (SN.ci > 0) sn_filter(SN.ci - 1); else if (sn_measure_shown()) SN.zone = 2; else nudge_start(&S.nudge, k); }
    else if (k == K_DOWN || k == K_OK) { if (SN.n) SN.zone = 0; else nudge_start(&S.nudge, K_DOWN); }
    else nudge_start(&S.nudge, k); }
  else { /* the list */
    if (k == K_DOWN) { if (SN.idx < SN.n - 1) { SN.idx++; SN.moved = 1; } else nudge_start(&S.nudge, k); }
    else if (k == K_UP) { if (SN.idx > 0) { SN.idx--; SN.moved = 1; } else if (SN.nchip > 1) SN.zone = 1; else nudge_start(&S.nudge, k); }
    else if (k == K_LEFT) { if (sn_measure_shown()) SN.zone = 2; else nudge_start(&S.nudge, k); }
    else if (k == K_RIGHT) nudge_start(&S.nudge, k);
    else if (k == K_OK) sn_ok(); }
  if (SN.zone != z0 || SN.idx != i0 || SN.ci != c0) sound_focus();
  return 1; }

/* ---- the frame ---- */
static void sn_tick(float dt) {
  float cd = dt > 0.034f ? 0.034f : dt; tween_tick(&S.x, cd); tween_tick(&S.op, cd); tween_tick(&S.out, dt); if (S.closing && !S.out.on && S.out.v <= 0) S.closing = 0;
  nudge_tick(&S.nudge, dt);
  if (SN.tok != S.tok) sn_reset();
  sn_facts_tick(); if (SN.dirty) { sn_list(); sn_addons(); }
  sn_words();
  if (SN.zone == 2 && !sn_measure_shown()) SN.zone = SN.n ? 0 : 1;
  if (SN.zone == 0 && !SN.n && SN.nchip > 1) SN.zone = 1;
  /* the list scrolled just enough to keep the focus whole, with a row's room round it */
  if (SN.idx < SN.n) { float vis = SN_LIST_B - SN_LIST_Y, top = SN.scroll.to, a = SN.iy[SN.idx] - (SN.idx > 0 ? SN_ROW_H * 0.6f : 0), b = SN.iy[SN.idx] + SN.ih[SN.idx] + (SN.idx < SN.n - 1 ? SN_ROW_H * 0.6f : 0);
    if (a < top) top = a; if (b > top + vis) top = b - vis; if (top < 0) top = 0;
    tween_to(&SN.scroll, top, ui_motion_dur(app_key_held() ? M_GLIDE_HELD : M_GLIDE), app_key_held() ? EASE_OUT : EASE_ROW); }
  tween_tick(&SN.scroll, dt);
  if (SN.ci < SN.nchip) { tween_to(&SN.chipOff, strip_target(SN.chipOff.to, SN.chipX[SN.ci], SN.chipW[SN.ci], SN.chipsW, SN_RW), ui_motion_dur(M_GLIDE), EASE_ROW); tween_tick(&SN.chipOff, dt); }
  tween_tick(&SN.infoK, dt); tween_tick(&SN.infoY, dt);
  if (SN.hold) { float hk = app_hold_k(SN.holdAt);
    if (SN.zone != 0 || SN.idx >= SN.n || SN.kind[SN.idx] == SK_FOLD || !S.open) SN.hold = 0;
    else if (hk >= 1) { SN.hold = 0; sn_info_open(); }
    else if (!app_ok_down()) { SN.hold = 0; sn_play(SN.idx); }
    else if (hk > 0 && !SN.swell) { SN.swell = 1; sound_play(SND_HOLD); } } }
/* a row's way in: the rows rise one after another when the page opens or the filter or sort changes; a row an addon
   just sent fades and rises a little */
static float sn_in(int k, int vis, float *dy) {
  double now = app_now(); const SnFact *f = SN.g[k] >= 0 ? sn_fact_of(SN.g[k], SN.i[k]) : NULL;
  if (ui_reduce_motion()) { *dy = 0; return clampf((float)((now - SN.enterAt) / M_FADE_RM), 0, 1); }
  float e = ease_apply(EASE_CSS_EASEOUT, clampf((float)((now - SN.enterAt - M_STAGGER * (vis < 6 ? vis : 6)) / 0.24), 0, 1));
  float b = f && f->born > 0 ? ease_apply(EASE_CSS_EASEOUT, clampf((float)((now - f->born) / 0.3), 0, 1)) : 1;
  *dy = (1 - e) * 16 + (1 - b) * 10; return e * b; }
/* line one: the fixed columns (resolution, range, sound, size, Mb/s, the service) */
static void sn_cols(const SnFact *f, float x, float y, float h, float a) {
  float cy = y, ty = y + (h - text_line_height(T_META.px)) / 2;
  if (f->res[0]) sn_chip(x + SN_C_RES, cy, h, f->res, INK_NEUTRAL, f->resS, a);
  if (f->range[0]) sn_chip(x + SN_C_RANGE, cy, h, f->range, f->rangeI, f->rangeS, a);
  if (f->audio[0]) sn_chip(x + SN_C_AUDIO, cy, h, f->audio, f->audioI, f->audioS, a);
  if (f->size[0]) sn_text(f->size, x + SN_C_SIZE, ty, T_META, T_META.weight | TEXT_TNUM, C_TEXT1, 0, 1);
  if (f->rate[0]) sn_text(f->rate, x + SN_C_RATE, ty, T_META, T_META.weight | TEXT_TNUM, C_TEXT2, 0, 1);
  if (f->svc[0]) sn_chip(x + SN_C_SVC, cy, h, f->svc, f->svcI, NK_EXACT, a); }
static void sn_row(int k, float y, int foc, float a) {
  const SnFact *f = sn_fact_of(SN.g[k], SN.i[k]); if (!f) return; float x = SN_RX, w = SN_RW, h = SN_ROW_H, nx = foc ? nudge_x(&S.nudge) : 0, ny = foc ? nudge_y(&S.nudge) : 0; x += nx; y += ny;
  if (foc) gfx_rrect(sn_mx(x, w), y, w, h, RAD_STILL, C_SURF3);
  int dl = SN.kind[k] == SK_DL; if (dl) gfx_opacity_push(0.72f); /* (on the way: needs a download first) */
  float ix = x + SN_PAD, iw = w - 2 * SN_PAD; sn_cols(f, ix, y + 14, SN_RCHIP, a);
  float ly = y + 14 + SN_RCHIP + 8, lx = ix; const char *an = S.groups[SN.g[k]].name;
  float aw = sn_text(an, ix + iw, ly, T_CAPTION, T_CAPTION.weight, C_TEXT2, 260, 1);
  if (f->fl & FL_OUT) aw += SP_16 + sn_text(T("Won't play here"), ix + iw - aw - SP_16, ly, T_CAPTION, 600, INK_WARN.text, 0, 1);
  if (SN.kind[k] == SK_RESUME) lx += SP_12 + sn_text(T("Resume last stream"), lx, ly, T_CAPTION, 600, C_TEXT1, 0, 0);
  sn_text(f->rel, lx, ly, T_CAPTION, T_CAPTION.weight, C_TEXT3, ix + iw - aw - SP_24 - lx, 0);
  if (dl) gfx_opacity_pop();
  if (foc) { nk_ring(sn_mx(x, w), y, w, h, RAD_STILL, a * (1 - SN.infoK.v)); if (SN.hold) { float hk = app_hold_k(SN.holdAt); if (hk > 0) hold_trace_draw(sn_mx(x, w), y, w, h, RAD_STILL, ease_apply(EASE_IN_OUT, hk)); } } }
static void sn_best(int k, float y, int foc, float a) {
  const SnFact *f = sn_fact_of(SN.g[k], SN.i[k]); if (!f) return; float x = SN_RX + (foc ? nudge_x(&S.nudge) : 0), w = SN_RW, h = SN_BEST_H, ix = x + SN_PAD + 4, iw = w - 2 * SN_PAD - 8; y += foc ? nudge_y(&S.nudge) : 0;
  gfx_rrect(sn_mx(x, w), y, w, h, RAD_CARD, foc ? C_SURF3 : C_SURF2);
  char kick[64]; nk_upper(T("Best for this TV"), kick, sizeof kick); /* (a few bytes, once a frame for one card) */
  nk_kicker(kick, app_rtl() ? SB_W - ix : ix, y + 20, 600, C_TEXT2, app_rtl() ? ALIGN_RIGHT : ALIGN_LEFT);
  sn_text(S.groups[SN.g[k]].name, ix + iw, y + 20, T_CAPTION, T_CAPTION.weight, C_TEXT3, 320, 1);
  sn_cols(f, ix, y + 58, 40, a);
  char why[200]; snprintf(why, sizeof why, "%s%s%s", f->why[0] ? T("Why:") : "", f->why[0] ? " " : "", f->why[0] ? f->why : f->rel);
  sn_text(why, ix, y + 58 + 40 + 16, T_CAPTION, T_CAPTION.weight, C_TEXT2, iw, 0);
  if (foc) { nk_ring(sn_mx(x, w), y, w, h, RAD_CARD, a * (1 - SN.infoK.v)); if (SN.hold) { float hk = app_hold_k(SN.holdAt); if (hk > 0) hold_trace_draw(sn_mx(x, w), y, w, h, RAD_CARD, ease_apply(EASE_IN_OUT, hk)); } } }
static void sn_fold_row(float y, int foc, float a) {
  float x = SN_RX + (foc ? nudge_x(&S.nudge) : 0), w = SN_RW, h = SN_FOLD_H; char t[64], n[12]; snprintf(n, sizeof n, "%d", SN.ndl); snprintf(t, sizeof t, "%s", T1("Needs download ({n})", "n", n));
  if (foc) gfx_rrect(sn_mx(x, w), y, w, h, RAD_STILL, C_SURF3);
  float tw = sn_text(t, x + SN_PAD, y + (h - T_META.lh) / 2, T_META, 600, foc ? C_TEXT1 : C_TEXT2, 0, 0);
  { float ix = x + SN_PAD + tw + SP_12; icon_draw_rot("nx_chev", sn_mx(ix, 24), y + (h - 24) / 2, 24, foc ? C_TEXT1 : C_TEXT2, SN.fold ? 90 : app_rtl() ? 180 : 0); } /* (open: pointing down) */
  if (foc) nk_ring(sn_mx(x, w), y, w, h, RAD_STILL, a); }
/* the left column: the title's art, the episode, Your setup, the addons */
static void sn_left(void) {
  int rtl = app_rtl(); float x = NX_GUTTER;
  int drew = 0; if (SN.logo[0]) { float asp = 0; GLuint t = img_get(SN.logo, 640, 200, &asp); /* (the title page's size: nothing decoded again) */
    if (t && asp > 0) { float w = SN_LOGO_W, h = w / asp; if (h > SN_LOGO_H) { h = SN_LOGO_H; w = h * asp; } gfx_image(t, sn_mx(x, w), SN_LOGO_FOOT - h, w, h, 0, WHITE_A(255), 0, 0, 1, 1); drew = 1; }
    else if (img_failed(SN.logo)) SN.logo[0] = 0; }
  if (!drew && !SN.logo[0]) { int n = text_wrap_count(S.title, SN_LW, 2, T_H1.px, T_H1.weight, T_H1.track); if (n < 1) n = 1;
    text_draw_wrapped(S.title, rtl ? SB_W - x : x, SN_LOGO_FOOT - n * T_H1.lh, SN_LW, 2, T_H1.px, T_H1.weight, C_TEXT1, T_H1.track, rtl ? ALIGN_RIGHT : ALIGN_LEFT, T_H1.lh); }
  if (S.ep[0]) sn_text(S.ep, x, SN_EP_Y, T_META, T_META.weight, C_TEXT2, SN_LW, 0);
  /* Your setup: why the list is in this order */
  { float y = SN_SET_Y, w = SN_LW, ix = x + 28, vx = x + 156, vw = w - 156 - 28; gfx_rrect(sn_mx(x, w), y, w, SN_SET_H, RAD_CARD, C_SURF2);
    char kick[48]; nk_upper(T("Your setup"), kick, sizeof kick); nk_kicker(kick, rtl ? SB_W - ix : ix, y + 22, w - 56, C_TEXT2, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    float ry = y + 62; sn_text(T("Picture"), ix, ry + 2, T_CAPTION, T_CAPTION.weight, C_TEXT3, 0, 0); sn_text(SN.setPic, vx, ry, T_META, T_META.weight, C_TEXT1, vw, 0);
    ry += 40; sn_text(T("Sound"), ix, ry + 2, T_CAPTION, T_CAPTION.weight, C_TEXT3, 0, 0); sn_text(SN.setSnd[0], vx, ry, T_META, T_META.weight, C_TEXT1, vw, 0);
    sn_text(SN.setSnd[1], vx, ry + 30, T_META, T_META.weight, C_TEXT2, vw, 0);
    ry += 72; sn_text(T("Line"), ix, ry + 2, T_CAPTION, T_CAPTION.weight, C_TEXT3, 0, 0); float lw = sn_text(SN.setLine, vx, ry, T_META, T_META.weight | TEXT_TNUM, C_TEXT1, vw, 0);
    if (sn_measure_shown()) { const char *ml = T("Measure"); float bh = 40, bw = nk_pill_w(bh, 0, NULL, ml), bx = vx + lw + SP_16, by = ry + (T_META.lh - bh) / 2; int f = SN.zone == 2;
      float fx = f ? nudge_x(&S.nudge) : 0; hit_add(sn_mx(bx, bw), by, bw, bh, NULL, sn_measure_act, 0, 0); nk_pill(sn_mx(bx, bw) + fx, by, bh, 0, NULL, ml, f, 0, 1); }
    sn_text(T("Change: Settings > Audio"), ix, y + SN_SET_H - 22 - T_CAPTION.lh, T_CAPTION, T_CAPTION.weight, C_TEXT3, w - 56, 0); }
  /* the addons: answered with a count, still looking, or no answer */
  { float y = SN_ADD_Y; double now = app_now();
    for (int a = 0; a < SN.nad && y + SN_ADD_LH <= SN_LIST_B + 8; a++, y += SN_ADD_LH) { float cy = y + T_META.lh / 2, mx = sn_mx(x + 6, 0);
      if (SN.adSt[a] == 0) gfx_circle(mx, cy, 5, INK_INSTANT.text);
      else if (SN.adSt[a] == 1) { float p = 0.45f + 0.35f * (float)sin(now * 4.0); gfx_ring(mx - 6, cy - 6, 12, 12, 6, 2, col_alpha(C_TEXT2, p)); }
      else { gfx_rect(mx - 5, cy - 1, 10, 2, C_TEXT3); }
      sn_text(SN.adName[a], x + 28, y, T_META, T_META.weight, SN.adSt[a] == 2 ? C_TEXT3 : C_TEXT1, SN_LW - 28 - 140, 0);
      sn_text(SN.adNote[a], x + SN_LW, y, T_META, T_META.weight | TEXT_TNUM, SN.adSt[a] == 0 ? C_TEXT2 : C_TEXT3, 140, 1); } } }
/* the chips: All, the formats, each addon; the chosen one white, ringed while focused; a strip when they run past */
static void sn_chips(void) {
  float full = SN_RW, so = strip_drawn(SN.chipOff.v, SN.chipsW, full), th = text_line_height(T_LABEL.px); int fl = strip_more_before(so), fr = strip_more_after(so, full, SN.chipsW);
  for (int c = 0; c < SN.nchip; c++) { float w = SN.chipW[c], l = SN.chipX[c] - so; if (l + w < -SN_RX || l > SB_W) continue;
    float fa = strip_fade_at(SN_RX + l + w / 2, SN_RX, full, fl, fr); if (fa < 0.01f) continue; int sel = SN.chip[c] == SN.flt, foc = SN.zone == 1 && c == SN.ci;
    float x = sn_mx(SN_RX + l, w) + (foc ? nudge_x(&S.nudge) : 0), y = SN_CHIP_Y; if (fa < 1) gfx_opacity_push(fa);
    hit_add(x, y, w, SN_CHIP_H, sn_chip_focus, sn_chip_act, c, 0);
    gfx_rrect(x, y, w, SN_CHIP_H, SN_CHIP_H / 2, sel ? C_FOCUS : C_SURF2);
    float lw = text_width(SN.chipL[c], T_LABEL.px, T_LABEL.weight, 0), ty = y + (SN_CHIP_H - th) / 2; int rtl = app_rtl();
    text_draw(SN.chipL[c], rtl ? x + w - 20 : x + 20, ty, T_LABEL.px, T_LABEL.weight, sel ? C_ON_FOCUS : C_TEXT1, 0, 0, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    text_draw(SN.chipC[c], rtl ? x + w - 20 - lw - 10 : x + 20 + lw + 10, ty, T_LABEL.px, T_LABEL.weight | TEXT_TNUM, sel ? col_alpha(C_ON_FOCUS, 0.6f) : C_TEXT3, 0, 0, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    if (foc) nk_ring(x, y, w, SN_CHIP_H, SN_CHIP_H / 2, 1);
    if (fa < 1) gfx_opacity_pop(); } }
/* the details: the row grows into a panel with all of the stream's own words (wrapped, nothing cut); Up/Down scroll */
static void sn_info_draw(void) {
  float k = SN.infoK.v, e = clampf(k, 0, 1); const Stream *s = sn_stream(SN.infoG, SN.infoI); if (!s || e <= 0.001f) return;
  float px = lerpf(SN.infoFrom[0], SN.infoTo[0], e), py = lerpf(SN.infoFrom[1], SN.infoTo[1], e), pw = lerpf(SN.infoFrom[2], SN.infoTo[2], e), ph = lerpf(SN.infoFrom[3], SN.infoTo[3], e);
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A((int)(150 * e))); hit_shield(sn_mx(px, pw), py, pw, ph);
  gfx_rrect(sn_mx(px, pw), py, pw, ph, RAD_CARD, C_SURF2); gfx_ring(sn_mx(px, pw), py, pw, ph, RAD_CARD, 1, C_LINE);
  float ca = clampf((k - 0.55f) / 0.45f, 0, 1); if (ca <= 0.001f) return;
  float cw = SN_RW - 2 * SN_IPAD, tx = px + SN_IPAD; int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT; float dx = rtl ? SB_W - tx : tx;
  gfx_clip_push(sn_mx(px, pw) + 4, py + 4, pw - 8, ph - 8); gfx_opacity_push(ca); gfx_offset_push(0, (1 - ca) * 8 - SN.infoY.v);
  float y = py + SN_IPAD; text_draw(SN.infoT, dx, y, T_ROW.px, T_ROW.weight, C_TEXT1, T_ROW.track, cw, al); y += T_ROW.lh + 6;
  if (SN.infoSub[0]) { text_draw(SN.infoSub, dx, y, T_CAPTION.px, T_CAPTION.weight | TEXT_TNUM, C_TEXT2, 0, cw, al); y += T_CAPTION.lh; }
  for (int i = 0; i < 3; i++) { const char *t = info_text(s, i); if (!t[0]) continue; y += SP_24;
    nk_kicker(SN.infoLbl[i], dx, y, cw, C_TEXT3, al); y += T_LABEL.lh + 6;
    y += text_draw_wrapped(t, dx, y, cw, 80, T_BODY.px, T_BODY.weight, C_TEXT1, T_BODY.track, al, T_BODY.lh) * T_BODY.lh; }
  gfx_offset_pop(); gfx_opacity_pop(); gfx_clip_pop();
  float mx = SN.infoH - (SN.infoTo[3] - 2 * SN_IPAD); /* more below: a soft hint of it at the foot */
  if (mx > 1 && SN.infoY.v < mx - 1) { gfx_opacity_push(ca); gfx_clip_push(sn_mx(px, pw), py + ph - 56, pw, 56); gfx_rrect_v(sn_mx(px, pw), py + ph - 76, pw, 76, RAD_CARD, BLACK_A(0), BLACK_A(110)); gfx_clip_pop(); gfx_opacity_pop(); } }
static void sn_draw(void) {
  float a = S.closing ? S.out.v : S.open ? S.op.v : 0; if (a <= 0.001f) return;
  int rtl = app_rtl(); gfx_opacity_push(a);
  if (S.open) hit_shield(0, 0, SB_W, SB_H);
  gfx_rect(0, 0, SB_W, SB_H, C_PAGE);
  /* the title's backdrop at 12%, soft, behind the left column only (made once at its size) */
  if (SN.bg[0]) { GLuint t = img_get_shaped(SN.bg, 760, (int)SB_H, 0, 11); if (t) { float bx = sn_mx(0, 760); gfx_image(t, bx, 0, 760, SB_H, 0, WHITE_A(31), 0, 0, 1, 1);
      gfx_rrect_h(sn_mx(560, 200), 0, 200, SB_H, 0, rtl ? C_PAGE : BLACK_A(0), rtl ? BLACK_A(0) : C_PAGE); } }
  sn_left();
  /* the right column's head: "Sources" and how many came */
  { float tw = sn_text(T("Sources"), SN_RX, SN_HEAD_Y, T_H1, T_H1.weight, C_TEXT1, 0, 0);
    float room = SN_RW - tw - SP_24 - (nk_key_was_seen(K_YELLOW) || nk_key_was_seen(K_BLUE) ? 440 : 0); /* (the shortcuts' room at the right) */
    if (SN.head[0]) sn_text(SN.head, SN_RX + tw + SP_24, SN_HEAD_Y + T_H1.lh - T_META.lh - 4, T_META, T_META.weight | TEXT_TNUM, C_TEXT2, room, 0); }
  if (SN.nchip > 1) sn_chips();
  /* the list */
  float cx = sn_mx(SN_RX - 16, SN_RW + 32), cw = SN_RW + 32; gfx_clip_push(cx, SN_LIST_Y - 8, cw, SB_H - SN_LIST_Y + 8);
  float off = SN.scroll.v, top = off - 20, bot = off + SN_LIST_B - SN_LIST_Y + 40; int vis0 = -1;
  if (!SN.n) { float y = SN_LIST_Y;
    if (S.loading) for (int i = 0; i < 5; i++) { float ya = 1 - 0.18f * i; gfx_opacity_push(ya); ph_box(sn_mx(SN_RX, SN_RW), y, SN_RW, i ? SN_ROW_H : SN_BEST_H, i ? RAD_STILL : RAD_CARD); gfx_opacity_pop(); y += (i ? SN_ROW_H : SN_BEST_H) + SN_GAP; }
    else sn_text(SN.flt != SF_ALL ? T("Nothing here with this filter") : emptyNote[0] ? emptyNote : T("No sources found"), SN_RX, SN_LIST_Y + 8, T_BODY_L, T_BODY_L.weight, C_TEXT2, SN_RW, 0); }
  for (int k = 0; k < SN.n; k++) { float iy = SN.iy[k], ih = SN.ih[k]; if (iy > bot) break; if (iy + ih < top) continue; if (vis0 < 0) vis0 = k;
    float dy, fa = sn_in(k, k - vis0, &dy); if (fa <= 0.003f) continue; float y = SN_LIST_Y + iy - off + dy; int foc = SN.zone == 0 && k == SN.idx;
    hit_add(sn_mx(SN_RX, SN_RW), y, SN_RW, ih, sn_item_focus, sn_item_act, k, 0);
    if (fa < 1) gfx_opacity_push(fa);
    if (SN.kind[k] == SK_BEST) sn_best(k, y, foc, 1); else if (SN.kind[k] == SK_FOLD) sn_fold_row(y, foc, 1); else sn_row(k, y, foc, 1);
    if (fa < 1) gfx_opacity_pop(); }
  gfx_clip_pop();
  /* rows going under the chips or off the foot fade there (only while there are some) */
  { float ta = clampf(off / 40, 0, 1), end = SN.n ? SN.iy[SN.n - 1] + SN.ih[SN.n - 1] : 0, ba = clampf((end - off - (SB_H - SN_LIST_Y - 40)) / 40, 0, 1);
    if (ta > 0.003f) gfx_rrect_v(cx, SN_LIST_Y - 8, cw, 44, 0, col_alpha(C_PAGE, ta), BLACK_A(0));
    if (ba > 0.003f) gfx_rrect_v(cx, SB_H - 96, cw, 96, 0, BLACK_A(0), col_alpha(C_PAGE, ba)); }
  /* the shortcuts, on the head's line at the right, once this remote has sent them */
  { float hx = rtl ? NX_GUTTER : SB_W - NX_GUTTER, hy = SN_HEAD_Y + T_H1.lh - T_META.lh / 2 - 4; float w = nk_key_hint(hx, hy, K_BLUE, T(SN.flt == SF_INSTANT ? "All sources" : "Instant only"), C_TEXT3, !rtl);
    nk_key_hint(rtl ? hx + (w ? w + SP_32 : 0) : hx - (w ? w + SP_32 : 0), hy, K_YELLOW, T("Sort"), C_TEXT3, !rtl); }
  if (SN.infoK.v > 0.001f) sn_info_draw();
  gfx_opacity_pop(); }
