/* Home's rows in the person's order (homeLayout {"o": keys in order, "h": keys hidden, "m": keys the person moved or
   hid}): the same rule on every face.
   Keys: cw (Continue Watching), up (Upcoming episodes), fy (For you: off until turned on; on in Nuvio Noir), t10m and t10s
   (Noir's Top 10 Films and Series Today, when the caller offers them: core/tmdb.h tmdb_top10), b1 and b2 (Noir's Because
   you watched), gem (Hidden gems) and new (New for you) from Taste (core/taste.h taste_list), pick (Noir's "Pick a few
   you love" while a profile is new: core/taste.h taste_cold_due), live (Live TV, when there
   are live catalogs), and c:<catalog key> (core/stremio.c: a stable hash of the addon's id, the catalog's type and id,
   never its position). A row not in the saved order (an addon installed since) goes just after the row it follows by
   default. Layouts saved with the old position keys (c:a<addon>_<catalog>) are read once in the new keys and saved
   again. In Noir only the rows in "m" keep the place they were given; the others are the row planner's
   (core/rowplan.h). */
#ifndef SB_HOMESLOTS_H
#define SB_HOMESLOTS_H
#include "core/stremio.h"
typedef struct { char key[80], title[96]; int kind, d, hidden, touched, dropped; float rank; } HomeSlot; /* kind 0 cw, 1 up, 2 live, 3 a catalog (d: its index in defs), 4 For you (core/taste.h: hidden until turned on), 5-11 Noir's (HS_*); touched: in "m"; dropped: the planner left it out (screens/board_noir.inc) */
enum { HS_TOP_FILMS = 5, HS_TOP_SERIES = 6, HS_BECAUSE1 = 7, HS_BECAUSE2 = 8, HS_GEMS = 9, HS_NEW = 10, HS_COLD = 11 };
enum { HS_F_TOP10 = 1, HS_F_NOIR = 2, HS_F_COLD = 4 }; /* flags: Noir's Top 10 rows offered; Noir's Home (For you on, Taste's rows, Noir's order); Noir's cold start row ("pick", second) */
int home_slots(HomeSlot *out, int max, const CatalogDef *defs, int nd, int band, int flags); /* band: the live row is there (its catalogs are not rows of their own) */
#endif
