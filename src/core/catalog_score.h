#ifndef SB_CATALOG_SCORE_H
#define SB_CATALOG_SCORE_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Only explicitly labelled user scores. Year, maturity rating and percent
   approval are different scales, and a missing score is not zero. */
static inline int poster_score(const char *line, char *out, size_t cap) {
  const char *p = strstr(line, "IMDb ");
  if (!p)
    p = strstr(line, "TMDB ");
  if (!p || p[5] < '0' || p[5] > '9')
    return 0;
  const char *n = p + 5;
  size_t len = strspn(n, "0123456789");
  if (n[len] == '.') {
    size_t frac = strspn(n + len + 1, "0123456789");
    if (!frac)
      return 0;
    len += 1 + frac;
  }
  if (n[len] && n[len] != ' ' && n[len] != 0x1f)
    return 0;
  double value = strtod(n, NULL);
  if (!(value > 0 && value <= 10))
    return 0;
  int count = snprintf(out, cap, "%.4s %.1f", p, value);
  return count > 0 && (size_t)count < cap;
}
#endif
