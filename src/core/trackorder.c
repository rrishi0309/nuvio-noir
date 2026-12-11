#include "core/trackorder.h"
#include <ctype.h>
#include <string.h>
#include <strings.h>

static int before(const TrackOrder *a, const TrackOrder *b) {
  if (a->role != b->role)
    return a->role < b->role;
  if (a->language != b->language)
    return a->language > b->language;
  if (a->atmos != b->atmos)
    return a->atmos > b->atmos;
  return a->label && b->label && strcasecmp(a->label, b->label) < 0;
}

void track_order(const TrackOrder *keys, int *order, int n) {
  for (int i = 0; i < n; i++) {
    int j = i;
    while (j > 0 && before(&keys[i], &keys[order[j - 1]])) {
      order[j] = order[j - 1];
      j--;
    }
    order[j] = i;
  }
}

static int named(const char *s, const char *word) {
  size_t n = strlen(word);
  for (const char *p = s; (p = strcasestr(p, word)); p++)
    if ((p == s || !isalnum((unsigned char)p[-1])) && !isalnum((unsigned char)p[n]))
      return 1;
  return 0;
}

int track_subtitle_flags(const char *name) {
  return (named(name, "forced") ? TRACK_FORCED : 0) |
         (named(name, "SDH") || named(name, "hearing impaired") ? TRACK_SDH : 0);
}
