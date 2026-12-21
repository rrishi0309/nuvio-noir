/* Finds channels and programmes across the installed Live TV addons. Main thread only.
   Nothing is requested until a screen calls livefind_want(). Results come from the channel lists and
   programme times loaded so far, so a caller must treat them as partial while livefind_loading() is set. */
#ifndef SB_LIVEFIND_H
#define SB_LIVEFIND_H
#include "core/livewords.h"
#include "core/stremio.h"
#include "core/tvguide.h"
#include <time.h>

typedef struct {
  Item channel; /* type "tv", ready for player_choose_best or streams_show */
  TvShow show; /* the programme that matched, else what is on now; title "" when the addon sends no times */
  int byShow; /* the programme matched, rather than the channel's name */
  int live; /* show is on at the time asked about */
  char source[64]; /* the addon's name */
} LiveHit;

int livefind_available(void); /* an enabled addon offers channels */
void livefind_want(void); /* call each tick while results are on screen: keeps a bounded load going */
int livefind_loading(void);
unsigned livefind_version(void); /* changes when a query could answer differently */
/* Best first: on now, then soonest, then channel names. Whole words only, so "F1" also finds Formula 1 and
   Grand Prix but never TF1. One hit for each channel. Returns how many were written. */
int livefind_query(const char *q, time_t now, LiveHit *out, int max);
void livefind_reset(void); /* another profile, or its addons changed */

/* ---- for the Sport screen ---- */
/* A channel's number stays good until livefind_version() changes. One that is no longer good reads as "". */
typedef struct {
  int channel;
  TvShow show; /* title "" when the addon sends no times */
  int live;
  int byShow; /* the programme names the sport, rather than the channel or its category */
} LiveRow;
/* What a sport (SPORT_*) has now and in the next 24 hours: matches on now, then later ones, with the channels that are
   for this sport after the first while they are few. SPORT_COUNT: every sport channel, with what is on it now. */
int livefind_sport(int sport, time_t now, LiveRow *out, int max);
unsigned livefind_sports(time_t now); /* a bit for each sport that has something, SPORT_COUNT's for any sport channel */
int livefind_find(const char *id); /* a channel's number, or -1 */
int livefind_item(int channel, Item *out);
const char *livefind_id(int channel);
const char *livefind_name(int channel);
const char *livefind_picture(int channel); /* its logo, else its poster */
const char *livefind_source(int channel);
typedef struct {
  int channels, addons; /* addons: how many have channels here */
  int failed; /* addons that did not answer */
  int partial; /* more than fits was offered: some channels or programmes are left out */
  int silent; /* addons with channels but no programme times */
  char silentName[64]; /* one of them */
} LiveInfo;
void livefind_info(LiveInfo *out);
void livefind_retry(void); /* asks again for what failed */
void livefind_rest(void); /* every frame: stops a load nobody asks for any more, and later lets its memory go */
#endif
