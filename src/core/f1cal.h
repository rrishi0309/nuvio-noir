/* The Formula 1 season's dates: race weekends and their sessions, never a result.
   From the public Jolpica F1 API, asked only while the Formula 1 view is open, and kept on the device for 12 hours.
   An older copy is used while there is no connection. Main thread only. */
#ifndef SB_F1CAL_H
#define SB_F1CAL_H
#include <time.h>

enum { F1_PRACTICE1, F1_PRACTICE2, F1_PRACTICE3, F1_SPRINT_QUALIFYING, F1_SPRINT, F1_QUALIFYING, F1_RACE, F1_KINDS };
typedef struct {
  time_t start, end; /* end is an estimate */
  int kind;
  int dayOnly; /* no time is given yet: start is that day at 00:00 UTC */
} F1Session;
typedef struct {
  char name[80], circuit[96], place[96];
  int season, round, n;
  F1Session session[F1_KINDS]; /* the ones given, in time order */
} F1Race;

enum { F1CAL_LOADING, F1CAL_READY, F1CAL_BREAK, F1CAL_FAILED }; /* BREAK: no race is left and the next season is not out */
void f1cal_want(time_t now); /* call each tick while the view is on screen */
int f1cal_state(time_t now);
const F1Race *f1cal_next(time_t now); /* the weekend that is on or comes next, or NULL */
const F1Session *f1cal_session(const F1Race *race, time_t now); /* the one that is on or comes next */
int f1cal_season(time_t now); /* the year still to be announced during the break */
void f1cal_retry(void);
unsigned f1cal_version(void);
void f1cal_reset(void); /* tests: forgets what is in memory */
const char *f1cal_label(int kind); /* a key for T() */
#endif
