/* The detail page and the player share this source picker. The inspector follows the focused file.
   Blur the underlying page once. On a TV the video is a separate plane, so use a translucent scrim. */
#ifndef SB_WINDOWED
#define SB_WINDOWED 0 /* target.h: 1 on a desktop window */
#endif
#include "screens/streams.h"
#include "screens/player.h"
#include "screens/source_label.h"
#include <SDL2/SDL.h>
#include "screens/sheet.h"
#include "core/app.h"
#include "core/audiolang.h"
#include "core/best.h"
#include "core/fmtfacts.h"
#include "core/keys.h"
#include "core/playpolicy.h"
#include "core/i18n.h"
#include "core/soundpath.h"
#include "core/store.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/text.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "core/hit.h"
#include "core/stremio.h"
#include "core/streamid.h"
#include "core/json.h"

#define MAXG (ADDONS_MAX + 1) /* "Last used", then one group per addon */
#define MAXITEMS 151
#define LIVE_LIST_SECONDS 30
#define SW 1032.0f /* the sheet */
#define PADX 42.0f
#define LW (SW - 2 * PADX) /* its content */
#define CHIPS_Y 136.0f
#define CLIP_Y 350.0f
#define ROW_PX 22      /* text of the two rows of buttons above the list */
#define LIST_PAD                                                                                                    \
  14.0f /* the list starts this far under its clip: a held row's line runs outside the row, and the first one's top \
           was cut */
#define DS_MAX 1 /* a row's words: at most this many lines, then an ellipsis */
enum { R_PLAIN, R_RESUME, R_BEST };
enum { SORT_QUALITY, SORT_LARGE, SORT_SMALL, SORT_NEW, SORT_ADDON, SORT_COUNT };
static const char *const orderNames[] = { "Quality", "Largest first", "Smallest first", "Newest first", "Addon order" };
enum { CTRL_SORT, CTRL_EDITION, CTRL_FORMAT, CTRL_REFRESH, CTRL_COUNT };
enum { QUICK_4K, QUICK_HD, QUICK_CACHED, QUICK_LANG, QUICK_HEALTH, QUICK_RESET, QUICK_GROUPS, QUICK_COUNT };
enum { Q_4K = 1, Q_HD = 2, Q_CACHED = 4, Q_LANG = 8 };
/* 3 combines the two playback candidates. 4 searches the original file. */
enum { FILTER_DV = 1, FILTER_ATMOS = 2, FILTER_FILE_ATMOS = 4, FORMAT_COUNT };
static const char *const formatNames[FORMAT_COUNT] = {
  "All formats", "Dolby Vision", "Dolby Atmos", "DV + Atmos", "Atmos in file"
};
static const char *edition_name(int index) {
  return index ? best_editions[index - 1].label : "All editions";
}
static unsigned edition_bit(int index) {
  return index ? best_editions[index - 1].bit : 0;
}
#define SRC_MAX 40 /* streams kept per addon (the most it can show) */
typedef struct {
  char name[96];
  Stream *items;
  int n;
  int resume;
  /* its best stream for this TV, scored once when its streams come (and again only if the speed or length
     changes), so the pick over every addon compares one stream per addon, not all of them, on each answer */
  const Stream *best;
  int bestOk, bestDur, bestCapsOn;
  unsigned bestPass;
  double bestMbps;
  TvCaps bestCaps;
  /* what the addon sent (see derive()): its streams, their tiers and order of arrival; iord: each row's */
  Stream *src;
  int nsrc, nextOrd;
  signed char tier[SRC_MAX];
  int sord[SRC_MAX], iord[SRC_MAX];
  unsigned editions[SRC_MAX];
  unsigned char formats[SRC_MAX], flags[SRC_MAX];
} Group;
static struct {
  StreamPick pick; /* while choosing over live video, use the player's position-preserving switch */
  int playing;
  FmtFactsInput playback; /* the current route's observations */
  int open, zone; /* 0 list, 1 addons, 2 watched, 3 sort/edition/format, 4 quick filters */
  Tween x,
      op; /* the panel's slide and fade: an even ease-out (the quick-tween curve put it all in the first two frames) */
  Tween out;
  int closing;
  SGlass glass;
  Group groups[MAXG];
  int ng, per, extra; /* streams kept per addon, plus one for the first extra addons */
  unsigned tok, request, scope, resumeVer; /* resumeVer: sb_resume_version() when the Resume row was read */
  int loading, providers, health, original;
  BestGroups groupPrefs;
  int groupEditor, groupFocus, groupN, groupFirst, groupError;
  unsigned groupScope;
  char groupRows[STREAMS_MAX_KEPT + BEST_GROUP_MAX + 1][BEST_GROUP_LEN];
  StreamAddon provider[ADDONS_MAX];
  AddonReply replies[ADDONS_MAX];
  double t, started;
  int received;
  char key[160];
  char type[16], id[64], vid[80], title[256], ep[400];
  int requestTruncated;
  int filter, chipIdx;
  int sort, dates, edition, format, control, quickFocus;
  unsigned quick, options;
  unsigned editions, formats, preferred;
  int chips[MAXG + 1];
  int nchips;
  QT chipsX, controlX, quickX; /* how far each row above the list has moved to keep the focus in view */
  const Stream *items[MAXITEMS];
  int itemGroup[MAXITEMS], kind[MAXITEMS], quality[MAXITEMS];
  int n, idx, rev; /* rev: moves on whenever the rows are taken again, so a hit from an older draw can be told */
  QT listY;
  Nudge nudge;
  FPill pill;
  float itemH[MAXITEMS], itemY[MAXITEMS], headY[MAXITEMS];
  int laid;
#if SB_WEBOS
  unsigned soundRevision;
#endif
  double nwAt[MAXITEMS];
  double enterAt; /* the rows rise in one after another from here (opening, a new filter) */
  const Stream *seen[MAXITEMS];
  int nseen;
  char setup[240], bestName[256], resumeName[256];
  int bestShown, rowChosen;
  /* the tabs: the focus highlight and the current tab's underline glide from tab to tab (in the row's own x) */
  FPill chipPill;
  QT ulX, ulW;
  int ulOn;
  Tween phA, msgA, spA; /* the waiting rows, the "none" words and the spinner fade in and out (never pop) */
  /* A short OK plays the focused file, holding it opens the listing. */
  int holding;
  double holdAt;
  int info, infoKind;
  char infoSum[220];
  Tween infoK;
  QT infoY;
  float infoH, infoW, infoFrom[4], infoTo[4];
  const Stream *infoS; /* -> infoCopy: its own copy (the rows may be taken again while it shows) */
  Stream infoCopy;
  SGlass pglass;
  /* measured once, not per frame: each row's header line (in layout), the chips' words and widths (chipsLaid), the
   * total */
  SourceLabel rows[MAXITEMS];
  int total, chipsLaid;
  char chLbl[MAXG + 1][120], chCnt[MAXG + 1][12];
  float chW[MAXG + 1];
  unsigned chLg;
  BestLangs langs; /* this title's audio languages, for the order and the best pick */
  unsigned langVer;
  int showAll, hidden; /* showAll: "Show all sources" was chosen for this list; hidden: the sources the language setting hides */
  char onlySig[96];
  int fixOn, fixG, fixOrd; /* the focused row, by addon and order of arrival, while its rows are taken again */
} S;
void streams_invalidate_cache(void) {
  S.key[0] = '\0';
}
int streams_over_video(void) {
  return S.open && S.pick;
}
int streams_open(void) {
  return S.open;
}
static void count_redo(void) {
  int n = 0;
  S.hidden = 0;
  for (int g = 0; g < S.ng; g++)
    if (!S.groups[g].resume) {
      n += S.groups[g].n;
      S.hidden += best_tiers_hidden(S.groups[g].tier, S.groups[g].nsrc);
    }
  S.total = n;
  S.chipsLaid = 0;
}
static int count(void) {
  return S.total;
}
static void groups_clear(void) {
  for (int g = 0; g < S.ng; g++) {
    free(S.groups[g].items);
    free(S.groups[g].src);
  }
  memset(S.groups, 0, sizeof S.groups);
  S.ng = 0;
  S.fixOn = 0;
  count_redo();
}
static void render_chips(void) {
  S.chipsLaid = 0;
  int curG = S.chipIdx < S.nchips ? S.chips[S.chipIdx] : -1;
  S.nchips = 0;
  S.chips[S.nchips++] = -1;
  for (int g = 0; g < S.ng; g++)
    if (S.groups[g].n && !S.groups[g].resume)
      S.chips[S.nchips++] = g;
  int k = 0;
  for (int i = 0; i < S.nchips; i++)
    if (S.chips[i] == curG)
      k = i;
  S.chipIdx = k;
}
static int was_seen(const Stream *s) {
  for (int i = 0; i < S.nseen; i++)
    if (S.seen[i] == s)
      return 1;
  return 0;
}
static int same_route(const Stream *a, const Stream *b) {
  return !strcmp(a->url, b->url) && !strcmp(a->ext, b->ext) &&
         !strcmp(a->hdrs, b->hdrs) && !strcmp(a->rhdrs, b->rhdrs);
}
static int playing_row(int i) {
  return S.playing && S.groups[0].n && same_route(S.items[i], &S.groups[0].items[0]);
}
static int refresh_playback(void) {
  FmtFactsInput now = { .immersive = -1 };
#if SB_WEBOS || SB_STREAMS_TEST
  if (S.playing && S.groups[0].n)
    player_source_playback(&now);
#endif
  const FmtFactsInput *old = &S.playback;
  if (now.observed == old->observed && now.route == old->route && now.immersive == old->immersive &&
      !strcmp(now.playedRange ? now.playedRange : "", old->playedRange ? old->playedRange : "") &&
      !strcmp(now.convertedAudio ? now.convertedAudio : "", old->convertedAudio ? old->convertedAudio : ""))
    return 0;
  S.playback = now;
  return 1;
}
static FmtFactsInput playback_setup(FmtFactsInput in) {
  fmtfacts_set_playback(&in, S.playback.route, S.playback.immersive, S.playback.playedRange, S.playback.convertedAudio);
  return in;
}
static FmtFactsInput picker_setup(int dur) {
  FmtFactsInput in = fmtfacts_setup(dur, S.langs.pri);
  in.audioFallback = S.langs.fb;
  return in;
}
static int source_quality(const Stream *s) {
  StreamFormat fmt;
  best_stream_format(s, &fmt);
  const char *res = fmt.res;
  return !strcmp(res, "4K") ? 0 : !strcmp(res, "1080p") ? 1 : !strcmp(res, "720p") ? 2 : *res ? 3 : 4;
}
/* Sort a provider before allocating its share of All, then merge those shares in the same
   order. Unknown sizes and dates stay at the end in both directions. Equal keys stay stable. */
static double sort_key(const Stream *s) {
  if (S.sort == SORT_ADDON)
    return 0;
  if (S.sort == SORT_NEW)
    return s->uploadDay ? -s->uploadDay : 1e12;
  if (S.sort == SORT_QUALITY)
    return source_quality(s) * 2 + !(best_edition(s) & S.preferred);
  double mb = best_size_mb(s);
  return !mb ? 1e12 : S.sort == SORT_SMALL ? mb : -mb;
}
static void group_quality(int n, double *arrived) {
  double keys[MAXITEMS];
  for (int i = 0; i < n; i++) {
    keys[i] = S.kind[i] == R_PLAIN ? sort_key(S.items[i]) : -1e13;
    S.quality[i] = S.kind[i] != R_PLAIN || S.sort != SORT_QUALITY ? -1 : (int)keys[i] / 2;
  }
  for (int i = 1; i < n; i++) {
    const Stream *stream = S.items[i];
    int quality = S.quality[i], group = S.itemGroup[i], kind = S.kind[i], j = i;
    double at = arrived[i], key = keys[i];
    while (j > 0 && keys[j - 1] > key) {
      S.items[j] = S.items[j - 1];
      S.itemGroup[j] = S.itemGroup[j - 1];
      S.kind[j] = S.kind[j - 1];
      S.quality[j] = S.quality[j - 1];
      keys[j] = keys[j - 1];
      arrived[j] = arrived[j - 1];
      j--;
    }
    S.items[j] = stream;
    S.itemGroup[j] = group;
    S.kind[j] = kind;
    S.quality[j] = quality;
    keys[j] = key;
    arrived[j] = at;
  }
}
static unsigned char filter_formats(const Stream *s, const StreamFormat *fmt, const FmtFactsInput *in);
static void rebuild_rows(void) {
  BestOrder order;
  best_order_load(&order);
  if (!strcmp(S.type, "tv"))
    order.groups.n = 0;
  S.groupPrefs = order.groups;
  const Stream *sel = S.idx < S.n ? S.items[S.idx] : NULL;
  int selKind = S.idx < S.n ? S.kind[S.idx] : 0;
  int followBest = S.idx == 0 && selKind == R_BEST && !S.rowChosen && !S.holding && !S.info;
  if (S.fixOn) { /* the rows were taken again: the focused one by who it is, not where it was */
    S.fixOn = 0;
    if (selKind != R_RESUME && S.fixG >= 0) {
      sel = NULL;
      for (int j = 0; S.fixG < S.ng && j < S.groups[S.fixG].n; j++)
        if (S.groups[S.fixG].iord[j] == S.fixOrd)
          sel = &S.groups[S.fixG].items[j];
      for (int j = 0; !sel && S.fixG < S.ng && j < S.groups[S.fixG].nsrc; j++)
        if (S.groups[S.fixG].sord[j] == S.fixOrd)
          sel = &S.groups[S.fixG].src[j];
    }
  }
  double now = app_now();
  int n = 0;
  double nw[MAXITEMS];
  /* All, with more rows than fit: each addon an equal share from its top, the rows left over to the addons with
     more, and the focused row always kept (the first addons used to fill it, and the later ones' rows were only
     under their tabs, #18) */
  int take[MAXG], available[MAXG], offset[MAXG];
  unsigned char duplicate[STREAMS_MAX_KEPT + 1] = { 0 };
  unsigned char availableFormats[STREAMS_MAX_KEPT + 1];
  /* Keep the provider cache independent of the playing track. A filtered
     view can replace the Now playing row with the same file under its addon. */
  FmtFactsInput playback = { 0 };
  if (S.playback.observed)
    playback = playback_setup(picker_setup(best_runtime(sb_meta_cached(S.type, S.id))));
  const Stream *releases[STREAMS_MAX_KEPT + 1];
  int nr = 0;
  const Stream *keep = !followBest && selKind != R_RESUME ? sel : NULL;
  for (int g = 0; g < S.ng; g++) {
    offset[g] = nr;
    for (int i = 0; i < S.groups[g].n; i++) {
      const Stream *s = S.groups[g].resume ? NULL : &S.groups[g].items[i];
      availableFormats[nr] = S.groups[g].formats[i];
      if (s && S.playback.observed && same_route(s, &S.groups[0].items[0])) {
        StreamFormat fmt;
        best_stream_format(s, &fmt);
        availableFormats[nr] = filter_formats(s, &fmt, &playback);
      }
      releases[nr++] = s;
    }
  }
  best_stream_duplicates(releases, nr, duplicate);
  /* A later provider may return a cached route to the same file. Leave that
     route available and keep the focused one until the user moves away. */
  if (keep && S.filter < 0)
    for (int i = 0; i < nr; i++)
      if (releases[i] == keep)
        duplicate[i] = 0;
  int total = 0;
  S.dates = 0;
  for (int i = 0; i < nr; i++) {
    const Stream *s = releases[i];
    if (!s || duplicate[i] || (S.pick && !s->url[0]))
      continue;
    total++;
    S.dates |= s->uploadDay > 0;
  }
  if (S.total != total)
    S.chipsLaid = 0;
  S.total = total;
  if (S.sort == SORT_NEW && !S.dates)
    S.sort = SORT_QUALITY;
  if (S.filter >= 0)
    memset(duplicate, 0, sizeof duplicate); /* provider tabs keep their own complete lists */
  /* Only offer combinations present in this tab. A DV + Atmos file is eligible for
     both individual filters too. Re-evaluate if a later reply replaces a row. */
  unsigned tags[FORMAT_COUNT] = { 0 }, formats = 0, fileOnlyEditions = 0;
  int fileOnly = 0;
  /* A late reply can replace a duplicate, or metadata can change the wanted
     audio. Keep the active filters together whenever any such row survives. */
  int matched = !S.quick;
  for (int g = 0; !matched && g < S.ng; g++) {
    if (S.filter >= 0 && S.filter != g)
      continue;
    for (int j = 0; j < S.groups[g].n; j++) {
      int i = offset[g] + j;
      if (releases[i] && !duplicate[i] && (!S.pick || releases[i]->url[0]) &&
          (S.groups[g].flags[j] & S.quick) == S.quick)
        matched = 1;
    }
  }
  if (!matched)
    S.quick = 0;
  for (int g = 0; g < S.ng; g++) {
    Group *group = &S.groups[g];
    if (S.filter >= 0 && S.filter != g)
      continue;
    for (int j = 0; j < group->n; j++) {
      int i = offset[g] + j;
      if (!releases[i] || duplicate[i] || (S.pick && !releases[i]->url[0]))
        continue;
      if ((group->flags[j] & S.quick) != S.quick)
        continue;
      if ((availableFormats[i] & FILTER_FILE_ATMOS) && !(availableFormats[i] & FILTER_ATMOS)) {
        fileOnly = 1;
        fileOnlyEditions |= group->editions[j];
      }
      for (int f = 0; f < FORMAT_COUNT; f++)
        if ((availableFormats[i] & f) == f) {
          tags[f] |= group->editions[j];
          formats |= 1u << f;
        }
    }
  }
  if (!(formats & (1u << S.format)))
    S.format = 0;
  S.editions = tags[S.format];
  if (!(S.editions & edition_bit(S.edition)))
    S.edition = 0;
  S.formats = 0;
  for (int f = 1; f < FORMAT_COUNT; f++)
    if (!S.edition || (tags[f] & edition_bit(S.edition)))
      S.formats |= formats & (1u << f);
  /* Skip a redundant stop on Red. Preserve an active file search if LG's
     route changes or a later provider reply updates the candidates. */
  if (S.format != FILTER_FILE_ATMOS && (!fileOnly || (S.edition && !(fileOnlyEditions & edition_bit(S.edition)))))
    S.formats &= ~(1u << FILTER_FILE_ATMOS);
  S.options = S.quick | (S.providers ? 1u << QUICK_HEALTH : 0);
  if (strcmp(S.type, "tv"))
    S.options |= 1u << QUICK_GROUPS;
  if (S.quick || S.edition || S.format || S.filter >= 0)
    S.options |= 1u << QUICK_RESET;
  if ((S.control == CTRL_EDITION && !S.editions) || (S.control == CTRL_FORMAT && !S.formats))
    S.control = CTRL_SORT;
  for (int g = 0; g < S.ng; g++) {
    Group *group = &S.groups[g];
    for (int j = 0; j < group->n; j++) {
      int i = offset[g] + j;
      if (!releases[i]) {
        duplicate[i] = S.edition || S.format || S.quick || (S.sort && !(S.playing && S.sort == SORT_ADDON));
        continue;
      }
      if ((S.edition && !(group->editions[j] & edition_bit(S.edition))) ||
          (availableFormats[i] & S.format) != S.format || (S.pick && !releases[i]->url[0]))
        duplicate[i] = 1;
      unsigned flags = group->flags[j];
      if (!duplicate[i] && (S.filter < 0 || g == S.filter)) {
        if ((flags & (S.quick & ~(Q_4K | Q_HD))) == (S.quick & ~(Q_4K | Q_HD)))
          S.options |= flags & (Q_4K | Q_HD);
        if ((flags & S.quick) == S.quick)
          S.options |= flags;
      }
      if ((flags & S.quick) != S.quick)
        duplicate[i] = 1;
    }
  }
  if (!(S.options & (1u << S.quickFocus)) || (S.quickFocus == QUICK_HEALTH && S.zone != 4))
    for (int i = 0; i < QUICK_COUNT; i++)
      if (S.options & (1u << i)) {
        S.quickFocus = i;
        break;
      }
  for (int g = 0; g < S.ng; g++) {
    available[g] = S.groups[g].n;
    for (int i = 0; i < S.groups[g].n; i++)
      available[g] -= duplicate[offset[g] + i];
    take[g] = available[g];
  }
  int keepG = -1, keepI = 0;
  if (keep) {
    int g = S.itemGroup[S.idx];
    if (g >= 0 && g < S.ng && total >= MAXITEMS - 1) {
      double selectedKey = sort_key(keep);
      int before = 1;
      for (int i = 0; i < S.groups[g].n; i++) {
        const Stream *s = &S.groups[g].items[i];
        if (duplicate[offset[g] + i])
          continue;
        if (s == keep) {
          keepG = g;
          before = 0;
        } else {
          double key = sort_key(s);
          keepI += key < selectedKey || (before && key == selectedKey);
        }
      }
    }
  }
  for (int pass = 0; S.filter < 0 && pass < 2; pass++) {
    int sum = 0, room = MAXITEMS - 1 - pass; /* (pass 1: one row kept for the focused one, left out by pass 0) */
    for (int g = 0; g < S.ng; g++)
      sum += take[g] = available[g];
    if (sum > room) {
      int q = 0, t = 0;
      for (;; q++) {
        int u = 0;
        for (int g = 0; g < S.ng; g++)
          u += available[g] < q + 1 ? available[g] : q + 1;
        if (u > room)
          break;
        t = u;
      }
      for (int g = 0; g < S.ng; g++) {
        take[g] = available[g] < q ? available[g] : q;
        if (t < room && available[g] > take[g])
          take[g]++, t++;
      }
    }
    if (keepG < 0 || keepI < take[keepG])
      break;
  }
  for (int g = 0; g < S.ng && n < MAXITEMS - 1; g++) {
    if (!S.groups[g].n)
      continue;
    if (S.filter >= 0 && g != S.filter)
      continue;
    int order[SRC_MAX];
    double keys[SRC_MAX];
    for (int i = 0; i < S.groups[g].n; i++) {
      int j = i;
      keys[i] = take[g] < available[g] ? sort_key(&S.groups[g].items[i]) : 0;
      while (j && keys[order[j - 1]] > keys[i]) {
        order[j] = order[j - 1];
        j--;
      }
      order[j] = i;
    }
    for (int j = 0, taken = 0; j < S.groups[g].n && n < MAXITEMS - 1; j++) {
      int i = order[j];
      const Stream *s = &S.groups[g].items[i];
      if (duplicate[offset[g] + i])
        continue;
      if (taken++ >= take[g] && s != keep)
        continue;
      S.items[n] = s;
      S.itemGroup[n] = g;
      S.kind[n] = S.groups[g].resume ? R_RESUME : R_PLAIN;
      nw[n] = was_seen(s) ? 0 : now;
      n++;
    }
  } /* rows new to the list fade in (never pop) */
  /* Keep the TV recommendation above the original provider sequence. Explicit
     size, date and filtered views still show only the requested results. */
  int original = S.original && S.sort == SORT_ADDON;
  if (S.filter < 0 && n && !S.edition && !S.format && !S.quick && (!S.sort || original)) {
    /* Consider every retained stream, including streams outside the visible page.
       The normal ranking can reuse each addon's cached winner. */
    const Stream *list[MAXG];
    int provider[MAXG];
    int m = 0, dur = best_dur(sb_meta_cached(S.type, S.id), S.type);
    double mbps = best_net_mbps();
    FmtFactsInput in = picker_setup(dur);
    const TvCaps *cp = best_caps();
    TvCaps caps;
    memset(&caps, 0, sizeof caps);
    if (cp)
      caps = *cp;
    for (int g = 0; g < S.ng; g++) {
      Group *G = &S.groups[g];
      if (G->resume || !G->n)
        continue;
      if (order.groups.n) {
        /* Fold the previous winner into each comparison so a group tie
           is resolved against the same baseline across providers. Include
           retained files outside the provider's display quota without
           changing the order or the size of its tab. */
        const Stream *one[SRC_MAX + 1];
        int k = 0;
        if (m)
          one[k++] = list[0];
        for (int i = 0; i < G->n; i++)
          if (!duplicate[offset[g] + i])
            one[k++] = &G->items[i];
        for (int i = 0; G->nsrc > G->n && i < G->nsrc; i++) {
          if (G->tier[i] == BEST_TIER_HIDDEN)
            continue;
          int j = 0;
          while (j < G->n && G->iord[j] != G->sord[i])
            j++;
          if (j == G->n)
            one[k++] = &G->src[i];
        }
        const Stream *winner = best_pick_for_setup_order(one, k, &in, &S.langs, &order);
        if (winner && (!m || winner != list[0])) {
          provider[0] = g;
          list[0] = winner;
          m = 1;
        }
        continue;
      }
      if (!G->bestOk || G->bestDur != dur || G->bestMbps != mbps || G->bestCapsOn != (cp != NULL) ||
          G->bestPass != in.pass ||
          memcmp(&G->bestCaps, &caps, sizeof caps)) {
        const Stream *one[40];
        int k = 0;
        for (int i = 0; i < G->n && k < 40; i++)
          one[k++] = &G->items[i];
        G->best = best_pick_for_setup_order(one, k, &in, &S.langs, &order);
        G->bestPass = in.pass;
        G->bestOk = 1, G->bestDur = dur, G->bestMbps = mbps, G->bestCapsOn = cp != NULL, G->bestCaps = caps;
      }
      const Stream *pick = G->best;
      if (pick && duplicate[offset[g] + (pick - G->items)]) {
        const Stream *one[SRC_MAX];
        int k = 0;
        for (int i = 0; i < G->n; i++)
          if (!duplicate[offset[g] + i])
            one[k++] = &G->items[i];
        pick = best_pick_for_setup_order(one, k, &in, &S.langs, &order);
      }
      if (pick) {
        provider[m] = g;
        list[m++] = pick;
      }
    }
    const Stream *b = best_pick_for_setup_order(list, m, &in, &S.langs, &order);
    if (b && !(S.playing && S.groups[0].n && same_route(b, &S.groups[0].items[0]))) {
      int at = S.playing && S.kind[0] == R_RESUME ? 1 : 0;
      memmove(S.items + at + 1, S.items + at, (n - at) * sizeof *S.items);
      memmove(S.itemGroup + at + 1, S.itemGroup + at, (n - at) * sizeof *S.itemGroup);
      memmove(S.kind + at + 1, S.kind + at, (n - at) * sizeof *S.kind);
      memmove(nw + at + 1, nw + at, (n - at) * sizeof *nw);
      S.items[at] = b;
      for (int i = 0; i < m; i++)
        if (list[i] == b)
          S.itemGroup[at] = provider[i];
      S.kind[at] = R_BEST;
      nw[at] = S.bestShown || was_seen(b) ? 0 : now;
      S.bestShown = 1;
      n++;
    }
  }
  /* A pinned recommendation already represents its file. Keep the provider view complete. */
  if (S.filter < 0 && (S.playing || S.bestShown)) {
    int written = 0;
    for (int i = 0; i < n; i++) {
      int pinned = 0;
      if (S.kind[i] == R_PLAIN)
        for (int j = 0; j < n && S.kind[j] != R_PLAIN; j++) {
          if (original && S.kind[j] == R_BEST)
            continue; /* Leave its original slot intact. */
          if (S.items[i] == S.items[j] ||
              (S.playing && S.kind[j] == R_RESUME && same_route(S.items[i], S.items[j])))
            pinned = 1;
        }
      if (!pinned) {
        S.items[written] = S.items[i];
        S.itemGroup[written] = S.itemGroup[i];
        S.kind[written] = S.kind[i];
        nw[written++] = nw[i];
      }
    }
    n = written;
  }
  group_quality(n, nw);
  for (int i = 0; i < n; i++) {
    if (nw[i] == 0) { /* kept rows keep their fade */
      int k = -1;
      for (int j = 0; j < S.n; j++)
        if (S.items[j] == S.items[i] && S.kind[j] == S.kind[i]) {
          k = j;
          break;
        }
      S.nwAt[i] = k >= 0 ? S.nwAt[k] : 0;
    } else
      S.nwAt[i] = nw[i];
  }
  S.n = n;
  S.nseen = 0;
  for (int i = 0; i < n && S.nseen < MAXITEMS; i++)
    S.seen[S.nseen++] = S.items[i];
  int k = -1;
  /* Before the first navigation, keep the recommendation in view. Later
     replies must not take someone from the top to the old winner's new row. */
  if (sel && !followBest)
    for (int i = 0; i < S.n; i++)
      if (S.items[i] == sel) {
        k = i; /* Follow the file if the recommendation changes. */
        if (S.kind[i] == selKind)
          break;
      }
  S.idx = k >= 0 ? k : (S.idx < S.n ? S.idx : (S.n ? S.n - 1 : 0));
  /* The recommendation can change between OK down and OK up. Follow the pressed
     file even when it moves out of the pinned row. Never accept a replacement. */
  if (S.holding && (S.idx >= S.n || !same_route(&S.infoCopy, S.items[S.idx]))) {
    int held = -1;
    for (int i = 0; i < S.n; i++)
      if (same_route(&S.infoCopy, S.items[i])) {
        held = i;
        break;
      }
    if (held >= 0)
      S.idx = held;
    else
      S.holding = 0;
  }
  S.laid = 0;
  S.rev++;
}
static void rebuild(void) {
  refresh_playback();
  rebuild_rows();
}
/* ---- each addon's rows, in the user's audio language first ----
   A group keeps what its addon sent (up to SRC_MAX: past that a stream in a better-fitting language takes the place
   of the last one in the worst), each with its order of arrival and how its language fits. Its rows are taken from
   those again whenever they change, or the languages do (the title's original one comes in): the fitting ones
   first, each tier in the addon's own order, cut to the addon's share, its best stream for this TV kept in the last
   place (so the best fit sees it). */
static void focus_save(void) {
  if (S.fixOn)
    return; /* (one already waits for the rebuild: the same stream) */
  S.fixOn = 1;
  S.fixG = -1;
  if (S.idx >= S.n || S.kind[S.idx] == R_RESUME)
    return;
  int g = S.itemGroup[S.idx];
  if (g < 0 || g >= S.ng || S.groups[g].resume)
    return;
  for (int j = 0; j < S.groups[g].n; j++)
    if (&S.groups[g].items[j] == S.items[S.idx]) { /* (compared, never read: the rows may be gone) */
      S.fixG = g;
      S.fixOrd = S.groups[g].iord[j];
      return;
    }
  for (int j = 0; j < S.groups[g].nsrc; j++)
    if (&S.groups[g].src[j] == S.items[S.idx]) {
      S.fixG = g;
      S.fixOrd = S.groups[g].sord[j];
      return;
    }
}
static int src_add(Group *g, const Stream *arr, int n) {
  for (int i = 0; i < n; i++) {
    int t = best_src_tier(&arr[i], &S.langs, S.showAll), at = g->nsrc;
    if (g->nsrc >= SRC_MAX) {
      at = -1; /* full: it takes the place of the last one in the worst tier, if that is worse than its own */
      for (int q = 0; q < g->nsrc; q++)
        if (g->tier[q] > t &&
            (at < 0 || g->tier[q] > g->tier[at] || (g->tier[q] == g->tier[at] && g->sord[q] > g->sord[at])))
          at = q;
      if (at < 0)
        continue;
    } else {
      Stream *s = realloc(g->src, (g->nsrc + 1) * sizeof *s);
      if (!s)
        return 0;
      g->src = s;
      g->nsrc++;
    }
    g->src[at] = arr[i];
    g->tier[at] = (signed char)t;
    g->sord[at] = g->nextOrd++;
  }
  return 1;
}
static unsigned char filter_formats(const Stream *s, const StreamFormat *fmt, const FmtFactsInput *in) {
  FmtSource f = fmtfacts_source_formats(s, fmt, in);
  return (f.dv ? FILTER_DV : 0) | (f.atmos ? FILTER_ATMOS : 0) | (f.fileAtmos ? FILTER_FILE_ATMOS : 0);
}
static void derive(int gIdx) {
  Group *g = &S.groups[gIdx];
  int lim = S.per + (gIdx <= S.extra), ord[SRC_MAX], m = 0;
  /* Both orders respect the language exclusion. The original order skips
     language promotion and the quality substitution at the provider cap. */
  for (int i = 0; i < g->nsrc; i++) {
    if (g->tier[i] == BEST_TIER_HIDDEN)
      continue;
    int j = m++;
    while (j) {
      int prev = ord[j - 1];
      int byTier = S.sort != SORT_ADDON && g->tier[prev] != g->tier[i];
      if (byTier ? g->tier[prev] < g->tier[i] : g->sord[prev] < g->sord[i])
        break;
      ord[j--] = prev;
    }
    ord[j] = i;
  }
  int k = m < lim ? m : lim;
  FmtFactsInput in = picker_setup(best_dur(sb_meta_cached(S.type, S.id), S.type));
  if (k && k < m && S.sort != SORT_ADDON) {
    const Stream *all[SRC_MAX];
    int na = 0;
    for (int i = 0; i < g->nsrc; i++)
      if (g->tier[i] != BEST_TIER_HIDDEN)
        all[na++] = &g->src[i];
    const Stream *b = best_pick_for_setup(all, na, &in, &S.langs);
    int bi = b ? (int)(b - g->src) : -1, bestSlot = -1;
    for (int i = 0; i < k; i++)
      if (ord[i] == bi)
        bestSlot = i;
    if (bi >= 0 && bestSlot < 0) {
      bestSlot = k - 1;
      int displaced = ord[bestSlot];
      ord[bestSlot] = bi;
      for (int i = k; i < m; i++)
        if (ord[i] == bi) {
          ord[i] = displaced;
          break;
        }
    }
    /* Keep one Atmos candidate for Red. Prefer a route that can play Atmos on
       this setup, even when an earlier file can only play it as ordinary audio. */
    int slot = k - 1 - (bestSlot == k - 1);
    int atmos = -1;
    for (int i = 0; slot >= 0 && i < m; i++) {
      const Stream *s = &g->src[ord[i]];
      StreamFormat fmt;
      best_stream_format(s, &fmt);
      FmtSource f = fmtfacts_source_formats(s, &fmt, &in);
      if (f.atmos && !f.unplayable) {
        atmos = i;
        break;
      }
      if (atmos < 0 && f.fileAtmos)
        atmos = i;
    }
    if (atmos >= k)
      ord[slot] = ord[atmos];
  }
  Stream *items = k > 0 ? realloc(g->items, k * sizeof *items) : g->items;
  if (k > 0 && !items)
    return;
  g->items = items;
  for (int i = 0; i < k; i++) {
    g->items[i] = g->src[ord[i]];
    g->iord[i] = g->sord[ord[i]];
    g->editions[i] = best_edition(&g->items[i]);
    StreamFormat fmt;
    best_stream_format(&g->items[i], &fmt);
    g->flags[i] = (!strcmp(fmt.res, "4K") ? Q_4K : !strcmp(fmt.res, "1080p") ? Q_HD : 0) |
                  (best_stream_cache(&g->items[i], NULL, 0) == STREAM_CACHE_READY ? Q_CACHED : 0) |
                  (S.langs.pri[0] && g->tier[ord[i]] == 0 ? Q_LANG : 0);
    g->formats[i] = filter_formats(&g->items[i], &fmt, &in);
  }
  g->n = k;
  g->bestOk = 0;
  if (getenv("SB_LANGLOG")) /* development: each addon's first rows, how their language fits, when each came */
    for (int i = 0; i < k && i < 6; i++) {
      char t[2048];
      best_stream_info(&g->items[i], t, sizeof t);
      fprintf(stderr, "[langlog] %s row %d: tier %d, sent #%d of %d | %.90s\n", g->name, i, g->tier[ord[i]],
              g->sord[ord[i]], g->nsrc, t);
    }
}
/* Reuse the replies when the viewer changes speakers or playback settings. Only
   a clipped provider needs to reconsider which files to keep. */
static void refresh_formats(void) {
#if SB_WEBOS
  S.soundRevision = best_sound_path()->revision;
#endif
  FmtFactsInput in = picker_setup(0);
  focus_save();
  for (int g = 0; g < S.ng; g++) {
    Group *group = &S.groups[g];
    if (group->resume)
      continue;
    group->bestOk = 0;
    if (group->nsrc > group->n) {
      derive(g);
      continue;
    }
    for (int i = 0; i < group->n; i++) {
      StreamFormat fmt;
      best_stream_format(&group->items[i], &fmt);
      group->formats[i] = filter_formats(&group->items[i], &fmt, &in);
    }
  }
}
/* the languages for this title, again (the settings, or its original language came in): 1 when the rows changed */
static int langs_refresh(void) {
  BestLangs L;
  audiolang_langs(S.type, S.id, &L);
  S.langVer = audiolang_version();
  char sig[96];
  best_only_langs_sig(sig);
  if (best_langs_eq(&L, &S.langs) && !strcmp(sig, S.onlySig))
    return 0;
  snprintf(S.onlySig, sizeof S.onlySig, "%s", sig);
  S.langs = L;
  fprintf(stderr, "[streams] audio languages now %s%s%s: rows taken again\n", L.pri[0] ? L.pri : "(none)",
          L.fb[0] ? ", then " : "", L.fb);
  focus_save();
  for (int g = 0; g < S.ng; g++) {
    Group *G = &S.groups[g];
    if (G->resume)
      continue;
    for (int i = 0; i < G->nsrc; i++)
      G->tier[i] = (signed char)best_src_tier(&G->src[i], &S.langs, S.showAll);
    G->bestOk = 0;
    if (G->nsrc)
      derive(g);
  }
  return 1;
}
/* "Show all sources": the streams the language setting hid are listed for this list (the setting itself is kept) */
static void show_all(void) {
  focus_save();
  S.showAll = 1;
  for (int g = 0; g < S.ng; g++) {
    Group *G = &S.groups[g];
    if (G->resume)
      continue;
    for (int i = 0; i < G->nsrc; i++)
      G->tier[i] = (signed char)best_src_tier(&G->src[i], &S.langs, S.showAll);
    G->bestOk = 0;
    if (G->nsrc)
      derive(g);
  }
  count_redo();
  render_chips();
  S.enterAt = app_now();
  rebuild();
}
/* nothing is listed because the language setting hid every stream that came (not while still asking the addons) */
static int all_hidden(void) {
  return !S.loading && !S.n && S.filter < 0 && S.hidden > 0 && !S.showAll;
}
static void add(const Stream *arr, int n, int gIdx, const char *gName, int resume) {
  if (gIdx < 0 || gIdx >= MAXG) {
    static unsigned told; /* once per lookup */
    if (told != S.tok)
      fprintf(stderr, "[streams] more than %d addons answered: the rest are left out of the list\n", ADDONS_MAX);
    told = S.tok;
    return;
  }
  Group *g = &S.groups[gIdx];
  if (gIdx >= S.ng)
    S.ng = gIdx + 1;
  if (!g->name[0])
    snprintf(g->name, sizeof g->name, "%s", gName ? gName : T("Addon"));
  g->resume = resume;
  if (resume) {
    int k = n < 40 - g->n ? n : 40 - g->n;
    Stream *items = k > 0 ? realloc(g->items, (g->n + k) * sizeof *items) : NULL;
    if (!items)
      return;
    g->items = items;
    memcpy(g->items + g->n, arr, k * sizeof *arr);
    g->n += k;
  } else {
    focus_save();
    if (!src_add(g, arr, n))
      return;
    derive(gIdx);
  }
  count_redo();
  if (S.open) {
    render_chips();
    rebuild();
  }
}
/* the Resume row: the saved stream, its specs laid out as the best fit's are; 0 when there is none */
static int resume_load(Stream *r) {
  S.resumeVer = sb_resume_version();
  if (!strcmp(S.type, "tv") || !sb_resume_stream(S.id, S.vid, r))
    return 0;
  snprintf(r->name, sizeof r->name, "%s", T("Resume last stream"));
  return 1;
}
static void on_part(StreamGroup *g, int gi, void *ud) {
  if ((unsigned)(uintptr_t)ud == S.tok) {
    S.received += g->n;
    /* core refreshed the saved stream (a file that was still downloading when chosen) before this part: read it again */
    if (!S.playing && sb_resume_version() != S.resumeVer)
      for (int k = 0; k < S.ng; k++)
        if (S.groups[k].resume && S.groups[k].n) {
          Stream r;
          if (resume_load(&r))
            S.groups[k].items[0] = r;
        }
    add(g->items, g->n, gi + 1, g->name, 0);
  }
  free(g->items);
} /* the part is ours: add() keeps copies */
static void on_reply(int idx, AddonReply reply, void *ud) {
  if ((unsigned)(uintptr_t)ud != S.tok || idx < 0 || idx >= S.providers)
    return;
  S.replies[idx] = reply;
  static const char *const states[] = { "waiting", "ok", "empty", "invalid", "timeout", "failed" };
  const char *state = (unsigned)reply.state < sizeof states / sizeof *states ? states[reply.state] : "unknown";
  fprintf(stderr, "[streams] reply slot=%d state=%s http=%d results=%d provider=%.0fms elapsed=%.0fms\n",
          idx + 1, state, reply.status, reply.results, reply.seconds * 1000, (app_now() - S.started) * 1000);
}
static void on_done(int total, void *ud) {
  if ((unsigned)(uintptr_t)ud != S.tok)
    return;
  S.request = 0;
  S.loading = 0;
  for (int i = 0; i < S.providers; i++)
    if (!S.replies[i].state)
      S.replies[i].state = ADDON_FAILED;
  if (S.open) {
    rebuild();
    int empty = 0, failed = 0, late = 0, kept = 0, dv = 0, atmos = 0, fileAtmos = 0;
    for (int i = 0; i < S.providers; i++) {
      const AddonReply *r = &S.replies[i];
      empty += r->state == ADDON_EMPTY;
      failed += r->state != ADDON_OK && r->state != ADDON_EMPTY;
      late += r->state == ADDON_TIMEOUT;
    }
    for (int g = 0; g < S.ng; g++) {
      const Group *group = &S.groups[g];
      if (group->resume)
        continue;
      kept += group->n;
      for (int i = 0; i < group->n; i++) {
        unsigned f = group->formats[i];
        dv += !!(f & FILTER_DV);
        atmos += !!(f & FILTER_ATMOS);
        fileAtmos += !!(f & FILTER_FILE_ATMOS);
      }
    }
    fprintf(stderr, "[streams] kind=%s inPlayer=%d elapsed=%.0fms providers=%d empty=%d failed=%d "
                    "timeouts=%d received=%d retained=%d displayed=%d predictedDV=%d predictedAtmos=%d fileAtmos=%d\n",
            !strcmp(S.type, "movie") ? "movie" : !strcmp(S.type, "tv") ? "live" :
            !strcmp(S.type, "series") ? "series" : "other", !!S.pick, (app_now() - S.started) * 1000,
            S.providers, empty, failed, late, total, kept, S.n, dv, atmos, fileAtmos);
  }
}
static void request_sources(const char *type, const char *vid, int only, int refresh) {
  S.started = app_now();
  S.received = 0;
  fprintf(stderr, "[streams] start kind=%s inPlayer=%d providers=%d refresh=%d single=%d\n",
          !strcmp(type, "movie") ? "movie" : !strcmp(type, "tv") ? "live" :
          !strcmp(type, "series") ? "series" : "other", !!S.pick, S.providers, refresh, only >= 0);
  unsigned token = S.tok;
  unsigned request = sb_streams_sources(type, vid, only, refresh, on_part, on_done, on_reply, (void *)(uintptr_t)token);
  if (S.loading && S.tok == token)
    S.request = request; /* a cache hit may already have called on_done */
}
static int key(int k);
static void tick(float dt);
/* a rounded pill with an icon and a word: focused (accent) or resting (rest); w is the width it needs */
static void draw_pill(float px, float py, float w, float h, int focused, uint32_t rest, const char *icon, const char *lb,
                      int rtl, int al) {
  uint32_t fg = focused ? NOIR_INK : WHITE_A(242);
  if (focused) {
    noir_pill(px, py, w, h, h / 2, 1, 0);
  } else {
    gfx_rrect(px, py, w, h, h / 2, rest);
    gfx_rrect_v(px, py, w, h * 0.5f, h / 2, WHITE_A(16), WHITE_A(0));
    gfx_ring(px, py, w, h, h / 2, 1, WHITE_A(44));
  }
  icon_draw(icon, rtl ? px + w - 14 - 24 : px + 14, py + 8, 24, fg);
  text_draw(lb, rtl ? px + w - 46 : px + 46, py + (h - text_line_height(21)) / 2, 21, 650, fg, 0, 0, al);
}
static void draw(void);
static int sheet_menu(void);
#ifdef SB_STREAMS_TEST
static Screen sheet; /* keep the renderer out of the offline request tests */
#else
static Screen sheet = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL, NULL, sheet_menu };
#endif
static float sheet_x(void) {
  return app_rtl() ? 52 : SB_W - SW - 52;
}
static char emptyNote[200]; /* said instead of "No streams found." (an episode that has not aired) */
void streams_empty_note(const char *t) {
  snprintf(emptyNote, sizeof emptyNote, "%s", t ? t : "");
}
void streams_show(const char *type, const char *id, const char *vid, const char *title, const char *epLabel) {
  streams_in_video(type, id, vid, title, epLabel, NULL, NULL);
}
void streams_in_video(const char *type, const char *id, const char *vid, const char *title, const char *epLabel,
                      const Stream *playing, StreamPick pick) {
  S.pick = pick;
  S.health = S.groupEditor = 0;
  S.playing = playing && playing->url[0];
  S.holding = S.info = 0;
  tween_set(&S.infoK, 0);
  emptyNote[0] = 0;
  char k[160];
  S.original = !strcmp(store_get("preserveAddonOrder", "false"), "true");
  int keyLen = snprintf(k, sizeof k, "%d|%d|%s|%s", sb_debrid_only(), S.original, type, vid);
  if (keyLen < 0 || (size_t)keyLen >= sizeof k)
    k[0] = 0;
  float cur = pick ? 0 : S.closing ? S.out.v : S.open ? S.op.v : 0;
  S.open = 1;
  S.closing = 0;
  S.zone = 0;
  app_overlay = &sheet;
  /* from closed: it slides in once with its glass baked; reopened mid-close: the slide just turns back */
  if (cur < 0.01f) {
    tween_set(&S.op, 0);
    tween_set(&S.x, 48);
    tween_set(&S.phA, 1);
    tween_set(&S.msgA, 0);
    tween_set(&S.spA, 1);
    Uint32 b0 = SDL_GetTicks();
    if (!pick)
      sglass_bake(&S.glass, 0, 0, SB_W, SB_H);
    fpill_snap(&S.pill);
    S.enterAt = app_now() + (SDL_GetTicks() - b0) / 1000.0 + 0.06;
  } else
    tween_set(&S.op, cur);
  tween_to(&S.op, 1, 0.2f, EASE_CSS_EASEOUT);
  tween_to(&S.x, 0, 0.26f, EASE_CSS_EASEOUT);
  snprintf(S.title, sizeof S.title, "%s", title ? title : "");
  snprintf(S.ep, sizeof S.ep, "%s", epLabel ? epLabel : "");
  BestOrder order;
  best_order_load(&order);
  S.preferred = best_edition_mask(&order);
  /* minimised and reopened: keep the results (and the focus) instead of asking every addon again */
  unsigned scope = store_stream_scope();
  /* Live endpoints can rotate between programmes. Only reuse a just-opened list. */
  int live = !strcmp(type, "tv");
  if (k[0] && S.scope == scope && !strcmp(k, S.key) && (S.loading || S.ng) &&
      app_now() - S.t < (live ? LIVE_LIST_SECONDS : 600)) {
    if (langs_refresh())
      count_redo();
    else
      refresh_formats();
    /* Always open the player picker on the actual file, even after a filtered selection. */
    if (pick) {
      S.rowChosen = 0;
      S.n = S.idx = S.chipIdx = S.edition = S.format = S.control = S.quick = S.fixOn = 0;
      int before = S.sort;
      S.sort = S.original ? SORT_ADDON : SORT_QUALITY;
      if (before != S.sort)
        for (int g = 1; g < S.ng; g++)
          derive(g);
      S.filter = -1;
      qt_set(&S.listY, 0);
      qt_set(&S.chipsX, 0);
    }
    focus_save();
    S.groups[0].n = 0;
    Stream saved;
    if (S.playing || resume_load(&saved)) {
      add(S.playing ? playing : &saved, 1, 0, T("Last used"), 1);
      if (S.groups[0].n)
        return;
    }
    render_chips();
    rebuild();
    return;
  }
  sb_streams_cancel(S.request);
  S.scope = scope;
  snprintf(S.key, sizeof S.key, "%s", k);
  S.t = app_now();
  S.n = 0;
  S.rev++;
  S.idx = 0;
  S.nseen = 0;
  S.bestShown = S.rowChosen = 0;
  S.showAll = 0;
  S.sort = S.original ? SORT_ADDON : SORT_QUALITY;
  S.quick = S.edition = S.format = S.control = 0;
  S.quickFocus = 0;
  qt_set(&S.controlX, 0);
  qt_set(&S.quickX, 0);
  best_only_langs_sig(S.onlySig);
  groups_clear();
  snprintf(S.type, sizeof S.type, "%s", type);
  snprintf(S.id, sizeof S.id, "%s", id);
  snprintf(S.vid, sizeof S.vid, "%s", vid);
  S.requestTruncated = strcmp(type, S.type) || strcmp(vid, S.vid);
  audiolang_prefetch(S.type, S.id);
  audiolang_langs(S.type, S.id, &S.langs);
  S.langVer = audiolang_version();
  fprintf(stderr, "[streams] audio languages %s%s%s\n", S.langs.pri[0] ? S.langs.pri : "(none)",
          S.langs.fb[0] ? ", then " : "", S.langs.fb);
#if SB_WEBOS
  S.soundRevision = best_sound_path()->revision;
#endif
  S.filter = -1;
  S.chipIdx = 0;
  S.nchips = 0;
  /* Cap the total even when every addon returns a full list. The resume row has its own slot. */
  memset(S.replies, 0, sizeof S.replies);
  int na = sb_stream_addons(type, vid, S.provider, ADDONS_MAX);
  S.providers = na && S.provider[0].key ? na : 0;
  S.per = na > STREAMS_MAX_KEPT / 40 ? STREAMS_MAX_KEPT / na : 40;
  S.extra = S.per < 40 ? STREAMS_MAX_KEPT % na : 0;
  S.tok++;
  S.loading = 1;
  qt_set(&S.chipsX, 0);
  qt_set(&S.listY, 0);
  Stream r;
  if (S.playing || resume_load(&r)) {
    add(S.playing ? playing : &r, 1, 0, T("Last used"), 1);
  } else
    rebuild();
  request_sources(type, vid, -1, live);
}
int streams_live_alternative(const char *id, const char *vid, const char *failed, Stream *out) {
  if (!S.key[0] || S.requestTruncated || S.scope != store_stream_scope() || S.loading ||
      strcmp(S.type, "tv") || strcmp(id, S.id) || strcmp(vid, S.vid) || app_now() - S.t >= LIVE_LIST_SECONDS ||
      !strcmp(store_get("autoBestNoLang", "play"), "list"))
    return 0;
  /* A completed picker already owns the active channel's alternatives. Use
     their original provider order and headers, never the Now playing row. */
  const Stream *list[STREAMS_MAX_KEPT];
  int n = 0, found = 0;
  for (int g = 1; g < S.ng; g++) {
    const Group *group = &S.groups[g];
    for (int i = 0; i < group->nsrc; i++) {
      const Stream *s = &group->src[i];
      if (!strcmp(failed, s->url)) {
        found = 1;
        continue;
      }
      if ((strncmp(s->url, "https://", 8) && strncmp(s->url, "http://", 7)) || sb_playback_p2p(s) ||
          best_was_skipped(s) || sb_stream_is_limit(s) || best_stream_hidden(s))
        continue;
      if (n == STREAMS_MAX_KEPT)
        return 0;
      list[n++] = s;
    }
  }
  if (!found || !n)
    return 0;
  BestLangs langs;
  audiolang_langs(S.type, S.vid, &langs);
  FmtFactsInput in = fmtfacts_setup(best_dur(sb_meta_cached(S.type, S.id), S.type), langs.pri);
  const Stream *pick = best_first_on() ? list[0] : best_pick_for_setup(list, n, &in, &langs);
  if (!pick)
    return 0;
  *out = *pick;
  fprintf(stderr, "[streams] live retry from recent list candidates=%d age=%.1fs\n", n, app_now() - S.t);
  return 1;
}
void streams_close(int instant) {
  if (!S.open && !instant)
    return;
  if (S.pick) {
    instant = 1; /* the underlying page is asleep during playback */
    app_occluder_drop();
  }
  S.pick = NULL;
  S.playing = 0;
  S.open = S.health = S.groupEditor = 0;
  if (app_overlay == &sheet)
    app_overlay = NULL;
  S.info = 0;
  S.holding = 0;
  tween_set(&S.infoK, 0);
  if (instant) {
    if (S.request) {
      sb_streams_cancel(S.request);
      S.request = 0;
      S.loading = 0;
      S.key[0] = 0;
    }
    S.closing = 0;
    tween_set(&S.op, 0);
    return;
  }
  S.closing = 1;
  app_occluder_drop();
  tween_set(&S.out, S.op.v);
  tween_to(&S.out, 0, 0.18f, EASE_IN_OUT);
  tween_to(&S.x, 32, 0.2f, EASE_CSS_EASEOUT);
}
static void play(int i) {
  if (S.scope != store_stream_scope())
    return;
  const Stream *s = S.items[i];
  fpill_press(&S.pill);
  if (S.pick) {
    StreamPick pick = S.pick;
    int current = playing_row(i);
    if (!s->url[0])
      return;
    Stream chosen = *s;
    char vid[sizeof S.vid];
    snprintf(vid, sizeof vid, "%s", S.vid);
    streams_close(1);
    if (!current)
      pick(&chosen, vid);
    return;
  }
  if (S.kind[i] != R_PLAIN) /* the last played and the best rows: chosen by the app, a failure moves on by itself */
    app_play_auto(s, S.type, S.id, S.vid, 0);
  else
    app_play(s, S.type, S.id, S.vid, 0);
}
/* the best pick's details: the row grows into a panel that hugs the stream's own words (every line as the addon wrote
   it, wrapped, nothing cut), on the sheets' glass; a long one scrolls with Up/Down */
#define INFO_PAD 36.0f
#define INFO_M 64.0f /* the screen's safe margin */
static const char *INFO_LBL[3] = { "Name", "Description", "File" };
static const char *info_text(const Stream *s, int i) {
  return i == 0 ? s->name : i == 1 ? s->title : s->filename;
}
static const char *info_title(void) {
  if (S.infoKind == R_RESUME)
    return T(S.playing ? "Now playing" : "Resume last stream");
  return S.infoKind == R_BEST ? T("Best for this TV") : T("Source details");
} /* the details panel's heading: the row it came from */
static void info_sub(const Stream *s, char *out, size_t cap) {
  const char *sum = S.infoSum;
  snprintf(out, cap, "%s%s%s", s->addon, s->addon[0] && sum[0] ? "  \xc2\xb7  " : "", sum);
}
/* the widest line of some words (each of their lines measured alone) */
static float lines_w(const char *t, int px, int wt) {
  float m = 0;
  char b[600];
  const char *p = t;
  while (*p) {
    const char *e = strchr(p, '\n');
    size_t l = e ? (size_t)(e - p) : strlen(p);
    if (l >= sizeof b)
      l = sizeof b - 1;
    memcpy(b, p, l);
    b[l] = 0;
    float w = text_width(b, px, wt, 0);
    if (w > m)
      m = w;
    if (!e)
      break;
    p = e + 1;
  }
  return m;
}
static float info_measure(const Stream *s, float w) {
  char sub[320];
  info_sub(s, sub, sizeof sub);
  float h = text_line_height(30) + 8 + text_wrap_count(sub, w, 3, 24, 600, 0) * 32.0f;
  for (int i = 0; i < 3; i++) {
    const char *t = info_text(s, i);
    if (!t[0])
      continue;
    h += 26 + text_line_height(21) + 6 + text_wrap_count(t, w, 80, 26, 400, 0) * 36.0f;
  }
  return h;
}
static void layout(void);
static void info_open(void);
/* a desktop's right button on the best or resume row: its details, as holding OK does */
static int sheet_menu(void) {
  if (!S.open || S.health || S.groupEditor || S.info || S.zone != 0 || S.idx >= S.n)
    return 0;
  S.holding = 0;
  info_open();
  return 1;
}
static void info_open(void) {
  if (S.idx >= S.n)
    return;
  S.rowChosen = 1;
  const Stream *s = S.items[S.idx];
  S.infoCopy = *s;
  S.infoS = &S.infoCopy;
  S.infoKind = playing_row(S.idx) ? R_RESUME : S.kind[S.idx];
  layout();
  snprintf(S.infoSum, sizeof S.infoSum, "%s", S.rows[S.idx].badges);
  S.info = 1;
  qt_set(&S.infoY, 0);
  /* its width: the widest line, between a minimum and the sheet's content; its height: the words, within the screen's
   * margins */
  char sub[320];
  info_sub(s, sub, sizeof sub);
  float nat = fmaxf(text_width(info_title(), 30, 700, -0.2f), lines_w(sub, 24, 600));
  for (int i = 0; i < 3; i++) {
    const char *t = info_text(s, i);
    if (t[0])
      nat = fmaxf(nat, lines_w(t, 26, 400));
  }
  float cw = clampf(ceilf(nat) + 2, 520, LW - 2 * INFO_PAD);
  S.infoW = cw;
  S.infoH = info_measure(s, cw);
  float pw = cw + 2 * INFO_PAD, ph = clampf(S.infoH + 2 * INFO_PAD, 180, SB_H - 2 * INFO_M);
  float rowY = CLIP_Y + LIST_PAD + S.listY.v + S.itemY[S.idx],
        py = clampf(rowY + S.itemH[S.idx] / 2 - ph / 2, INFO_M, SB_H - INFO_M - ph), rx = app_rtl() ? LW - pw : 0;
  S.infoFrom[0] = 0;
  S.infoFrom[1] = rowY;
  S.infoFrom[2] = LW;
  S.infoFrom[3] = S.itemH[S.idx];
  S.infoTo[0] = rx;
  S.infoTo[1] = py;
  S.infoTo[2] = pw;
  S.infoTo[3] = ph;
  if (!S.pick)
    sglass_bake(&S.pglass, sheet_x() + PADX + rx, py, pw, ph);
  else
    S.pglass.ok = 0; /* the same frosted backdrop and accent as the sheet, for its own place */
  tween_to(&S.infoK, 1, 0.34f, EASE_ROW);
}
static void info_close(void) {
  S.info = 0;
  tween_to(&S.infoK, 0, 0.26f, EASE_ROW);
}
/* an episode's list: its Watched pill by its name at the top (Up from the list or the providers) */
static int is_ep_list(void) {
  return S.ep[0] && strcmp(S.type, "tv") && strchr(S.vid, ':') != NULL;
}
static Item ep_item(void) {
  Item it;
  memset(&it, 0, sizeof it);
  snprintf(it.id, sizeof it.id, "%s", S.id);
  snprintf(it.type, sizeof it.type, "%s", S.type);
  snprintf(it.videoId, sizeof it.videoId, "%s", S.vid);
  it.ep = 1;
  return it;
}
static void ep_toggle(void) {
  Item it = ep_item();
  lib_toggle_watched(&it, js_arr(sb_meta_cached(S.type, S.id), "videos"));
  app_refresh_boards();
}
static void ep_act(int a, int b) {
  (void)a;
  (void)b;
  S.zone = 2;
  ep_toggle();
}
static int chip_cur(void) {
  for (int i = 0; i < S.nchips; i++)
    if (S.chips[i] == S.filter)
      return i;
  return 0;
}
/* the list shows another source's streams (a tab of the filter row), from its first one */
static void chip_go(int i) {
  S.chipIdx = i;
  S.filter = S.chips[i];
  S.quick = S.edition = S.format = 0;
  S.idx = 0;
  S.n = 0; /* (no focused row to find again: the new list starts at its first one) */
  qt_set(&S.listY, 0);
  S.enterAt = app_now();
  rebuild();
}
static int can_retry(void) {
  /* Even language-hidden sources have a group. Leave those to "Show all sources". */
  return S.open && !S.closing && !S.loading && !S.n && !S.ng && S.filter < 0 && !emptyNote[0] &&
         !S.requestTruncated && S.scope == store_stream_scope();
}
static void retry_focus(int a, int rev) {
  (void)a;
  if (rev == S.rev && can_retry())
    S.zone = 0;
}
static void retry_act(int a, int rev) {
  (void)a;
  if (rev != S.rev || !can_retry())
    return;
  S.zone = 0;
  S.t = S.enterAt = app_now();
  S.tok++;
  S.rev++;
  S.loading = 1;
  tween_set(&S.msgA, 0);
  tween_set(&S.spA, 1);
  memset(S.replies, 0, sizeof S.replies);
  request_sources(S.type, S.vid, -1, 1);
}
static void show_all_act(int a, int b) {
  (void)a;
  (void)b;
  show_all();
}
static void control_act(int which, int rev) {
  if (rev != S.rev || !S.open || S.health || S.info || S.holding)
    return;
  if (which == CTRL_SORT) {
    int before = S.sort;
    S.sort = (S.sort + 1) % SORT_COUNT;
    if (S.sort == SORT_NEW && !S.dates)
      S.sort = SORT_ADDON;
    if (before == SORT_ADDON || S.sort == SORT_ADDON)
      for (int g = 1; g < S.ng; g++)
        derive(g);
  } else if (which == CTRL_EDITION) {
    if (!S.editions)
      return;
    do {
      S.edition = (S.edition + 1) % (EDITION_COUNT + 1);
    } while (S.edition && !(S.editions & edition_bit(S.edition)));
  } else if (which == CTRL_FORMAT) {
    if (!S.formats)
      return;
    do {
      S.format = (S.format + 1) % FORMAT_COUNT;
    } while (S.format && !(S.formats & (1u << S.format)));
  } else {
    if (S.loading || S.requestTruncated || emptyNote[0] || S.scope != store_stream_scope())
      return;
    /* Re-query without dropping the playing file, or reusing the detail page's prefetch. */
    for (int g = 1; g < S.ng; g++) {
      free(S.groups[g].items);
      free(S.groups[g].src);
      S.groups[g] = (Group){0};
    }
    S.ng = S.groups[0].items ? 1 : 0;
    S.filter = -1;
    S.quick = S.edition = S.format = S.chipIdx = S.nseen = S.fixOn = S.bestShown = S.rowChosen = 0;
    S.loading = 1;
    S.t = app_now();
    S.tok++;
    count_redo();
    render_chips();
  }
  S.idx = S.n = 0;
  S.enterAt = app_now();
  qt_set(&S.listY, 0);
  rebuild();
  if (which == CTRL_REFRESH) {
    memset(S.replies, 0, sizeof S.replies);
    request_sources(S.type, S.vid, -1, 1);
  }
}
static void control_focus(int which, int rev) {
  if (rev == S.rev && !S.health && !S.info && !S.holding) {
    S.zone = 3;
    S.control = which;
  }
}
/* The same panel opens over Settings (session totals) and over Sources
   (this title's replies). Only the latter owns a video that can be retried. */
static struct {
  StreamAddon addons[ADDONS_MAX];
  int n, idx, title;
  unsigned scope;
} H;
static int health_key(int k);
static void health_draw(void);
static Screen healthSheet = { .key = health_key, .instantClose = 1,
#ifndef SB_STREAMS_TEST
                              .draw = health_draw
#endif
};
void streams_addon_health(void) {
  H.scope = store_stream_scope();
  H.n = sb_addon_health(H.addons, ADDONS_MAX);
  H.title = H.idx = 0;
  app_overlay = &healthSheet;
}
static int health_retryable(int i) {
  if (!H.title || !S.open || !S.health || i < 0 || i >= H.n || S.loading || S.requestTruncated ||
      S.scope != store_stream_scope() || emptyNote[0])
    return 0;
  return !S.groups[i + 1].nsrc;
}
static void health_close(int a, int b) {
  (void)a;
  (void)b;
  if (H.title) {
    S.health = 0;
    S.rev++;
  } else if (app_overlay == &healthSheet)
    app_overlay = NULL;
}
static void health_focus(int i, int rev) {
  if (i >= 0 && i < H.n && rev == S.rev)
    H.idx = i;
}
static void health_act(int i, int rev) {
  if (rev != S.rev || !health_retryable(i))
    return;
  StreamAddon check[ADDONS_MAX];
  if (sb_stream_addons(S.type, S.vid, check, ADDONS_MAX) != H.n || check[i].key != H.addons[i].key)
    return;
  S.replies[i] = (AddonReply){0};
  S.loading = 1;
  S.tok++;
  S.rev++;
  request_sources(S.type, S.vid, i, 1);
}
static int health_key(int k) {
  if (k == K_BACK || k == K_LEFT || H.scope != store_stream_scope())
    health_close(0, 0);
  else if (k == K_OK)
    health_act(H.idx, S.rev);
  else if (H.n) {
    int step = k == K_UP ? -1 : k == K_DOWN ? 1 : k == K_CH_UP ? -5 : k == K_CH_DOWN ? 5 : 0;
    H.idx += step;
    H.idx = H.idx < 0 ? 0 : H.idx >= H.n ? H.n - 1 : H.idx;
  }
  return 1;
}
/* Never render response bodies, transport addresses, or a configured
   address masquerading as a provider name. */
static const char *public_name(const char *name) {
  if (!*name || strpbrk(name, "/\\?=@&#\r\n:"))
    return T("Addon");
  for (const char *p = name; *p; ) {
    size_t n = strcspn(p, " .");
    if (n >= 32)
      return T("Addon");
    p += n;
    if (*p)
      p++;
  }
  return name;
}
static void reply_text(AddonReply reply, int waiting, char *out, size_t cap) {
  const char *msg = "";
  char count[24];
  switch (reply.state) {
  case ADDON_IDLE:
    snprintf(out, cap, "%s", waiting ? T("Waiting…") : T("No activity"));
    return;
  case ADDON_EMPTY: msg = T("No results"); break;
  case ADDON_TIMEOUT: msg = T("Timed out"); break;
  case ADDON_INVALID: msg = T("Invalid response"); break;
  case ADDON_FAILED:
    if (reply.status == 429)
      msg = T("Rate limited");
    else if (reply.status > 0) {
      snprintf(count, sizeof count, "HTTP %d", reply.status);
      msg = count;
    } else
      msg = T("Connection failed");
    break;
  case ADDON_OK:
    snprintf(count, sizeof count, "%d", reply.results);
    msg = reply.results ? T1("{n} found", "n", count) : T("Successful");
    break;
  }
  snprintf(out, cap, "%s · %.2f s", msg, reply.seconds);
}
static void success_text(long long last, char *out, size_t cap) {
  time_t t = (time_t)last;
  struct tm tm;
  snprintf(out, cap, "—");
  if (last && localtime_r(&t, &tm))
    strftime(out, cap, "%m-%d %H:%M", &tm);
}
static void health_draw(void) {
  if (H.scope != store_stream_scope()) {
    health_close(0, 0);
    return;
  }
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT, end = rtl ? ALIGN_LEFT : ALIGN_RIGHT;
  float w = 1200, x = (SB_W - w) / 2, left = rtl ? x + w - 56 : x + 56, right = rtl ? x + 56 : x + w - 56;
  hit_act(0, 0, SB_W, SB_H, health_close, 0, 0);
  hit_shield(x, 72, w, 936);
  noir_scrim(0.76f);
  noir_card_frame(NULL, x, 72, w, 936, 40);
  text_draw(T("Addon health"), left, 105, 38, TEXT_DISPLAY, WHITE_A(255), -.6f, 760, al);
  char line[400];
  snprintf(line, sizeof line, "%s  ·  %d / %d", H.title ? T("This title") : T("This session"), H.n ? H.idx + 1 : 0, H.n);
  text_draw(line, right, 114, 23, 600, WHITE_A(202), 0, 320, end);
  noir_divider(x + 56, 156, w - 112, 0.85f);
  if (!H.n)
    text_draw(T("No addons"), left, 200, 26, 500, WHITE_A(200), 0, 990, al);
  int first = H.idx > 2 ? H.idx - 2 : 0;
  if (first > 0 && first > H.n - 5)
    first = H.n > 5 ? H.n - 5 : 0;
  for (int i = first; i < H.n && i < first + 5; i++) {
    float y = 175 + 160 * (i - first);
    int focus = i == H.idx;
    AddonHealth a = sb_addon_stats(H.addons[i].key);
    AddonStats stats = a.streams;
    AddonReply reply = H.title ? S.replies[i] : stats.last;
    char status[144], date[32], manifest[144];
    reply_text(reply, H.title, status, sizeof status);
    reply_text(a.manifest.last, 0, manifest, sizeof manifest);
    if (H.title && reply.state == ADDON_OK && !S.groups[i + 1].n)
      snprintf(status, sizeof status, "%s · %.2f s", T("No matching sources"), reply.seconds);
    success_text(stats.lastSuccess > a.manifest.lastSuccess ? stats.lastSuccess : a.manifest.lastSuccess,
                 date, sizeof date);
    hit_add(x + 28, y, w - 56, 148, health_focus, health_act, i, S.rev);
    noir_pill(x + 28, y, w - 56, 148, 24, focus, 0);
    uint32_t pri = focus ? NOIR_INK : WHITE_A(252), sec = focus ? NOIR_INK_SUB : WHITE_A(206);
    text_draw(public_name(H.addons[i].name), left, y + 13, 27, 700, pri, 0, 540, al);
    text_draw(status, right, y + 14, 24, 600,
              reply.state >= ADDON_INVALID ? (focus ? RGB(168, 28, 36) : RGB(255, 163, 155)) : sec, 0, 520, end);
    snprintf(line, sizeof line, "%s  %s", T("Last success"), date);
    text_draw(line, left, y + 57, 22, 500, sec, 0, 510, al);
    if (a.manifest.requests)
      snprintf(line, sizeof line, "%s  %s  ·  %u/%u", T("Manifest"), manifest,
               a.manifest.succeeded, a.manifest.requests);
    else
      snprintf(line, sizeof line, "%s  %s", T("Manifest"), manifest);
    text_draw(line, right, y + 57, 22, 500, sec, 0, 560, end);
    snprintf(line, sizeof line, "%s  ·  %s %u  ·  %s %u  ·  %s %u  ·  %s %u", T("Sources"), T("Requests"), stats.requests,
             T("Successful"), stats.succeeded, T("Empty"), stats.empty, T("Failed"), stats.requests - stats.succeeded);
    text_draw(line, left, y + 99, 21, 500, focus ? NOIR_INK_SUB : WHITE_A(178), 0, health_retryable(i) ? 810 : 1080, al);
    if (health_retryable(i))
      text_draw(T("OK to retry"), right, y + 99, 21, 700, focus ? ACC : ACC2, 0, 250, end);
  }
}
static void group_close(int unused, int rev) {
  if (rev == S.rev && S.groupEditor) {
    S.groupEditor = 0;
    S.rev++;
  }
}
static int group_current(int rev) {
  return S.open && S.groupEditor && rev == S.rev && S.groupScope == store_scope_serial() &&
         S.scope == store_stream_scope();
}
static void group_row_add(const char *id) {
  if (S.groupN >= (int)(sizeof S.groupRows / sizeof *S.groupRows))
    return;
  for (int i = 0; i < S.groupN; i++)
    if (!strcmp(id, S.groupRows[i]))
      return;
  snprintf(S.groupRows[S.groupN++], BEST_GROUP_LEN, "%s", id);
}
static void group_editor_open(void) {
  char id[BEST_GROUP_LEN];
  S.groupN = S.groupFocus = S.groupFirst = S.groupError = 0;
  if (S.idx < S.n && best_release_group(S.items[S.idx], id))
    group_row_add(id);
  for (int i = 0; i < S.groupPrefs.n; i++)
    group_row_add(S.groupPrefs.entries[i].id);
  for (int g = 0; g < S.ng; g++)
    for (int i = 0; i < S.groups[g].nsrc; i++)
      if (best_release_group(&S.groups[g].src[i], id))
        group_row_add(id);
  S.groupScope = store_scope_serial();
  S.groupEditor = 1;
  S.rev++;
}
static void group_focus(int i, int rev) {
  if (group_current(rev))
    S.groupFocus = i;
}
static void group_act(int i, int rev) {
  if (!group_current(rev) || i < 0 || i > S.groupN + 1)
    return;
  if (i == S.groupN + 1) {
    group_close(0, rev);
    return;
  }
  S.groupFocus = i;
  BestGroups prefs;
  best_groups_parse(&prefs, store_get(BEST_GROUP_KEY, ""));
  S.groupError = 0;
  if (i == S.groupN)
    prefs.n = 0;
  else {
    const char *id = S.groupRows[i];
    int pref = best_group_pref(&prefs, id);
    if (!best_group_set(&prefs, id, pref == 0 ? 1 : pref == 1 ? -1 : 0)) {
      S.groupError = 1;
      return;
    }
  }
  char saved[BEST_GROUP_PREF_CAP];
  best_groups_format(&prefs, saved);
  store_set(BEST_GROUP_KEY, saved);
  rebuild();
}
static int group_key(int k) {
  enum { VISIBLE = 7 };
  if (!group_current(S.rev) || k == K_BACK || k == K_LEFT)
    group_close(0, S.rev);
  else if (k == K_OK)
    group_act(S.groupFocus, S.rev);
  else {
    int step = k == K_UP ? -1 : k == K_DOWN ? 1 : k == K_CH_UP ? -VISIBLE : k == K_CH_DOWN ? VISIBLE : 0;
    int next = S.groupFocus + step;
    S.groupFocus = next < 0 ? 0 : next > S.groupN + 1 ? S.groupN + 1 : next;
    if (S.groupFocus < S.groupFirst)
      S.groupFirst = S.groupFocus;
    else if (S.groupFocus >= S.groupFirst + VISIBLE && S.groupFocus < S.groupN)
      S.groupFirst = S.groupFocus - VISIBLE + 1;
  }
  return 1;
}
static void group_button(float x, float y, float w, int i, const char *label, const char *state, int rtl) {
  int focused = i == S.groupFocus;
  hit_add(x, y, w, 59, group_focus, group_act, i, S.rev);
  noir_pill(x, y, w, 59, 15, focused, 0);
  text_draw(label, rtl ? x + w - 20 : x + 20, y + 15, 25, 650, focused ? NOIR_INK : WHITE_A(252), 0,
            state ? w / 2 : w - 40, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  if (state)
    text_draw(state, rtl ? x + 20 : x + w - 20, y + 16, 24, 600, focused ? NOIR_INK_SUB : WHITE_A(211), 0,
              w / 2 - 40, rtl ? ALIGN_LEFT : ALIGN_RIGHT);
}
static void group_draw(void) {
  if (!group_current(S.rev)) {
    group_close(0, S.rev);
    return;
  }
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  enum { VISIBLE = 7 };
  int rows = S.groupN < VISIBLE ? S.groupN : VISIBLE;
  int first = S.groupFirst;
  float w = 900, h = 309 + 67 * (rows ? rows : 1), x = (SB_W - w) / 2, y = (SB_H - h) / 2;
  float tx = rtl ? x + w - 36 : x + 36;
  hit_act(0, 0, SB_W, SB_H, group_close, 0, S.rev);
  hit_shield(x, y, w, h);
  noir_scrim(0.76f);
  noir_card_frame(NULL, x, y, w, h, 34);
  text_draw(T("Release groups"), tx, y + 26, 36, TEXT_DISPLAY, WHITE_A(255), 0, w - 72, al);
  if (rows < S.groupN) {
    char position[32];
    snprintf(position, sizeof position, "%d–%d / %d", first + 1, first + rows, S.groupN);
    text_draw(position, rtl ? x + 36 : x + w - 36, y + 35, 23, 600, WHITE_A(211), 0, 180,
              rtl ? ALIGN_LEFT : ALIGN_RIGHT);
  }
  text_draw(S.groupError ? T("Release group list is full.") : T("Release groups break ties between comparable sources."),
            tx, y + 78, 24, 500, WHITE_A(211), 0, w - 72, al);
  y += 125;
  if (!rows)
    text_draw(T("No release groups found."), tx, y + 17, 24, 500, WHITE_A(211), 0, w - 72, al);
  for (int j = 0; j < rows; j++) {
    int i = first + j, pref = best_group_pref(&S.groupPrefs, S.groupRows[i]);
    const char *state = pref > 0 ? T("Preferred") : pref < 0 ? T("Avoided") : T("No preference");
    group_button(x + 36, y + 67 * j, w - 72, i, S.groupRows[i], state, rtl);
  }
  y += 67 * (rows ? rows : 1) + 8;
  group_button(x + 36, y, w - 72, S.groupN, T("Reset release groups"), NULL, rtl);
  group_button(x + 36, y + 67, w - 72, S.groupN + 1, T("Done"), NULL, rtl);
}
static void quick_focus(int which, int rev) {
  if (rev == S.rev && !S.health && !S.groupEditor && !S.info && !S.holding && (S.options & (1u << which))) {
    S.zone = 4;
    S.quickFocus = which;
  }
}
static void quick_act(int which, int rev) {
  if (rev != S.rev || !S.open || S.health || S.groupEditor || S.info || S.holding || !(S.options & (1u << which)))
    return;
  if (which == QUICK_GROUPS) {
    if (!S.closing && S.scope == store_stream_scope())
      group_editor_open();
    return;
  }
  if (which == QUICK_RESET) {
    if (!S.closing && S.scope == store_stream_scope()) {
      /* Keep the selected file and sort order. No new lookup or change to language exclusions. */
      S.quick = S.edition = S.format = S.chipIdx = 0;
      S.filter = -1;
      S.zone = 0;
      qt_set(&S.chipsX, 0);
      rebuild();
    }
    return;
  }
  if (which == QUICK_HEALTH) {
    H.scope = S.scope;
    H.n = S.providers;
    memcpy(H.addons, S.provider, H.n * sizeof *H.addons);
    H.idx = S.filter > 0 && S.filter <= H.n ? S.filter - 1 : 0;
    H.title = S.health = 1;
    S.rev++;
    return;
  }
  S.quick ^= 1u << which;
  if (which == QUICK_4K || which == QUICK_HD)
    S.quick &= ~(which == QUICK_4K ? Q_HD : Q_4K);
  S.idx = S.n = 0;
  qt_set(&S.listY, 0);
  S.enterAt = app_now();
  rebuild();
}
static int key(int k) {
  if (S.n && S.zone == 0 && (k == K_OK || k == K_DOWN || k == K_UP || k == K_CH_UP || k == K_CH_DOWN))
    S.rowChosen = 1;
  if (S.health)
    return health_key(k);
  if (S.groupEditor)
    return group_key(k);
  if (S.zone == 4 && k != K_YELLOW && k != K_BLUE && k != K_RED && k != K_GREEN) {
    if (k == K_OK)
      quick_act(S.quickFocus, S.rev);
    else if (k == K_UP)
      S.zone = S.n ? 3 : is_ep_list() ? 2 : 0;
    else if (k == K_DOWN)
      S.zone = 0;
    else if (k == K_BACK)
      streams_close(0);
    else if (k == K_RIGHT || k == K_LEFT) {
      int step = k == K_RIGHT ? 1 : -1;
      for (int i = S.quickFocus + step; i >= 0 && i < QUICK_COUNT; i += step)
        if (S.options & (1u << i)) {
          S.quickFocus = i;
          break;
        }
    }
    return 1;
  }
  if (S.holding) {
    if (k == K_BACK)
      S.holding = 0;
    return 1;
  }
  if (S.n && !S.info && (k == K_YELLOW || k == K_BLUE || k == K_RED || k == K_GREEN) && !emptyNote[0]) {
    control_act(k == K_YELLOW ? CTRL_SORT : k == K_BLUE ? CTRL_EDITION :
                k == K_RED ? CTRL_FORMAT : CTRL_REFRESH, S.rev);
    return 1;
  }
  if (S.zone == 3) {
    if (k == K_OK)
      control_act(S.control, S.rev);
    else if (k == K_UP)
      S.zone = S.nchips > 1 ? 1 : is_ep_list() ? 2 : 0;
    else if (k == K_DOWN)
      S.zone = 4;
    else if (k == K_BACK)
      streams_close(0);
    else if (k == K_RIGHT || k == K_LEFT) {
      int step = k == K_RIGHT ? 1 : -1;
      for (int i = S.control + step; i >= 0 && i < CTRL_COUNT; i += step) {
        if ((i == CTRL_EDITION && !S.editions) || (i == CTRL_FORMAT && !S.formats))
          continue;
        S.control = i;
        break;
      }
    }
    return 1;
  }
  if (S.zone == 2) { /* the Watched pill */
    if (k == K_OK)
      ep_toggle();
    else if (k == K_UP && !S.n && !emptyNote[0] && (S.providers || S.groupPrefs.n))
      S.zone = 4;
    else if (k == K_DOWN) {
      S.zone = S.nchips > 1 ? 1 : 0;
    } else if (k == K_BACK || k == K_LEFT)
      streams_close(0);
    else
      nudge_start(&S.nudge, k);
    return 1;
  }
  if (S.info) {
    float mx = S.infoH - (S.infoTo[3] - 2 * INFO_PAD);
    if (mx < 0)
      mx = 0;
    /* any way out closes it (it shrinks back into its row): Back, OK, Left/Right, or Up/Down past its ends */
    if (k == K_BACK || k == K_OK || k == K_LEFT || k == K_RIGHT)
      info_close();
    else if (k == K_DOWN || k == K_UP) {
      float to = S.infoY.to + (k == K_DOWN ? 160 : -160);
      to = to < 0 ? 0 : to > mx ? mx : to;
      if (to == S.infoY.to)
        info_close();
      else
        qt_to(&S.infoY, to, 0.24f);
    }
    return 1;
  }
  if (S.zone == 1) {
    if (k == K_RIGHT) {
      if (S.chipIdx >= S.nchips - 1) {
        nudge_start(&S.nudge, k);
        return 1;
      }
      chip_go(S.chipIdx + 1);
    } else if (k == K_LEFT) {
      if (S.chipIdx > 0)
        chip_go(S.chipIdx - 1);
      else
        streams_close(0);
    } else if (k == K_DOWN || k == K_OK) {
      if (k == K_DOWN && !emptyNote[0])
        S.zone = 3;
      else if (S.n)
        S.zone = 0;
      else if (k == K_OK && all_hidden())
        show_all();
      else if (k == K_DOWN)
        nudge_start(&S.nudge, k);
    } else if (k == K_UP) {
      if (is_ep_list()) {
        S.zone = 2;
      } else
        nudge_start(&S.nudge, k);
    } else if (k == K_BACK)
      streams_close(0);
    return 1;
  }
  if (k == K_CH_UP || k == K_CH_DOWN) {
    int target = S.idx + (k == K_CH_UP ? -5 : 5);
    S.idx = !S.n || target < 0 ? 0 : target >= S.n ? S.n - 1 : target;
  } else if (k == K_DOWN) {
    if (S.idx < S.n - 1)
      S.idx++;
    else
      nudge_start(&S.nudge, k);
  } else if (k == K_UP) {
    if (S.idx > 0)
      S.idx--;
    else if (!emptyNote[0] && (S.n || (!is_ep_list() && (S.providers || S.groupPrefs.n))))
      S.zone = 4;
    else if (S.nchips > 1)
      S.zone = 1;
    else if (is_ep_list()) {
      S.zone = 2;
    } else
      nudge_start(&S.nudge, k);
  } else if (k == K_RIGHT) {
    if (!S.n && (S.providers || S.groupPrefs.n) && !emptyNote[0])
      S.zone = 4;
    else if (chip_cur() < S.nchips - 1)
      chip_go(chip_cur() + 1); /* the next source, without going up to the tabs (#36) */
    else
      nudge_start(&S.nudge, k);
  } else if (k == K_OK) {
    if (S.idx < S.n) {
      S.infoCopy = *S.items[S.idx]; /* preserve the route while other addons are still answering */
      S.holding = 1;
      S.holdAt = app_now();
    } /* a tap plays it, held: its details */
    else if (all_hidden())
      show_all();
    else
      retry_act(0, S.rev);
  } else if (k == K_LEFT && chip_cur() > 0)
    chip_go(chip_cur() - 1); /* the previous source; on "All", Left still closes the list */
  else if (k == K_LEFT || k == K_BACK)
    streams_close(0);
  return 1;
}
static const char *row_desc(int i) {
  const Stream *s = S.items[i];
  if (S.kind[i] == R_BEST && !S.rows[i].caption[0] && !S.rows[i].badges[0])
    return T("Top-ranked playable source");
  if (!s->url[0] && s->ext[0])
    return T("Open on another device");
  return S.rows[i].caption;
}
#define NM_PX 26
#define NM_LH 33.0f /* 27px at 1.3 */
#define DS_PX 24
#define DS_LH 31.0f
#define ICO 26.0f /* the play mark before the best and resume names, and its room */
#define CACHE_ICO 24.0f
static float head_h(void) {
  return 15 + text_line_height(23) + 8;
}
static const char *format_tag(const SourceLabel *r) {
  if (!r->atmos)
    return r->dv ? "Dolby Vision" : "";
  /* The file label indicates a candidate. Only the audio tray confirms it. */
  static char tag[96];
  snprintf(tag, sizeof tag, "%s · %s", T("File"), r->dv ? "Dolby Vision · Atmos" : "Dolby Atmos");
  return tag;
}
static float tag_width(const SourceLabel *r) {
  return r->dv || r->atmos ? text_width(format_tag(r), 20, 700, 0) + 30 : 0;
}
/* Keep the edition or date at the front. If the old label needs shortening, stop at a UTF-8 boundary. */
static void prepend_label(char *label, size_t cap, const char *prefix) {
  static const char sep[] = " · ";
  size_t n = strlen(prefix), gap = sizeof sep - 1;
  if (!n || n >= cap)
    return;
  size_t room = cap - n - 1;
  size_t keep = room > gap ? room - gap : 0;
  size_t len = strlen(label);
  if (keep > len)
    keep = len;
  while (keep && ((unsigned char)label[keep] & 0xc0) == 0x80)
    keep--;
  if (keep) {
    memmove(label + n + gap, label, keep);
    memcpy(label + n, sep, gap);
  }
  memcpy(label, prefix, n);
  label[keep ? n + gap + keep : n] = 0;
}
static void row_prefixes(SourceLabel *row, int uploadDay) {
  for (int j = EDITION_COUNT; j >= 1; j--)
    if (row->edition & edition_bit(j))
      prepend_label(row->badges, sizeof row->badges, T(edition_name(j)));
  if (uploadDay) {
    char date[16];
    snprintf(date, sizeof date, "%04d-%02d-%02d", uploadDay / 10000, uploadDay / 100 % 100, uploadDay % 100);
    prepend_label(row->caption, sizeof row->caption, date);
  }
}
static void layout(void) {
  if (S.laid)
    return;
  S.laid = 1;
  float y = 0;
  int lastQuality = -2;
  /* Only quote a bitrate or warn about buffering when we have a runtime. */
  FmtFactsInput in = picker_setup(best_runtime(sb_meta_cached(S.type, S.id)));
  in.title = S.title;
  FmtFactsInput playback = playback_setup(in);
  const char *sound = T("Sound output unknown");
#if SB_WEBOS
  const SoundPath *path = best_sound_path();
  const char *mode = store_get("soundSystem", "auto");
  sound = T(sound_output_label(path));
  if (path->out == SOUND_OUT_UNKNOWN && !strcmp(mode, "speakers"))
    sound = T("TV speakers or FlexConnect");
  else if (path->out == SOUND_OUT_UNKNOWN && !strcmp(mode, "receiver"))
    sound = T("eARC selected");
#elif SB_PREVIEW
  if (!strcmp(store_get("soundSystem", "auto"), "speakers"))
    sound = T("TV speakers or FlexConnect");
#endif
  const char *hdr = !in.caps ? T("HDR support unknown") : in.caps->dv && in.caps->hdr ? T("Dolby Vision / HDR10") :
                    in.caps->dv ? T("Dolby Vision") : in.caps->hdr ? T("HDR10") : T("SDR");
  snprintf(S.setup, sizeof S.setup, "%s · %s · %s", T("Your setup"), sound, hdr);
  for (int i = 0; i < S.n; i++) {
    S.headY[i] = -1;
    if (S.quality[i] >= 0 && S.quality[i] != lastQuality) {
      S.headY[i] = y;
      y += head_h();
    }
    lastQuality = S.quality[i];
    SourceLabel *row = &S.rows[i];
    const FmtFactsInput *setup = S.playback.observed && playing_row(i) ? &playback : &in;
    source_label(row, S.items[i], setup, S.kind[i] != R_PLAIN);
    char group[BEST_GROUP_LEN];
    if (S.groupPrefs.n && best_release_group(S.items[i], group))
      prepend_label(row->badges, sizeof row->badges, best_group_reason(&S.groupPrefs, group));
    if (row->fileAtmos && !row->atmos)
      prepend_label(row->caption, sizeof row->caption, T("Atmos in file"));
#if SB_WEBOS || SB_STREAMS_TEST
    if (row->losesAtmos)
      prepend_label(row->badges, sizeof row->badges, T("AC-3 conversion removes Atmos"));
#endif
    if (S.kind[i] == R_BEST) {
      snprintf(S.bestName, sizeof S.bestName, "%s", row->name);
      snprintf(row->name, sizeof row->name, "%s", T("Best for this TV"));
    } else if (S.kind[i] == R_RESUME || playing_row(i)) {
      snprintf(S.resumeName, sizeof S.resumeName, "%s", row->name);
      snprintf(row->name, sizeof row->name, "%s", T(S.playing ? "Now playing" : "Resume"));
    }
    row_prefixes(row, S.sort == SORT_NEW ? S.items[i]->uploadDay : 0);
    if (row->mayBuffer)
      prepend_label(row->caption, sizeof row->caption, T("May buffer"));
    const char *nm = row->name;
    const char *ds = row_desc(i);
    int ico = S.kind[i] != R_PLAIN;
    float cacheW = stream_cache_icon(S.items[i]) ? CACHE_ICO + 12 : 0;
    float tag = tag_width(row);
    int nl = text_wrap_count(nm, LW - 48 - (ico ? ICO + 10 : 0) - cacheW - (tag ? tag + 12 : 0), 2, NM_PX, 700, -0.25f),
        dl = ds[0] ? text_wrap_count(ds, LW - 48, DS_MAX, DS_PX, TEXT_READING, 0) : 0;
    S.itemY[i] = y;
    S.itemH[i] = 15 + nl * NM_LH + 5 + dl * DS_LH + (S.rows[i].badges[0] ? DS_LH : 0) + 16;
    y += S.itemH[i] + 8;
  }
}
const char *streams_title_badges(const char *type, const char *vid) {
  if (S.scope != store_stream_scope() || !S.key[0] || strcmp(type, S.type) || strcmp(vid, S.vid))
    return "";
  layout();
  for (int i = 0; i < S.n; i++)
    if (S.kind[i] == R_BEST || S.kind[i] == R_RESUME)
      return S.rows[i].badges;
  return S.n == 1 ? S.rows[0].badges : "";
}
static void tick(float dt) {
  if ((S.open || S.loading || S.closing) && S.scope != store_stream_scope()) {
    streams_close(1);
    S.tok++;
    S.rev++;
    S.n = S.nseen = S.nchips = S.loading = 0;
    S.key[0] = 0;
    groups_clear();
    return;
  }
  /* Include queue time. Retain usable rows if a provider outlives the network deadline. */
  if (S.loading && app_now() - S.started >= 50) {
    sb_streams_cancel(S.request);
    for (int i = 0; i < S.providers; i++)
      if (!S.replies[i].state)
        on_reply(i, (AddonReply){.state = ADDON_TIMEOUT, .seconds = app_now() - S.started}, (void *)(uintptr_t)S.tok);
    on_done(S.received, (void *)(uintptr_t)S.tok);
    S.tok++;
  }
  tween_tick(&S.x, dt > 0.034f ? 0.034f : dt);
  tween_tick(&S.op, dt > 0.034f ? 0.034f : dt);
  tween_tick(&S.out, dt);
  if (S.closing && !S.out.on && S.out.v <= 0)
    S.closing = 0;
  if (S.groupEditor && !group_current(S.rev))
    group_close(0, S.rev);
  nudge_tick(&S.nudge, dt);
  qt_tick(&S.chipsX, dt);
  qt_tick(&S.controlX, dt);
  qt_tick(&S.quickX, dt);
  qt_tick(&S.listY, dt);
  fpill_tick(&S.pill, dt);
  sglass_tick(&S.glass, dt);
  int rowsChanged = S.open && S.playing && refresh_playback();
#if SB_WEBOS
  if (S.open && S.soundRevision != best_sound_path()->revision) {
    refresh_formats();
    rowsChanged = 1;
  }
#endif
  if (S.open && audiolang_version() != S.langVer && langs_refresh()) { /* the title's original language came in */
    count_redo();
    render_chips();
    rowsChanged = 1;
  }
  if (rowsChanged)
    rebuild_rows();
  layout();
  float y = S.idx > 1 && S.idx < S.n ? S.itemY[S.idx - 1] : 0;
  /* Keep the last page filled when several short rows fit without scrolling. */
  float end = S.n ? S.itemY[S.n - 1] + S.itemH[S.n - 1] : 0;
  y = fminf(y, fmaxf(0, end - (SB_H - CLIP_Y - 70 - 2 * LIST_PAD)));
  if (!app_ptr_hold())
    qt_to(&S.listY, -y, 0.24f); /* (a desktop's hover: the list stays put) */
  if (S.zone == 0 && S.idx < S.n)
    fpill_to(&S.pill, 0, S.itemY[S.idx], LW, S.itemH[S.idx], GLIDE_DUR);
  else
    fpill_hide(&S.pill);
  fpill_tick(&S.chipPill, dt);
  qt_tick(&S.ulX, dt);
  qt_tick(&S.ulW, dt);
  tween_to(&S.phA, S.loading && !S.n ? 1 : 0, 0.22f, EASE_IN_OUT);
  tween_to(&S.msgA, !S.loading && !S.n ? 1 : 0, 0.26f, EASE_IN_OUT);
  tween_to(&S.spA, S.loading ? 1 : 0, 0.25f, EASE_IN_OUT);
  tween_tick(&S.phA, dt);
  tween_tick(&S.msgA, dt);
  tween_tick(&S.spA, dt);
  tween_tick(&S.infoK, dt);
  qt_tick(&S.infoY, dt);
  sglass_tick(&S.pglass, dt);
  if (S.holding) {
    if (S.zone != 0 || S.idx >= S.n || !S.open)
      S.holding = 0;
    else if (app_hold_k(S.holdAt) >= 1) {
      S.holding = 0;
      info_open();
    } else if (!app_ok_down()) {
      S.holding = 0;
      play(S.idx);
    }
  }
}
static void chip_focus(int i, int b) {
  (void)b;
  if (S.health || S.holding || S.info)
    return;
  if (S.zone != 1 || S.chipIdx != i) {
    S.zone = 1;
    S.chipIdx = i;
  }
}
static void chip_act(int i, int b) {
  (void)b;
  if (S.health || S.holding || S.info)
    return;
  if (i >= 0 && i < S.nchips && S.filter != S.chips[i]) {
    S.zone = 1;
    chip_go(i);
  }
}
static void item_focus(int i, int b) {
  if (S.health || S.info || S.holding || b != S.rev || i >= S.n)
    return;
  S.rowChosen = 1;
  if (S.zone != 0 || S.idx != i) {
    S.zone = 0;
    S.idx = i;
  }
}
static void item_act(int i, int b) {
  if (S.health || S.info || S.holding || b != S.rev || i >= S.n)
    return;
  S.zone = 0;
  S.idx = i;
  play(i);
}
static void outside_act(int a, int b) {
  (void)a;
  (void)b;
  if (S.info)
    info_close();
  else
    streams_close(0);
} /* beside the sheet: put it away */
/* the small spinner: a quarter turn of the accent on a faint ring */
static void spinner(float cx, float cy) {
  gfx_ring(cx - 10, cy - 10, 20, 20, 10, 3, acc_a(0.25f));
  float ph = (float)fmod(app_now() / 0.8, 1) * 6.2832f;
  for (int i = 0; i < 7; i++) {
    float an = ph - 2.36f + i * 0.26f;
    gfx_circle(cx + cosf(an) * 8.5f, cy + sinf(an) * 8.5f, 1.5f, ACC2);
  }
}
static void chip_text(int i, char *lbl, size_t lc, char *cnt, size_t cc) {
  int g = S.chips[i];
  if (g < 0) {
    snprintf(lbl, lc, "%s", T("All"));
    snprintf(cnt, cc, "%d", count());
  } else {
    snprintf(lbl, lc, "%s", public_name(S.groups[g].name));
    snprintf(cnt, cc, "%d", S.groups[g].n);
  }
}
static void draw_chip_row(float x0, float y, int rtl) {
  float x = 0;
  float xs[MAXG + 1], *ws = S.chW;
  if (!S.chipsLaid || S.chLg != i18n_gen()) {
    S.chipsLaid = 1;
    S.chLg = i18n_gen();
    for (int i = 0; i < S.nchips; i++) {
      chip_text(i, S.chLbl[i], sizeof S.chLbl[i], S.chCnt[i], sizeof S.chCnt[i]);
      ws[i] = 44 + text_width(S.chLbl[i], 24, 600, 0) + 10 + text_width(S.chCnt[i], 24, 600, 0);
    }
  }
  for (int i = 0; i < S.nchips; i++) {
    xs[i] = x;
    x += ws[i] + 6;
  }
  int cu = -1;
  for (int i = 0; i < S.nchips; i++)
    if (S.chips[i] == S.filter)
      cu = i;
  int at = S.zone == 1 ? S.chipIdx : cu;
  float want = 0;
  if (at >= 0 && at < S.nchips) {
    float e = xs[at] + ws[at];
    if (e > LW - 20)
      want = e - LW + 20;
  }
  qt_to(&S.chipsX, want, 0.24f);
  gfx_clip_push(x0 - 6, y - 6, LW + 12, 76);
  /* the focus highlight glides from tab to tab as the list's does; the current tab's underline follows it */
  if (S.zone == 1 && S.chipIdx < S.nchips)
    fpill_to(&S.chipPill, xs[S.chipIdx], 0, ws[S.chipIdx], 56, GLIDE_DUR);
  else
    fpill_hide(&S.chipPill);
  if (cu >= 0) {
    float ux = xs[cu] + 20, uw = ws[cu] - 40;
    if (!S.ulOn) {
      qt_set(&S.ulX, ux);
      qt_set(&S.ulW, uw);
      S.ulOn = 1;
    } else {
      qt_to(&S.ulX, ux, GLIDE_DUR);
      qt_to(&S.ulW, uw, GLIDE_DUR);
    }
  } else
    S.ulOn = 0;
#define CHIP_X(lx_, w_) (rtl ? x0 + LW - ((lx_) - S.chipsX.v) - (w_) : x0 + (lx_) - S.chipsX.v)
  {
    float nx = S.zone == 1 ? nudge_x(&S.nudge) : 0;
    if (S.chipPill.a.v > 0.001f) {
      gfx_offset_push(CHIP_X(S.chipPill.x.v, S.chipPill.w.v) - S.chipPill.x.v + nx, y);
      fpill_halo(&S.chipPill, 14, 0.96f, acc_a(0.34f));
      fpill_draw(&S.chipPill, 14, 0.96f);
      gfx_offset_pop();
    }
    if (S.ulOn)
      gfx_rrect(CHIP_X(S.ulX.v, S.ulW.v) + (cu == S.chipIdx && S.zone == 1 ? nx : 0), y + 56 + 5, S.ulW.v, 4, 2,
                acc_a(0.9f));
  } /* 4 px, the text's width, just under the tab */
  for (int i = 0; i < S.nchips; i++) {
    const char *lbl = S.chLbl[i], *cnt = S.chCnt[i];
    int cur = S.chips[i] == S.filter, f = S.zone == 1 && i == S.chipIdx;
    float cx = CHIP_X(xs[i], ws[i]), h = 56;
    float nx = f ? nudge_x(&S.nudge) : 0;
    cx += nx;
    hit_add(cx, y, ws[i], h, chip_focus, chip_act, i, 0);
    uint32_t fg = f ? ACC_FG : cur ? WHITE_A(255) : WHITE_A(191);
    float ty = y + (h - text_line_height(24)) / 2;
    if (rtl) {
      text_draw(cnt, cx + 22, ty, 24, 600, col_alpha(fg, 0.66f), 0, 0, ALIGN_LEFT);
      text_draw(lbl, cx + ws[i] - 22, ty, 24, 600, fg, 0, 0, ALIGN_RIGHT);
    } else {
      float w = text_draw(lbl, cx + 22, ty, 24, 600, fg, 0, 0, ALIGN_LEFT);
      text_draw(cnt, cx + 22 + w + 10, ty, 24, 600, col_alpha(fg, 0.66f), 0, 0, ALIGN_LEFT);
    }
  }
  gfx_clip_pop();
#undef CHIP_X
}
/* a row's way in: rows rise 22 px and fade in one after another (40 ms apart, 0.32 s each, the page's ease-out) when
   the sheet opens or the filter changes; a row an addon just sent fades and rises 12 px; closing, they sink a little
   with the sheet. Alpha and offset only: no extra layer */
static float row_in(int i, int vis, double now, float *dy) {
  float e = (float)((now - S.enterAt - 0.025 * (vis < 8 ? vis : 8)) / 0.24);
  e = e < 0 ? 0 : e > 1 ? 1 : e;
  e = 1 - (1 - e) * (1 - e) * (1 - e);
  float f = S.nwAt[i] > 0 && now - S.nwAt[i] < 0.3 ? (float)((now - S.nwAt[i]) / 0.3) : 1;
  f = 1 - (1 - f) * (1 - f) * (1 - f);
  float out = S.closing ? 1 - S.out.v : 0;
  *dy = (1 - e) * 14 + (1 - f) * 10 + out * 8;
  return e * f;
}
/* the details panel: the best row's accent plate grows into the panel and turns to the sheets' glass on the way; its
   words come in once it has room */
static void draw_info(float x0, int rtl) {
  const Stream *s = S.infoS;
  float k = S.infoK.v, e = clampf(k, 0, 1);
  float px = x0 + lerpf(S.infoFrom[0], S.infoTo[0], e), py = lerpf(S.infoFrom[1], S.infoTo[1], e),
        pw = lerpf(S.infoFrom[2], S.infoTo[2], e), ph = lerpf(S.infoFrom[3], S.infoTo[3], e);
  hit_act(-S.x.v, 0, SB_W + S.x.v * 2, SB_H, outside_act, 0, 0);
  hit_shield(px, py, pw, ph);
  gfx_shadow(px, py + 14, pw, ph, 20, 46, BLACK_A((int)(120 * e)));
  sglass_draw(&S.pglass, px, py, pw, ph, 20);
  if (e < 1)
    gfx_rrect(px, py, pw, ph, 20, col_alpha(ACC, 1 - e)); /* (the row's accent, fading as it grows) */
  gfx_ring(px, py, pw, ph, 20, 1, WHITE_A((int)(31 * e)));
  float ca = clampf((k - 0.55f) / 0.45f, 0, 1);
  if (ca <= 0.001f)
    return;
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float w = S.infoW, tx = rtl ? px + pw - INFO_PAD : px + INFO_PAD;
  gfx_clip_push(px + 4, py + 4, pw - 8, ph - 8);
  gfx_opacity_push(ca);
  gfx_offset_push(0, (1 - ca) * 8 - S.infoY.v);
  float y = py + INFO_PAD;
  char sub[320];
  info_sub(s, sub, sizeof sub);
  text_draw(info_title(), tx, y, 30, 700, WHITE_A(255), -0.2f, w, al);
  y += text_line_height(30) + 8;
  y += text_draw_wrapped(sub, tx, y + (32 - text_line_height(24)) / 2, w, 3, 24, 600, ACC3, 0, al, 32) * 32.0f;
  for (int i = 0; i < 3; i++) {
    const char *t = info_text(s, i);
    if (!t[0])
      continue;
    y += 26;
    char lb[64];
    snprintf(lb, sizeof lb, "%s", T(INFO_LBL[i]));
    text_upper(lb, sizeof lb);
    text_draw(lb, tx, y, 21, 800, WHITE_A(166), 1.4f, w, al);
    y += text_line_height(21) + 6;
    y += text_draw_wrapped(t, tx, y + (36 - text_line_height(26)) / 2, w, 80, 26, 400, WHITE_A(230), 0, al, 36) * 36.0f;
  }
  gfx_offset_pop();
  gfx_opacity_pop();
  gfx_clip_pop();
  /* more below: a soft hint of it at the bottom edge */
  float mx = S.infoH - (S.infoTo[3] - 2 * INFO_PAD);
  if (mx > 1 && S.infoY.v < mx - 1) {
    gfx_opacity_push(ca);
    gfx_clip_push(px, py + ph - 56, pw, 56);
    gfx_rrect_v(px, py + ph - 76, pw, 76, 20, BLACK_A(0), BLACK_A(90));
    gfx_clip_pop();
    gfx_opacity_pop();
  }
}
/* Keep the title and selected file in sight while browsing. All decorative surfaces are
   gradients over the single cached background, so no readback is needed during playback. */
static void inspector(int rtl) {
  const float w = SB_W - SW - 224, x = rtl ? SB_W - 94 : 94;
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float y = 122;
  if (S.ep[0]) {
    text_draw(S.ep, x, y, 26, 600, WHITE_A(211), 0, w, al);
    y += 48;
  }
  y += 68 * text_draw_wrapped(S.title, x, y, w, 2, 58, TEXT_DISPLAY, WHITE_A(255), -1.2f, al, 68) + 36;
  if (S.idx < S.n) {
    const SourceLabel *r = &S.rows[S.idx];
    const Stream *s = S.items[S.idx];
    float left = rtl ? x - w : x;
    const char *values[] = { r->resolution, r->size, r->bitrate };
    const char *labels[] = { T("Resolution"), T("File size"), T("Bitrate") };
    int n = !!values[0][0] + !!values[1][0] + !!values[2][0];
    if (n) {
      float part = w / n;
      gfx_shadow(left, y + 12, w, 126, 28, 36, BLACK_A(120));
      gfx_rrect_v(left, y, w, 126, 28, RGBA(22, 28, 42, 188), RGBA(11, 14, 22, 206));
      gfx_ring(left, y, w, 126, 28, 1.2f, WHITE_A(46));
      lglass_rim(left, y, w, 126, 28, 0, .28f, 1);
      int slot = 0;
      for (int j = 0; j < 3; j++) {
        if (!values[j][0])
          continue;
        float edge = x + (rtl ? -1 : 1) * slot * part;
        if (slot++)
          gfx_rect(edge, y + 26, 1, 74, WHITE_A(48));
        float tx = edge + (rtl ? -25 : 25);
        text_draw(labels[j], tx, y + 22, 22, 500, WHITE_A(187), 0, part - 42, al);
        text_draw(values[j], tx, y + 57, 30, 650, j == 2 && r->mayBuffer ? RGB(255, 199, 114) : WHITE_A(255),
                  -.25f, part - 42, al);
      }
      y += 161;
    }
    if (r->badges[0])
      y += text_draw_wrapped(r->badges, x, y, w, 2, 28, 650, RGB(201, 223, 255), 0, al, 37) * 37 + 22;
    char line[192];
    if (s->uploadDay) {
      int day = s->uploadDay;
      snprintf(line, sizeof line, "%s%s%s %04d-%02d-%02d", s->addon, *s->addon ? "   ·   " : "",
               T("Uploaded"), day / 10000, day / 100 % 100, day % 100);
    } else
      snprintf(line, sizeof line, "%s", s->addon);
    if (*line) {
      text_draw(line, x, y, 24, 600, WHITE_A(230), 0, w, al);
      y += 43;
    }
    const char *name = S.kind[S.idx] == R_BEST ? S.bestName
                       : S.kind[S.idx] == R_RESUME || playing_row(S.idx) ? S.resumeName
                                                                          : r->name;
    const char *file = *s->filename ? s->filename : name;
    text_draw_wrapped(file, x, y, w, 3, 24, 500, WHITE_A(181), 0, al, 34);
  }
  noir_divider(rtl ? x - w : x, 790, w, 0.9f);
  text_draw_wrapped(S.setup, x, 810, w, 2, 23, 500, WHITE_A(196), 0, al, 32);
  if (S.n && !S.info) {
    const char *action = playing_row(S.idx) ? T("Back") : T("Play");
    float width = key_hint(x, 920, K_OK, action, WHITE_A(232), rtl);
    const char *hint = T(SB_WINDOWED ? "Right-click for details" : "Hold for details");
    float tx = rtl ? x - width - 30 : x + width + 30;
    text_draw(hint, tx, 920 - text_line_height(23) / 2, 23, 500, WHITE_A(198), 0, w - width - 30, al);
  }
}
/* One row of buttons, each as wide as its label. Room left over is shared out; a row that doesn't fit takes its
   spacing in, then follows the focus sideways instead of shrinking its text. `extra` is what a button holds beside its
   label. Returns the row's scroll. */
static float fit_row(const char *const *labels, const float *extra, int n, int focus, QT *scroll, float *x, float *w) {
  float gap = 12, pad = 0, total = 0;
  int shown = 0;
  for (int i = 0; i < n; i++) {
    w[i] = labels[i] ? extra[i] + text_width(labels[i], ROW_PX, 600, 0) : 0;
    total += w[i];
    shown += labels[i] != NULL;
  }
  if (shown) {
    float room = LW - total - gap * (shown - 1);
    if (room < 0) {
      gap = 6;
      room = LW - total - gap * (shown - 1);
    }
    pad = clampf(room / shown, -10, 28);
  }
  float at = 0, end = 0;
  for (int i = 0; i < n; i++) {
    x[i] = at;
    if (!labels[i])
      continue;
    w[i] += pad;
    end = at + w[i];
    at = end + gap;
  }
  /* hovering never moves a row; the arrows do */
  if (focus < 0 || end <= LW)
    qt_to(scroll, 0, GLIDE_DUR);
  else if (!app_ptr_hold())
    qt_to(scroll, clampf(x[focus] + w[focus] / 2 - LW / 2, 0, end - LW), GLIDE_DUR);
  return scroll->v;
}
static void controls(float x0, int rtl) {
  const uint32_t dots[] = { RGB(255, 205, 72), RGB(95, 168, 255), RGB(255, 103, 112), RGB(97, 215, 166) };
  const char *labels[] = { T(orderNames[S.sort]), T(edition_name(S.edition)), S.formats ? T(formatNames[S.format]) : NULL,
                           T("Refresh") };
  const float extra[] = { 66, 66, 66, 66 };
  float xs[CTRL_COUNT], ws[CTRL_COUNT], y = 217;
  float scroll = fit_row(labels, extra, CTRL_COUNT, S.zone == 3 ? S.control : -1, &S.controlX, xs, ws);
  gfx_clip_push(x0 - 24, y - 30, LW + 48, 112); /* wide enough for the focused button's glow */
  for (int i = 0; i < CTRL_COUNT; i++) {
    if (!labels[i])
      continue;
    float w = ws[i], x = rtl ? x0 + LW - xs[i] + scroll - w : x0 + xs[i] - scroll;
    int enabled = i == CTRL_EDITION ? !!S.editions : i != CTRL_REFRESH || (!S.loading && !S.requestTruncated);
    int f = S.zone == 3 && S.control == i;
    if (S.open && enabled)
      hit_add(x, y, w, 52, control_focus, control_act, i, S.rev);
    if (f)
      lglass_accent(x, y, w, 52, 26, 1);
    else
      lglass_shell(x, y, w, 52, 26, WHITE_A(13), enabled ? .80f : .35f);
    float tw = text_width(labels[i], ROW_PX, 600, 0), left = (w - tw - 28) / 2; /* the dot and label together */
    gfx_circle(rtl ? x + w - left - 7 : x + left + 7, y + 26, 7, col_alpha(dots[i], enabled ? 1 : .4f));
    text_draw(labels[i], rtl ? x + w - left - 28 : x + left + 28, y + (52 - text_line_height(ROW_PX)) / 2, ROW_PX, 600,
              f ? ACC_FG : WHITE_A(enabled ? 238 : 140), 0, tw + 4, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  }
  gfx_clip_pop();
}
static void quick_controls(float x0, int rtl) {
  int live = !strcmp(S.type, "tv"), count = live ? QUICK_GROUPS : QUICK_COUNT;
  /* Clear shows only once there is something to clear. */
  const char *labels[] = { "4K", "1080p", T("Cached"), T("Preferred audio"), T("Addon health"),
                           S.options & (1u << QUICK_RESET) ? T("Clear") : NULL, T("Release groups") };
  float extra[QUICK_COUNT], xs[QUICK_COUNT], ws[QUICK_COUNT], y = 281;
  for (int i = 0; i < count; i++)
    extra[i] = S.quick & (1u << i) ? 42 : 28;
  float scroll = fit_row(labels, extra, count, S.zone == 4 ? S.quickFocus : -1, &S.quickX, xs, ws);
  gfx_clip_push(x0 - 24, y - 30, LW + 48, 110);
  for (int i = 0; i < count; i++) {
    if (!labels[i])
      continue;
    float w = ws[i], x = rtl ? x0 + LW - xs[i] + scroll - w : x0 + xs[i] - scroll;
    int focused = S.zone == 4 && S.quickFocus == i;
    int active = (S.quick & (1u << i)) != 0;
    int enabled = (S.options & (1u << i)) != 0;
    if (S.open && enabled)
      hit_add(x, y, w, 50, quick_focus, quick_act, i, S.rev);
    if (focused)
      lglass_accent(x, y, w, 50, 25, 1);
    else
      lglass_shell(x, y, w, 50, 25, active ? acc_a(.33f) : WHITE_A(13), enabled ? .8f : .35f);
    float room = w - (active ? 34 : 16);
    if (active)
      gfx_circle(rtl ? x + w - 18 : x + 18, y + 25, 5, focused ? ACC_FG : ACC2);
    text_draw(labels[i], x + w / 2 + (active ? (rtl ? -7 : 7) : 0), y + (50 - text_line_height(ROW_PX)) / 2, ROW_PX,
              600, focused ? ACC_FG : WHITE_A(enabled ? 242 : 117), 0, room, ALIGN_CENTER);
  }
  gfx_clip_pop();
}
static void draw_picker(float sx, int rtl);
static void draw(void) {
  if (S.groupEditor && S.open) {
    group_draw();
    return;
  }
  if (S.health && S.open) {
    health_draw();
    return;
  }
  float a = S.closing ? S.out.v : S.open ? S.op.v : 0;
  if (a <= 0.001f)
    return;
  layout();
  int rtl = app_rtl();
  float sx = sheet_x(), dx = S.x.v * (rtl ? -1 : 1);
  gfx_opacity_push(a);
  if (!S.pick && S.glass.ok) {
    gfx_opacity_push(S.glass.a.v);
    gfx_image(S.glass.t.tex, 0, 0, SB_W, SB_H, 0, WHITE_A(255), 0, 1, 1, 0);
    gfx_opacity_pop();
  }
  gfx_rect(0, 0, SB_W, SB_H, RGBA(6, 10, 19, S.pick ? 108 : 90));
  uint32_t shade = RGBA(7, 12, 22, 181), clear = RGBA(7, 12, 22, 0);
  gfx_rrect_h(0, 0, SB_W, SB_H, 0, rtl ? clear : shade, rtl ? shade : clear);
  inspector(rtl);
  gfx_offset_push(dx, 0);
  if (S.open) {
    hit_act(0, 0, SB_W, SB_H, outside_act, 0, 0);
    hit_shield(sx, 44, SW, SB_H - 88);
  }
  /* The details card replaces the picker. Keep its header and other rows
     from peeking out above and below the expanded card. */
  float detail = S.infoS ? clampf(S.infoK.v, 0, 1) : 0;
  if (detail < 0.999f) {
    gfx_opacity_push(1 - detail);
    draw_picker(sx, rtl);
    gfx_opacity_pop();
  }
  if (detail > 0.001f)
    draw_info(sx + PADX, rtl);
  gfx_offset_pop();
  gfx_opacity_pop();
}
static void draw_picker(float sx, int rtl) {
  gfx_shadow(sx, 58, SW, SB_H - 88, 42, 64, BLACK_A(155));
  gfx_rrect_v(sx, 44, SW, SB_H - 88, 42, RGBA(22, 28, 42, 240), RGBA(10, 13, 21, 248));
  gfx_ring(sx, 44, SW, SB_H - 88, 42, 1.5f, WHITE_A(46));
  lglass_rim(sx, 44, SW, SB_H - 88, 42, 0, .38f, 1);
  float x0 = sx + PADX, lx = rtl ? x0 + LW : x0;
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float hw = text_draw(T("Sources"), lx, 75, 36, TEXT_DISPLAY, WHITE_A(255), -0.65f, LW - 380, al);
  if (S.spA.v > 0.001f) {
    gfx_opacity_push(S.spA.v);
    spinner(rtl ? lx - hw - 26 : lx + hw + 26, 98);
    gfx_opacity_pop();
  }
  if (is_ep_list()) {
    Item it = ep_item();
    int on = lib_is_marked_watched(&it), f = S.zone == 2;
    const char *lb = T(on ? "Watched" : "Mark as watched");
    float w = 68 + text_width(lb, 21, 600, 0), px = rtl ? x0 : x0 + LW - w;
    hit_add(px, 77, w, 40, NULL, ep_act, 0, 0);
    draw_pill(px, 77, w, 40, f, on ? acc_a(0.4f) : WHITE_A(20), on ? "check" : "eye", lb, rtl, al);
  } else if (S.n) {
    char index[36];
    snprintf(index, sizeof index, "%d / %d", S.idx + 1, S.n);
    text_draw(index, rtl ? x0 : x0 + LW, 83, 24, 600, WHITE_A(187), 0, 200, rtl ? ALIGN_LEFT : ALIGN_RIGHT);
  }
  if (S.nchips > 1)
    draw_chip_row(x0, CHIPS_Y, rtl);
  if (!emptyNote[0] && (S.n || S.zone == 3))
    controls(x0, rtl);
  if (!emptyNote[0] && (S.n || S.providers || S.groupPrefs.n))
    quick_controls(x0, rtl);
  /* the list */
  gfx_clip_push(x0 - 16, CLIP_Y, LW + 32, SB_H - CLIP_Y - 70);
  gfx_offset_push(0, CLIP_Y + LIST_PAD + S.listY.v); /* (room at the sides for a held row's line too) */
  if (S.msgA.v > 0.001f && !S.n) {
    const char *m = S.filter >= 0  ? T("No streams from this provider yet…")
                    : emptyNote[0] ? emptyNote
                                   : T("No streams found.");
    char failure[200];
    if (!emptyNote[0] && S.filter < 0)
      for (int i = 0; i < S.providers; i++)
        if (S.replies[i].state >= ADDON_INVALID) {
          char status[112];
          reply_text(S.replies[i], 0, status, sizeof status);
          snprintf(failure, sizeof failure, "%.72s · %s", public_name(S.provider[i].name), status);
          m = failure;
          break;
        }
    if (all_hidden()) { /* every source is in a language the setting leaves out: said, with the way to see them */
      char cnt[16];
      snprintf(cnt, sizeof cnt, "%d", S.hidden);
      float my = 28 + 8 * (1 - S.msgA.v), tx = rtl ? lx - 22 : lx + 22;
      int nl = text_draw_wrapped(T1("All {n} sources are in other languages than the ones you chose in Settings", "n", cnt), tx,
                                 my, LW - 44, 4, 26, 400, WHITE_A((int)(199 * S.msgA.v)), 0, al, 36);
      const char *lb = T("Show all sources");
      float th = 40, w = 36 + 10 + text_width(lb, 21, 600, 0) + 22, py = my + nl * 36 + 18,
            px = rtl ? lx - w : lx;
      hit_act(px, py, w, th, show_all_act, 0, 0);
      draw_pill(px, py, w, th, S.zone == 0, WHITE_A(20), "eye", lb, rtl, al);
    } else {
      text_draw(m, rtl ? lx - 22 : lx + 22, 28 + 8 * (1 - S.msgA.v), 26, 400, WHITE_A((int)(199 * S.msgA.v)), 0,
                LW - 44, al);
      if (can_retry()) {
        const char *lb = T("Try again");
        float w = 46 + text_width(lb, 21, 600, 0) + 22, px = rtl ? lx - 22 - w : lx + 22;
        hit_add(px, 80, w, 40, retry_focus, retry_act, 0, S.rev);
        draw_pill(px, 80, w, 40, S.zone == 0, WHITE_A(20), "restart", lb, rtl, al);
      }
    }
  }
  if (S.phA.v > 0.001f) {
    gfx_opacity_push(S.phA.v); /* rows on their way: an addon's header and rows laid out as the real ones (their plates,
a name line and two lines of words in the waiting look), fading down the list */
    float yy = 0, rh = 18 + NM_LH + 8 + 2 * DS_LH + 20;
    static const float NW[4] = { 0.36f, 0.5f, 0.42f, 0.3f }, DW[4] = { 0.78f, 0.64f, 0.72f, 0.7f };
    ph_text(rtl ? lx - 22 : lx + 22, yy + 26, 170, 1, 24, text_line_height(24), al);
    yy += head_h();
    for (int i = 0; i < 4 && yy < SB_H - CLIP_Y; i++) {
      gfx_opacity_push(1 - 0.22f * i);
      gfx_rrect(x0, yy, LW, rh, 18, WHITE_A(14));
      float tx = rtl ? lx - 24 : x0 + 24;
      ph_text(tx, yy + 18, (LW - 48) * NW[i], 1, NM_PX, NM_LH, al);
      ph_text(tx, yy + 18 + NM_LH + 8, (LW - 48) * DW[i], 2, DS_PX, DS_LH, al);
      gfx_opacity_pop();
      yy += rh + 8;
    }
    gfx_opacity_pop();
  }
  float top = -S.listY.v - 10, bot = -S.listY.v + SB_H - CLIP_Y;
  double now = app_now();
  /* the highlight under the focus, then the rows */
  int vis0 = -1;
  for (int i = 0; i < S.n; i++)
    if (S.itemY[i] + S.itemH[i] >= top) {
      vis0 = i;
      break;
    } /* the stagger counts from the first row in view */
  for (int i = 0; i < S.n; i++) {
    float iy = S.itemY[i], ih = S.itemH[i];
    if (iy > bot)
      break;
    if (iy + ih < top)
      continue; /* every row's plate first, under the highlight too: no hole where it glides to */
    float rdy, fa = row_in(i, i - vis0, now, &rdy);
    const SourceLabel *r = &S.rows[i];
    gfx_rrect(x0, iy + rdy, LW, ih, 18, WHITE_A((int)(16 * fa + .5f)));
    if (r->dv || r->atmos) {
      uint32_t tint = r->dv && r->atmos ? RGB(162, 172, 255) : r->dv ? RGB(181, 162, 253) : RGB(113, 213, 244);
      gfx_ring(x0, iy + rdy, LW, ih, 18, 2, col_alpha(tint, fa * .67f));
    }
  }
  if (S.zone == 0 && S.n) {
    float pdy, pa = row_in(S.idx, S.idx - vis0, now, &pdy); /* the highlight comes in with its row */
    gfx_opacity_push(pa);
    gfx_offset_push(x0 + nudge_x(&S.nudge), nudge_y(&S.nudge) + pdy);
    const FPill *p = &S.pill;
    float scale = fpill_scale(p, .97f);
    if (scale != 1)
      gfx_scale_push(scale, scale, p->x.v + p->w.v / 2, p->y.v + p->h.v / 2);
    gfx_opacity_push(p->a.v);
    gfx_shadow(p->x.v, p->y.v + 8, p->w.v, p->h.v, 18, 24, BLACK_A(120));
    gfx_rrect_v(p->x.v, p->y.v, p->w.v, p->h.v, 18, NOIR_PEARL_TOP, NOIR_PEARL_BOT);
    gfx_ring(p->x.v, p->y.v, p->w.v, p->h.v, 18, 1.5f, WHITE_A(250));
    gfx_opacity_pop();
    if (scale != 1)
      gfx_scale_pop();
    gfx_offset_pop();
    gfx_opacity_pop();
  } /* the rows' own radius */
  for (int i = 0; i < S.n; i++) {
    float iy = S.itemY[i], ih = S.itemH[i];
    if (iy > bot)
      break;
    if (iy + ih < top && (S.headY[i] < 0 || S.headY[i] + head_h() < top))
      continue;
    float rdy, fa = row_in(i, i - vis0, now, &rdy);
    if (fa < 1)
      gfx_opacity_push(fa);
    if (rdy > 0.01f)
      gfx_offset_push(0, rdy);
    if (S.headY[i] >= 0) {
      static const char *const quality[] = { "4K", "1080p", "720p", "Other resolutions", "Resolution unknown" };
      text_draw(T(quality[S.quality[i]]), rtl ? lx - 22 : lx + 22, S.headY[i] + 15, 23, 600, WHITE_A(184), 0,
                LW - 44, al);
    }
    int f = S.zone == 0 && i == S.idx;
    float nx = f ? nudge_x(&S.nudge) : 0, ny = f ? nudge_y(&S.nudge) : 0;
    hit_add(x0, iy, LW, ih, item_focus, item_act, i, S.rev);
    const char *nm = S.rows[i].name;
    const char *ds = row_desc(i);
    const char *cache = stream_cache_icon(S.items[i]);
    float cacheW = cache ? CACHE_ICO + 12 : 0;
    int ico = S.kind[i] != R_PLAIN;
    float tx = rtl ? lx - 24 + nx : x0 + 24 + nx, ty = iy + 15 + ny;
    float tag = tag_width(&S.rows[i]);
    if (tag) {
      float ax = rtl ? x0 + 24 + cacheW + nx : x0 + LW - 24 - cacheW - tag + nx;
      gfx_rrect(ax, ty, tag, 33, 10, f ? RGBA(10, 14, 23, 32) : RGBA(161, 177, 255, 37));
      text_draw(format_tag(&S.rows[i]), ax + tag / 2, ty + (33 - text_line_height(20)) / 2, 20, 700,
                f ? NOIR_INK : RGB(206, 219, 255), 0, tag, ALIGN_CENTER);
    }
    uint32_t nc = f ? NOIR_INK : WHITE_A(248);
    if (cache)
      icon_draw(cache, rtl ? x0 + 24 + nx : x0 + LW - 24 - CACHE_ICO + nx, ty + (NM_LH - CACHE_ICO) / 2, CACHE_ICO, nc);
    if (ico) {
      icon_draw("play", rtl ? tx - ICO : tx, ty + (NM_LH - ICO) / 2 + 1, ICO, nc);
      tx += rtl ? -(ICO + 10) : ICO + 10;
    }
    int nl = text_draw_wrapped(nm, tx, ty + (NM_LH - text_line_height(NM_PX)) / 2,
                               LW - 48 - (ico ? ICO + 10 : 0) - cacheW - (tag ? tag + 12 : 0), 2, NM_PX, 700, nc, -0.25f, al, NM_LH);
    ty += nl * NM_LH + 5;
    if (S.rows[i].badges[0]) {
      text_draw(S.rows[i].badges, rtl ? lx - 24 + nx : x0 + 24 + nx, ty, 24, 600, f ? NOIR_INK : ACC3, 0,
                LW - 48, al);
      ty += DS_LH;
    }
    if (ds[0])
      text_draw_wrapped(ds, rtl ? lx - 24 + nx : x0 + 24 + nx, ty + (DS_LH - text_line_height(DS_PX)) / 2, LW - 48,
                        DS_MAX, DS_PX, TEXT_READING, f ? NOIR_INK_SUB : WHITE_A(204), 0, al, DS_LH);
    if (f) {
      float hk = S.holding ? app_hold_k(S.holdAt) : 0;
      if (hk > 0)
        hold_trace_draw(x0 + nx, iy + ny, LW, ih, 18, ease_apply(EASE_IN_OUT, hk));
    }
    if (rdy > 0.01f)
      gfx_offset_pop();
    if (fa < 1)
      gfx_opacity_pop();
  }
  gfx_offset_pop();
  gfx_clip_pop();
}
/* movie streams minimised (opened, then closed with Left/Back): hint how to bring them back */
