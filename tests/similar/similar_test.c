/* The no-key "Similar" ranking. --real FILE [pages]: ranks public Cinemeta lists saved as
   {"metas":{"type:id":meta},"cats":[{"type","genre","skip","metas":[]}]} */
#include "core/similar_core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fails;
#define CHECK(c, m) do { int ok_ = !!(c); printf("%s %s\n", ok_ ? "ok  " : "FAIL", m); fails += !ok_; } while (0)
static SimFeat feat(const char *js, const char *gk) {
  SimFeat f;
  memset(&f, 0x5a, sizeof f); /* whatever was there before must not show */
  cJSON *j = cJSON_Parse(js);
  simc_read(&f, j, gk);
  cJSON_Delete(j);
  return f;
}
#define NEAR(a, b) (fabsf((a) - (b)) < 0.001f)
static void synthetic(void) {
  SimFeat w = feat("{\"genres\":[\"Drama\",\"Music\"],\"director\":[\"A One\"],\"cast\":[\"P\",\"Q\",\"R\"],\"year\":\"2014\"}", NULL);
  SimFeat same = feat("{\"genres\":[\"drama\",\"MUSIC\"],\"director\":[\"a one\"],\"cast\":[\"p\",\"q\",\"r\"],\"releaseInfo\":\"2014\"}", NULL);
  SimFeat pop = feat("{\"genres\":[\"Drama\"],\"director\":[\"B\"],\"cast\":[\"Z\"],\"year\":\"2026\"}", NULL);
  SimFeat dir = feat("{\"genres\":[\"Drama\"],\"director\":[\"A One\"],\"cast\":[\"Z\"],\"year\":\"2026\"}", NULL);
  CHECK(w.ng == 2 && w.nd == 1 && w.nc == 3 && w.year == 2014, "reads genres, director, cast and year");
  CHECK(NEAR(simc_score(&w, &same), 8), "everything shared: 3 + 2 + 2 (cast is capped) + 1, whatever the case");
  CHECK(NEAR(simc_score(&w, &pop), 1.5f + 0.4f), "half the genres, 12 years apart");
  CHECK(NEAR(simc_score(&w, &dir) - simc_score(&w, &pop), 2), "the same director counts 2");
  CHECK(NEAR(simc_score(&w, &pop), simc_score(&pop, &w)), "the same both ways round");
  SimFeat none = feat("{}", NULL), bad = feat("{\"genres\":\"Drama\",\"director\":null,\"cast\":[1,null,\"\"],\"year\":20}", NULL);
  CHECK(!none.ng && !none.nd && !none.nc && !none.year && simc_score(&none, &none) == 0, "nothing known: 0, not a match");
  CHECK(!bad.ng && !bad.nd && !bad.nc && !bad.year, "wrong types and empty names are left out");
  SimFeat num = feat("{\"year\":2014}", NULL), run = feat("{\"year\":\"2011\xe2\x80\x93" "2019\"}", NULL);
  CHECK(num.year == 2014 && run.year == 2011, "a year as a number, and a series' first year");
  SimFeat tr = feat("{\"genres\":[\"Drame\"],\"_genresEn\":[\"Drama\"]}", "_genresEn");
  SimFeat tr0 = feat("{\"genres\":[\"Drama\"],\"_genresEn\":[]}", "_genresEn");
  CHECK(simc_score(&tr, &pop) == 3 && simc_score(&tr0, &pop) == 3, "English genres first, the shown ones when there are none");
  SimFeat dup = feat("{\"genres\":[\"Drama\",\"Drama\",\"Music\"]}", NULL);
  CHECK(dup.ng == 2, "a name given twice counts once");
  char big[2048] = "{\"cast\":[\"n0\"";
  for (int i = 1; i < 60; i++)
    snprintf(big + strlen(big), sizeof big - strlen(big), ",\"n%d\"", i);
  strcat(big, "]}");
  SimFeat many = feat(big, NULL);
  CHECK(many.nc == SIMC_WORDS, "a long cast stops at the room there is");
  float s[4] = { 5, 3, 3, 1 };
  int r[4] = { 9, 2, 7, 0 };
  CHECK(simc_place(s, r, 4, 4, 6, 50) == 0, "the best goes first");
  CHECK(simc_place(s, r, 4, 4, 3, 5) == 2, "equal scores keep the lists' order");
  CHECK(simc_place(s, r, 4, 4, 1, 3) == -1 && simc_place(s, r, 4, 5, 1, 3) == 4, "a full list turns the worst away");
  CHECK(simc_place(NULL, NULL, 0, 4, 0, 0) == 0, "an empty list takes anything");
}
static const char *str(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItem(o, k);
  return cJSON_IsString(v) ? v->valuestring : "";
}
#define CAP 30
static int real(const char *path, int pages) {
  FILE *f = fopen(path, "rb");
  if (!f) { perror(path); return 1; }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  rewind(f);
  char *b = malloc((size_t)n + 1);
  b[fread(b, 1, (size_t)n, f)] = 0;
  fclose(f);
  cJSON *j = cJSON_Parse(b);
  const cJSON *t, *c, *m, *g;
  cJSON_ArrayForEach(t, cJSON_GetObjectItem(j, "metas")) {
    SimFeat a, x;
    simc_read(&a, t, NULL);
    float sc[CAP + 1];
    int rk[CAP + 1], k = 0, page = 0;
    const cJSON *it[CAP + 1];
    cJSON_ArrayForEach(c, cJSON_GetObjectItem(j, "cats")) {
      int gi = 0, in = -1;
      cJSON_ArrayForEach(g, cJSON_GetObjectItem(t, "genres")) {
        if (gi < 3 && !strcmp(g->valuestring, str(c, "genre"))) in = gi;
        gi++;
      }
      int skip = cJSON_GetObjectItem(c, "skip")->valueint;
      if (in < 0 || strcmp(str(c, "type"), str(t, "type")) || skip >= pages * 50) continue;
      page = skip / 50 * 3 + in;
      int pos = 0;
      cJSON_ArrayForEach(m, cJSON_GetObjectItem(c, "metas")) {
        int rank = page * 1000 + pos++, dup = !strcmp(str(m, "id"), str(t, "id"));
        for (int i = 0; i < k; i++) dup |= !strcmp(str(it[i], "id"), str(m, "id"));
        if (dup) continue;
        simc_read(&x, m, NULL);
        float s = simc_score(&a, &x);
        int at = simc_place(sc, rk, k, CAP, s, rank);
        if (at < 0) continue;
        if (k < CAP) k++;
        for (int i = k - 1; i > at; i--) { sc[i] = sc[i - 1]; rk[i] = rk[i - 1]; it[i] = it[i - 1]; }
        sc[at] = s; rk[at] = rank; it[at] = m;
      }
    }
    printf("%s:", str(t, "name"));
    for (int i = 0; i < k && i < 6; i++) printf(" %s (%.1f)%s", str(it[i], "name"), sc[i], i < 5 ? "," : "");
    puts("");
  }
  cJSON_Delete(j);
  free(b);
  return 0;
}
int main(int argc, char **argv) {
  if (argc > 2 && !strcmp(argv[1], "--real"))
    return real(argv[2], argc > 3 ? atoi(argv[3]) : 4);
  synthetic();
  printf("\n%s (%d failed)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
