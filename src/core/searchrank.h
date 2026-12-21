/* How Search orders what it finds. Plain data only: no network, no clock, no screen. */
#ifndef SB_SEARCHRANK_H
#define SB_SEARCHRANK_H
#include "core/stremio.h"
#include <stddef.h>

#define SEARCH_TEXT 200
/* How well a title answers a query, best last. SEARCH_YEAR is added when the query's year is the title's too */
enum {
  SEARCH_LOOSE, /* the source thought so, its name does not say why (an actor, another title) */
  SEARCH_NEAR, /* a letter or two away */
  SEARCH_WORDS, /* every word, in any order */
  SEARCH_INSIDE, /* the whole query, further into the name */
  SEARCH_PARTIAL, /* the name starts with it, the last word unfinished */
  SEARCH_PREFIX, /* the name starts with it */
  SEARCH_EXACT, /* the name itself, with or without its article */
  SEARCH_YEAR = 10
};
typedef struct {
  char text[SEARCH_TEXT], base[SEARCH_TEXT]; /* folded; base leaves a trailing year out */
  int year; /* that year, 0 for none */
} SearchQuery;
typedef struct {
  short tier, main, near; /* main: it is the name up to its colon. near: a letter or two off, wherever it was put */
  float pop; /* 0 to 1, below 0 when nobody said */
  unsigned key; /* of the name, however it is spelt */
  int year, place, source; /* place: where it stood in the best answer it came in */
} SearchRank;

/* Lower case, no accents, punctuation as single spaces, "&" as "and". Returns the length. */
size_t search_fold(const char *s, char *out, size_t cap);
void search_read(SearchQuery *q, const char *text);
/* The query as sources are asked for it: single spaces and none of the full stops dictation adds. withYear 0 leaves
   out a trailing year, which most addons would look for in the title. */
void search_ask(const char *text, int withYear, char *out, size_t cap);
int search_year(const Item *it); /* 0 when it does not say */
int search_tier(const SearchQuery *q, const char *name, int year);
int search_fits(const SearchQuery *q, const Item *it); /* its name holds every word typed */
int search_same(const Item *a, const Item *b); /* one title under two addons' ids */
SearchRank search_rank(const SearchQuery *q, const Item *it, int source, int place);
int search_rank_cmp(const SearchRank *a, const SearchRank *b); /* below 0: a goes first */
/* Folds one source's answer into the n results held (room for max of each) and returns how many there are now.
   The first `keep` stay where they are and what they are. The rest is put in order; when full, the last give way. */
int search_merge(const SearchQuery *q, Item *items, SearchRank *ranks, int n, int max, int keep, const Item *add,
                 int nadd, int source);
#endif
