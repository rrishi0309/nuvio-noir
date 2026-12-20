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

typedef enum { EPORDER_NEXT_ORIGINAL, EPORDER_NEXT_ORDERED, EPORDER_NEXT_PENDING } EpisodeNext;
/* An applied order sets *next to NULL at the end of the rail. A pending
   group leaves the original successor available to the caller as a fallback. */
EpisodeNext eporder_next(const char *series, const cJSON *videos, const char *current, const cJSON **next);
#endif
