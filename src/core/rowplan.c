#include "core/rowplan.h"
#include <stdlib.h>
#include <string.h>

int rowplan_type_of(const char *k) {
  if (!k) return RP_OTHER;
  if (!strcmp(k, "cw")) return RP_CW; if (!strcmp(k, "fy")) return RP_FORYOU; if (!strcmp(k, "t10m") || !strcmp(k, "t10s")) return RP_TOP10;
  if (!strcmp(k, "b1") || !strcmp(k, "b2")) return RP_BECAUSE; if (!strcmp(k, "gem")) return RP_GEMS; if (!strcmp(k, "new")) return RP_NEW; if (!strcmp(k, "pick")) return RP_COLD;
  if (!strncmp(k, "c:", 2)) return RP_CATALOG; if (!strncmp(k, "trakt", 5)) return RP_TRAKT; return RP_OTHER; } /* (Upcoming, Live TV: other, as a catalog) */
float rowplan_prior(int type) {
  switch (type) { case RP_TOP10: return 1.0f; case RP_BECAUSE: return 0.95f; case RP_GEMS: return 0.6f; case RP_NEW: return 0.7f; case RP_CW: case RP_FORYOU: case RP_COLD: return 1.0f; default: return 0.8f; } }
static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float rowplan_score(const RpRow *r) {
  int m = r->n < 8 ? r->n : 8; if (m <= 0) return 0; float R = 0; for (int i = 0; i < m; i++) R += r->it[i].s < 0 ? RP_UNRANKED : clamp01(r->it[i].s); R /= (float)m;
  float E = r->E > 0 ? r->E : 1; /* (none counted yet: 1) */
  return R * rowplan_prior(r->type) * (0.6f + 0.8f * E) * (0.7f + 0.3f * clamp01(r->F)); }
float rowplan_fresh(const RpRow *r, const char (*seen)[24], int nseen) {
  int m = r->n < 8 ? r->n : 8; if (m <= 0) return 1; int fresh = 0;
  for (int i = 0; i < m; i++) { int s = 0; for (int k = 0; k < nseen && !s; k++) s = !strcmp(seen[k], r->it[i].id); fresh += !s; }
  return (float)fresh / (float)m; }

/* ---- the titles placed so far: a small open-addressing set (the rows' own arrays move as they thin) ---- */
#define TK 2048
typedef struct { char id[TK][24]; unsigned char on[TK]; int n; } Taken;
static unsigned hs(const char *s) { unsigned h = 2166136261u; for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u; return h; }
static int tk_has(const Taken *t, const char *id) { for (unsigned i = hs(id) & (TK - 1), k = 0; k < TK && t->on[i]; i = (i + 1) & (TK - 1), k++) if (!strcmp(t->id[i], id)) return 1; return 0; }
static void tk_add(Taken *t, const char *id) { if (!id[0] || t->n >= TK * 3 / 4 || tk_has(t, id)) return; unsigned i = hs(id) & (TK - 1); while (t->on[i]) i = (i + 1) & (TK - 1); t->on[i] = 1; memcpy(t->id[i], id, 24); t->id[i][23] = 0; t->n++; }
static void tk_row(Taken *t, const RpRow *r) { for (int i = 0; i < r->n; i++) tk_add(t, r->it[i].id); }
/* a row's first RP_FIRST places cleared of titles already placed (the rest kept as they are) */
static void thin(RpRow *r, const Taken *t) { if (r->keep) return; int k = 0, kept = 0;
  for (int i = 0; i < r->n; i++) { if (kept < RP_FIRST && tk_has(t, r->it[i].id)) continue; if (k != i) r->it[k] = r->it[i]; k++; kept++; } r->n = k; }

void rowplan_merge(const int *fixed, const float *rank, int n, int *out) {
  if (n <= 0) return; int *sm = malloc(sizeof(int) * (size_t)n), *fx = malloc(sizeof(int) * (size_t)n), ns = 0, nf = 0; if (!sm || !fx) { free(sm); free(fx); for (int i = 0; i < n; i++) out[i] = i; return; }
  for (int i = 0; i < n; i++) { if (fixed[i] >= 0) fx[nf++] = i; else sm[ns++] = i; }
  for (int a = 1; a < ns; a++) for (int c = a; c > 0 && rank[sm[c]] < rank[sm[c - 1]]; c--) { int t = sm[c]; sm[c] = sm[c - 1]; sm[c - 1] = t; } /* (stable) */
  for (int a = 1; a < nf; a++) for (int c = a; c > 0 && fixed[fx[c]] < fixed[fx[c - 1]]; c--) { int t = fx[c]; fx[c] = fx[c - 1]; fx[c - 1] = t; }
  int si = 0, fi = 0; for (int p = 0; p < n; p++) { if (fi < nf && (fixed[fx[fi]] <= p || si >= ns)) out[p] = fx[fi++]; else out[p] = sm[si++]; }
  free(sm); free(fx); }

int rowplan_assemble(RpRow *rows, int n, int *order, int max) {
  if (n <= 0) return 0; Taken *T = calloc(1, sizeof *T); int *pick = malloc(sizeof(int) * (size_t)n), *done = calloc((size_t)n, sizeof(int)), *sub = malloc(sizeof(int) * (size_t)n), *fx = malloc(sizeof(int) * (size_t)n), *mo = malloc(sizeof(int) * (size_t)n); float *rk = malloc(sizeof(float) * (size_t)n);
  if (!T || !pick || !done || !sub || !fx || !mo || !rk) { free(T); free(pick); free(done); free(sub); free(fx); free(mo); free(rk); return 0; }
  int nf = 0; for (int i = 0; i < n; i++) { rows[i].place = -1; rows[i].score = 0; if (rows[i].fixed >= 0) nf++; }
  /* 1. the fixed rows: their titles taken first (they are never thinned themselves) */
  for (int i = 0; i < n; i++) if (rows[i].fixed >= 0) { done[i] = 1; tk_row(T, &rows[i]); }
  for (int i = 0; i < n; i++) if (rows[i].fixed < 0) thin(&rows[i], T);
  /* 2-3. the best smart row, again and again; its titles leave the rest's first places; its type counts 0.8 times more */
  float tm[RP_NTYPES]; for (int t = 0; t < RP_NTYPES; t++) tm[t] = 1; int room = max - nf, np = 0; if (room < 0) room = 0;
  for (;;) { int best = -1; float bs = -1;
    for (int i = 0; i < n; i++) { if (done[i]) continue; int ty = rows[i].type >= 0 && rows[i].type < RP_NTYPES ? rows[i].type : RP_OTHER; float s = rowplan_score(&rows[i]) * tm[ty]; if (s > bs) { bs = s; best = i; } }
    if (best < 0) break; done[best] = 1;
    if (rows[best].n < RP_MIN_ITEMS || np >= room) continue; /* 4. too few left, or no room: dropped */
    rows[best].score = bs; pick[np++] = best; tk_row(T, &rows[best]); { int ty = rows[best].type >= 0 && rows[best].type < RP_NTYPES ? rows[best].type : RP_OTHER; tm[ty] *= 0.8f; }
    for (int i = 0; i < n; i++) if (!done[i]) thin(&rows[i], T); }
  /* the fixed rows where they stand, the smart ones in the order picked round them */
  int m = 0; for (int i = 0; i < n; i++) if (rows[i].fixed >= 0) { sub[m] = i; fx[m] = rows[i].fixed; rk[m] = 0; m++; }
  for (int k = 0; k < np; k++) { sub[m] = pick[k]; fx[m] = -1; rk[m] = (float)k; m++; }
  rowplan_merge(fx, rk, m, mo);
  for (int p = 0; p < m; p++) { order[p] = sub[mo[p]]; rows[order[p]].place = p; }
  free(T); free(pick); free(done); free(sub); free(fx); free(mo); free(rk); return m; }
/* the day's calls: what was counted on another day (or with no day) is none; what fits is what is left, never below 0 */
int rowplan_calls_used(const char *today, const char *day, int n) { return today && day && *day && !strcmp(today, day) && n > 0 ? n : 0; }
int rowplan_calls_grant(const char *today, const char *day, int n, int want, int cap) { int left = cap - rowplan_calls_used(today, day, n); if (left <= 0 || want <= 0) return 0; return want < left ? want : left; }
int rowplan_spread(const int *genre, int n, int *out, int max) {
  if (!genre || !out || n <= 0 || max <= 0) return 0; unsigned char *took = calloc((size_t)n, 1); if (!took) return 0; int m = 0;
  for (int i = 0; i < n && m < max; i++) { int had = 0; for (int k = 0; k < m && !had; k++) had = genre[i] && genre[out[k]] == genre[i]; if (!had) { out[m++] = i; took[i] = 1; } }
  for (int i = 0; i < n && m < max; i++) if (!took[i]) out[m++] = i;
  free(took); return m; }
