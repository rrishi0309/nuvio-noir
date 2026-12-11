/* Nuvio Noir's row planner (docs/design/SPEC.md 4.1-4.3): which of Home's rows show, in what order, with which titles
   in their first places. Pure scoring over what the caller hands in: no store, no network, no clock, no screen
   (tests/rowplan drives it; screens/board_noir.inc keeps the plan and applies it where nothing moves on screen).
   - A row is fixed (it keeps its place: Continue Watching first and For you second, locked; a row the person moved or
     hid in Arrange rows, where they put it) or smart (placed by its score).
   - rowScore = R x P x (0.6 + 0.8 E) x (0.7 + 0.3 F): R the mean of its first 8 titles' Taste scores (0.3 for one Taste
     did not rank), P its type's prior, E its engagement (1 until slice C5 counts), F the share of its titles not shown in
     the last three Home sessions.
   - Assembly: the fixed rows' titles are taken first; then, again and again, the best smart row is placed, its titles
     leave the first RP_FIRST places of every row still to place, and the others of its type count 0.8 times more. A row
     left with under RP_MIN_ITEMS titles is dropped; RP_ROWS_MAX rows at most. Continue Watching and Top 10 keep theirs. */
#ifndef SB_ROWPLAN_H
#define SB_ROWPLAN_H

enum { RP_CW, RP_FORYOU, RP_TOP10, RP_BECAUSE, RP_GEMS, RP_NEW, RP_CATALOG, RP_TRAKT, RP_OTHER, RP_COLD, RP_NTYPES }; /* RP_COLD: "Pick a few you love" (SPEC 4.6), second while it shows */
#define RP_ROWS_MAX  18  /* rows on Home at most */
#define RP_FIRST     10  /* the places of a later row cleared of titles shown above */
#define RP_MIN_ITEMS 6   /* a smart row left with fewer is dropped */
#define RP_ITEMS     48  /* titles of a row the planner reads */
#define RP_UNRANKED  0.3f

typedef struct { char id[24]; float s; } RpItem; /* s: Taste's score for the profile, 0..1; < 0 when Taste did not rank it */
typedef struct {
  char key[80]; int type;
  int fixed;               /* -1 smart; else the place it keeps */
  int keep;                /* its titles are never thinned (Continue Watching, Top 10) */
  int n; RpItem it[RP_ITEMS];
  float E, F;              /* engagement (1: none counted), freshness 0..1 */
  float score; int place;  /* out: its score when placed; its place, -1 dropped */
} RpRow;

int   rowplan_type_of(const char *key);   /* a Home row's key (core/homeslots.h) as RP_* */
float rowplan_prior(int type);            /* P */
float rowplan_score(const RpRow *r);      /* rowScore, with its titles as they are */
/* places n rows: order gets their indices, best first, at most max (RP_ROWS_MAX, or all the fixed ones when more); the
   rows' titles thinned in place, each row's place set (-1 dropped). How many placed */
int   rowplan_assemble(RpRow *rows, int n, int *order, int max);
/* the fixed rows where they stand (fixed[i] >= 0), the others in rank order (ascending; equal ranks keep their order):
   out gets the n indices. Home Studio's own order and the plan's agree through it */
void  rowplan_merge(const int *fixed, const float *rank, int n, int *out);
/* F: the share of a row's first 8 titles not among seen (the ids shown in the last three sessions) */
float rowplan_fresh(const RpRow *r, const char (*seen)[24], int nseen);

/* Noir's own TMDB calls (SPEC 4.4): RP_CALLS_DAY a day a TV, counted with the day they were made ("YYYY-MM-DD", the
   TV's local date; core/tmdb.c keeps it in the store's root). Another day's count is none: a new day starts again */
#define RP_CALLS_DAY 40
int   rowplan_calls_used(const char *today, const char *day, int n);                     /* the calls made today */
int   rowplan_calls_grant(const char *today, const char *day, int n, int want, int cap); /* how many of want fit (0..want) */

/* the cold start's row (SPEC 4.6): n titles in their order (TMDB's trending), each with its first genre (0 none); out
   gets up to max of their indices, one of each genre first (in their order), then the rest in order. How many */
int   rowplan_spread(const int *genre, int n, int *out, int max);
#endif
