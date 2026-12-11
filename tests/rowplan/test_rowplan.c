/* tests/rowplan: Nuvio Noir's row planner (src/core/rowplan.c) on made-up rows: the score, the locked and moved rows,
   the first places cleared, the type penalty, the drops, the cap, the same plan from the same rows, and Noir's 40
   TMDB calls a day (SPEC 4.4) */
#include "core/rowplan.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-4f)

/* a row of n titles "<pfx>0".."<pfx>n-1", each scored s (< 0: unranked) */
static void mk(RpRow *r, const char *key, int fixed, int n, const char *pfx, float s) {
  memset(r, 0, sizeof *r); snprintf(r->key, sizeof r->key, "%s", key); r->type = rowplan_type_of(key); r->fixed = fixed; r->keep = r->type == RP_CW || r->type == RP_TOP10; r->E = 1; r->F = 1;
  for (int i = 0; i < n && i < RP_ITEMS; i++) { snprintf(r->it[i].id, sizeof r->it[i].id, "%s%d", pfx, i); r->it[i].s = s; } r->n = n < RP_ITEMS ? n : RP_ITEMS; }
static const char *keys(const RpRow *rows, const int *ord, int n) { static char b[1024]; b[0] = 0; for (int i = 0; i < n; i++) { if (i) strcat(b, ","); strcat(b, rows[ord[i]].key); } return b; }
static int has(const RpRow *r, const char *id, int first) { int m = first < r->n ? first : r->n; for (int i = 0; i < m; i++) if (!strcmp(r->it[i].id, id)) return 1; return 0; }

int main(void) {
  /* the keys */
  CHECK(rowplan_type_of("cw") == RP_CW && rowplan_type_of("fy") == RP_FORYOU && rowplan_type_of("t10m") == RP_TOP10 && rowplan_type_of("t10s") == RP_TOP10, "the locked rows and Top 10");
  CHECK(rowplan_type_of("b1") == RP_BECAUSE && rowplan_type_of("b2") == RP_BECAUSE && rowplan_type_of("gem") == RP_GEMS && rowplan_type_of("new") == RP_NEW, "Taste's rows");
  CHECK(rowplan_type_of("c:hAAA") == RP_CATALOG && rowplan_type_of("up") == RP_OTHER && rowplan_type_of("live") == RP_OTHER, "a catalog; Upcoming and Live TV as other rows");
  CHECK(NEAR(rowplan_prior(RP_TOP10), 1.0f) && NEAR(rowplan_prior(RP_BECAUSE), 0.95f) && NEAR(rowplan_prior(RP_GEMS), 0.6f) && NEAR(rowplan_prior(RP_NEW), 0.7f) && NEAR(rowplan_prior(RP_CATALOG), 0.8f) && NEAR(rowplan_prior(RP_TRAKT), 0.8f), "P, SPEC 4.2");

  /* the score: R x P x (0.6 + 0.8E) x (0.7 + 0.3F); R the mean of the first 8 (unranked 0.3) */
  { RpRow r; mk(&r, "b1", -1, 12, "x", 0.5f); CHECK(NEAR(rowplan_score(&r), 0.5f * 0.95f * 1.4f * 1.0f), "all ranked 0.5, E 1, F 1: %f", rowplan_score(&r));
    for (int i = 8; i < 12; i++) r.it[i].s = 1; CHECK(NEAR(rowplan_score(&r), 0.5f * 0.95f * 1.4f), "only the first 8 count");
    r.it[0].s = -1; CHECK(NEAR(rowplan_score(&r), (7 * 0.5f + 0.3f) / 8 * 0.95f * 1.4f), "an unranked title counts 0.3");
    mk(&r, "c:a", -1, 8, "y", -1); r.E = 0.5f; r.F = 0; CHECK(NEAR(rowplan_score(&r), 0.3f * 0.8f * 1.0f * 0.7f), "a catalog, E 0.5, F 0: %f", rowplan_score(&r));
    r.E = 0; CHECK(NEAR(rowplan_score(&r), 0.3f * 0.8f * 1.4f * 0.7f), "E not counted (0) is 1");
    r.n = 0; CHECK(rowplan_score(&r) == 0, "an empty row scores 0"); }

  /* freshness: the share of the first 8 not shown lately */
  { RpRow r; mk(&r, "c:a", -1, 10, "z", -1); char seen[3][24] = { "z0", "z1", "z9" }; CHECK(NEAR(rowplan_fresh(&r, (const char (*)[24])seen, 3), 6.0f / 8), "2 of the first 8 shown: F 0.75"); r.n = 0; CHECK(NEAR(rowplan_fresh(&r, NULL, 0), 1), "an empty row is fresh"); }

  /* the locked rows first and second; the smart ones by score */
  { RpRow rows[6]; int ord[6];
    mk(&rows[0], "c:low", -1, 10, "a", -1); mk(&rows[1], "t10m", -1, 10, "t", 0.25f); /* (0.35: over the catalog's unranked 0.3 x 0.8 x 1.4 = 0.336) */ mk(&rows[2], "fy", 1, 20, "f", 0.9f); mk(&rows[3], "b1", -1, 20, "b", 0.8f); mk(&rows[4], "cw", 0, 3, "w", -1); mk(&rows[5], "gem", -1, 20, "g", 0.5f);
    int n = rowplan_assemble(rows, 6, ord, RP_ROWS_MAX);
    CHECK(n == 6 && !strcmp(keys(rows, ord, n), "cw,fy,b1,gem,t10m,c:low"), "cw, For you, then by score: %s", keys(rows, ord, n));
    CHECK(rows[4].place == 0 && rows[2].place == 1 && rows[3].place == 2, "each row knows its place");
    CHECK(rows[4].n == 3, "Continue Watching keeps its few titles (never dropped, never thinned)"); }

  /* a row the person moved keeps its place; the smart ones flow round it */
  { RpRow rows[5]; int ord[5];
    mk(&rows[0], "cw", 0, 4, "w", -1); mk(&rows[1], "c:mine", 3, 10, "m", -1); mk(&rows[2], "b1", -1, 20, "b", 0.9f); mk(&rows[3], "b2", -1, 20, "c", 0.8f); mk(&rows[4], "new", -1, 20, "n", 0.6f);
    int n = rowplan_assemble(rows, 5, ord, RP_ROWS_MAX);
    CHECK(!strcmp(keys(rows, ord, n), "cw,b1,b2,c:mine,new"), "moved to place 3, it stays there: %s", keys(rows, ord, n)); }

  /* the first 10 places of later rows cleared of titles above; the rest left as they are */
  { RpRow rows[3]; int ord[3];
    mk(&rows[0], "b1", -1, 20, "s", 0.9f); mk(&rows[1], "c:cat", -1, 30, "q", -1);
    for (int i = 0; i < 6; i++) snprintf(rows[1].it[i * 2].id, 24, "s%d", i); /* (six of b1's titles in its first 12 places) */
    snprintf(rows[1].it[20].id, 24, "s19"); /* (and one far down) */
    mk(&rows[2], "t10m", -1, 10, "s", 0.1f); /* (Top 10: the same titles, kept) */
    int n = rowplan_assemble(rows, 3, ord, RP_ROWS_MAX);
    CHECK(n == 3 && !strcmp(keys(rows, ord, n), "b1,c:cat,t10m"), "order: %s", keys(rows, ord, n));
    int dup = 0; for (int i = 0; i < 6; i++) { char id[8]; snprintf(id, sizeof id, "s%d", i); dup += has(&rows[1], id, RP_FIRST); } CHECK(dup == 0, "none of b1's titles in the catalog's first 10 places");
    CHECK(rows[1].n == 24 && has(&rows[1], "s19", RP_ITEMS), "the catalog's other titles kept, the one far down too (%d)", rows[1].n);
    CHECK(rows[2].n == 10 && has(&rows[2], "s0", 1), "Top 10 keeps its titles and ranks"); }

  /* the type penalty: the second catalog counts 0.8 times, so Because goes between */
  { RpRow rows[3]; int ord[3];
    mk(&rows[0], "c:one", -1, 10, "a", 0.5f); mk(&rows[1], "c:two", -1, 10, "b", 0.5f); mk(&rows[2], "b1", -1, 10, "c", 0.40f); /* catalogs 0.5 x 0.8 = 0.4; Because 0.4 x 0.95 = 0.38; the second catalog 0.4 x 0.8 = 0.32 */
    int n = rowplan_assemble(rows, 3, ord, RP_ROWS_MAX); CHECK(!strcmp(keys(rows, ord, n), "c:one,b1,c:two"), "penalty: %s", keys(rows, ord, n)); }

  /* a smart row left with under 6 titles is dropped */
  { RpRow rows[3]; int ord[3];
    mk(&rows[0], "fy", 1, 20, "p", 0.9f); mk(&rows[1], "cw", 0, 2, "w", -1); mk(&rows[2], "b1", -1, 12, "p", 0.95f); /* (b1: For you's titles, but 2 of its own past place 10) */
    for (int i = 10; i < 12; i++) snprintf(rows[2].it[i].id, 24, "own%d", i);
    int n = rowplan_assemble(rows, 3, ord, RP_ROWS_MAX); CHECK(n == 2 && rows[2].place == -1 && rows[2].n == 2, "b1 thinned to 2, dropped: %d rows, b1 %d left", n, rows[2].n);
    mk(&rows[2], "c:five", -1, 5, "f5_", -1); n = rowplan_assemble(rows, 3, ord, RP_ROWS_MAX); CHECK(n == 2 && rows[2].place == -1, "a catalog of 5: dropped"); }

  /* 18 rows at most (the fixed ones always) */
  { static RpRow rows[25]; int ord[25]; char k[16];
    for (int i = 0; i < 25; i++) { snprintf(k, sizeof k, "c:%02d", i); char p[8]; snprintf(p, sizeof p, "r%d_", i); mk(&rows[i], k, -1, 10, p, -1); rows[i].it[0].s = 1 - i * 0.01f; }
    rows[24].fixed = 2; int n = rowplan_assemble(rows, 25, ord, RP_ROWS_MAX);
    CHECK(n == RP_ROWS_MAX, "capped at %d: %d", RP_ROWS_MAX, n); CHECK(rows[24].place == 2, "the moved row is in, at its place"); int last = 0; for (int i = 0; i < 25; i++) if (rows[i].place >= 0) last++; CHECK(last == RP_ROWS_MAX, "the rest dropped"); }

  /* the same rows make the same plan; Home Studio's merge gives the plan's order back */
  { RpRow a[6], b[6]; int oa[6], ob[6];
    mk(&a[0], "cw", 0, 4, "w", -1); mk(&a[1], "fy", 1, 20, "f", 0.9f); mk(&a[2], "c:x", -1, 20, "x", -1); mk(&a[3], "b1", -1, 20, "b", 0.7f); mk(&a[4], "t10s", -1, 10, "t", 0.3f); mk(&a[5], "new", -1, 20, "n", 0.4f);
    memcpy(b, a, sizeof a); int na = rowplan_assemble(a, 6, oa, RP_ROWS_MAX), nb = rowplan_assemble(b, 6, ob, RP_ROWS_MAX);
    CHECK(na == nb && !memcmp(oa, ob, sizeof(int) * (size_t)na), "the same plan twice");
    int fixed[6]; float rk[6]; int mo[6]; for (int i = 0; i < 6; i++) { fixed[i] = a[i].fixed; rk[i] = a[i].place >= 0 ? (float)a[i].place : 99; }
    rowplan_merge(fixed, rk, 6, mo); CHECK(!memcmp(mo, oa, sizeof(int) * (size_t)na), "the merge keeps the plan's order");
    fixed[2] = 1; rk[2] = 0; rowplan_merge(fixed, rk, 6, mo); CHECK(mo[0] == 0 && (mo[1] == 1 || mo[1] == 2) && (mo[2] == 1 || mo[2] == 2), "two rows wanting place 1: both kept, in turn"); }

  /* Noir's calls: 40 a day a TV (SPEC 4.4) */
  { CHECK(rowplan_calls_used("2026-12-11", "2026-12-11", 12) == 12 && rowplan_calls_used("2026-12-11", "2026-12-10", 39) == 0 && rowplan_calls_used("2026-12-11", "", 5) == 0 && rowplan_calls_used("2026-12-11", NULL, 5) == 0, "another day's count, or none: none today");
    CHECK(rowplan_calls_grant("2026-12-11", "2026-12-11", 0, 1, RP_CALLS_DAY) == 1 && rowplan_calls_grant("2026-12-11", "2026-12-11", 39, 1, RP_CALLS_DAY) == 1 && rowplan_calls_grant("2026-12-11", "2026-12-11", 40, 1, RP_CALLS_DAY) == 0, "the 40th fits, the 41st does not");
    CHECK(rowplan_calls_grant("2026-12-11", "2026-12-11", 35, 10, RP_CALLS_DAY) == 5 && rowplan_calls_grant("2026-12-11", "2026-12-11", 52, 3, RP_CALLS_DAY) == 0 && rowplan_calls_grant("2026-12-11", "2026-12-11", 0, 0, RP_CALLS_DAY) == 0, "a part of a batch fits; past the cap, nothing");
    CHECK(rowplan_calls_grant("2026-12-12", "2026-12-11", 40, 10, RP_CALLS_DAY) == 10, "the next day starts again");
    /* a day as Noir spends it: each Top 10 list every 6 h (1 call) and an IMDb id for each title new to it (here all
       10 every time, far more than a real day), plus 2 after each of 8 finished titles: never past 40 */
    char day[16] = ""; int n = 0, made = 0, refused = 0;
    for (int h = 0; h < 24; h += 6) for (int tv = 0; tv < 2; tv++) { int g = rowplan_calls_grant("2026-12-11", day, n, 1, RP_CALLS_DAY); if (!g) { refused++; continue; }
      n = rowplan_calls_used("2026-12-11", day, n) + g; snprintf(day, sizeof day, "2026-12-11"); made += g; g = rowplan_calls_grant("2026-12-11", day, n, 10, RP_CALLS_DAY); n += g; made += g; refused += 10 - g; }
    for (int f = 0; f < 8; f++) { int g = rowplan_calls_grant("2026-12-11", day, n, 2, RP_CALLS_DAY); n += g; made += g; refused += 2 - g; }
    CHECK(made == 40 && n == 40 && refused > 0, "a heavy day: %d calls made (40 at most), %d refused", made, refused);
    CHECK(rowplan_calls_grant("2026-12-12", day, n, 1, RP_CALLS_DAY) == 1, "and the next day the Top 10 is asked again"); }

  /* the cold start's row: its type, and twelve titles across genres (one of each first, in TMDB's order) */
  { CHECK(rowplan_type_of("pick") == RP_COLD && NEAR(rowplan_prior(RP_COLD), 1.0f), "Pick a few you love: its own type");
    int g[14] = { 28, 28, 18, 35, 28, 18, 878, 0, 0, 16, 35, 27, 80, 18 }, o[14];
    int m = rowplan_spread(g, 14, o, 12); int want[12] = { 0, 2, 3, 6, 7, 8, 9, 11, 12, 1, 4, 5 };
    CHECK(m == 12 && !memcmp(o, want, sizeof want), "one of each genre first (and those with none), then the rest in order");
    m = rowplan_spread(g, 3, o, 12); CHECK(m == 3 && o[0] == 0 && o[1] == 2 && o[2] == 1, "fewer than asked: all of them");
    CHECK(rowplan_spread(g, 0, o, 12) == 0 && rowplan_spread(NULL, 5, o, 12) == 0 && rowplan_spread(g, 14, o, 0) == 0, "nothing in, nothing out"); }

  /* nothing at all */
  { int o[1]; CHECK(rowplan_assemble(NULL, 0, o, RP_ROWS_MAX) == 0, "no rows, no plan"); }

  printf("rowplan: %d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0; }
