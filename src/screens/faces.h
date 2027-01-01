/* Faces for the title page's people strip. With a TMDB key the title's cast list gives them all in one request.
   Without a key, for anyone it does not have, and beside it when it is slow: each name's IMDb id and photo from
   IMDb's name suggestions (the entry
   with exactly that name, accents aside, else the most popular one when it is plainly the same person); anyone
   IMDb has no photo for gets a free one, Wikidata's (Wikimedia Commons) by IMDb id, then the photo of their
   Wikipedia page when that page says they work in film or television. Lookups that fail are asked again up to
   three rounds; answers are kept in memory. */
#ifndef SB_FACES_H
#define SB_FACES_H
#include "cJSON.h"
/* called once per name when it is settled: id "" = unknown, "tm123" = TMDB's number (see faces_id); img "" = no photo anywhere */
typedef void (*FaceCb)(int i, const char *id, const char *img, void *ud);
typedef struct {
  int tv;
  char imdb[16]; /* "" = not known */
  int tmdb;      /* 0 = not known */
} FaceTitle;
/* a new lookup for up to 9 names; any earlier one stops answering */
void faces_find(const char *const *names, int n, const FaceTitle *t /* or NULL */, FaceCb cb, void *ud);
/* the people a title's details name: directors, writers, then the cast in billing order; how many */
int faces_people(const cJSON *meta, char (*names)[128], int cap);
void faces_title(const cJSON *meta, int tv, const char *id, FaceTitle *t);
/* the highlighted card's people, looked up before its page is opened; ask it every frame while the remote rests.
   Nothing until the title's details are in memory, once per title, and never while a page's own lookup runs */
void faces_ahead(const char *type, const char *id);
void faces_cancel(void);
void faces_tick(void); /* the retries' clock: once a frame from the screen that asked */
/* the IMDb id behind a "tm123" id, "" when nobody knows it; only the newest question is answered */
typedef void (*FaceIdCb)(const char *id, void *ud);
void faces_id(const char *name, const char *tm, FaceIdCb cb, void *ud);
#endif
