#ifndef SB_CATALOG_H
#define SB_CATALOG_H
#include <stddef.h>
#include "cJSON.h"

#define CATALOG_GRID_LIMIT 1000
#define CATALOG_EXTRA_CAP 200

typedef struct {
  float imdbScore, tmdbScore;
  double popularity;
  int votes;
  short year, runtime;
  unsigned char hasPopularity, hasVotes;
} CatalogMetrics;

typedef enum {
  CAT_ORDER_ORIGINAL, CAT_ORDER_POPULARITY, CAT_ORDER_TMDB, CAT_ORDER_VOTES,
  CAT_ORDER_YEAR, CAT_ORDER_RUNTIME, CAT_ORDER_IMDB, CAT_ORDER_NAME, CAT_ORDER_COUNT
} CatalogOrder;

typedef struct {
  int tv, genre, year, minScore, minVotes, minRuntime, maxRuntime;
  CatalogOrder order;
} DiscoverQuery;

typedef struct {
  int id;
  const char *name;
} DiscoverGenre;

struct Item;
struct ItemList;

/* Zero values mean no filter. The movie and TV date parameters differ. */
int discover_path(char *out, size_t cap, const DiscoverQuery *q, const char *lang, int page);
/* Last applied server filters, kept separately for films and series in local profile storage. */
cJSON *discover_preset(const DiscoverQuery *query);
DiscoverQuery discover_restore(const cJSON *preset, int tv);
const DiscoverGenre *discover_genres(int tv, int *count);
/* Parse a TMDB list into a caller-owned result. totalPages is capped at the last accessible page. */
struct ItemList *discover_parse(const cJSON *body, int tv, int page, int *totalPages);

void catalog_metrics_read(CatalogMetrics *out, const cJSON *meta);
void catalog_metrics_write(cJSON *meta, const CatalogMetrics *m);
int catalog_has_order(const CatalogMetrics *m, CatalogOrder order);
int catalog_index(const struct Item *items, int n, int *out, CatalogOrder order, CatalogOrder score,
                  int floor, int includeUnrated);

/* A single declared option per field. NULL removes that field. Failure leaves extra unchanged. */
int catalog_extra_replace(char *extra, const char *name, const char *value);
int catalog_extra_selected(const char *extra, const char *name, const char *value);
/* One oversize response may fill the grid. The caller advances using the raw response total. */
int catalog_append(struct ItemList *to, const struct ItemList *page);

#endif
