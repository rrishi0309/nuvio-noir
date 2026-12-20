#ifndef SB_MOVIEGUESTS_H
#define SB_MOVIEGUESTS_H

/* On this device only. Guests opt in from their own profile. Other profiles
   see a short list of genres, never the titles or history used to make it. */
typedef struct {
  int id;
  char name[64];
  char genres[6][64];
  int n;
} MovieGuest;
/* Nuvio rechecks both locks and the roster. Local profiles answer immediately. */
void movie_confirm_guests(void (*cb)(int ok, const char *err, void *ud), void *ud);
int movie_guests(MovieGuest *out, int cap);
int movie_can_share(void);
int movie_share(int on);
int movie_sharing(void);

#endif
