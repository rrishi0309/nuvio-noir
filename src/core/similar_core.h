/* How alike two titles are, from what Cinemeta's lists already carry (no key, no extra request a title).
   Score: shared genres (0..3: shared / all of both), the same director 2, shared cast 1 each up to 2,
   and up to 1 for release years close together (0 from 20 years apart). cJSON only, so tests/similar can run it. */
#ifndef SB_SIMILAR_CORE_H
#define SB_SIMILAR_CORE_H
#include "cJSON.h"
#define SIMC_WORDS 16
typedef struct {
  unsigned g[SIMC_WORDS], d[SIMC_WORDS], c[SIMC_WORDS]; /* hashes of the lower-case names */
  int ng, nd, nc, year;
} SimFeat;
/* genresKey: the array to read the genres from first ("genres" when it is missing or NULL) */
void simc_read(SimFeat *f, const cJSON *meta, const char *genresKey);
float simc_score(const SimFeat *a, const SimFeat *b);
/* Where a title belongs in a list kept best first (equal scores: the lower rank first).
   scores/ranks hold n entries, at most cap. -1: not good enough for a full list. */
int simc_place(const float *scores, const int *ranks, int n, int cap, float score, int rank);
#endif
