/* Everything that talks to Stremio and the addons: the account (sign-in, user, addon list,
   library sync), catalogs and metadata (with disk caches), streams from the addons, subtitles.
   Results come back on the main thread through callbacks. */
#ifndef SB_STREMIO_H
#define SB_STREMIO_H
#include "cJSON.h"
#include "core/addons.h"
#include "core/catalog.h"

#define CINEMETA "https://v3-cinemeta.strem.io"
#define STREMIO_API "https://api.strem.io"

/* a catalog entry / library card */
typedef struct Item {
  char id[64], type[16], name[256], poster[512], background[512], logo[512], description[1024], metaLine[96];
  char videoId[80];
  float progress, left;
  int cw;
  int up, upSe, upEp; /* Continue Watching's "Up next": videoId is the episode after the finished one, numbered so */
  int ep, anime;
  char epName[256]; /* an episode card on a title page: its menu offers the streams */
  CatalogMetrics catalog;
} Item;
typedef struct ItemList {
  Item *items;
  int n;
  int total; /* total: the metas in the answer (a page may hold more than kept); -1: the source did not answer */
} ItemList;

/* url: the first page as asked (also the cache's name); path: the address before the extra part, extra: what the
   first page is asked with (a required property's first option, or none), skip: the catalog takes "skip" (pages) */
typedef struct {
  char title[96], type[16], url[ADDON_URL_MAX + 256], key[48], path[ADDON_URL_MAX], extra[CATALOG_EXTRA_CAP];
  int skip, noAnime, epg;
} CatalogDef;

int sb_init(void);
/* ---- account ---- */
int acct_other_kept(void); /* the other service is signed in on this device too */
void acct_switch(void); /* over to the other service: the data swapped on this device, nothing downloaded first */
void acct_begin_add(void); /* the account in use set aside, to sign in to the other service */
int acct_restore_kept(
    void); /* no account in use and one kept: back to it (1). Also at start: an add that was left half way */
void sb_account_moved(void); /* another account is in use: anything still out for the old one is dropped */
int acct_is_nuvio(void); /* the account in use is a Nuvio one (core/nuvio.c); otherwise everything below is Stremio's */
int sb_signed_in(void);
const char *sb_auth_key(void);
const char *sb_user_email(void);
const char *sb_user_id(void);
typedef void (*SbCb)(int ok, const char *err, void *ud);
unsigned sb_login(const char *email, const char *password, SbCb cb, void *ud);
void sb_finish_login(const char *authKey, SbCb cb, void *ud); /* QR sign-in: fetches the user */
void sb_logout(void);
void sb_forget_local(void); /* this TV signs out (its kept account, addons, library), the session itself left alone */
void sb_sync_addons(void (*cb)(int changed, void *ud), void *ud);
void sb_pull_library(void (*cb)(int changed, void *ud), void *ud);
void sb_sync_soon(int force); /* pull if the last one was a while ago (core/sync.c: boards rebuild when it changed) */
unsigned sb_lib_sync_age(void); /* ms since the last library pull began (huge when none yet) */
cJSON *sb_addons(void); /* the installed addon list (array), including those off on this TV, and this device's own
                           (the Anime Kitsu addon while the Anime tab is on: core/anime_addon.c) */
cJSON *sb_addons_account(void); /* only the account's addons (what Settings lists and a sync compares) */
int sb_addon_on(const cJSON *addon); /* not switched off on this TV ("adOn_<key>") */
void sb_addon_key(const cJSON *addon, char *out, size_t cap); /* its manifest id, or its URL */

/* ---- catalogs ---- */
int sb_pinned_defs(CatalogDef *out, int max); /* the catalogs that always head Home, when their addon is installed */
int sb_home_defs(CatalogDef *out, int max); /* the first 8: every row is asked at once */
int sb_home_defs_all(CatalogDef *out, int max); /* all of them, up to max: the rows are asked as the focus nears */
int sb_disc_defs(CatalogDef *out, int max, const char *type,
                 int own); /* type NULL, "series" or "movie"; own: Cinemeta's rows only (no installed addon's) */
/* A detached copy for Settings. Manifests can be replaced while the picker is open. */
typedef struct {
  char key[20], title[96], addon[96];
  int selected;
} BoardChoice;
int sb_home_choices(BoardChoice *out, int max);
int sb_live_choices(BoardChoice *out, int max, int *addonCount);
int sb_live_defs(CatalogDef *out, int max);
int sb_live_available(void);
int sb_all_defs(CatalogDef *out, int max); /* every installed catalogue (the Catalogue tab) */
int sb_kind_defs(CatalogDef *out, int max, const char *type,
                 int lowMem); /* "series" or "movie": Cinemeta by genre, 36 rows (20 lowMem) */
/* cached copy first (cb with cached=1), then the fresh one if it differs; the list is malloc'd for the callback owner
 */
void sb_catalog(const CatalogDef *def, void (*cb)(ItemList *list, int cached, void *ud), void *ud);
void sb_catalog_url(const char *url, const char *type, int n, void (*cb)(ItemList *list, int cached, void *ud),
                    void *ud);
void sb_catalog_url_no_anime(const char *url, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud);
/* a search's catalog: never cached on disk; bg: on the previews' lane; returns the request's id */
unsigned sb_search_catalog(const char *url, const char *type, int n, int bg,
                           void (*cb)(ItemList *list, int cached, void *ud), void *ud);
/* the next page of a catalog that pages: everything from item `skip` on (never cached). list NULL: the request failed
   (it can be asked again); list->n 0: the end. more: the answer's hasMore (1 / 0), -1 when it did not say */
void sb_catalog_page(const CatalogDef *def, int skip, void (*cb)(ItemList *list, int more, void *ud), void *ud);
/* The matching installed manifest entry, borrowed. Grid replies can hold up to CATALOG_GRID_LIMIT items. */
const cJSON *sb_catalog_manifest(const CatalogDef *def);
unsigned sb_catalog_grid_page(const CatalogDef *def, int skip, void (*cb)(ItemList *, int, void *), void *ud);
int sb_source_def(const char *addonId, const char *base, const char *type, const char *catalog, const char *genre,
                  const char *title, CatalogDef *d);
int sb_name_defs(const char *title, CatalogDef *out, int max);
/* installed catalogs that search (their other properties optional), asked for q, the addons taking turns; 0 when none
   (Cinemeta's then) */
int sb_search_defs(const char *q, CatalogDef *out, int max);
void itemlist_free(ItemList *l); /* a malloc'd list (catalog answers) */
void itemlist_clear(ItemList *l); /* the items of a list kept elsewhere */

/* ---- metadata ---- */
void sb_meta(const char *type, const char *id, void (*cb)(cJSON *meta, void *ud),
             void *ud); /* meta belongs to the cache (do not free) */
cJSON *sb_meta_cached(const char *type, const char *id);
int sb_video_special(const cJSON *video); /* an explicit season 0 (a missing season is NOT a special) */
int sb_video_unreleased(const cJSON *video); /* not aired yet by the title page's rules (a future date, or TBA) */
void sb_fill_item(Item *it, const cJSON *m, const char *type);
const char *sb_poster_of(const Item *it, char *buf, size_t cap);
const char *sb_bg_small(const Item *it, char *buf, size_t cap);
const char *sb_bg_mid(const Item *it, char *buf, size_t cap);
const char *sb_bg_card(const Item *it, char *buf, size_t cap);
const char *sb_bg_large(const Item *it, char *buf,
                        size_t cap); /* the largest there is: for a picture drawn nearly full screen */
const char *sb_logo_of(const Item *it, char *buf, size_t cap);
int sb_is_imdb(const char *id);
void sb_meta_line(const cJSON *m, char *out, size_t cap);
int sb_runtime_min(const char *s);
void sb_fmt_runtime(int mn, char *out, size_t cap);

/* ---- library / Continue Watching / watched ---- */
cJSON *lib_all(void); /* the whole library (an object keyed by id; belongs to the store) */
cJSON *lib_get(const char *id); /* the account's item or NULL (belongs to the store) */
int lib_has(const char *id); /* in the Library (not removed) */
void lib_toggle(const Item *it);
/* Continue Watching kinds; LIB_CW_NO_ANIME (or-ed with SERIES, MOVIES or ALL) leaves anime out */
enum { LIB_CW_ALL = 0, LIB_CW_SERIES = 1, LIB_CW_MOVIES = 2, LIB_CW_ANIME = 3, LIB_CW_NO_ANIME = 8 };
int lib_id_is_anime(const char *type,
                    const char *id); /* type "anime", or an anime id (kitsu:, anilist:, mal:, anidb:) */
int lib_cw_items_k(ItemList *out, int kind); /* Continue Watching of one kind, newest first: every one there is */
int lib_watch_again_items(ItemList *out, int noAnime, int max);
int lib_cw_items(ItemList *out); /* Continue Watching, newest first (all kinds) */
int lib_cw_remove(const char *id); /* dismiss the row's card, keeping its playback progress */
typedef struct {
  char vid[80];
  float pct, leftMin;
} CwInfo;
int lib_cw_info(const Item *it, CwInfo *out);
/* Whether playing this very video carries on from the saved place, and where (ms; dur 0: length unknown). The one rule
   behind the player, the title page's Play button, the card menu and Continue Watching. */
int lib_resume_at(const char *id, const char *vid, double *at, double *dur);
/* the episode the saved place is in; 0 when it is not known */
int lib_saved_episode(const char *id, int *season, int *episode);
/* "S2 E4", "E5" (season below 0), "Special 3" (season 0), "" without an episode */
void sb_episode_words(int season, int episode, char *out, size_t cap);
/* what Play does with one video, in words: "Resume S2 E4 · 23min left", "Play S2 E5", "Resume · 1h 12min left", "Play" */
#define PLAY_LABEL_CAP 160
void lib_play_label(const char *id, const char *vid, int season, int episode, char *out, size_t cap);
int lib_item_watched(const Item *it); /* the badge: a film seen, a series seen to the end of one that has ended */
int lib_item_caught_up(const Item *it); /* a series still going (or not known to have ended), every aired episode seen */
/* How far the viewer got with library item l (it: the same title), without looking it up: nothing seen is 0. Place: one
   to come back to, given in *place. Watched, caught up and begun (something seen, more to come) exclude each other. */
enum { LIB_PLACE = 1, LIB_WATCHED = 2, LIB_CAUGHT_UP = 4, LIB_BEGUN = 8 };
int lib_standing(const cJSON *l, const Item *it, CwInfo *place);
double lib_seen_at(const cJSON *l); /* when it was last watched, here or on the phone (ms; 0: not known) */
/* The history: titles played or marked watched that were never saved, less those the viewer took out of it. lib_history
   gives the `max` seen last, in the library's own order (they belong to the store). */
int lib_history(const cJSON **out, int max);
int lib_in_history(const char *id);
int lib_history_remove(const char *id); /* out of the history and Continue Watching, on this TV; its place stays */
void sb_meta_warm(const char *type, const char *id); /* the title's metadata into memory, nothing called back */
unsigned sb_meta_version(void); /* bumps when a title's metadata comes into (or leaves) memory */
int sb_series_ended(const cJSON *meta); /* 1 ended, 0 still going, -1 can't tell */
void lib_set_series_aired(cJSON *lit, const cJSON *videos, int on); /* every aired episode watched / not */
int lib_is_marked_watched(const Item *it);
void lib_toggle_watched(const Item *it, const cJSON *videos);
int lib_movie_watched(const cJSON *lit);
int lib_item_is_anime(const cJSON *lit);
void lib_anime_tick(void); /* classify older IMDb Continue Watching entries when the Anime tab is enabled */
unsigned lib_anime_version(void);
void lib_anime_changed(void); /* library titles may have changed kind (the anime map came in) */
int lib_series_watched(const cJSON *lit, const cJSON *videos);
int lib_series_marked_all(const cJSON *lit, const cJSON *videos); /* the Watched button's state (see stremio.c) */
void lib_set_eps_watched(cJSON *lit, const cJSON *videos, const char **epIds, int n, int on);
void lib_set_movie_watched(cJSON *lit, int on);
void lib_ep_watched_map(const cJSON *lit, const cJSON *videos, int *outFlags); /* flags[i] per videos[i] */
cJSON *lib_new_item(const Item *it);
void lib_save(cJSON *lit); /* mtime, store, push */
/* force = push to the account now (pause, close, end); otherwise at most once a minute */
void lib_set_progress(const char *id, const Item *it, const char *vid, double timeOffsetMs, double durationMs,
                      int force, int season, int episode);
void lib_invalidate(void);
void lib_commit(void); /* many items changed in place: one version bump, one save */
unsigned lib_version(void); /* bumps on every change: boards rebuild when it moves */

/* ---- streams ---- */
#define STREAMS_MAX_KEPT 960 /* total stream copies kept by a title's streams sheet */
/* url: what plays ("p2p://<infoHash>/<fileIdx>?tr=..." for P2P streams, "ytid:<id>" for YouTube); ext: an externalUrl
   (opened on another device, never played); hdrs / rhdrs: proxyHeaders' request and response headers ("Name: value"
   lines) sent with every request for it; binge: behaviorHints.bingeGroup; size / hash: videoSize / videoHash */
#define SB_URL_MAX 4096 /* some addons' debrid links run past 2 KB (their whole setup sealed in the address) */
typedef enum { STREAM_CACHE_UNKNOWN, STREAM_CACHE_READY, STREAM_CACHE_PENDING } StreamCache;
#define STREAM_AUDIO_MAX 16
enum {
  STREAM_AUDIO_DEFAULT = 1,
  STREAM_AUDIO_SELECTED = 2,
  STREAM_AUDIO_EXTRA = 4 /* commentary or audio description */
};
typedef struct {
  char label[32], lang[4];
  unsigned char flags, channels;
} StreamAudioTrack;
typedef struct {
  StreamAudioTrack tracks[STREAM_AUDIO_MAX];
  unsigned char count, incomplete;
} StreamAudioHints;
typedef struct Stream {
  char addon[96], name[256], title[512], url[SB_URL_MAX], filename[256];
  int p2p;
  char ext[512], hdrs[512], rhdrs[256], binge[96], hash[24];
  double size;
  int notWeb, nsubs;
  unsigned long long addonKey;
  StreamCache cache;
  int debridVerified; /* the addon said so itself (behaviorHints.cached), not a label's guess */
  char labelTitle[256]; /* the separate addon title, when a description occupies title */
  char videoTrack[128], audioTrack[64], companionTrack[64]; /* bounded structured media fields, when supplied */
  char editionLabel[64]; /* explicit edition metadata, even when the displayed filename omits it */
  int uploadDay; /* YYYYMMDD from provider upload metadata, zero when unknown */
  char releaseFile[56]; /* validated torrent hash and file index, for grouping displayed routes */
  int hasAtmosTrack; /* includes alternate languages, independent of the selected track */
  StreamAudioHints audioHints; /* independent of the viewer's preferences */
} Stream;
typedef struct {
  char name[96];
  unsigned long long key;
} StreamAddon;
typedef struct {
  char name[96];
  Stream *items;
  int n;
} StreamGroup;
typedef void (*StreamPartCb)(StreamGroup *g, int groupIdx, void *ud);
typedef void (*StreamDoneCb)(int total, void *ud);
/* Session only. Never retain request URLs, payloads or error text here. */
typedef enum { ADDON_IDLE, ADDON_OK, ADDON_EMPTY, ADDON_INVALID, ADDON_TIMEOUT, ADDON_FAILED } AddonState;
typedef struct {
  AddonState state;
  int status, results;
  double seconds;
} AddonReply;
typedef struct {
  AddonReply last;
  unsigned requests, succeeded, empty;
  long long lastSuccess;
} AddonStats;
typedef struct {
  unsigned long long key;
  AddonStats streams, manifest;
} AddonHealth;
void sb_manifest_health(const char *url, int status, int valid, double elapsed);
int sb_addon_health(StreamAddon *addons, int max);
AddonHealth sb_addon_stats(unsigned long long key);
/* Report the outcome for this particular title, including cached responses.
   only = -1 requests every addon. refresh drops the matching prefetch. */
typedef void (*StreamReplyCb)(int idx, AddonReply reply, void *ud);
unsigned sb_streams_sources(const char *type, const char *vid, int only, int refresh, StreamPartCb part,
                            StreamDoneCb done, StreamReplyCb reply, void *ud);
void sb_streams_warm(const char *type, const char *vid);
void sb_streams_warm_clear(void); /* leave the detail target; foreground readers keep their requests */
unsigned sb_streams_warm_version(void);
unsigned sb_streams(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, void *ud);
/* Explicit retry after an empty result: discard any prefetched answer for this video. */
unsigned sb_streams_retry(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, void *ud);
/* a preview's lookup: on the previews' own network lane, 5 s per addon, addons that keep failing left out for a while,
   and cancellable (the card left: what is still out stops) */
int sb_stream_is_limit(const Stream *s); /* the entry is an addon saying its rate limit is reached */
unsigned sb_streams_bg(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, void *ud);
void sb_streams_cancel(unsigned tok);
/* the same, also told after each answer how many addons are still out of how many (the "waiting for N addons" line)
   and which one answered: idx, its place among the addons serving the video (the groupIdx of its part, which only
   comes when it had streams) */
typedef void (*StreamAnsCb)(int pending, int count, int idx, void *ud);
unsigned sb_streams_ex(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, StreamAnsCb ans,
                       void *ud);
/* the addons that serve streams for this video, in the user's order; then one of them alone, by that
 * place */
int sb_stream_addons(const char *type, const char *vid, StreamAddon *out, int max); /* out NULL: count only */
unsigned sb_streams_one(const char *type, const char *vid, int which, StreamPartCb part, StreamDoneCb done, void *ud);
void sb_stream_info(const Stream *s, char *out, size_t cap);
/* the last played stream of a title/episode */
unsigned sb_resume_version(void); /* bumps when a fresh addon answer updated a remembered stream */
typedef enum { RESUME_UNAVAILABLE, RESUME_PLAYABLE, RESUME_P2P_BLOCKED } ResumeStream;
ResumeStream sb_resume_lookup(const char *id, const char *vid, Stream *out);
int sb_resume_stream(const char *id, const char *vid, Stream *out);
void sb_remember_stream(const char *id, const char *vid, const Stream *s);
void sb_forget_rejected_stream(const char *id, const char *vid, const char *url);
void sb_forget_stream(const char *id, const char *vid); /* (the stream remembered for it is not offered again) */

/* ---- subtitles ---- */
/* from: where it came from (the stream itself, a subtitles addon, the OpenSubtitles fallback); addon: that source's
   name; label: the addon's own label for it ("" when none); order: the addon's place in the list;
   preferred: the track's rank in the preferred provider's language results (0 when absent) */
enum { SUB_STREAM = 0, SUB_ADDON = 1, SUB_FALLBACK = 2 };
typedef struct {
  char lang[24], name[64], url[1024];
  int n;
  char addon[64], label[96];
  int from, order, preferred;
  char rel[96];
  int hm;
  double fps;
} SubEntry; /* rel: the file's own name when told; hm: found by the video's hash; fps: the frame rate it was timed for
               (0 unknown) */
/* the subtitles a stream object carried (stream.subtitles), kept from its addon's answer; *out malloc'd (NULL when
 * none) */
int sb_stream_subs(const Stream *s, SubEntry **out);

/* ---- search ---- */
unsigned sb_suggest(const char *q, void (*cb)(ItemList *list, char names[6][128], int nnames, void *ud), void *ud);
#endif
