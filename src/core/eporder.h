#ifndef SB_EPORDER_H
#define SB_EPORDER_H
#include "cJSON.h"

#define EPORDER_AIR "air"
#define EPORDER_KEY_CAP 66

/* The empty string is the original order. TMDB keys are "g" followed by the group ID. */
const char *eporder_saved(const char *series);
int eporder_save(const char *series, const char *key);

typedef struct {
  const cJSON **videos; /* caller frees the array; the input still owns every video */
  int count;
  int matched; /* within the alternate order */
  int regular; /* matched plus unmatched; specials follow */
} EpisodeOrder;

/* Return a permutation of the original video nodes when the order can be applied.
   Set groups to NULL for air date; use the TMDB group's "groups" array otherwise. */
EpisodeOrder eporder_arrange(const cJSON *videos, const cJSON *groups);
EpisodeOrder eporder_resolve(const char *series, const cJSON *videos, const char *key, int *pending);

/* Return 1 and update *next when an order applies. NULL ends the current
   rail or suspends Next until a pending group resolves. Return 0 to keep the
   original order on failure. The caller checks release and queue precedence. */
int eporder_next(const char *series, const cJSON *videos, const char *current, const cJSON **next);
#endif
