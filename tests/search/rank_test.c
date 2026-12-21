/* How Search orders titles: folding, tiers, duplicates and merging. Plain data, nothing is linked but the module. */
#include "core/searchrank.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void folds(const char *in, const char *want) {
  char out[SEARCH_TEXT];
  size_t n = search_fold(in, out, sizeof out);
  if (strcmp(out, want) || n != strlen(want)) {
    printf("fold \"%s\": \"%s\", wanted \"%s\"\n", in, out, want);
    abort();
  }
}
static int tier(const char *query, const char *name, int year) {
  SearchQuery q;
  search_read(&q, query);
  return search_tier(&q, name, year);
}
static void is(const char *query, const char *name, int year, int want) {
  int got = tier(query, name, year);
  if (got != want) {
    printf("\"%s\" for \"%s\" (%d): %d, wanted %d\n", name, query, year, got, want);
    abort();
  }
}
static Item title(const char *id, const char *type, const char *name, int year) {
  Item it = { .cw = 0 };
  snprintf(it.id, sizeof it.id, "%s", id);
  snprintf(it.type, sizeof it.type, "%s", type);
  snprintf(it.name, sizeof it.name, "%s", name);
  if (year)
    snprintf(it.metaLine, sizeof it.metaLine, "%d", year);
  return it;
}
static Item known(const char *id, const char *name, int year, double popularity) {
  Item it = title(id, "movie", name, year);
  it.catalog.popularity = popularity;
  it.catalog.hasPopularity = 1;
  return it;
}
static Item pool[64];
static SearchRank ranks[64];
static int held;
static SearchQuery asked;
static void start(const char *q) {
  held = 0;
  search_read(&asked, q);
}
static void answer(int source, int keep, int max, const Item *it, int n) {
  held = search_merge(&asked, pool, ranks, held, max, keep, it, n, source);
}
static void order(const char *const *ids, int n) {
  int ok = n == held;
  for (int i = 0; ok && i < n; i++)
    ok = !strcmp(pool[i].id, ids[i]);
  if (ok)
    return;
  for (int i = 0; i < held; i++)
    printf("%d %s \"%s\" tier %d\n", i, pool[i].id, pool[i].name, ranks[i].tier);
  abort();
}
#define ORDER(...) order((const char *const[]){ __VA_ARGS__ }, sizeof((const char *const[]){ __VA_ARGS__ }) / sizeof(char *))

static void test_fold(void) {
  folds("", "");
  folds("  The   Last  Meridian ", "the last meridian");
  folds("Am\xc3\xa9lie", "amelie");
  folds("AME\xcc\x81LIE", "amelie"); /* a combining accent */
  folds("Spider-Man: No Way Home", "spider man no way home");
  folds("WALL\xc2\xb7" "E", "wall e");
  folds("Ocean's Eleven", "oceans eleven");
  folds("Ocean\xe2\x80\x99s Eleven", "oceans eleven");
  folds("L'Avventura", "l avventura");
  folds("L\xe2\x80\x99" "Auberge espagnole", "l auberge espagnole");
  folds("Fast & Furious", "fast and furious");
  folds("Stra\xc3\x9f" "e", "strasse");
  folds("\xc3\x86on Flux", "aeon flux");
  folds("\xc5\x81\xc3\xb3" "d\xc5\xba", "lodz");
  folds("\xc4\xb0stanbul \xc4\xb1\xc5\x9f\xc4\xb1k", "istanbul isik"); /* Turkish dotted and dotless i */
  folds("Ti\xe1\xba\xbfng Vi\xe1\xbb\x87t", "tieng viet");
  folds("\xd0\x81\xd0\xbb\xd0\xba\xd0\xb8", "\xd0\xb5\xd0\xbb\xd0\xba\xd0\xb8"); /* Ёлки, елки */
  folds("\xce\x9a\xcf\x85\xce\xbd\xcf\x8c\xce\xb4\xce\xbf\xce\xbd\xcf\x84\xce\xb1\xcf\x82",
        "\xce\xba\xcf\x85\xce\xbd\xce\xbf\xce\xb4\xce\xbf\xce\xbd\xcf\x84\xce\xb1\xcf\x83"); /* Κυνόδοντας */
  folds("\xd8\xa3\xd9\x8e\xd9\x81\xd9\x84\xd8\xa7\xd9\x85", "\xd8\xa7\xd9\x81\xd9\x84\xd8\xa7\xd9\x85"); /* Arabic alef and a vowel mark */
  folds("\xe5\x8d\x83\xe3\x81\xa8\xe5\x8d\x83\xe5\xb0\x8b", "\xe5\x8d\x83\xe3\x81\xa8\xe5\x8d\x83\xe5\xb0\x8b");
  folds("\xef\xbc\xa6\xef\xbc\x91", "f1"); /* full width */
  folds("bad \xff\xc3 bytes \xe2\x80", "bad bytes");
  folds("\xf0\x9f\x8f\x8e F1", "f1"); /* an emoji */
  char tiny[4];
  assert(search_fold("Dune", tiny, sizeof tiny) == 3 && !strcmp(tiny, "dun"));
  assert(search_fold("\xe5\x8d\x83\xe5\x8d\x83", tiny, sizeof tiny) == 3);
  assert(search_fold("ab\xe5\x8d\x83", tiny, sizeof tiny) == 2); /* never half a character */
}
static void test_tiers(void) {
  is("amelie", "Am\xc3\xa9lie", 2001, SEARCH_EXACT);
  is("Am\xc3\xa9lie", "Amelie", 2001, SEARCH_EXACT);
  is("spider man", "Spider-Man", 2002, SEARCH_EXACT);
  is("spiderman", "Spider-Man", 2002, SEARCH_EXACT);
  is("spiderman", "Spider-Man: No Way Home", 2021, SEARCH_PREFIX);
  is("walle", "WALL\xc2\xb7" "E", 2008, SEARCH_EXACT);
  is("f1", "F1: The Movie", 2025, SEARCH_PREFIX);
  is("f1", "Legends of F1", 2024, SEARCH_INSIDE);
  is("f1", "F11 and Be There", 2018, SEARCH_LOOSE);
  is("f1", "TF1", 0, SEARCH_LOOSE);
  is("matrix", "The Matrix", 1999, SEARCH_EXACT);
  is("the matrix", "Matrix", 1999, SEARCH_EXACT);
  is("die hard", "Die Hard", 1988, SEARCH_EXACT);
  is("miserables", "Les Mis\xc3\xa9rables", 2012, SEARCH_EXACT);
  is("avventura", "L'Avventura", 1960, SEARCH_EXACT);
  is("the", "The Matrix", 1999, SEARCH_PREFIX);
  is("mer", "Meridian", 0, SEARCH_PARTIAL);
  is("the last mer", "The Last Meridian", 2026, SEARCH_PARTIAL);
  is("meridian", "The Last Meridian", 2026, SEARCH_INSIDE);
  is("meridian last", "The Last Meridian", 2026, SEARCH_WORDS);
  is("fast furious", "Fast & Furious", 2009, SEARCH_WORDS);
  is("fast and furious", "Fast & Furious", 2009, SEARCH_EXACT);
  is("rocky 2", "Rocky II", 1979, SEARCH_EXACT);
  is("rocky ii", "Rocky 2", 1979, SEARCH_EXACT);
  is("dune part 2", "Dune: Part Two", 2024, SEARCH_EXACT);
  is("rocky 3", "Rocky II", 1979, SEARCH_LOOSE);
  is("malcolm", "Malcolm X", 1992, SEARCH_PREFIX);
  is("interstelar", "Interstellar", 2014, SEARCH_NEAR);
  is("spider mann", "Spider-Man: No Way Home", 2021, SEARCH_NEAR);
  is("harry poter", "Harry Potter and the Goblet of Fire", 2005, SEARCH_NEAR);
  is("tom hanks", "Forrest Gump", 1994, SEARCH_LOOSE);
  is("", "Dune", 2021, SEARCH_LOOSE);
  is("dune", "", 0, SEARCH_LOOSE);
  is("???", "Dune", 2021, SEARCH_LOOSE);
}
static void test_years(void) {
  is("dune 2021", "Dune", 2021, SEARCH_EXACT + SEARCH_YEAR);
  is("dune (2021)", "Dune", 2021, SEARCH_EXACT + SEARCH_YEAR);
  is("dune 2021", "Dune", 1984, SEARCH_EXACT);
  is("dune 2021", "Dune (2021)", 0, SEARCH_EXACT + SEARCH_YEAR);
  is("dune", "Dune (2021)", 0, SEARCH_EXACT);
  is("blade runner 2049", "Blade Runner 2049", 2017, SEARCH_EXACT + SEARCH_YEAR);
  is("blade runner 2049", "Blade Runner", 1982, SEARCH_EXACT);
  is("wonder woman 1984", "Wonder Woman 1984", 2020, SEARCH_EXACT + SEARCH_YEAR);
  is("1917", "1917", 2019, SEARCH_EXACT); /* the only word is the title, not a year */
  is("2001 a space odyssey", "2001: A Space Odyssey", 1968, SEARCH_EXACT);
  is("room 1408", "1408", 2007, SEARCH_LOOSE);
  char out[64];
  search_ask("  Dune   2021 ", 1, out, sizeof out);
  assert(!strcmp(out, "Dune 2021"));
  search_ask("  Dune   2021 ", 0, out, sizeof out);
  assert(!strcmp(out, "Dune"));
  search_ask("Dune (2021)", 0, out, sizeof out);
  assert(!strcmp(out, "Dune"));
  search_ask("1917", 0, out, sizeof out);
  assert(!strcmp(out, "1917"));
  search_ask("The Odyssey.", 1, out, sizeof out); /* as dictated */
  assert(!strcmp(out, "The Odyssey"));
  search_ask(" ... ", 1, out, sizeof out);
  assert(!strcmp(out, "."));
  search_ask("", 1, out, sizeof out);
  assert(!out[0]);
  char small[5];
  search_ask("ab\xe5\x8d\x83", 1, small, sizeof small);
  assert(!strcmp(small, "ab"));

  /* what stays on screen while the next letters are typed */
  Item a = title("tt1", "movie", "Dune", 2021), b = title("tt2", "movie", "Dune", 1984);
  const struct {
    const char *q;
    int a, b;
  } T[] = { { "du", 1, 1 }, { "dune ", 1, 1 }, { "dune 2", 1, 0 }, { "dune 202", 1, 0 }, { "dune 2021", 1, 0 },
            { "dune p", 0, 0 }, { "dun3", 0, 0 } };
  for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
    SearchQuery q;
    search_read(&q, T[i].q);
    assert(search_fits(&q, &a) == T[i].a && search_fits(&q, &b) == T[i].b);
  }
}
static void test_same(void) {
  Item a = title("tt1", "movie", "Am\xc3\xa9lie", 2001), b = title("tmdb:9", "movie", "Amelie", 2001);
  assert(search_same(&a, &b) && search_same(&b, &a));
  b = title("tmdb:9", "movie", "Amelie", 2002);
  assert(search_same(&a, &b));
  b = title("tmdb:9", "movie", "Amelie", 2010);
  assert(!search_same(&a, &b));
  b = title("tmdb:9", "movie", "Amelie", 0);
  assert(search_same(&a, &b));
  b = title("tmdb:9", "series", "Amelie", 2001);
  assert(!search_same(&a, &b));
  b = title("tt2", "movie", "Am\xc3\xa9lie", 2001); /* two entries of one catalogue are two titles */
  assert(!search_same(&a, &b));
  a = title("tmdb:9", "movie", "Dune", 2021);
  b = title("tmdb:9", "series", "Game of Thrones", 2011); /* TMDB numbers films and series apart */
  assert(!search_same(&a, &b));
  a = title("x1", "movie", "Spider-Man", 2002);
  b = title("y1", "movie", "Spiderman (2002)", 0);
  assert(search_same(&a, &b));
  a = title("n:1", "tv", "ESPN", 0);
  b = title("m:1", "tv", "ESPN", 0);
  assert(!search_same(&a, &b));
}
static void test_order(void) {
  /* Exact, then prefix, then the rest. The loose ones are still there, as their addon listed them. */
  start("dune");
  Item mixed[] = { title("a1", "movie", "Lynch on Lynch", 2004), title("a2", "movie", "Children of Dune", 2003),
                   title("a3", "movie", "Dune: Part Two", 2024), title("a4", "movie", "Jodorowsky", 2013),
                   title("a5", "movie", "Dune", 1984), title("a6", "movie", "Dune", 2021) };
  answer(1, 0, 64, mixed, 6);
  ORDER("a6", "a5", "a3", "a2", "a1", "a4");

  /* Popularity decides between equals, and where nobody says, the year between films of one name */
  start("dune");
  Item famous[] = { known("a1", "Dune", 2021, 2), known("a2", "Dune", 1984, 900) };
  answer(1, 0, 64, famous, 2);
  ORDER("a2", "a1");
  start("batman");
  Item films[] = { title("b1", "movie", "Batman: Gotham Tales", 2008), known("b2", "Batman Begins", 2005, 200) };
  answer(1, 0, 64, films, 2);
  ORDER("b2", "b1");
  start("dune 2021");
  Item years[] = { known("a1", "Dune", 1984, 900), title("a2", "movie", "Planet Dune", 2021), known("a3", "Dune", 2021, 5) };
  answer(1, 0, 64, years, 3);
  ORDER("a3", "a2", "a1");
  start("f1");
  Item f1[] = { title("c1", "movie", "Hunt vs Lauda: F1's Greatest Racing Rivals", 2013),
                title("c2", "movie", "F11 and Be There", 2018), title("c3", "series", "F1 Academy", 2023),
                title("c4", "movie", "F1: The Movie", 2025) };
  answer(1, 0, 64, f1, 4);
  ORDER("c4", "c3", "c1", "c2");
  /* a film nobody knows is spelt that way: the famous one follows it */
  start("interstelar");
  Item near[] = { known("d1", "Interstelar", 2014, 10), known("d2", "Interstelar 2: Operation Terra", 2016, 15),
                  known("d3", "Interstella 5555", 2003, 16), known("d4", "Interstellar", 2014, 235) };
  answer(0, 0, 64, near, 4);
  ORDER("d1", "d4", "d2", "d3");
}
static void test_sources(void) {
  Item imdb[] = { known("tt1", "The Matrix", 1999, 400), known("tt2", "The Matrix Reloaded", 2003, 150) };
  Item other[] = { title("tmdb:1", "movie", "Matrix", 1999), title("tmdb:7", "movie", "The Matrix Awakens", 2021) };
  Item third[] = { title("x:3", "movie", "Commander Matrix", 2010), title("tt2", "movie", "The Matrix Reloaded", 2003) };
  snprintf(other[0].description, sizeof other[0].description, "from the other addon");
  snprintf(other[0].poster, sizeof other[0].poster, "other.jpg");
  const Item *lists[] = { imdb, other, third };
  static const int turns[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
  for (int t = 0; t < 6; t++) { /* whoever answers first, the grid ends up the same */
    start("matrix");
    for (int i = 0; i < 3; i++)
      answer(turns[t][i], 0, 64, lists[turns[t][i]], 2);
    ORDER("tt1", "tt2", "tmdb:7", "x:3");
    assert(!strcmp(pool[0].name, "The Matrix") && !strcmp(pool[0].description, "from the other addon"));
  }
}
static void test_keep(void) {
  start("sky");
  Item first[] = { title("a1", "movie", "Big Sky", 2020), title("a2", "movie", "Sky Fall", 2012),
                   title("a3", "movie", "Blue Sky", 1994), title("a4", "movie", "Vanilla", 2001) };
  answer(1, 0, 64, first, 4);
  ORDER("a2", "a1", "a3", "a4");
  /* The first two are on screen: a better match goes below them, ahead of what is not seen yet */
  Item late[] = { title("b1", "movie", "Sky", 2015), title("tt9", "movie", "Big Sky", 2020) };
  answer(2, 2, 64, late, 2);
  ORDER("a2", "a1", "b1", "a3", "a4");
  assert(!strcmp(pool[1].id, "a1")); /* not even its id changes under the cursor */
  /* everything seen: appended, in order among themselves */
  Item more[] = { title("c1", "movie", "Other", 2000), title("c2", "movie", "Sky High", 2005) };
  answer(3, held, 64, more, 2);
  ORDER("a2", "a1", "b1", "a3", "a4", "c2", "c1");

  /* full: the least of the unseen gives way, never what is on screen */
  start("sky");
  answer(1, 0, 4, first, 4);
  answer(2, 1, 4, late, 1);
  ORDER("a2", "b1", "a1", "a3");
  Item loose[] = { title("z", "movie", "Nothing alike", 2024) };
  answer(3, 1, 4, loose, 1);
  ORDER("a2", "b1", "a1", "a3");
  answer(4, 4, 4, late, 2);
  answer(5, 9, 4, more, 2);
  ORDER("a2", "b1", "a1", "a3");
  Item blank = { .cw = 0 };
  answer(6, 0, 64, &blank, 1);
  answer(6, 0, 64, NULL, 0);
  assert(held == 4);
}
int main(void) {
  test_fold();
  test_tiers();
  test_years();
  test_same();
  test_order();
  test_sources();
  test_keep();
  puts("Search folding, title matching, years, duplicates, order and merging passed");
}
