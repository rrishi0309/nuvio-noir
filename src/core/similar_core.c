#include "core/similar_core.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
static int words(unsigned *out, const cJSON *a) {
  int n = 0;
  const cJSON *v;
  if (!cJSON_IsArray(a))
    return 0;
  cJSON_ArrayForEach(v, a) {
    if (n >= SIMC_WORDS)
      break;
    if (!cJSON_IsString(v) || !v->valuestring[0])
      continue;
    unsigned h = 2166136261u; /* FNV-1a */
    for (const unsigned char *s = (const unsigned char *)v->valuestring; *s; s++)
      h = (h ^ (*s < 0x80 ? (unsigned)tolower(*s) : *s)) * 16777619u;
    int had = 0;
    for (int i = 0; i < n; i++)
      had |= out[i] == h;
    if (!had)
      out[n++] = h;
  }
  return n;
}
static int year_of(const cJSON *m) {
  static const char *const K[] = { "year", "releaseInfo" };
  for (int i = 0; i < 2; i++) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(m, K[i]);
    int y = cJSON_IsNumber(v) ? v->valueint : cJSON_IsString(v) ? atoi(v->valuestring) : 0;
    if (y >= 1870 && y < 2200)
      return y;
  }
  return 0;
}
void simc_read(SimFeat *f, const cJSON *m, const char *genresKey) {
  memset(f, 0, sizeof *f);
  if (genresKey)
    f->ng = words(f->g, cJSON_GetObjectItemCaseSensitive(m, genresKey));
  if (!f->ng)
    f->ng = words(f->g, cJSON_GetObjectItemCaseSensitive(m, "genres"));
  f->nd = words(f->d, cJSON_GetObjectItemCaseSensitive(m, "director"));
  f->nc = words(f->c, cJSON_GetObjectItemCaseSensitive(m, "cast"));
  f->year = year_of(m);
}
static int shared(const unsigned *a, int na, const unsigned *b, int nb) {
  int n = 0;
  for (int i = 0; i < na; i++)
    for (int j = 0; j < nb; j++)
      n += a[i] == b[j];
  return n;
}
float simc_score(const SimFeat *a, const SimFeat *b) {
  int g = shared(a->g, a->ng, b->g, b->ng), all = a->ng + b->ng - g, c = shared(a->c, a->nc, b->c, b->nc);
  float s = all ? 3.0f * (float)g / (float)all : 0;
  if (shared(a->d, a->nd, b->d, b->nd))
    s += 2;
  s += (float)(c > 2 ? 2 : c);
  int apart = abs(a->year - b->year);
  if (a->year && b->year && apart < 20)
    s += 1.0f - (float)apart / 20.0f;
  return s;
}
int simc_place(const float *scores, const int *ranks, int n, int cap, float score, int rank) {
  int at = n;
  while (at > 0 && (scores[at - 1] < score || (scores[at - 1] == score && ranks[at - 1] > rank)))
    at--;
  return at < cap ? at : -1;
}
