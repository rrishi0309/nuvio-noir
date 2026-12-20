/* Titles, descriptions, genres, logos, posters and episode names in the app's language, from TMDB with
   the user's own key (added from the phone: the TV keyboard is no place for 32 characters). Cinemeta is
   English only. One find + one details call per title (+ one per season for a series' page), kept 3 days
   on disk so a title costs nothing the second time. What TMDB has no translation for stays empty: the
   English stays. The English UI only requests translations for anime logos. Movie credit-scene
   keywords are independent of the language and use the shared TMDB request cache.

   Everything here is for the main thread and never blocks: a lookup that is not known yet is queued for
   the workers and answered by a later frame (draw code reads tmdb_loc() every frame; nothing here does
   disk or network work on the caller's thread). Pointers handed out stay valid until the next frame. */
#ifndef SB_TMDB_H
#define SB_TMDB_H
#include "cJSON.h"
#include <string.h>

static inline int tmdb_imdb_id(const char *id) {
  if (!id || strncmp(id, "tt", 2))
    return 0;
  size_t digits = strspn(id + 2, "0123456789");
  return digits >= 5 && digits <= 10 && !id[2 + digits];
}

/* Movie IMDb id only. Nonblocking, including with an English UI. UNKNOWN includes pending,
   missing and failed requests. NONE means a valid keyword list has no stinger tag. */
enum { TMDB_STINGER_UNKNOWN = -1, TMDB_STINGER_NONE = 0, TMDB_STINGER_MID = 1, TMDB_STINGER_POST = 2 };
int tmdb_stingers(const char *id);
const char *tmdb_stinger_label(int flags);

typedef struct {
  int s, e;
  const char *name, *overview;
} TmdbEp;
typedef struct {
  const char *name, *overview, *logo, *poster; /* "" when TMDB has none in the app's language */
  const char *genres[8];
  int ngenres; /* TMDB's genre names, in the app's language */
  int noLogo; /* TMDB has only logos in another script: draw the name, not the metahub logo */
  int light; /* a row's lookup: no episode list (the page asks again) */
  const TmdbEp *eps;
  int neps; /* sorted by season, episode; TMDB's stand-in names left out */
} TmdbLoc;

enum { TMDB_OFF = 0, TMDB_PENDING, TMDB_READY, TMDB_NONE };
/* how long a screen holds its English art back for the translation, as the page does */
#define TMDB_WAIT_CARD 0.7f /* a card near the cursor: its translated poster */
#define TMDB_WAIT_HERO 0.7f /* the hero */
#define TMDB_WAIT_PAGE 1.5f /* a title page */

void tmdb_init(void); /* after store_init and i18n_init; otherwise done on first use */
int tmdb_has_key(void);
int tmdb_has_user_key(void); /* a key set in Settings or supplied by the owner’s account */
int tmdb_builtin(void); /* this build carries the app's own key: nobody needs to add one */
void tmdb_key_clear(void); /* "Remove the TMDB key" */
void tmdb_key_drop_nuvio(void); /* profile left or key withdrawn: cancel its check, keep manual keys and preferences */
/* a key from the clipboard (fromNuvio 0) or from the Nuvio account (1), checked with TMDB on a thread, then kept and
   used at once. The account's key never replaces one the user added, nor comes back after "Remove". 1: being checked */
enum { TK_NONE = 0, TK_CHECKING, TK_KEPT, TK_BAD = -1, TK_NET = -2 };
enum {
  TKO_NOT_A_KEY = 0,
  TKO_CHECKING = 1,
  TKO_SAME = 2
}; /* what an offer did: nothing (not a key, or not wanted), sent to TMDB, or the key in use already */
int tmdb_key_offer(const char *k, int fromNuvio);
int tmdb_key_check_state(void); /* the last offer: TK_* */
int tmdb_key_from_nuvio(void); /* the key in use came from the Nuvio account */
/* changes whenever lookups start again (a key added or removed, another language): screens drop what they
   applied */
unsigned tmdb_generation(void);
int tmdb_wanted(const char *id); /* the UI is not English, there is a key, and it is an IMDb id (in English, anime ids
                                    are asked for the logo only) */

/* the title in the app's language: NULL while unknown (then it is asked for), when TMDB has nothing for it
   or when lookups are off. light = 1 for rows (no episodes); 0 for a title page (a series' episodes too). */
const TmdbLoc *tmdb_loc(const char *type, const char *id, int light);
const TmdbLoc *tmdb_peek(const char *id); /* in-memory translation for speculative art; never queues a lookup */
int tmdb_state(const char *type, const char *id, int light); /* TMDB_OFF / PENDING / READY / NONE; asks too */
void tmdb_first(const char *type, const char *id, int light); /* the focused title goes ahead of the queue */

/* the wait pattern: a screen keeps one TmdbWait per thing it holds back (the focused card, the hero, the page).
   1 = go ahead (the translation is in, there is none, lookups are off, or maxSec went by since this id was
   first asked here); 0 = keep waiting (draw the placeholder). A new id restarts the clock and goes first. */
typedef struct {
  char id[24];
  int light;
  double at;
} TmdbWait;
int tmdb_wait(TmdbWait *w, const char *type, const char *id, int light, float maxSec);

/* one episode's name / overview ("" when there is none); 0 when the episode is unknown */
int tmdb_episode(const TmdbLoc *L, int season, int episode, const char **name, const char **overview);
/* applies a lookup to a meta (once per language, idempotent): description, genres (the English kept in
   "_genresEn"), episode titles and overviews in place; the name, logo and poster beside the English ones
   ("locName", "locLogo", "locPoster") because the library takes its name and poster from the meta */
void tmdb_apply_meta(cJSON *meta, const TmdbLoc *L);

/* for the other TMDB users (the age rating): a GET with the user's key, the answer on the main thread.
   0 when there is no key. path: "/movie/123/release_dates" */
#include "core/net.h"
unsigned tmdb_request(const char *path, NetCb cb, void *ud);

/* Episode order metadata for an IMDb series. The catalog is the TMDB "results" array;
   a named order returns the detail response's "groups" array. The arrays are borrowed. */
#define TMDB_EPORDER_ID_CAP 65
int tmdb_episode_group_id(const char *id);
int tmdb_episode_orders(const char *imdb, const cJSON **orders);
int tmdb_episode_group(const char *imdb, const char *groupId, const cJSON **groups);
unsigned tmdb_episode_orders_revision(void); /* changes when asynchronous results settle */
#endif
