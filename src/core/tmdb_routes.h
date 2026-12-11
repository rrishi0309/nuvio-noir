#ifndef SB_TMDB_ROUTES_H
#define SB_TMDB_ROUTES_H
#include <string.h>

/* Fixed vocabulary only. Never use IDs, raw URLs or query parameters as
   counters or labels, including on malformed requests. */
enum { TR_FIND, TR_DETAILS, TR_IDS, TR_SEASON, TR_DISCOVER, TR_TREND, TR_SEARCH, TR_PERSON, TR_RATING,
       TR_CONFIG, TR_OTHER, TR_COUNT };
static inline int tmdb_route(const char *path) {
  if (!path)
    return TR_OTHER;
  if (!strncmp(path, "/3/", 3))
    path += 2;
  if (!strncmp(path, "/find/", 6)) return TR_FIND;
  if (!strncmp(path, "/discover/", 10)) return TR_DISCOVER;
  if (!strncmp(path, "/trending/", 10)) return TR_TREND;
  if (!strncmp(path, "/search/", 8)) return TR_SEARCH;
  if (!strncmp(path, "/person/", 8)) return TR_PERSON;
  if (!strncmp(path, "/configuration", 14)) return TR_CONFIG;
  if (strncmp(path, "/tv/", 4) && strncmp(path, "/movie/", 7))
    return TR_OTHER;
  path += path[1] == 't' ? 4 : 7;
  path += strspn(path, "0123456789");
  if (!strncmp(path, "/external_ids", 13)) return TR_IDS;
  if (!strncmp(path, "/season/", 8)) return TR_SEASON;
  if (!strncmp(path, "/content_ratings", 16) || !strncmp(path, "/release_dates", 14)) return TR_RATING;
  return TR_DETAILS;
}
#endif
