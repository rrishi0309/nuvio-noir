/* Words in channel names, programme titles and typed searches: whole words, whatever their case and accents.
   Also which sport a text is about. No state apart from the phrase list built on first use; main thread only. */
#ifndef SB_LIVEWORDS_H
#define SB_LIVEWORDS_H
#include <stddef.h>

/* In the order the Sport screen offers them */
enum {
  SPORT_F1, SPORT_FOOTBALL, SPORT_BASKETBALL, SPORT_TENNIS, SPORT_NFL, SPORT_CRICKET, SPORT_RUGBY, SPORT_BASEBALL,
  SPORT_HOCKEY, SPORT_GOLF, SPORT_FIGHT, SPORT_MOTOR, SPORT_CYCLING, SPORT_OTHER, SPORT_COUNT
};
const char *livewords_sport(int sport); /* its English name, a key for T() */

/* " word word ": lower case, no accents, one space around every word. "" when there is no word.
   Returns the length written, which never splits a character. */
size_t livewords_fold(const char *text, char *out, size_t cap);

/* Bits (1 << SPORT_*) for the sports a folded text names. *maybe, if given, gets the ones it only names when the
   channel is a sport channel ("basket"). A phrase two sports share goes to the one named outright. */
unsigned livewords_sports(const char *folded, unsigned *maybe);
int livewords_sporty(const char *folded); /* names sport in general: "Sports", "Deportes", "ESPN" */

/* A typed search: every term has to be there. A sport's own name also stands for its other names. */
#define LIVEWORDS_TERMS 8
typedef struct {
  char text[256], words[256 + LIVEWORDS_TERMS * 2]; /* words: each term by itself, with a space on either side */
  struct { short at, sport; } term[LIVEWORDS_TERMS]; /* sport -1: only the words themselves */
  int n;
} LiveQuery;
int livewords_query(const char *typed, LiveQuery *out); /* the number of terms; 0 for under two characters */
/* A bit for each of the wanted terms the text has, stopping at the first it lacks */
unsigned livewords_match(const LiveQuery *q, const char *folded, unsigned sports, unsigned want);
static inline unsigned livewords_all(const LiveQuery *q) {
  return (1u << q->n) - 1;
}
#endif
