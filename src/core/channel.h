#ifndef SB_CHANNEL_H
#define SB_CHANNEL_H
#include "core/stremio.h"
#include <string.h>

static inline int channel_at(const ItemList *list, int i) {
  return i >= 0 && i < list->n && list->items[i].id[0] && !strcmp(list->items[i].type, "tv");
}
/* Mixed collections may contain films, blank ids and repeats. Never step onto the same channel. */
static inline int channel_next(const ItemList *list, int at, int step) {
  if (!channel_at(list, at) || (step != -1 && step != 1))
    return -1;
  int j = at;
  for (int k = 1; k < list->n; k++) {
    j = (j + step + list->n) % list->n;
    if (channel_at(list, j) && strcmp(list->items[at].id, list->items[j].id))
      return j;
  }
  return -1;
}
#endif
