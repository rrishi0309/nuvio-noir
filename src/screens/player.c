#include "platform/tizen/alternate_audio.h"
#include "core/livewatch.h"
#include "core/loadwatch.h"
#include "core/creditprompt.h"
#include "core/eporder.h"
#include "core/playtools.h"
#include "core/playmetrics.h"
#include "core/subedge.h"
#include "core/subpos.h"
#include "core/subsize.h"
#ifndef SB_WEBOS
#define SB_WEBOS 0 /* target.h: 1 on LG webOS */
#endif
#include "screens/player.h"
#include "screens/board.h"
#include "screens/detail.h"
#include "screens/btrailer.h"
#include "screens/streams.h"
#include "screens/source_label.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/diag.h"
#include "core/fmtfacts.h"
#include "core/trackorder.h"
#include "core/seriesprefs.h"
#include "core/net.h"
#include "core/prefetch.h"
#include "core/playpolicy.h"
#include "core/partyapp.h"
#include "core/tvmix.h"
#include "core/reltime.h"
#include "core/seekpreview.h"
#include "core/store.h"
#include "core/subs.h"
#include "core/video.h"
#if SB_WEBOS && SB_STARFISH
#include "platform/webos/starfish.h"
#endif
#include "ui/shared.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/img.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include "core/touch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include <time.h>
#include "core/p2p.h"
#include "core/mkvsubs.h"
#include "core/audiolang.h"
#include "core/best.h"
#include "core/soundpath.h"
#include "core/trailer.h"
#include "core/tmdb.h"
#include "core/parental.h"
#include "ui/glass.h"
#include "core/rating.h"
#include "core/hproxy.h"
#include "core/stallwatch.h"
#include "core/addons.h"
#include "core/subsync.h"
#include "core/dialogue.h"
#include "core/hit.h"
#include "ui/osk.h"
#include "ui/asssubs.h"
#include "ui/pgssubs.h"
#include "core/form.h"
#include "screens/phone.h"
#include "platform/plat.h"
#include "ui/nerds.h"
#include <math.h>
#include <SDL2/SDL.h>
typedef struct {
  SourceLabel label;
  float height;
} SourceLayout;

#define EMB_MAX 64 /* subtitle tracks listed from the file: a streaming-service pack carries 30 or more */

#ifndef SB_WINDOWED
#define SB_WINDOWED 0
#endif
#ifndef SB_MAC_UI
#define SB_MAC_UI 0
#endif
/* the Mac's controls: not the TV's (a row of big round buttons under a wide bar, the title large at the bottom left)
   but one glass panel low in the window with the bar and the buttons in it, the title small at the top left, a button's
   name in a tooltip over it. The TV, Windows and the phone keep their own (SB_MAC_UI is set in macOS's target.h) */
#define MAC_UI (SB_MAC_UI)
#define MAC_TITLE_BOT 150 /* the Mac's title block ends about here: the rating and the peers chips go under it */
typedef struct {
  float bx; /* the left margin of the bar and the buttons */
  float rowTop, rowH; /* the buttons' row */
  float barTop, barL; /* the bar's row (the times and the track) and the times' height */
  float tx, tw; /* the track */
  float timeL, timeR; /* the times' edges: the elapsed one's left, the remaining one's right */
  float px, py, pw, ph; /* the Mac's panel (0 on the TV) */
  float tsz; /* the times' text size */
} OsdGeom;
static OsdGeom osd_geom(void) {
  OsdGeom g;
  memset(&g, 0, sizeof g);
  float W = SB_W, H = SB_H;
  if (MAC_UI) {
    float pad = 30, tw0 = 100;
    g.tsz = 22;
    g.barL = text_line_height(22);
    g.rowH = 64;
    g.ph = 24 + g.barL + 14 + g.rowH + 22;
    g.pw = fminf(W - 96, 1320);
    g.px = (W - g.pw) / 2;
    g.py = H - 40 - g.ph;
    g.bx = g.px + pad;
    g.barTop = g.py + 24;
    g.rowTop = g.barTop + g.barL + 14;
    g.timeL = g.px + pad;
    g.timeR = g.px + g.pw - pad;
    g.tx = g.px + pad + tw0 + 16;
    g.tw = g.pw - 2 * (pad + tw0 + 16);
    return g;
  }
  g.tsz = 25;
  g.bx = 72;
  g.barL = text_line_height(25);
  g.rowH = 94;
  g.rowTop = H - 54 - 94;
  g.barTop = g.rowTop - 30 - g.barL;
  g.timeL = g.bx;
  g.timeR = W - g.bx;
  g.tx = g.bx + 132 + 20;
  g.tw = W - 2 * g.bx - 2 * (132 + 20);
  return g;
}

/* ---- the stream's text, read for the info chips: resolution, HDR, audio ---- */
static void lower(const char *s, char *out, size_t cap) {
  size_t i = 0;
  for (; s[i] && i + 1 < cap; i++)
    out[i] = (char)tolower((unsigned char)s[i]);
  out[i] = 0;
}
static int has_word(const char *s, const char *w) {
  const char *p = s;
  size_t n = strlen(w);
  while ((p = strstr(p, w))) {
    int a = p == s || !isalnum((unsigned char)p[-1]), b = !isalnum((unsigned char)p[n]);
    if (a && b)
      return 1;
    p += n;
  }
  return 0;
}
static const char *res_of_video(int w, int h) {
  if (!w || !h)
    return "";
  if (w >= 3200 || h >= 1800)
    return "4K";
  if (w >= 2400 || h >= 1300)
    return "1440p";
  if (w >= 1700 || h >= 950)
    return "1080p";
  if (w >= 1150 || h >= 650)
    return "720p";
  return "SD";
}
static void fmt_time(double s, char *out, size_t cap) {
  int t = s < 0 ? 0 : (int)s, h = t / 3600, m = (t % 3600) / 60, x = t % 60;
  if (h)
    snprintf(out, cap, "%d:%02d:%02d", h, m, x);
  else
    snprintf(out, cap, "%d:%02d", m, x);
}
static const char *lang_name(const char *c) {
  const char *n = subs_lang_name(c);
  return n ? T(n) : "";
}
#define lang_match subs_lang_match

/* ---- motion: the page's CSS transitions (duration, cubic-bezier, delay), retargeted from where they are ---- */
static const float C_EASE[4] = { .25f, .1f, .25f, 1 }, C_OUT[4] = { .2f, .8f, .2f, 1 },
                   C_SEEK[4] = { .23f, 1, .32f, 1 }, C_TRIN[4] = { .2f, .9f, .25f, 1 }, C_TROUT[4] = { .4f, 0, 1, 1 },
                   C_LGIN[4] = { .4f, 0, .2f, 1 }, C_INOUT[4] = { .42f, 0, .58f, 1 };
static float bez(const float *c, float x) {
  if (x <= 0)
    return 0;
  if (x >= 1)
    return 1;
  if (!c)
    return x;
  float t = x;
  for (int i = 0; i < 8; i++) {
    float u = 1 - t, b = 3 * u * u * t * c[0] + 3 * u * t * t * c[2] + t * t * t - x,
          d = 3 * u * u * c[0] + 6 * u * t * (c[2] - c[0]) + 3 * t * t * (1 - c[2]);
    if (fabsf(b) < 1e-4f || fabsf(d) < 1e-6f)
      break;
    t -= b / d;
    if (t < 0)
      t = 0;
    if (t > 1)
      t = 1;
  }
  float u = 1 - t;
  return 3 * u * u * t * c[1] + 3 * u * t * t * c[3] + t * t * t;
}
typedef struct {
  float from, to, v, t, dur;
  const float *c;
  int on;
} Mo;
static void mo_set(Mo *m, float v) {
  m->from = m->to = m->v = v;
  m->on = 0;
}
static void mo_to(Mo *m, float to, float dur, const float *c, float delay) {
  if (m->to == to && (m->on || m->v == to))
    return;
  m->from = m->v;
  m->to = to;
  dur *= ANIM_SPEED;
  delay *= ANIM_SPEED;
  m->t = -delay;
  m->dur = dur > 0 ? dur : 1e-4f;
  m->c = c;
  m->on = 1;
  if (dur <= 0 && delay <= 0) {
    m->v = to;
    m->on = 0;
  }
}
static void mo_tick(Mo *m, float dt) {
  if (!m->on)
    return;
  m->t += dt;
  if (m->t < 0)
    return;
  float x = m->t / m->dur;
  if (x >= 1) {
    m->v = m->to;
    m->on = 0;
    return;
  }
  m->v = m->from + (m->to - m->from) * bez(m->c, x);
}
/* a keyframe entrance started at `at` (0 = none running): 0..1 */
static float kf(double at, float dur, const float *c, float delay) {
  if (!at)
    return 1;
  return bez(c, (float)((app_now() - at - delay * ANIM_SPEED) / (dur * ANIM_SPEED)));
}

/* ---- state ---- */
#define MAXBTN 11
#define AUDIO_MAX 64 /* the Matroska reader keeps up to 64 track entries */
#define MAXROW (AUDIO_MAX + 1) /* leave room for recovery even with a full track list */
typedef struct {
  int k; /* 0 note 1 skel 2 ep 3 src 4 chip; ls: a subtitle row's list, 1 OpenSubtitles 2 the addons' */
  char lb[200], sub[120], ov[300], th[512], vl[48];
  int on, spin, tool;
  int i, ls;
  const cJSON *v;
  Stream *st;
  char u[1024];
  float d, hh, ww, vw;
  uint32_t sw;
} TItem; /* hh, ww, vw: measured on first draw (items are made fresh, zeroed) */
typedef struct {
  char title[64], vl[32];
  TItem *items;
  int n;
} TCol;
typedef struct {
  float x, y, w, h;
} PicRect;
static float fill_ease(double t);
enum { PR_DV_ATMOS = 4 };
typedef struct {
  int k; /* 0 none 1 intro 2 recap 3 outro 4 Dolby preference */
  int big, nbtn, idx, autoN;
  double t0, adur;
  struct {
    const char *id;
    char lb[48];
    double to;
    int main;
  } b[2];
} PPrompt;
static struct {
  float partyRate;
  int open, closing, live, failed, started;
  double openedAt;
  double playRequested, sourceReady; /* duration diagnostics only, cleared at the first picture */
  char type[16], id[64], vid[80], name[256], logo[512], bg[512], poster[512], saddon[96], url[SB_URL_MAX],
      alt[SB_URL_MAX];
  int altTried, p2pRetried;
  int viaApp, nlGaveUp;
  LoadWatch nl;
  LiveWatch lv; /* a live channel that drops (core/livewatch.h) */
  int liveOver; /* the channel was given up: OK opens it again */
  int liveAud; /* the viewer's audio track on it, plus one, for after a reload */
#if SB_WEBOS || SB_PREVIEW
  PlayMetrics metrics;
  double firstPictureMs, metricsNext;
  unsigned metricsRevision;
  int measuredPicture;
  const char *diagFallback;
  DiagError diagError;
  int diagVideoError;
  char diagVideoCodec[32];
  int diagHeaderProxy;
#endif
  double lastPos;
  int isTrailer, isHls;
  cJSON *meta;
  const cJSON *videos;
  unsigned orderRev;
  int trackOrderUpdates, orderPending;
  int season, episode;
  char epTitle[256], year[8], genre[64];
  struct {
    int has;
    char vid[80], se[32], title[256], thumb[512], ov[600];
  } next;
  int sim;
  double startAt;
  int pastEnd; /* the saved place was past the end: begun again from the start */
  int mode; /* 0 video 1 osd 2 tray 3 prompt */
  int row; /* 0 btns 1 bar */
  int bIdx;
  struct {
    const char *id;
    const char *icon;
    char lb[48];
    int big, nx;
    float x0, x, y, w, lw;
    Mo dx;
  } btns[MAXBTN];
  int nbtn, nL;
  /* the page's classes as motions: the title block, bar and buttons, the clock, the shades, the paused label, the
     spinner, the loading line, the seek pill, the knob, the prompt, the subtitles' lift */
  Mo in, artA, ttlA, ttlX, ttlY, barA, barY, btnA, btnY, topR, topY, dim, dimT, vig, pzA, bufA, lnA, skA, skS, knA, prA,
      prY, prB, subB, ccS, pgA, pgY;
  struct {
    ParGuide g;
    int age, certAge, guideIn, certIn, asked;
    unsigned sess;
    double at, askAt;
  } pg; /* the viewer notice: an age and what for, as the picture comes, gone in 5 s */
  Mo dlyA, dlyR;
  int dlyF;
  /* a phone's controls: the fade of all of them, of all but the bar (a finger on the bar), of the lock chip and of the
     menu; the lock, the menu, the chosen speed, how long the chip stays, a finger scrubbing */
  Mo phA, phS, phC, phM;
  int locked, menu, rateI, scrub;
  double chipUntil;
  double dlyAt; /* the delay card (mode 4): its showing, its focus ring's place, the focused button, when the value last
                   changed */
  double hideAt;
  int osd;
  /* the info chips: kept per place, each with its own entrance */
  struct {
    char t[100], old[100];
    const char *icon;
    int bold, sep;
    double at, xAt;
    float delay, oldW;
  } chip[8];
  int nchip; /* old, xAt, oldW: the words before a change, crossfading */
  double seekT, seekFrom, seekCommitAt, lastKeyAt;
  SceneList scenes;
  SleepTimer sleep;
  double subHold, replayUntil, replayWait, stingerCheck;
  double backUntil;
  int backReleased;
  int replayMode, stingers, stingerShown;
  int seekDir, rep, skm, skOn;
  char seekTxt[48];
  double seekTxtUntil;
  /* the focus pill under the buttons and its name */
  Mo focX, focY, focW, focH, focA, tipA;
  char tip[48];
  double tipAt, focFadeAt;
  int focSeen;
  int ldd, exitFade;
  char trName[128], p2pLine[160];
  Mo p2pA;

  /* prompts (shown: the one drawn, kept while it fades out) */ PPrompt prompt, shown;
  int dismissed[PR_DV_ATMOS + 1];
  struct {
    int has;
    double s, e;
  } intro, recap, outro;
  int skipsAsked, skipsOk;
  /* the skip sources being asked (merged by rank when they have answered) */
  struct {
    unsigned tok;
    int pending, sent, nsrc, isEp, se, en, chapWait;
    double quickAt, endAt, d;
    struct {
      char url[440];
      int kind, tries, live;
      double retryAt;
    } job[3];
    struct {
      int rank;
      struct {
        int has;
        double s, e;
      } g[3];
    } src[4];
  } sk;
  int nextTried;
  int altPicking, altDelay, altAudioP2p; /* alternate audio (Tizen only; stays 0 elsewhere) */
  Stream previousEpisode;
  int ended;
  double endGoAt;
  double metaRetryAt;
  /* the paused screensaver, the file size, the picture size */
  double liveT0, steadyAt; /* the first frame came / playing steadily since */
  int ssOn;
  double ssAt, ssCheckAt, lastAct;
  double size;
  char sizeTxt[24];
  unsigned sizeTok, sizeReq;
  int httpSt, sizeAns, canNext;
  double errAt;
  /* pictured: this source's picture has run at least once (a failure after it is not a stream that "didn't play");
     autoNextAt: an auto-picked stream that failed tries the next one by itself then */
  int pictured;
  double autoNextAt;
  int lastVw, lastVh;
  float layoutW, layoutH;
  PicRect picture;
  double aspRefreshAt;
  /* the pointer: the time bubble over the bar */ int hvOn, barDown;
  float hvP;
  Mo hvA;
  /* a desktop: the wheel's volume and its pill */ int volHm;
  double volUntil;
  Mo volA;
  int extTry, embKnown, embWaitOver;
  double extRetryAt, embWaitAt;
  /* the stream as its addon gave it (headers, group, file facts); the subtitles addons installed for this video, the
     language chosen in their tab */
  Stream st;
  StreamFormat sourceFormat; /* source hints only, never proof of what the TV played */
  SubFindSource adxSources[SUBS_ADDONS_MAX];
  int nAdxSources;
  char subLang[24];
  int browseProvider; /* source order + 1, or zero to browse by language */
  unsigned ytTok;
  /* the addons' subtitles (the stream's own, then each subtitles addon's), apart from the built-in list in ext */
  SubEntry *adx;
  int nAdx, adxLoading, adxTry;
  int adxUsePreference, adxPreferredPending;
  double adxRetryAt;
  unsigned adxReq;
  /* tray */ struct {
    int kind; /* 0 none 1 eps 2 src 3 aud 4 subs 5 epsrc */
    char tabs[40][48];
    int ntabs, tab, seasonList[40], season;
    int zone; /* 0 row 1 tabs 2 cols */
    TItem row[MAXROW];
    int n, idx, onBtn;
    TCol cols[4];
    int ncols, c, r[4];
    char title[300], epvid[80];
    int backIdx, backTab;
    Mo open, openA;
    float ox, oy;
    Mo rowX, tabsX, colY[4], ringX, ringY, ringA, plY[4], plA[4];
    float ringW, ringH;
    int loading;
    int armed;
  } tray;
  /* the sources tray's lists: one per addon serving the video (in the user's order), each asked when first seen */
  struct {
    char vid[80];
    struct {
      StreamAddon addon;
      Stream *items;
      SourceLayout *rows;
      int n, st, open;
      unsigned tok;
      Mo fa, bh, ia;
      float bhT;
      int leaving, seen, touched;
    } g[ADDONS_MAX];
    int ng, on;
  } srcs; /* fa: how open its list is (alpha, slide), bh: its list's height as laid out now, ia: its rows fading in as
             they come */
  /* subs */ SubEntry *ext;
  int next_;
  int nExt, extLoading;
  char curSub[1540];
  struct {
    int list;
    char addon[64], lang[24];
  } pick;
  Cue *cues;
  int ncues;
  int subEnc; /* the code page the chosen external subtitle is read in when it is not UTF-8: a SUBS_CS_ value */
  double subDelay;
  VidTrack emb[EMB_MAX];
  int nEmb;
  SeriesPrefs seriesPrefs;
  int subAutoReady;
  enum { SUB_SEARCH, SUB_INTERIM, SUB_AUTO_PICKED, SUB_MANUAL } subMode;
  unsigned subReq;
  unsigned trSubTok;
  int locDone;
  int curAud;
  int autoAudDone;
  int langsSet; /* Freeze preferences once the initial audio choice has been made. */
  unsigned langVersion;
  char langPri[4], langFb[4];
  int didResume;
  /* the place the load was asked to begin at until the platform confirms it (resume_verify); when the picture came */
  double loadAt, loadAtSeen, loadAtNext;
  int loadAtTries;
  struct {
    int warned;
    /* While converting, convOrd is the index among the original file's audio tracks. */
    int conv, convOrd, hevc, outCh;
    int rescue; /* native startup already failed: never reload that file on a converter error */
    double convAt, convT0, okAt, deferUntil;
    int suspended;
    int nativeOrd; /* file track to select after returning to the original container, plus one */
    double nativeUntil;
    int nOriginal;
    VidTrack original[AUDIO_MAX]; /* platform inventory when Matroska metadata is unavailable */
    int dv, copyA, dvTried, dvSeen; /* source profile for the local Dolby Vision stream (5, 7 or 8), else 0 */
    int dvOut; /* the profile the local stream signals (0 none) */
    int keepDv81, baseOnly, inputRetried;
    int fmp4, fmp4Refused, joc, jocComplexity, jocNamed;
    char copiedCodec[16], dvInfo[160];
    double dvAt;
    double immersiveAt;
    unsigned immersiveGen;
    int immersiveTrack;
    char immersive[48];
    HlsConvStats priorProxy;
    int fellBack; /* the sound couldn't be converted: the original stream plays the TV's own way, no conversion again */
    int prevPick; /* the file track the TV was playing before one picked in Audio was converted, plus one */
    int ddCompat; /* webOS 5.6: restore the same native track if local AC3 fails */
    int ordinalCopy; /* LG omitted this track. Keep the previous native track for recovery. */
    int saveAudio; /* Save an explicit track choice only once local playback succeeds. */
    int pickAlt; /* after a fallback: a track the TV plays is to be chosen once its tracks are known */
    double pickAltAt;
    int indexed, played; /* the converted stream: in HLS segments (not one stream); its picture seen running */
    /* forced: Settings > Audio > DTS sound is Convert and this HEVC film converts although the TV once refused HEVC
       from the local stream (shorter waits; a picture that runs clears that "no"). noAlt: after a fallback no track
       the TV plays was found (1), the note that its sound can't play was shown (2). lateList: none was found before
       the TV listed its tracks: they are looked at again when it does */
    int forced, noAlt, lateList;
    StallWatch sw;
  } dts;
  int audioFileListed, audioNativeCount, audioFilePick;
#if SB_WEBOS
  int probeDD, ddTried; /* automatic DD+ compatibility probe, once per source */
  int probe81, probeRoute; /* file audio ordinal + 1 while checking an alternate stream behind Direct */
  unsigned probeGen;
  double probeAt;
  unsigned soundRevision, audioRestarts;
  int audioManual, atmosSwitched;
  int restartOffered, reopeningNative;
  int reportIndex;
  SoundImmersive reported;
#endif
  int assPlain; /* styled subtitles were too slow here: plain for the rest of this film */
  double lastSave;
  int marked;
  char aspect[8];
  const char *res;
  char infoKey[1300], health[192], healthFormat[96];
  double healthAt;
  int healthStats;
  int pausedShown;
  double pausedAt;
  /* P2P streams: resolved by the engine first; the file's own subtitles and chapters from the stream itself */
  int isP2p, resolving;
  double posTick;
  int mkvTracksOk, chapWant;
  Nudge nudge;
  double nameAt;
  /* #81 (webOS): the native load that asked to begin at the saved place (armed: its generation, the place, when it went
     out). LG's player answers 702 "Resume error" for a Matroska file whose first SeekHead reaches the Cues only through
     a second one (mkvpropedit's in-place edits leave that), and it can't seek in one either. Such an error is held
     (holding, err its text) until the file reader says how the index is reached; for that layout the film goes, once,
     through the local converter as one stream from the place, picture and sound copied (on), each seek a reload */
  struct {
    int armed, holding, on, paused, release; /* release: the held error goes to the usual handling, whatever the
                                                state says now */
    unsigned gen, clkGen; /* clkGen: the #81 stream's load the no-picture wait was last started for */
    double target, t0;
    char err[160];
  } r81;
} P;
static int stop_blocked_playback(const char *url);
/* the film's loads read ahead as Settings > Playback > Buffer ahead says (a desktop's player; #44); a trailer the
   standard way */
static void pl_buffer(void) {
  video_buffer_ahead(P.isTrailer ? 0 : atoi(store_get("bufferAhead", "0")));
}
static void pl_load(const char *u) {
  if (stop_blocked_playback(u))
    return;
  pl_buffer();
  video_load(u);
}
static void pl_load_timed(const char *u, double d) {
  if (stop_blocked_playback(u))
    return;
  pl_buffer();
  video_load_timed(u, d);
}
/* a phone's gestures that outlive a touch event: what waits, is held or still shows (the touch code is with TP, near
   the end of the file; P starts over per film, this is dropped by player_touch_cancel()) */
static struct {
  unsigned tapAt; /* a tap on a side third that changes the controls waits out the double-tap window: when it lifted */
  int tapShow; /* ... and what it will do: 1 bring the controls in, 0 take them out */
  int arm, holdOn; /* a finger on the film that may turn into a hold or a swipe; the 2x hold in force */
  int swKind; /* this finger: 0 not decided, 1 brightness, 2 volume, -1 neither */
  int swOn, swFixed, swPct, swDirty, swSide, brSet;
  float swY0, swLv0;
  float menuOff, menuMax; /* the menu's list scrolled (dp units of the canvas) and how far it can go */
  double hudUntil;
  int pinch, pinchDone; /* two fingers down; the step made, nothing more until they lift */
  float pinchSpan0;
  int rpSide; /* the double-tap ripple: -1 left, 1 right */
  char rpTot[48], rpTime[16], toL1[32], toL2[64];
  double rpUntil, toUntil;
  Mo rpA, rpG, hudA, chipA, toA;
} GS;
static MkvSession *mkv; /* the subtitle reader of the stream playing (outside P: P starts over per source) */
static unsigned p2pTok;
static struct {
  TvMixQueue queue;
  unsigned scope;
  int at, party;
} mix;

static int mix_start_pending(void) {
  return mix.queue.count && (!P.started || P.resolving || P.dts.deferUntil || P.autoNextAt);
}

static int mix_blocks_start(void) {
  return mix.queue.count && (app_away() || mix.scope != store_scope_serial());
}

static void close_player(int goNext, int goSim);
static void save_progress(int push);
static int r81_place_sure(void);
static void r81_retire(void);
static void r81_watch(void);
static double audio_position(void);
static HlsConvStats dv_proxy_stats(void);
static void show_osd(int keepFocus);
static void ph_chip_show(void);
static void hide_osd(void);
static void dismiss_prompt(void);
#if SB_WEBOS
static void dv_ask_preference(void);
static void cancel_playback_probe(void) {
  if (P.probe81 || P.probeDD) {
    P.probe81 = P.probeDD = 0;
    hls_conv_stop();
  }
}
#endif
static void dts_conv_failed(const char *why, int videoErr);
static void render_tray(int fresh);
static void tray_origin(void);
static double now_(void) {
  return app_now();
}
/* SB_TOUCHLOG=1 (development): what a phone's fingers did to the film, and where a seek they asked for landed */
static int tlog(void) {
  static int v = -1;
  if (v < 0)
    v = getenv("SB_TOUCHLOG") != NULL;
  return v;
}
static double tlogCheckAt, tlogTarget;
/* where a looping motion (a spinner, the loading line) is in its turn: worked out in double precision, as a float clock
   steps visibly once the app has been running a while */
static float clock_ph(double period) {
  return (float)fmod(now_() / period, 1.0);
}
int player_open(void) {
  return P.open;
}
const char *player_ui_scene(void) {
  if (streams_over_video())
    return "sources";
  if (P.mode == 2) {
    switch (P.tray.kind) {
    case 1: return "episodes";
    case 2:
    case 5: return "sources";
    case 3: return "audio";
    case 4: return "subtitles";
    case 6: return "party";
    default: return "tools";
    }
  }
  if (P.mode == 3)
    return "prompt";
  if (P.seekT >= 0 || P.barDown)
    return "seek";
  return P.mode == 1 ? "controls" : "player";
}
static void live_hold(void);
int player_away(void) {
  P.subHold = 0;
  P.backUntil = 0;
#if SB_WEBOS || SB_PREVIEW
  P.metrics.running = P.metrics.buffering = 0;
#endif
  if (!P.open || P.closing)
    return 0;
  if (lv_active(&P.lv)) { /* nothing reconnects behind another app; Play does it on return */
    live_hold();
    return 1;
  }
#if SB_WEBOS
  cancel_playback_probe();
#endif
  if (mix_start_pending() || (partyapp_active() && (!P.started || P.resolving || P.dts.deferUntil))) {
    /* A source callback can run while webOS pumps network events in the background. */
    player_profile_locked();
    return 0;
  }
  VidState s = video_state();
  int playing = s == VID_PLAYING || s == VID_BUFFERING || s == VID_LOADING;
  if (playing) {
    video_pause();
    save_progress(1);
  }
  if (P.dts.conv && !P.dts.suspended) {
    double at = audio_position();
    P.dts.convAt = at >= 0 ? at : P.lastPos;
    P.dts.priorProxy = dv_proxy_stats();
    P.dts.suspended = 1;
    hls_conv_stop();
    return 1;
  }
  return playing;
}
int player_art_full(void) {
  return P.open && P.artA.v > 0.98f;
} /* the loading art covers the screen */
float player_cover(void) {
  return P.open ? P.in.v : 0;
}
/* the page under the player: while it covers it only partly, and while a logo flies between them over the art
   (the page's copy is the one that flies back) */
int player_page_under(void) {
  return P.open && (P.in.v < 0.999f || (sx_flying() && !P.live));
}
int player_live(void) {
  return P.open && P.live && !P.closing && P.artA.v < 0.02f;
}
/* a channel held after its connection went is paused to the viewer, whatever became of the video */
static VidState play_state(void) {
  return P.lv.state == LV_HELD ? VID_PAUSED : video_state();
}
static int paused(void) {
  return P.dts.suspended || play_state() == VID_PAUSED;
}
int player_paused(void) {
  return P.open && !P.closing && P.live && paused();
} /* (the app's screensaver may come over a paused film) */
/* P.live means first picture, even for movies. Channel URLs can be extensionless
   or point to a local header proxy, so the suffix alone cannot identify files. */
static int live_channel(void) {
  return !strcmp(P.type, "tv");
}
static int file_source(void) {
  return !P.isTrailer && !P.isHls && !live_channel();
}
static double dur(void) {
  return video_duration();
}

/* ---- the art screen: the title's logo breathing over its cover, a loading line, a status ---- */
static char status[400];
/* a line of status words: it fades and slides a few px as it comes and goes, and crossfades when its words change */
typedef struct {
  char cur[400], old[400];
  double at;
} XLine;
static XLine stX[3];
/* a light line on the loading screen, sparingly: at most one per loading, only once the real status has stayed the
   same for 4 s; it shows for 3.5 s and fades back to the status; never once the picture runs, never on a failure */
static const char *const WAIT_LINES[] = { "Warming up the pixels\xe2\x80\xa6",
                                          "Asking the internet nicely\xe2\x80\xa6",
                                          "Popcorn status: ready. Stream status: almost.",
                                          "Untangling the cables\xe2\x80\xa6",
                                          "Convincing the bits to line up\xe2\x80\xa6",
                                          "Finding the remote. Oh, you have it.",
                                          "Rewinding the tape\xe2\x80\xa6 just kidding",
                                          "Dimming the lights\xe2\x80\xa6",
                                          "Good things come to those who buffer",
                                          "Polishing the frames\xe2\x80\xa6",
                                          "Telling the actors to get ready\xe2\x80\xa6",
                                          "Silencing phones in the theatre\xe2\x80\xa6",
                                          "Loading the plot twist\xe2\x80\xa6",
                                          "Almost there. Probably.",
                                          "Feeding the hamsters that run the servers\xe2\x80\xa6",
                                          "Adjusting the volume knob for drama\xe2\x80\xa6",
                                          "Rolling the opening credits\xe2\x80\xa6",
                                          "This is the part where you grab a snack" };
#define NWAIT ((int)(sizeof WAIT_LINES / sizeof *WAIT_LINES))
static unsigned loadGen; /* bumps with each new stream (prepare) */
static int same_but_digits(const char *a, const char *b) { /* "Finding peers… 4s" and "… 5s": the same message */
  while (*a || *b) {
    while (*a >= '0' && *a <= '9')
      a++;
    while (*b >= '0' && *b <= '9')
      b++;
    if (*a != *b)
      return 0;
    if (*a) {
      a++;
      b++;
    }
  }
  return 1;
}
static const char *loading_line(const char *st) {
  static unsigned seen;
  static int used;
  static double since, showAt;
  static char last[400];
  static const char *pick;
  double now = app_now();
  if (seen != loadGen) {
    seen = loadGen;
    used = 0;
    showAt = 0;
    since = now;
    last[0] = 0;
  }
  if (P.live || P.failed || P.lv.state)
    return st;
  if (!same_but_digits(st, last)) {
    snprintf(last, sizeof last, "%s", st);
    since = now;
  }
  if (showAt) {
    if (now - showAt < 3.5)
      return pick;
    showAt = 0;
    since = now;
    return st;
  }
  if (!used && now - since > 4) {
    used = 1;
    showAt = now;
    pick = T(WAIT_LINES[(unsigned)(now * 1000) % NWAIT]);
    return pick;
  }
  return st;
}
static void xline_draw(XLine *x, const char *t, float tx, float y, int px, uint32_t col, float maxW, int al) {
  if (strcmp(t, x->cur)) {
    if (same_but_digits(t, x->cur) && x->cur[0])
      snprintf(x->cur, sizeof x->cur, "%s", t); /* a counter ticking: in place, no fade */
    else {
      snprintf(x->old, sizeof x->old, "%s", x->cur);
      snprintf(x->cur, sizeof x->cur, "%s", t);
      x->at = app_now();
    }
  }
  float k = clampf((float)((app_now() - x->at) / 0.26), 0, 1);
  k = 1 - (1 - k) * (1 - k) * (1 - k);
  if (k < 1 && x->old[0]) {
    gfx_opacity_push(1 - k);
    text_draw(x->old, tx, y - 6 * k, px, 600, col, 0, maxW, al);
    gfx_opacity_pop();
  }
  if (x->cur[0]) {
    if (k < 1)
      gfx_opacity_push(k);
    text_draw(x->cur, tx, y + 6 * (1 - k), px, 600, col, 0, maxW, al);
    if (k < 1)
      gfx_opacity_pop();
  }
}
static void set_status(const char *t) {
  snprintf(status, sizeof status, "%s", t ? t : "");
}
#if SB_WEBOS || SB_PREVIEW
static void playback_totals(const char *event) {
  if (!P.started || P.isTrailer || P.failed)
    return;
  const PlayMetrics *m = &P.metrics;
  fprintf(stderr, "[playback] source=%u %s stalls=%u stallTime=%.2fs seeks=%u confirmed=%u timeouts=%u\n",
          loadGen, event, m->stalls, m->stalledSec, m->seeks, m->confirmed, m->timedOut);
}
static int diag_native_code(void) {
#if SB_WEBOS
  return video_error_code();
#else
  return 0;
#endif
}
static void diag_remember_native_error(void) {
  P.diagError = DIAG_ERROR_NATIVE;
  P.diagVideoError = diag_native_code();
}
#endif
/* a stream the app chose (the best one, the next episode's, Resume's remembered one) rather than one picked from a
   list: when it fails before its picture ever ran, the next best is tried by itself, a few times at most */
#define AUTO_TRIES 5
/* The links of a channel that failed are left out of the next choices, like any stream that failed. A channel is asked
   for again and again through an evening, though, and often has one link: one bad moment must not hide it until the
   app restarts, so they are let back in when the viewer asks for the channel again. */
static char *liveBad[8];
static void live_skip(const char *url) {
  int i = 0;
  while (i < 7 && liveBad[i])
    i++;
  if (liveBad[i]) { /* full: the oldest is let go */
    best_unskip(liveBad[0]);
    free(liveBad[0]);
    memmove(liveBad, liveBad + 1, 7 * sizeof *liveBad);
  }
  liveBad[i] = strdup(url);
  best_skip(url);
}
static void live_forget(void) {
  for (int i = 0; i < 8; i++) {
    if (liveBad[i])
      best_unskip(liveBad[i]);
    free(liveBad[i]);
    liveBad[i] = NULL;
  }
}
static int autoPick, autoTries, autoFromStart; /* autoFromStart: "Watch from the beginning", kept by the retries */
static void fail(const char *t) {
#if SB_WEBOS
  cancel_playback_probe();
#endif
#if SB_WEBOS || SB_PREVIEW
  playback_totals("failed");
  if (video_state() == VID_ERROR)
    diag_remember_native_error();
  else if (!P.diagError)
    P.diagError = DIAG_ERROR_PLAYBACK;
#endif
  fprintf(stderr, "[player] playback failed\n");
  memset(&P.lv, 0, sizeof P.lv);
  P.failed = 1;
  video_unload();
  P.live = 0;
  P.canNext = P.st.url[0] && strcmp(P.type, "other") && !P.isTrailer;
  if (P.canNext && sb_playback_allows(&P.st)) {
    sb_streams_warm_clear();
    if (live_channel())
      live_skip(P.st.url);
    else
      best_skip(P.st.url); /* OK picks the best of the others */
  }
  int autoGo = P.canNext && autoPick && !P.pictured && autoTries < AUTO_TRIES;
  /* A confirmed rejection cannot be repaired by waiting on the same link.
     Keep retry on the next tick so the failing load can unwind before prepare(). */
  int rejected = autoGo && P.httpSt == 400 && !P.isP2p && !P.altTried;
  if (rejected)
    sb_forget_rejected_stream(P.id, P.vid, P.st.url);
  P.autoNextAt = autoGo ? now_() + (rejected ? .001 : 1.5) : 0;
  if (autoGo)
    fprintf(stderr, "[player] auto-picked stream failed: the next one by itself (%d of %d)\n", autoTries + 1,
            AUTO_TRIES);
  /* a channel with no other link left to try: OK opens it again */
  P.liveOver = !autoGo && !P.canNext && live_channel();
  char s[400];
  if (autoGo)
    snprintf(s, sizeof s, "%s", T("Trying the next stream…"));
  else if (form_touch())
    snprintf(s, sizeof s, "%s", t);
  else
    snprintf(s, sizeof s, "%s  ·  %s", t,
             P.liveOver  ? T("OK: try again  ·  Back: close")
             : P.canNext ? T("OK: try the next stream  ·  Back: close")
                         : T("Press Back to close"));
  set_status(s);
}
static int stop_blocked_playback(const char *url) {
  if (sb_playback_allows(&P.st) && sb_playback_allows_url(url) && !(P.isP2p && sb_debrid_only()))
    return 0;
  P.resolving = P.dts.conv = P.dts.suspended = 0;
  P.dts.deferUntil = 0;
  p2pTok++;
  p2p_player_closed();
  hls_conv_stop();
  if (mkv) {
    mkv_close(mkv);
    mkv = NULL;
  }
  fail(T("P2P playback is disabled in Debrid only mode"));
  return 1;
}
/* why a stream did not play, in words: what its server answered, the P2P stream's peers, then the TV's own codes
   ("202 Media Not Found; 203 AV Type Not Founded") read with what the stream's text says it is */
static int tv_code(const char *tv, int lo, int hi) {
  for (const char *p = tv; p && *p; p = strstr(p, "; "), p = p ? p + 2 : NULL) {
    int k = atoi(p);
    if (k >= lo && k <= hi)
      return 1;
  }
  return 0;
}
static int redirect_status(int status) {
  return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}
static const char *fail_reason(void) {
  const char *tv = video_error();
  const TvCaps *c = best_caps();
  int http = !P.isP2p && !strncmp(P.url, "http", 4) && P.sizeTok;
  fprintf(stderr, "[player] failure: native %d, probeHTTP=%d, P2P %d probe=%s live=%d hls=%d pictured=%d\n",
          atoi(tv), P.httpSt, P.isP2p, !P.sizeTok ? "skipped" : P.sizeAns ? "answered" : "pending",
          live_channel(), P.isHls, P.pictured);
  if (http && P.httpSt == 0)
    return T("The stream’s server didn’t answer");
  if (http && redirect_status(P.httpSt) && !P.pictured)
    return T("The connection to the stream dropped");
  if (http && P.httpSt == 400)
    return T("The server rejected this request (HTTP 400). Try another source");
  if (http && (P.httpSt == 401 || P.httpSt == 403))
    return T("The stream’s server refused it: check your debrid account");
  if (http && (P.httpSt == 404 || P.httpSt == 410))
    return T("The stream’s server can’t find this file");
  if (http && P.httpSt == 429)
    return T("The stream’s server is busy: try again in a moment");
  if (http && P.httpSt >= 500)
    return T("The stream’s server has a problem");
  if (http && P.httpSt >= 400)
    return T("The stream’s server didn’t send the video");
  if (P.isP2p && (!P.p2pLine[0] || atoi(P.p2pLine) < 2))
    return T("Not enough peers yet");
  if (strstr(tv, "Network") || tv_code(tv, 300, 399))
    return T("The connection to the stream dropped");
  const StreamFormat *fmt = &P.sourceFormat;
  char lab[sizeof P.st.name + sizeof P.st.title + sizeof P.st.filename + sizeof P.st.labelTitle];
  sb_stream_info(&P.st, lab, sizeof lab);
  int hevc = !strcmp(fmt->codec, "HEVC");
  int ten = strcasestr(lab, "10bit") || strcasestr(lab, "10 bit") || strcasestr(lab, "10-bit") || fmt->hdrBase;
  if (c && !strcmp(fmt->codec, "AV1") && !c->av1)
    return T(form_touch() ? "This device can’t play AV1 video" : "This TV can’t play AV1 video");
  if (c && hevc && ten && !c->hdr)
    return T(form_touch() ? "This device can’t play HEVC 10-bit video" : "This TV can’t play HEVC 10-bit video");
  if (c && !strncmp(fmt->hdr, "DV", 2) && !fmt->hdrBase && !c->dv)
    return T(form_touch() ? "This device can’t play Dolby Vision video" : "This TV can’t play Dolby Vision video");
  if (c && !strcmp(fmt->res, "4K") && c->maxRes && c->maxRes < 2160)
    return T(form_touch() ? "This device can’t play 4K video" : "This TV can’t play 4K video");
  if (c && (fmt->hdrBase || !strcmp(fmt->hdr, "HLG")) && !c->hdr)
    return T(form_touch() ? "This device can’t show HDR video" : "This TV can’t show HDR video");
  if (video_audio_unsupported() || (c && ((!strncmp(fmt->audio, "TrueHD", 6) && !c->truehd) ||
                                         (!strncmp(fmt->audio, "DTS", 3) && !c->dts))))
    if (tv_code(tv, 200, 200) || tv_code(tv, 203, 203) || video_audio_unsupported())
      return T(form_touch() ? "This device can’t play this video’s sound (DTS or TrueHD)"
                            : "This TV can’t play this video’s sound (DTS or TrueHD)");
  if (tv_code(tv, 201, 201) || tv_code(tv, 203, 203) || strstr(tv, "Codec"))
    return T(form_touch() ? "The video format isn’t supported by this device"
                          : "The video format isn’t supported by this TV");
  if (tv_code(tv, 202, 202) || P.nlGaveUp)
    return T(form_touch() ? "The device couldn’t open the video" : "The TV couldn’t open the video");
  return T("Playback error");
}

#if SB_WEBOS
static void pl_load_resume(const char *u);
/* The TV's player reads a stream's link itself, with the TV's own connection, clock and certificates. Some links it
   never opens (no error and no picture, the loading ring turns for ever) or refuses at once, where the app's own
   connection reads them: the subtitle reader and the converter already do. Once per stream, before any picture, the
   same moment is loaded through the app's local address, as Tizen does. The TV's codes 200, 201 and 203 say it read the
   link and not the format: another connection does not change that. */
/* a link the TV's player reads itself: not P2P, and not already the app's local address (a stream with its own headers) */
static int native_remote_source(void) {
  return !P.isP2p && strcmp(P.type, "tv") && !strncmp(P.url, "http", 4) && !strstr(P.url, "://127.0.0.1:");
}
static int own_connection_retry(const char *why) {
  if (P.viaApp || P.altTried || P.dts.fellBack || P.pictured || P.isTrailer || P.isHls || P.dts.conv || P.r81.on || !native_remote_source() ||
      tv_code(why, 200, 201) || tv_code(why, 203, 203))
    return 0;
  char u[SB_URL_MAX];
  if (!hproxy_url(P.url, NULL, NULL, u, sizeof u) || !strstr(u, "://127.0.0.1:"))
    return 0;
  P.viaApp = 1;
  fprintf(stderr, "[player] the TV's player did not open the link (%s): once more through the app's own connection\n",
          why && *why ? "load failed" : "no answer");
  /* the place asked and not yet reached, else the last one reached: loaded there the resume's way, so the saved place
     stays guarded (save_progress) until resume_verify sees the TV there */
  double at = P.loadAt > 0 ? P.loadAt : P.lastPos;
  P.loadAt = 0;
  lw_reset(&P.nl);
  if (at > 0) {
    P.startAt = at;
    P.didResume = 0;
    P.live = 0;
    P.liveT0 = 0;
    pl_load_resume(u);
  } else
    pl_load(u);
  return 1;
}
/* A load the TV's player never answers (core/loadwatch.h): no picture, and nothing more buffered for a while. 1 when
   the wait is over and the stream is given up */
static int native_load_watch(VidState vs) {
  /* (a resume load still watched for #81's 702 is watched here too: r81_tick returns before this while it holds one) */
  int channel = live_channel() && !P.isP2p && !strncmp(P.url, "http", 4);
  if (P.failed || !P.started || P.pictured || P.lv.state || P.dts.suspended ||
      (!channel && (!native_remote_source() || P.isHls)) ||
      P.dts.conv || P.dts.deferUntil || P.dts.nativeOrd || P.r81.on || P.isTrailer || P.resolving ||
      paused() || video_pause_intent() ||
      video_live() || (vs != VID_LOADING && vs != VID_BUFFERING && vs != VID_PLAYING)) {
    /* (VID_PLAYING without a picture: the TV's "bufferingEnd" before its first "playing") */
    lw_reset(&P.nl);
    return 0;
  }
  double t = now_(), b = video_buffered_end();
  if (!lw_tick(&P.nl, t, video_load_generation(), b, 0))
    return 0;
  char why[80];
  snprintf(why, sizeof why, "no picture after %.0f s", t - P.nl.t0);
  fprintf(stderr, "[player] the TV's player has shown no picture for %.0f s (%.0f s buffered): %s\n", t - P.nl.t0,
          b > 0 ? b : 0, vs == VID_LOADING ? "still loading" : "buffering");
  if (own_connection_retry(why))
    return 0;
  P.nlGaveUp = 1;
  return 1;
}
#else
static inline int own_connection_retry(const char *why) {
  (void)why;
  return 0;
}
#endif

static const TvMixEntry *mix_current(void) {
  if (!mix.queue.count)
    return NULL;
  const TvMixEntry *entry = &mix.queue.entries[mix.at];
  const TvMixTitle *title = &mix.queue.titles[entry->title];
  return !strcmp(P.type, title->type) && !strcmp(P.id, title->id) && !strcmp(P.vid, entry->video.vid) ? entry : NULL;
}

static const char *next_episode_label(void) {
  return T(mix.queue.count ? "TV Mix · Next episode" : "Next episode");
}

static int mix_owns_progress(void) {
  const TvMixEntry *entry = mix_current();
  return !entry || (mix.scope == store_scope_serial() && mix.queue.titles[entry->title].mode != TVMIX_SHUFFLE);
}

/* ---- library / progress ---- */
/* episodes: a series, or any title whose metadata lists videos and where a video (not the title itself) plays (anime
   and channel addons give their own types: "anime", "tv"...; their ids may be "kitsu:123:5", with no season) */
static int episodic(void) {
  if (!strcmp(P.type, "series"))
    return 1;
  if (!strcmp(P.type, "movie") || !strcmp(P.type, "other") || !P.vid[0] || !strcmp(P.vid, P.id))
    return 0;
  const cJSON *v = P.meta ? js_arr(P.meta, "videos") : NULL;
  return v && (mix_current() || cJSON_GetArraySize(v) > 1);
}
static Item lib_item(void) {
  Item it;
  memset(&it, 0, sizeof it);
  snprintf(it.id, sizeof it.id, "%s", P.id);
  snprintf(it.type, sizeof it.type, "%s", P.type);
  snprintf(it.name, sizeof it.name, "%s", P.name);
  snprintf(it.poster, sizeof it.poster, "%s", P.poster);
  snprintf(it.background, sizeof it.background, "%s", P.bg);
  snprintf(it.logo, sizeof it.logo, "%s", P.logo);
  return it;
}
/* A remembered debrid link that has gone stale often plays a short notice clip ("link expired", 20 to 60 s) instead of
 * the title. A link the addon reports as debrid (behaviorHints.cached, not P2P, not a plain file) of a film or a
 * series that plays for less than SHORT_CLIP_SEC is taken for such a clip when the film's or the episode's own
 * runtime is known and is SHORT_CLIP_MIN_RUNTIME_MIN or more (an episode with none of its own is not given the
 * series'): with no runtime, or a short one, the length played is believed (a real short film, short episodes). A clip
 * is never saved as progress or as "watched", and it does not start the next episode. */
#define SHORT_CLIP_SEC 90
#define SHORT_CLIP_MIN_RUNTIME_MIN 10
static int runtime_of(const cJSON *o) {
  const cJSON *rt = o ? cJSON_GetObjectItemCaseSensitive(o, "runtime") : NULL;
  char b[64] = "";
  if (cJSON_IsString(rt) && rt->valuestring)
    snprintf(b, sizeof b, "%s", rt->valuestring);
  else if (cJSON_IsNumber(rt) && rt->valuedouble > 0 && rt->valuedouble < 100000)
    snprintf(b, sizeof b, "%d min", (int)rt->valuedouble);
  return sb_runtime_min(b);
}
static int meta_runtime_min(void) {
  if (!P.meta)
    return 0;
  if (!episodic())
    return runtime_of(P.meta);
  const cJSON *v = P.vid[0] ? js_arr(P.meta, "videos") : NULL, *e;
  cJSON_ArrayForEach(e, v)
    if (!strcmp(js_str(e, "id", ""), P.vid))
      return runtime_of(e);
  return 0;
} /* (0: the runtime is not known; an episode with none of its own is not given the series') */
static int debrid_link(void) {
  return !P.st.p2p && P.st.debridVerified && !strncmp(P.st.url, "http", 4);
}
static int short_clip(void) {
  double d = dur();
  if (!(d > 0 && d < SHORT_CLIP_SEC) || P.isTrailer)
    return 0;
  if (strcmp(P.type, "movie") && strcmp(P.type, "series"))
    return 0; /* channels, trailers and the like can be that short */
  return debrid_link() && meta_runtime_min() >= SHORT_CLIP_MIN_RUNTIME_MIN;
}
static int short_clip_undecided(void) {
  double d = dur();
  if (!(d > 0 && d < SHORT_CLIP_SEC) || P.isTrailer || P.meta)
    return 0;
  if (strcmp(P.type, "movie") && strcmp(P.type, "series"))
    return 0;
  return debrid_link(); /* (a short debrid play whose runtime has not arrived: it may be a notice clip) */
}
static int clip_suspect(void) {
  return short_clip() || short_clip_undecided();
}
/* A known duration during loading does not mean the clock has reached the saved place. */
static int resume_pending(void) {
  return !P.didResume || P.loadAt > 0;
}
static void save_progress(int push) {
  double d = dur();
  if (!mix_owns_progress()) {
    P.lastSave = now_();
    return;
  }
  if (P.dts.suspended || !P.id[0] || P.isTrailer || !strcmp(P.type, "tv") || !isfinite(d) || d <= 0 ||
      getenv("SB_PLAY_NOSAVE"))
    return; /* (SB_PLAY_NOSAVE: development plays leave the library alone) */
  if (resume_pending())
    return; /* the place asked isn't confirmed yet: the saved one stays */
  if (clip_suspect()) {
    P.lastSave = now_();
    return;
  }
  if (!r81_place_sure())
    return; /* (#81: a seek is a reload; until the new stream's clock reports, the saved place stays) */
  double at = P.r81.on ? video_reported_time() : video_time();
  if (!isfinite(at) || at < 0)
    return; /* (buffering: no clock this moment) */
  Item it = lib_item();
  int season = -1, episode = -1;
  if (acct_is_nuvio() && episodic()) {
    const cJSON *video;
    cJSON_ArrayForEach(video, js_arr(P.meta, "videos"))
      if (!strcmp(js_str(video, "id", ""), P.vid)) {
        season = (int)js_num(video, "season", -1);
        episode = (int)js_num(video, "episode", -1);
        break;
      }
  }
  lib_set_progress(P.id, &it, P.vid, at * 1000, d * 1000, push, season, episode);
  P.lastSave = now_();
}
static void mark_watched(void) {
  if (!mix_owns_progress() || P.isTrailer || P.marked || !strcmp(P.type, "tv") || getenv("SB_PLAY_NOSAVE") ||
      clip_suspect())
    return;
  if (mix_current() && !P.videos)
    return; /* Wait for the real episode list before recording a watched entry. */
  P.marked = 1;
  Item it = lib_item();
  cJSON *l = lib_get(P.id);
  if (!l)
    l = lib_new_item(&it);
  if (episodic() && P.videos) {
    const char *ids[1] = { P.vid };
    lib_set_eps_watched(l, P.videos, ids, 1, 1);
  } else
    lib_set_movie_watched(l, 1);
}
static char resumeMsg[80];
/* The second this film begins at: the one rule behind both ways of getting there (pl_load_resume asks for it with the
   load, try_resume jumps to it at the first picture), so they cannot disagree. 0: from the start. *fromLib is 1 when
   the library's saved place gives it (and the toast says so), 0 when the caller named it (P.startAt: another source,
   the same moment). A negative P.startAt is "Watch from the beginning". A saved place counts when it is of this very
   video (series: this episode), past 5 s and not over (lib_resume_at, sb_place_done). Either way a place
   that is not a number or is over a week is no place: from the start. */
static int resume_sane(double sec) {
  return isfinite(sec) && sec > 0 && sec <= 7 * 86400.0;
}
static double resume_sec(int *fromLib) {
  *fromLib = 0;
  if (live_channel() || P.isTrailer || P.startAt < 0)
    return 0;
  if (P.startAt != 0)
    return resume_sane(P.startAt) ? P.startAt : 0;
  double at, length;
  if (!lib_resume_at(P.id, P.vid, &at, &length)) /* the rule the Play button's words follow */
    return 0;
  *fromLib = 1;
  return at / 1000;
}
/* said as the picture comes up, not while it loads behind the art */
static void resume_say(double sec) {
  char ft[32];
  fmt_time(sec, ft, sizeof ft);
  snprintf(resumeMsg, sizeof resumeMsg, "%s%s", T("Resuming from "), ft);
}
static void verify_target(double sec) {
  P.loadAt = sec;
  P.loadAtSeen = P.loadAtNext = 0;
  P.loadAtTries = 0;
}
static void try_resume(void) {
  if (P.didResume || P.isTrailer)
    return;
  double d = dur();
  if (debrid_link() && (!isfinite(d) || d <= 0 || (d < SHORT_CLIP_SEC && !P.meta)) && now_() - P.liveT0 < 10)
    return; /* (the clip check can't decide yet: tried again on the next frame) */
  P.didResume = 1;
  if (short_clip())
    return; /* a stale link's notice clip: no place of the title's is sought in it */
  int fromLib;
  double sec = resume_sec(&fromLib);
  if (sec <= 0 || (d > 0 && sec >= d))
    return; /* (the place is of a longer cut: this file has no such second, and plays from its start) */
  video_seek(sec);
  if (SB_WEBOS) {
    verify_target(sec);
    P.loadAtNext = now_() + 5;
  }
  if (fromLib)
    resume_say(sec);
}
/* The film's first load. The saved place goes with the load when the platform can begin there: one seek less before
   the first picture (loading at 0, buffering, then a flush and a new request at the place took 1.5 to 4 s on a slow
   source, more on webOS, whose seeks wait out a pause between key presses). Then try_resume has nothing left to do
   (didResume), and loadAt keeps the place asked until the platform's first position report says it began there
   (resume_verify). A platform that can't begin at a place has loaded from 0 (video_load_at loads either way), and
   try_resume jumps at the first picture as before. Only for loads that carry no position of their own: the
   conversion's, the reloads after an audio change or an error call pl_load / pl_load_timed and keep their jump. */
static void pl_load_resume(const char *u) {
  if (stop_blocked_playback(u))
    return;
#if SB_WEBOS && SB_STARFISH
  const StreamFormat *f = &P.sourceFormat;
  if (!P.isTrailer && !P.isP2p && !P.isHls && !P.viaApp && !P.dts.fellBack && !P.diagHeaderProxy &&
      !P.altTried && !P.dts.conv && !P.pictured && strcmp(P.type, "tv") && !strcmp(u, P.url) &&
      !f->dvProfile && !f->dv7Hint && !f->hdrBase && !f->hi10 && (!*f->hdr || !strcmp(f->hdr, "SDR")) &&
      !strcasestr(f->audio, "atmos") && !strcasestr(f->companion, "atmos"))
    video_starfish_candidate();
#endif
  int fromLib = 0;
  double sec = P.didResume ? 0 : resume_sec(&fromLib);
  if (sec <= 0) {
    pl_load(u);
    return;
  }
  pl_buffer();
  if (!video_load_at(u, sec))
    return;
  if (SB_WEBOS && !P.dts.fellBack && !P.isP2p && file_source() && !strncmp(u, "http", 4) &&
      (!strcmp(u, P.url) || P.viaApp)) {
    P.r81.armed = 1;
    P.r81.holding = 0;
    P.r81.gen = video_load_generation();
    P.r81.target = sec;
    P.r81.t0 = now_();
  }
  P.didResume = 1;
  verify_target(sec);
  fprintf(stderr, "[player] loading at %.0f s: the resume place goes with the load\n", sec);
  if (fromLib)
    resume_say(sec);
}
/* The place asked for is past the end of this file (it was saved in a longer cut): the TV shows nothing or calls the
   film over, which would mark it watched and go on to the next. The same file from its start instead, once. */
static int resume_past_end(void) {
  if (P.loadAt <= 0 || P.pastEnd || P.dts.conv || P.r81.on || P.isHls || !file_source())
    return 0;
  char own[SB_URL_MAX];
  const char *u = P.altTried ? P.alt : P.url;
  if (P.viaApp && !P.altTried && hproxy_url(P.url, NULL, NULL, own, sizeof own))
    u = own;
  fprintf(stderr, "[player] the saved place is past this file's end: from its start\n");
  P.pastEnd = 1;
  P.startAt = -1;
  P.didResume = 1;
  P.loadAt = P.liveT0 = P.steadyAt = 0;
  P.live = 0;
  resumeMsg[0] = 0;
  r81_retire();
  pl_load(u);
  return 1;
}
/* The platform was asked to begin at P.loadAt: some TVs take the request and begin at 0 all the same. Its first
   position report says: before the place by more than a keyframe's worth (30 s, or half the place when that is less,
   so a 20 s place begun at 0 is caught), the jump as before, late (what try_resume would have done), checked again
   5 s later and jumped once more if the TV still is not there. A platform with no clock gets 10 s.
   Return 1 on a confirmed refusal, keeping the target for another source. A manual seek drops this check. */
static int resume_verify(void) {
  if (P.loadAt <= 0 || !video_live())
    return 0;
  double dur = video_duration();
  if (!video_start_dropped() && dur > 0 && P.loadAt >= dur && resume_past_end())
    return 0;
  if (video_start_dropped() || (dur > 0 && P.loadAt >= dur)) {
    P.loadAt = 0;
    resumeMsg[0] = 0;
    r81_retire();
    return 0;
  }
  if (!P.loadAtSeen)
    P.loadAtSeen = now_();
  if (now_() < P.loadAtNext || video_settling() || P.dts.nativeOrd)
    return 0;
  double rep = video_reported_time();
  if (rep < 0 && (now_() - P.loadAtSeen < 10 || (P.loadAtTries && now_() < P.loadAtNext + 5)))
    return 0;
  double at = P.loadAt;
  if (rep < at - fmin(30, at / 2) && (rep >= 0 || P.loadAtTries)) {
    if (P.loadAtTries >= 2) {
      resumeMsg[0] = 0;
      r81_retire();
      return 1;
    }
    P.loadAtTries++;
    P.loadAtNext = now_() + 5;
    fprintf(stderr, "[player] the TV began at %.0f s, not %.0f s: the jump, late\n", rep, at);
    video_seek(at);
    return 0;
  }
  double reached = rep >= 0 ? rep : at;
  if (P.lastPos < reached)
    P.lastPos = reached;
  P.loadAt = 0;
  r81_retire(); /* (#81: it began where asked) */
  return 0;
}
static void resume_drop(void) {
  P.loadAt = 0;
  if (P.r81.holding)
    P.r81.release = 1; /* (#81: the viewer moved on: no switch at the old place) */
  r81_retire(); /* (#81: the viewer's seek: a 702 now is not the resume's) */
}
static void say_resume(void) {
  if (!resumeMsg[0])
    return;
  toast(resumeMsg, 2500, NULL);
  resumeMsg[0] = 0;
}

/* ---- subtitles ---- */
static const char *want_sub(void) {
  return store_get("subsLang", "eng");
}
/* Settings > Subtitles > "Subtitles shown": All lists every language; "My languages" lists the languages this viewer
   reads: the subtitle language, the audio language (when it is picked by itself) and the app's own. A track with no
   language is always listed, and so is the one that is playing (tray_data keeps its row). With none of the three set,
   everything is listed rather than nothing */
static int sub_lang_shown(const char *lang) {
  if (!lang || !*lang)
    return 1;
  const char *mode = store_get("subsShown", "all");
  if (!strcmp(mode, "custom")) {
    const cJSON *list = store_node("subsShownLanguages"), *entry;
    int any = 0;
    cJSON_ArrayForEach(entry, (cJSON_IsArray(list) ? list : NULL)) {
      if (!cJSON_IsString(entry) || !*entry->valuestring)
        continue;
      any = 1;
      if (subs_lang_match(lang, entry->valuestring))
        return 1;
    }
    return !any;
  }
  if (strcmp(mode, "mine"))
    return 1;
  const char *mine[3] = { want_sub(),
                          !strcmp(store_get("enableDefaultAudioTrack", "true"), "true")
                              ? store_get("defaultAudioTrack", "")
                              : "",
                          i18n_lang() };
  int any = 0;
  for (int i = 0; i < 3; i++) {
    if (!mine[i] || !*mine[i])
      continue;
    any = 1;
    if (subs_lang_match(lang, mine[i]))
      return 1;
  }
  return !any;
}
static int size_idx(void) {
  return subsize_id(store_get("subtitleSize", "2"));
}
#define SUB_SIZES SUBSIZE_PCT
static int pos_idx(void) {
  return subpos_id(store_get("subsPos", "0"));
}
/* the picture's rectangle on the screen, as apply_aspect last placed it */
static void pic_rect(float *px, float *py, float *pw, float *ph) {
  int set = P.picture.w > 0 && P.picture.h > 0;
  *px = set ? P.picture.x : 0;
  *py = set ? P.picture.y : 0;
  *pw = set ? P.picture.w : SB_W;
  *ph = set ? P.picture.h : SB_H;
}
/* where the lines rest: 8 % above the foot of the screen, moved by the viewer's choice (Settings > Subtitles) as a
   share of the picture's height */
static float sub_rest(void) {
  float px, py, pw, ph;
  pic_rect(&px, &py, &pw, &ph);
  return SB_H * 0.08f + ph * SUBPOS_PCT[pos_idx()] / 100.0f;
}
/* (the same choices as Settings > Subtitles; silver, grey and soft yellow for dark rooms and OLED screens) */
static const char *SUB_COLORS[] = { "#ffffff", "#d0d0d0", "#a0a0a0", "#f0e2a8", "#ffe600", "#00e5ff" };
#define NSUBCOL ((int)(sizeof SUB_COLORS / sizeof *SUB_COLORS))
static const int SUB_OPS[] = { 100, 90, 80, 70, 60, 50 };
#define NSUBOP ((int)(sizeof SUB_OPS / sizeof *SUB_OPS))
static GfxLayer subLayer; /* (the lines below full opacity: sub_layer_begin) */
static const char *hdr_sub_opacity(void) {
#if SB_WEBOS
  const char *value = store_get("subsHdrOpacity", "sdr");
  char hdr[32];
  if (strcmp(value, "sdr") && !P.isTrailer && video_hdr(hdr, sizeof hdr) &&
      (strcasestr(hdr, "hdr") || strcasestr(hdr, "hlg") || strcasestr(hdr, "dolby")))
    return value;
#endif
  return NULL;
}
static int op_idx(void) {
  const char *hdr = hdr_sub_opacity();
  int v = atoi(hdr ? hdr : store_get("subsOpacity", "100"));
  for (int i = 0; i < NSUBOP; i++)
    if (SUB_OPS[i] == v)
      return i;
  return 0;
}
static int bg_idx(void) { /* the background's darkness in tenths (core/subedge.h) */
  return subbg_id(store_get("subsBgStyle", "0"));
}
static int color_idx(void) {
  const char *v = store_get("subsColor", "#ffffff");
  for (int i = 0; i < NSUBCOL; i++)
    if (!strcasecmp(SUB_COLORS[i], v))
      return i;
  return -1;
}
static uint32_t hexcol(const char *h) {
  return 0xff000000u | (unsigned)strtoul(h + 1, NULL, 16);
}
static void refresh_tray(int kind) {
  if (P.tray.kind == kind)
    render_tray(0);
}
static void sync_stop(int keepTimes);
static int sync_carry(Cue *cues, int n);
static void sync_auto_follow(unsigned was);
static void sync_restart(int was);
static int sync_running(void);
static unsigned cueTimesGen; /* bumped when the lines' times change in place (Auto-sync): their index is made again */
/* The chosen subtitle's progress. A token per choice (an answer for an earlier choice is dropped); while its lines
   load, the tray shows a spinner on it; a file that cannot be read says so. Each choice and its first line on screen
   go to the log ([subs]), so the TV's log tells what happened. */
static struct {
  unsigned tok;
  double at, checkAt, askAt;
  int wait, tv, mkv, pgs, failed, shown, retry, ready, pendingEnc;
} SL;
enum { EMB_PGS = 3 };
static int embKind[EMB_MAX], embSdh[EMB_MAX]; /* 1 plain text, 2 SubStation, 3 PGS, 0 TV */
static int emb_pgs(int n) {
  for (int i = 0; i < P.nEmb; ++i)
    if (P.emb[i].idx == n)
      return embKind[i] == EMB_PGS;
  return 0;
}
static void subtitle_flags(char *out, size_t cap, int flags) {
  if (!flags)
    return;
  size_t n = strlen(out);
  snprintf(out + n, cap - n, "%s%s%s%s", n ? " · " : "",
           flags & TRACK_FORCED ? T("Forced") : "", flags == (TRACK_FORCED | TRACK_SDH) ? " · " : "",
           flags & TRACK_SDH ? T("SDH") : "");
}
static int emb_flags(int i) {
  const VidTrack *t = &P.emb[i];
  return track_subtitle_flags(t->name) | (t->forced ? TRACK_FORCED : 0) | (embSdh[i] ? TRACK_SDH : 0);
}
static int emb_pref_flags(int i) {
  return emb_flags(i) | (strcasestr(P.emb[i].name, "commentary") ? SERIES_SUB_COMMENTARY : 0);
}
static int ext_pref_flags(const SubEntry *e) {
  return track_subtitle_flags(e->label) | track_subtitle_flags(e->rel) |
         (strcasestr(e->label, "commentary") || strcasestr(e->rel, "commentary") ? SERIES_SUB_COMMENTARY : 0);
}
static int ext_pref_kind(int list, const SubEntry *e) {
  return list == 1 ? SERIES_SUB_BUILTIN : e->from == SUB_STREAM ? SERIES_SUB_STREAM : SERIES_SUB_ADDON;
}
static void emb_language(int i, char *out, size_t cap) {
  const VidTrack *t = &P.emb[i];
  const char *ln = lang_name(t->lang);
  if (*ln)
    snprintf(out, cap, "%s", ln);
  else if (*t->lang && strcmp(t->lang, "und"))
    snprintf(out, cap, "%s", t->lang);
  else if (*t->name && strcmp(t->name, "#"))
    snprintf(out, cap, "%s", t->name);
  else
    snprintf(out, cap, "%s %d", T("Track"), i + 1);
}
static void emb_label(int i, char *out, size_t cap) {
  emb_language(i, out, cap);
  if (embKind[i] == EMB_PGS)
    snprintf(out + strlen(out), cap - strlen(out), " · PGS");
  subtitle_flags(out, cap, emb_flags(i));
}
/* The second track belongs to this playback only. It never participates in automatic
   choices, series preferences, the TV decoder or the primary track's sync job. */
static struct {
  unsigned token;
  int embedded, list, wait, n;
  double checkAt;
  char url[1024], addon[128], lang[24];
  Cue *cues;
} secondSub = { .embedded = -1 };
static void dialogue_close(void);
static void dialogue_search(void);
/* The viewer's newer choice while its lines are on their way: [0] the subtitles, [1] the second track. What works
   stays on screen, and stays the current one, until the newer one has lines; when it fails nothing has changed. */
static struct {
  unsigned tok; /* 0: none */
  int list, emb, retried; /* a downloaded file of list 1 or 2, else emb: a track in the file */
  double at, askAt, checkAt;
  SubEntry e;
} subNext[2] = { { .emb = -1 }, { .emb = -1 } };
/* The reader follows two tracks: one being looked for comes first, then what is on. It reads pictures (PGS) in its
   first place only, and one such track at a time. */
static void sub_reader_select(void) {
  int primary = SL.mkv && !strncmp(P.curSub, "emb:", 4) ? atoi(P.curSub + 4) : -1;
  int want[] = { subNext[0].emb, primary, subNext[1].emb, secondSub.embedded }, a = -1, b = -1;
  for (int i = 0; i < 4; i++)
    if (want[i] < 0 || want[i] == a)
      continue;
    else if (a < 0)
      a = want[i];
    else if (b < 0 && !(emb_pgs(a) && emb_pgs(want[i])))
      b = want[i];
  if (mkv)
    mkv_select_pair(mkv, b >= 0 && emb_pgs(b) ? b : a, b >= 0 && emb_pgs(b) ? a : b);
}
static void sub_next_drop(int second) {
  int emb = subNext[second].emb;
  memset(&subNext[second], 0, sizeof subNext[second]);
  subNext[second].emb = -1;
  if (emb >= 0)
    sub_reader_select();
}
static int sub_next_is(int second, int list, const SubEntry *e) {
  return subNext[second].tok && subNext[second].list == list && !strcmp(subNext[second].e.url, e->url) &&
         !strcmp(subNext[second].e.addon, e->addon) && !strcmp(subNext[second].e.lang, e->lang);
}
/* the server may well answer a moment later (none at all, busy, or broken for now); a missing file will not */
static int sub_hiccup(int status) {
  return status <= 0 || status == 408 || status == 429 || status >= 500;
}
static void on_sub_next(int status, Cue *cues, int n, void *ud);
static void sub_next(int second, int list, const SubEntry *e, int emb) {
  static unsigned tok;
  sub_next_drop(second);
  if (!++tok)
    tok = 1;
  subNext[second].tok = tok;
  subNext[second].at = now_();
  subNext[second].list = list;
  if (e)
    subNext[second].e = *e;
  subNext[second].emb = emb;
  fprintf(stderr, "[subs] %s track asked for: %s\n", second ? "second" : "another", e ? "external" : "in the file");
  if (e)
    subs_load(e->url, on_sub_next, (void *)(uintptr_t)tok);
  else
    sub_reader_select();
}
static void second_clear(void) {
  unsigned token = secondSub.token + 1;
  subs_free(secondSub.cues, secondSub.n);
  memset(&secondSub, 0, sizeof secondSub);
  secondSub.token = token;
  secondSub.embedded = -1;
}
/* it goes off with the subtitles, or by itself: one on its way is not wanted either */
static void second_off(void) {
  sub_next_drop(1);
  second_clear();
}
static int primary_is(int embedded, const char *url) {
  return embedded >= 0 ? !strncmp(P.curSub, "emb:", 4) && embedded == atoi(P.curSub + 4)
                       : !strncmp(P.curSub, "ext:", 4) && !strcmp(P.curSub + 4, url);
}
/* the second track asked for has lines */
static void second_on(Cue *cues, int n) {
  int embedded = subNext[1].emb, list = subNext[1].list;
  SubEntry e = subNext[1].e;
  sub_next_drop(1);
  if (primary_is(embedded, e.url)) { /* it became the first one meanwhile */
    subs_free(cues, n);
    return;
  }
  second_clear();
  secondSub.embedded = embedded;
  if (embedded < 0) {
    secondSub.list = list;
    snprintf(secondSub.url, sizeof secondSub.url, "%s", e.url);
    snprintf(secondSub.lang, sizeof secondSub.lang, "%s", e.lang);
    snprintf(secondSub.addon, sizeof secondSub.addon, "%s", e.addon);
    secondSub.cues = cues;
    secondSub.n = n;
  }
  sub_reader_select();
}
static void second_choose(int embedded, int list, const SubEntry *e) {
  P.replayUntil = 0;
  if (embedded >= 0 || e) {
    if (!strcmp(P.curSub, "off")) {
      toast(T("Choose primary subtitles first"), 3000, NULL);
      return;
    }
    if (primary_is(embedded, e ? e->url : "")) {
      toast(T("Already selected"), 3000, NULL);
      return;
    }
    if (embedded >= 0 && (!mkv || !P.mkvTracksOk || emb_pgs(embedded))) {
      toast(T("This subtitle can’t be shown here"), 3000, NULL);
      return;
    }
  }
  if (embedded < 0 && !e) {
    second_off();
    sub_reader_select();
  } else
    sub_next(1, list, e, embedded);
  refresh_tray(4);
}
static int second_row(int list, const SubEntry *entries, int n) {
  if (secondSub.list == list)
    for (int i = 0; i < n; i++)
      if (!strcmp(entries[i].url, secondSub.url) && !strcmp(entries[i].addon, secondSub.addon) &&
          !strcmp(entries[i].lang, secondSub.lang))
        return i;
  return -1;
}
static void second_check(void) {
  if (secondSub.embedded < 0 || now_() < secondSub.checkAt)
    return;
  secondSub.checkAt = now_() + .5;
  int status = mkv_track_status(mkv, secondSub.embedded, video_time() - P.subDelay);
  if (status < 0 && (!mkv || mkv_state(mkv) != MKV_CACHED ||
                     !mkv_lines_in(mkv, secondSub.embedded, -1e6, 1e6, NULL, 0, NULL, 0))) {
    second_clear();
    sub_reader_select();
    refresh_tray(4);
    toast(T("Subtitle extraction failed"), 3000, NULL);
  } else if (secondSub.wait != (status == 0)) {
    secondSub.wait = status == 0;
    refresh_tray(4);
  }
}
static void sub_begin(void) {
#if SB_WEBOS
  pgssubs_clear();
#endif
  SL.pgs = 0;
  P.replayUntil = 0; /* A newer track selection always wins over temporary replay captions. */
  cueTimesGen++;
  SL.tok++;
  SL.at = now_();
  SL.checkAt = SL.askAt = 0;
  SL.wait = 1;
  SL.tv = SL.mkv = SL.failed = SL.shown = SL.retry = SL.ready = SL.pendingEnc = 0;
}
/* Only failed automatic loads need storage. Their URLs survive cumulative list replacements. */
typedef struct FailedSub {
  struct FailedSub *next;
  char url[];
} FailedSub;
static FailedSub *failedSubs;
static void sub_reset(void) {
#if SB_WEBOS
  pgssubs_clear();
#endif
  sub_next_drop(0);
  second_off();
  dialogue_close();
  while (failedSubs) {
    FailedSub *next = failedSubs->next;
    free(failedSubs);
    failedSubs = next;
  }
  unsigned t = SL.tok + 1;
  memset(&SL, 0, sizeof SL);
  SL.tok = t;
  P.subEnc = SUBS_CS_1252;
  memset(embKind, 0, sizeof embKind);
}
static int tv_has_text(int n) {
  VidTrack t[EMB_MAX];
  int k = video_text_tracks(t, EMB_MAX);
  for (int i = 0; i < k; i++)
    if (t[i].idx == n)
      return 1;
  return 0;
}
static void clear_captions(void) {
  sub_next_drop(0);
  second_off();
  P.subMode = SUB_MANUAL;
  sync_stop(0);
  snprintf(P.curSub, sizeof P.curSub, "off");
  subs_free(P.cues, P.ncues);
  P.cues = NULL;
  P.ncues = 0;
  sub_begin();
  SL.wait = 0;
  video_select_text(-1);
  if (mkv)
    mkv_select(mkv, -1);
  fprintf(stderr, "[subs] off\n");
}
static void subs_off(void) {
  seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_OFF, NULL, 0, NULL);
  clear_captions();
  refresh_tray(4);
}
static void auto_sub(void);
#define SUB_AGAIN_S 1.0
static void on_sub_cues(int status_, Cue *cues, int n, void *ud) {
  if (!P.open || (unsigned)(uintptr_t)ud != SL.tok || strncmp(P.curSub, "ext:", 4)) {
    subs_free(cues, n);
    return;
  } /* another choice since */
  if (n > 0) {
    int was = 0; /* a sync check under way on the old lines: made again on the new ones */
    if (SL.pendingEnc) { /* the same file in another code page: an Auto-sync's times carry over */
      was = sync_running();
      sync_stop(sync_carry(cues, n));
      P.subEnc = SL.pendingEnc;
      SL.pendingEnc = 0;
    }
    subs_free(P.cues, P.ncues);
    P.cues = cues;
    P.ncues = n;
    SL.wait = 0;
    sync_restart(was);
    fprintf(stderr, "[subs] external: %d lines read in %.1f s\n", n, now_() - SL.at);
    refresh_tray(4);
    return;
  }
  subs_free(cues, n);
  if (sub_hiccup(status_) && P.subMode == SUB_MANUAL && !SL.retry) {
    SL.retry = 1;
    SL.askAt = now_() + SUB_AGAIN_S;
    fprintf(stderr, "[subs] external: no file yet (HTTP %d), asking once more\n", status_);
    return;
  } /* one network hiccup */
  if (SL.pendingEnc) {
    SL.pendingEnc = SL.wait = 0;
    fprintf(stderr, "[subs] external: re-read failed (HTTP %d), keeping the current lines\n", status_);
    toast(T("Couldn’t load these subtitles"), 3000, NULL);
    refresh_tray(4);
    return;
  }
  fprintf(stderr, "[subs] external: failed (HTTP %d, %s)\n", status_,
          status_ >= 200 && status_ < 300 ? "nothing readable in it" : "no file");
  if (P.subMode == SUB_AUTO_PICKED) {
    const char *url = P.curSub + 4;
    FailedSub *bad = malloc(sizeof *bad + strlen(url) + 1);
    if (bad) {
      strcpy(bad->url,url);
      bad->next = failedSubs;
      failedSubs = bad;
      P.subMode = SUB_SEARCH;
      fprintf(stderr, "[subs] auto: provider failed, trying next\n");
    }
  } else
    toast(T("Couldn’t load these subtitles"), 3000, NULL);
  snprintf(P.curSub, sizeof P.curSub, "off");
  second_off();
  sub_reader_select();
  SL.wait = 0;
  if (P.subMode == SUB_SEARCH)
    auto_sub();
  refresh_tray(4); /* the tray tells the truth: nothing is on */
}
/* a downloaded subtitle is known by the list it came from and its identity there (the same file can be in both lists,
   or twice in one from two addons): only that row is ticked, whatever the lists become after */
static int sub_is(int list, const SubEntry *e) {
  return list && P.pick.list == list && !strncmp(P.curSub, "ext:", 4) && !strcmp(e->url, P.curSub + 4) &&
         !strcmp(e->addon, P.pick.addon) && !strcmp(e->lang, P.pick.lang);
}
static int sub_row(int list, const SubEntry *l, int n) {
  for (int i = 0; i < n; i++)
    if (sub_is(list, &l[i]))
      return i;
  return -1;
}
/* the one on has lines to show (or the TV draws it): a newer choice waits its turn */
static int sub_showing(void) {
  if (!strcmp(P.curSub, "off") || P.isTrailer)
    return 0;
  return !strncmp(P.curSub, "ext:", 4) ? P.ncues > 0 : SL.tv || (SL.mkv && SL.ready && !SL.failed);
}
/* a downloaded subtitle becomes the current one, with its lines or before they are here */
static void ext_sub_on(int list, const SubEntry *e, int automatic, Cue *cues, int n) {
  if (!automatic)
    seriesprefs_sub(&P.seriesPrefs, ext_pref_kind(list, e), e->lang, ext_pref_flags(e), e->addon);
  P.subMode = automatic ? SUB_AUTO_PICKED : SUB_MANUAL;
  sync_stop(0);
  snprintf(P.curSub, sizeof P.curSub, "ext:%s", e->url);
  P.subEnc = SUBS_CS_1252;
  P.pick.list = list;
  snprintf(P.pick.addon, sizeof P.pick.addon, "%s", e->addon);
  snprintf(P.pick.lang, sizeof P.pick.lang, "%s", e->lang);
  subs_free(P.cues, P.ncues);
  P.cues = cues;
  P.ncues = n;
  video_select_text(-1);
  if (secondSub.list && !strcmp(e->url, secondSub.url))
    second_clear();
  sub_begin();
  SL.wait = !cues;
  sub_reader_select();
}
static void set_ext_sub(int list, const SubEntry *e, int automatic) {
  if (!automatic && sub_showing()) {
    if (sub_next_is(0, list, e))
      return; /* (it is on its way) */
    P.subMode = SUB_MANUAL; /* nothing is picked by itself any more */
    P.replayUntil = 0;
    if (subNext[0].tok && sub_is(list, e)) { /* back to the one that is on */
      sub_next_drop(0);
      seriesprefs_sub(&P.seriesPrefs, ext_pref_kind(list, e), e->lang, ext_pref_flags(e), e->addon);
    } else
      sub_next(0, list, e, -1);
    refresh_tray(4);
    return;
  }
  sub_next_drop(0);
  ext_sub_on(list, e, automatic, NULL, 0);
  fprintf(stderr, "[subs] chose external track\n");
  subs_load_as(e->url, P.subEnc, on_sub_cues, (void *)(uintptr_t)SL.tok);
  refresh_tray(4);
}
static void sub_next_failed(int second, const char *why) {
  fprintf(stderr, "[subs] %s track: %s, nothing changes\n", second ? "second" : "other", why);
  sub_next_drop(second);
  toast(T("Couldn’t load these subtitles"), 3000, NULL);
  refresh_tray(4);
}
static void on_sub_next(int status, Cue *cues, int n, void *ud) {
  int second = subNext[1].tok == (unsigned)(uintptr_t)ud;
  if (!P.open || P.closing || !(second || subNext[0].tok == (unsigned)(uintptr_t)ud)) {
    subs_free(cues, n);
    return;
  } /* another choice since */
  if (n <= 0) {
    subs_free(cues, n);
    if (subNext[second].retried || !sub_hiccup(status))
      sub_next_failed(second, status >= 200 && status < 300 ? "nothing readable in it" : "no file");
    else {
      subNext[second].retried = 1;
      subNext[second].askAt = now_() + SUB_AGAIN_S;
      fprintf(stderr, "[subs] %s track: no file yet (HTTP %d), asking once more\n", second ? "second" : "other", status);
    }
    return;
  }
  fprintf(stderr, "[subs] %s track: %d lines read in %.1f s\n", second ? "second" : "other", n,
          now_() - subNext[second].at);
  if (second)
    second_on(cues, n);
  else {
    int list = subNext[0].list;
    SubEntry e = subNext[0].e;
    sub_next_drop(0);
    ext_sub_on(list, &e, 0, cues, n);
  }
  refresh_tray(4);
}
static int enc_page(int enc) {
  return enc == SUBS_CS_1250 ? 1250 : enc == SUBS_CS_1251 ? 1251 : 1252;
}
/* the viewer's choice of code page for the external subtitle on (Windows-1252, 1250 for Central European, 1251 for
   Cyrillic): the file is read again that way */
static void set_sub_enc(int enc) {
  if (strncmp(P.curSub, "ext:", 4) || P.isTrailer || SL.wait)
    return;
  unsigned was = SL.tok;
  sub_begin();
  sync_auto_follow(was);
  SL.pendingEnc = enc;
  fprintf(stderr, "[subs] external read as Windows-%d\n", enc_page(enc));
  subs_load_as(P.curSub + 4, enc, on_sub_cues, (void *)(uintptr_t)SL.tok);
  refresh_tray(4);
}
static void set_emb_sub(int n, int mode) {
  if (secondSub.embedded == n)
    second_clear();
  P.subMode = mode;
  sync_stop(0);
  snprintf(P.curSub, sizeof P.curSub, "emb:%d", n);
  subs_free(P.cues, P.ncues);
  P.cues = NULL;
  P.ncues = 0;
  sub_begin();
  if (P.mkvTracksOk && mkv) {
    SL.mkv = 1;
    SL.pgs = emb_pgs(n);
    video_select_text(-1);
    sub_reader_select();
    fprintf(stderr, "[subs] chose embedded #%d: read from the file\n", n);
  } /* shown once its lines are read */
  else {
    SL.wait = 0;
    SL.tv = 1;
    video_select_text(n);
    fprintf(stderr, "[subs] chose embedded #%d: drawn by the TV\n", n);
  }
  refresh_tray(4);
}
/* Only the tray and remote make a new choice. Decoder recovery can reopen a manual track. */
static void choose_emb_sub(int n) {
  for (int i = 0; i < P.nEmb; i++)
    if (P.emb[i].idx == n) {
      int other = strncmp(P.curSub, "emb:", 4) || atoi(P.curSub + 4) != n;
      if (other && subNext[0].tok && subNext[0].emb == n)
        return; /* (it is on its way) */
      if (other && P.mkvTracksOk && mkv && sub_showing() && mkv_track_status(mkv, n, video_time() - P.subDelay) <= 0) {
        P.subMode = SUB_MANUAL;
        P.replayUntil = 0;
        sub_next(0, 0, NULL, n);
        refresh_tray(4);
        return;
      }
      sub_next_drop(0);
      seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_EMBEDDED, P.emb[i].lang, emb_pref_flags(i), NULL);
      set_emb_sub(n, SUB_MANUAL);
      return;
    }
}
/* the reader's progress for the chosen embedded track, a few times a second: ready (the TV lets go if it was drawing
   meanwhile), still reading (a plain text track goes to the TV after 6 s, when the TV lists it), or given up (the TV
   draws it when it can, else the viewer is told) */
static void sub_next_check(void) {
  if (SL.askAt && now_() >= SL.askAt) {
    SL.askAt = 0;
    subs_load_as(P.curSub + 4, SL.pendingEnc ? SL.pendingEnc : P.subEnc, on_sub_cues, (void *)(uintptr_t)SL.tok);
  }
  for (int second = 0; second < 2; second++) {
    if (subNext[second].askAt && now_() >= subNext[second].askAt) {
      subNext[second].askAt = 0;
      subs_load(subNext[second].e.url, on_sub_next, (void *)(uintptr_t)subNext[second].tok);
    }
    int n = subNext[second].emb;
    if (n < 0 || now_() < subNext[second].checkAt)
      continue;
    subNext[second].checkAt = now_() + .25;
    int st = mkv_track_status(mkv, n, video_time() - P.subDelay), k = -1;
    double at = subNext[second].at;
    for (int i = 0; i < P.nEmb; i++)
      if (P.emb[i].idx == n)
        k = i;
    /* the TV can draw the first track when the file can't be read, or takes long (as sub_check has it) */
    int tv = !second && k >= 0 && embKind[k] != EMB_PGS && tv_has_text(n) &&
             (st < 0 || (now_() - at > 6 && embKind[k] == 1));
    if (st < 0 && !tv)
      sub_next_failed(second, mkv_error(mkv));
    else if (st > 0 && second) {
      second_on(NULL, 0);
      refresh_tray(4);
    } else if (st > 0 || tv) {
      sub_next_drop(0);
      if (k >= 0)
        seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_EMBEDDED, P.emb[k].lang, emb_pref_flags(k), NULL);
      set_emb_sub(n, SUB_MANUAL);
      SL.at = at;
    }
  }
}
static void sub_check(void) {
  sub_next_check();
  second_check();
  if (!SL.mkv || strncmp(P.curSub, "emb:", 4) || now_() < SL.checkAt)
    return;
  SL.checkAt = now_() + .25;
  int n = atoi(P.curSub + 4), st = mkv_track_status(mkv, n, video_time() - P.subDelay), k = -1;
  for (int i = 0; i < P.nEmb; i++)
    if (P.emb[i].idx == n)
      k = i;
  if (st > 0 && (SL.wait || SL.failed)) {
    SL.wait = SL.failed = 0;
    if (SL.tv) {
      SL.tv = 0;
      video_select_text(-1);
      fprintf(stderr, "[subs] embedded #%d: app drawing again at %.1f s\n", n, video_time());
    }
    if (!SL.ready)
      fprintf(stderr, "[subs] embedded #%d ready in %.1f s\n", n, now_() - SL.at);
    SL.ready = 1;
    refresh_tray(4);
  } else if (!st && !SL.wait && !SL.failed) {
    SL.wait = 1;
    refresh_tray(4);
  } /* after a seek: reading the new spot */
  else if (st < 0 && !SL.failed) {
    SL.failed = 1;
    SL.wait = 0;
    /* LG can omit PGS from its list, shifting the indices of the text tracks. */
    if (!SL.pgs && tv_has_text(n)) {
      if (!SL.tv)
        video_select_text(n);
      SL.tv = 1;
      fprintf(stderr, "[subs] embedded #%d: the file can't be read here (%s): the TV draws it\n", n, mkv_error(mkv));
    } else {
      fprintf(stderr, "[subs] embedded #%d: the file can't be read here (%s)\n", n, mkv_error(mkv));
      toast(T("Subtitle extraction failed"), 3000, NULL);
      if (mkv_state(mkv) != MKV_CACHED) {
        second_off();
        snprintf(P.curSub, sizeof P.curSub, "off");
        mkv_select(mkv, -1);
      } /* A seek back into cached lines can restore this track. */
    }
    refresh_tray(4);
  } else if (!st && SL.wait && !SL.tv && !SL.ready && now_() - SL.at > 6 && k >= 0 && embKind[k] == 1 &&
             tv_has_text(n)) {
    SL.tv = 1;
    video_select_text(n);
    fprintf(stderr, "[subs] embedded #%d still being read: the TV draws it meanwhile\n", n);
  }
}
/* an embedded ASS / SSA track read from the file is drawn styled (libass) while the setting says so; plain otherwise,
   and from the moment renders get too slow here */
static void ass_sync(void) {
  int n = -1, k = -1;
  if (!strncmp(P.curSub, "emb:", 4) && SL.mkv && !SL.tv && mkv && !P.assPlain &&
      strcmp(store_get("subsAssStyle", "styled"), "plain")) {
    n = atoi(P.curSub + 4);
    for (int i = 0; i < P.nEmb; i++)
      if (P.emb[i].idx == n)
        k = i;
  }
  int want = k >= 0 && embKind[k] == 2;
  static int openN = -1;
  static const void *openMkv;
  if (!want) {
    if (asssubs_on()) {
      asssubs_close();
      openN = -1;
    }
    return;
  }
  if (!asssubs_on() || openN != n || openMkv != mkv) {
    if (!mkv_can_style(mkv, n)) {
      if (asssubs_on())
        asssubs_close();
      return; /* only the plain text survived, and no worker can fetch raw ASS events */
    }
    asssubs_open(mkv, n, P.url, P.emb[k].lang);
    openN = n;
    openMkv = mkv;
  }
  if (asssubs_too_slow()) {
    P.assPlain = 1;
    asssubs_close();
    openN = -1;
    mkv_style(mkv, n, 0);
    toast(T("Styled subtitles are too heavy here: shown plain"), 4000, NULL);
    return;
  }
  float vx, vy, vw, vh;
  pic_rect(&vx, &vy, &vw, &vh);
  int w = video_width(), h = video_height();
  VidState vs = video_state();
  asssubs_tick(video_time() - P.subDelay, vs == VID_PLAYING && !video_settling(), video_fps(), vx, vy, vw, vh, w, h,
               SUB_SIZES[size_idx()] / 100.0f, (float)SUBPOS_PCT[pos_idx()]);
}
static void sync_auto_arm(void);
static int auto_available(const SubEntry *e) {
  for (FailedSub *bad = failedSubs; bad; bad = bad->next)
    if (!strcmp(e->url, bad->url))
      return 0;
  return 1;
}
static int auto_candidate(const SubEntry *e, const char *lang) {
  return !strcmp(e->lang, lang) && auto_available(e) &&
         (!*P.seriesPrefs.sub || !(ext_pref_flags(e) & (TRACK_FORCED | SERIES_SUB_COMMENTARY)));
}
/* The two providers and the file can arrive in any order. Don't settle for a different provider or
   a different track type while the chosen one can still arrive. Reuse the player's bounded wait. */
enum { SUB_WAIT = -2, SUB_OFF = -1, SUB_DEFAULT = 0, SUB_BUILTIN = 1, SUB_ADDONS = 2, SUB_EMBEDDED = 3 };
static int series_sub_pick(int *at) {
  const SeriesPrefs *p = &P.seriesPrefs;
  if (p->kind == SERIES_SUB_OFF)
    return SUB_OFF;
  if (!*p->sub)
    return SUB_DEFAULT;
  int best = 0, list = SUB_DEFAULT;
  for (int i = 0; i < P.nEmb; i++) {
    int rank = seriesprefs_sub_rank(p, SERIES_SUB_EMBEDDED, P.emb[i].lang, emb_pref_flags(i), NULL);
    if (rank > best || (rank && rank == best && embKind[*at] == EMB_PGS && embKind[i] != EMB_PGS)) {
      best = rank;
      list = SUB_EMBEDDED;
      *at = i;
      if (best == SERIES_SUB_EXACT && embKind[i] != EMB_PGS)
        return list;
    }
  }
  if (best == SERIES_SUB_EXACT)
    return list;
  for (int l = SUB_BUILTIN; l <= SUB_ADDONS; l++) {
    const SubEntry *entries = l == SUB_BUILTIN ? P.ext : P.adx;
    int n = l == SUB_BUILTIN ? P.nExt : P.nAdx;
    for (int i = 0; i < n; i++) {
      const SubEntry *e = &entries[i];
      int rank = seriesprefs_sub_rank(p, ext_pref_kind(l, e), e->lang, ext_pref_flags(e), e->addon);
      if (rank > best && auto_available(e)) {
        best = rank;
        list = l;
        *at = i;
        if (best == SERIES_SUB_EXACT)
          return list;
      }
    }
  }
  if (!P.embWaitOver && (!P.embKnown || (P.adxLoading && !P.adxRetryAt) || (P.extLoading && !P.extRetryAt))) {
    if (!P.embWaitAt)
      P.embWaitAt = now_() + 8;
    return SUB_WAIT;
  }
  return list;
}
static void auto_external(int list, const SubEntry *e, const char *why) {
  fprintf(stderr, "[subs] auto: selected external track\n");
  (void)why;
  set_ext_sub(list,e,1);
  sync_auto_arm();
}
/* the preferred add-on's track in this language, when it has one */
static int auto_preferred(const char *w) {
  int preferred = -1;
  for (int i = 0; i < P.nAdx; i++)
    if (P.adx[i].preferred && auto_candidate(&P.adx[i], w) &&
        (preferred < 0 || P.adx[i].preferred < P.adx[preferred].preferred))
      preferred = i;
  if (preferred < 0)
    return 0;
  auto_external(2, &P.adx[preferred], "preferred add-on");
  return 1;
}
static void auto_sub(void) {
  if (!P.subAutoReady || P.subMode == SUB_MANUAL || P.subMode == SUB_AUTO_PICKED || P.isTrailer)
    return;
  if (P.subMode == SUB_SEARCH) {
    int at = 0, list = series_sub_pick(&at);
    if (list == SUB_OFF) {
      P.subMode = SUB_AUTO_PICKED;
      video_select_text(-1);
    } else if (list == SUB_EMBEDDED)
      set_emb_sub(P.emb[at].idx, SUB_AUTO_PICKED);
    else if (list == SUB_BUILTIN || list == SUB_ADDONS)
      auto_external(list, list == SUB_BUILTIN ? &P.ext[at] : &P.adx[at], "series choice");
    if (list != SUB_DEFAULT)
      return;
  }
  const char *want = want_sub();
  if (!*want)
    return;
  /* "Subtitles in the file first": the file's own track in the language wins over the preferred add-on's */
  int fileFirst = P.adxUsePreference && !strcmp(store_get("subsFileFirst", "false"), "true");
  for (const char *w = want; w; w = w == want ? subs_lang_fallback(want) : NULL) {
    if (P.adxUsePreference && !fileFirst && auto_preferred(w))
      return;
    if (P.subMode == SUB_INTERIM)
      return;
    int em = -1;
    for (int j = 0; j < P.nEmb; j++)
      if (lang_match(P.emb[j].lang, w) &&
          (!*P.seriesPrefs.sub || !(emb_pref_flags(j) & (TRACK_FORCED | SERIES_SUB_COMMENTARY))) &&
          (em < 0 || (P.emb[em].forced && !P.emb[j].forced) ||
           (P.emb[em].forced == P.emb[j].forced && embKind[em] == EMB_PGS && embKind[j] != EMB_PGS)))
        em = j;
    if (em >= 0) {
      int interim = P.adxUsePreference && !fileFirst && (P.adxPreferredPending || P.adxRetryAt);
      fprintf(stderr,"[subs] auto: %s -> embedded/%s\n",interim ? "waiting for preferred add-on" : "in file", P.emb[em].lang);
      set_emb_sub(P.emb[em].idx, interim ? SUB_INTERIM : SUB_AUTO_PICKED);
      return;
    }
    if (!P.embKnown && !P.embWaitOver) {
      if (!P.embWaitAt)
        P.embWaitAt = now_() + 8;
      return;
    }
    if (fileFirst && auto_preferred(w))
      return;
    if (P.adxUsePreference && (P.adxPreferredPending || (P.extLoading && !P.extRetryAt && !P.nExt)))
      return;
    for (int i = 0; i < P.nExt; i++)
      if (auto_candidate(&P.ext[i], w)) {
        auto_external(1,&P.ext[i],"external language match");
        return;
      }
    if (P.adxUsePreference && P.adxLoading && !P.adxRetryAt)
      return;
    for (int i = 0; i < P.nAdx; i++)
      if (auto_candidate(&P.adx[i], w)) {
        auto_external(2,&P.adx[i],"add-on language match");
        return;
      }
    /* Pending lists can still supply the exact regional match. */
    if ((P.adxLoading && !P.adxRetryAt) || (P.extLoading && !P.extRetryAt))
      return;
  }
}
/* a trailer's captions (IMDb's or YouTube's): handed over with the trailer, read when the CC button turns them on */
static TrailerSub trSubs[TRAILER_MAX_SUBS], trNext[TRAILER_MAX_SUBS];
static int trSubsN, trNextN;
void player_trailer_subs(const TrailerSub *subs, int n) {
  if (n > TRAILER_MAX_SUBS)
    n = TRAILER_MAX_SUBS;
  if (n < 0 || !subs)
    n = 0;
  if (n)
    memcpy(trNext, subs, n * sizeof *subs);
  trNextN = n;
}
static void on_tr_cues(Cue *cues, int n, void *ud) {
  if (!P.open || (unsigned)(uintptr_t)ud != P.trSubTok || strncmp(P.curSub, "ext:", 4)) {
    subs_free(cues, n);
    return;
  }
  subs_free(P.cues, P.ncues);
  P.cues = cues;
  P.ncues = n;
  SL.wait = 0;
  fprintf(stderr, "[subs] trailer captions: %d lines\n", n);
  if (!n) {
    snprintf(P.curSub, sizeof P.curSub, "off"); /* nothing is on: the next press asks again */
    toast(T("Couldn’t load these subtitles"), 3000, NULL);
  }
}
/* one press on (the language the viewer reads, else the first), one press off */
static void cc_toggle(void) {
  if (!trSubsN)
    return;
  if (strcmp(P.curSub, "off")) {
    subs_off();
    return;
  }
  const char *w = want_sub();
  int pick = -1;
  for (const char *lang = w; lang && pick < 0; lang = lang == w ? subs_lang_fallback(w) : NULL)
    for (int i = 0; i < trSubsN && pick < 0; i++)
      if (lang_match(trSubs[i].lang, lang))
        pick = i;
  if (pick < 0)
    pick = 0;
  snprintf(P.curSub, sizeof P.curSub, "ext:%.*s", (int)sizeof trSubs[pick].url - 1, trSubs[pick].url);
  P.pick.list = 0;
  subs_free(P.cues, P.ncues);
  P.cues = NULL;
  P.ncues = 0;
  sub_begin();
  P.trSubTok++;
  trailer_sub_load(&trSubs[pick], on_tr_cues, (void *)(uintptr_t)P.trSubTok);
}
/* the built-in OpenSubtitles list; no answer: asked again 15, 30 and 45 s later */
static unsigned subtitleRequest;
static void on_subs(SubEntry *subs, int n, int ok, void *ud) {
  if (!P.open || (unsigned)(uintptr_t)ud != P.subReq) {
    free(subs);
    return;
  }
  if (!ok && P.extTry < 3) {
    free(subs);
    P.extRetryAt = now_() + (P.extTry + 1) * 15;
    auto_sub();
    return;
  }
  free(P.ext);
  P.ext = subs;
  P.nExt = n;
  P.extLoading = 0;
  auto_sub();
  refresh_tray(4);
}
/* the addons' lists (the stream's own, every subtitles addon's): each answer replaces the list with all that came so
   far; nothing from anyone: asked again 15, 30 and 45 s later */
static void on_adx(SubEntry *subs, int n, int final, int ok, int preferredPending,
                   const SubFindSource *sources, int nsrc, void *ud) {
  if (!P.open || (unsigned)(uintptr_t)ud != P.adxReq) {
    free(subs);
    return;
  }
  P.adxPreferredPending = preferredPending;
  P.nAdxSources = nsrc;
  if (nsrc)
    memcpy(P.adxSources, sources, nsrc * sizeof *sources);
  if (P.browseProvider > 1) { /* order 0 is the stream's own shortcut, always valid */
    int still = 0;
    for (int i = 0; i < nsrc; i++)
      still |= sources[i].order + 1 == P.browseProvider;
    if (!still)
      P.browseProvider = 0;
  }
  if (final && !ok && !n && P.adxTry < 3 && nsrc) {
    free(subs);
    P.adxRetryAt = now_() + (P.adxTry + 1) * 15;
    auto_sub();
    refresh_tray(4);
    return;
  }
  free(P.adx);
  P.adx = subs;
  if (P.pick.list == 2 && !strncmp(P.curSub, "ext:", 4))
    for (int i = 0; i < n; i++)
      if (!strcmp(P.curSub + 4, subs[i].url)) {
        snprintf(P.pick.addon, sizeof P.pick.addon, "%s", subs[i].addon);
        snprintf(P.pick.lang, sizeof P.pick.lang, "%s", subs[i].lang);
        break;
      }
  P.nAdx = n;
  P.adxLoading = !final;
  auto_sub();
  refresh_tray(4);
}
static int hashable(const char *u) {
  return !strncmp(u, "http", 4) && !strstr(u, ".m3u8");
}
static int builtin_subs_on(void) {
  return strcmp(store_get("subsOpenSubtitles", "true"), "false") != 0;
}
static void fill_sub_query(SubQuery *q) {
  memset(q, 0, sizeof *q);
  snprintf(q->type, sizeof q->type, "%s", P.type);
  snprintf(q->vid, sizeof q->vid, "%s", P.vid);
  snprintf(q->url, sizeof q->url, "%s", P.url);
  snprintf(q->filename, sizeof q->filename, "%s", P.st.filename);
  subs_filename_from_url(P.st.url[0] ? P.st.url : P.url, q->filename, sizeof q->filename);
  snprintf(q->hash, sizeof q->hash, "%s", P.st.hash);
  q->size = P.st.size > 0 ? P.st.size : P.size;
  q->hashable = file_source() && hashable(P.url);
  q->skipOpenSubtitles = !builtin_subs_on();
}
static char artName[256], artPoster[512], artBg[512],
    artLogo[512]; /* the next play's title and pictures as handed over (a phone's) */
static SubEntry castSubs[16];
static int castSubsN = -1; /* the next play's subtitles as a phone sent them (-1: none sent) */
static int castSubsNew; /* they came for the play about to start; left over from any other play they are dropped */
static void load_ext_subs(int n) {
  if (!P.type[0] || !P.vid[0] || P.isTrailer)
    return;
  if (castSubsN >= 0) {
    int k = castSubsN;
    castSubsN = -1;
    SubEntry *l = calloc(16, sizeof *l);
    memcpy(l, castSubs, sizeof castSubs);
    for (int i = 0; i < k; i++)
      subs_lang_canon(castSubs[i].lang, l[i].lang, sizeof l[i].lang);
    P.subReq = ++subtitleRequest;
    on_subs(l, k, 1, (void *)(uintptr_t)P.subReq);
    return;
  } /* cast: the phone's own list */
  if (live_channel())
    return; /* Keep the stream's own captions and TV tracks. Skip movie subtitle searches. */
  if (getenv("SB_PLAY_SUBS")) {
    SubEntry *l = calloc(16, sizeof *l);
    int k = 0;
    char b[4096];
    snprintf(b, sizeof b, "%s", getenv("SB_PLAY_SUBS")); /* development: "url,url,..." as the external list */
    char *tokenState = NULL;
    for (char *u = strtok_r(b, ",", &tokenState); u && k < 16; u = strtok_r(NULL, ",", &tokenState)) {
      snprintf(l[k].lang, sizeof l[k].lang, "eng");
      snprintf(l[k].name, sizeof l[k].name, "English");
      snprintf(l[k].url, sizeof l[k].url, "%s", u);
      l[k].n = k + 1;
      l[k].from = SUB_FALLBACK;
      k++;
    }
    P.subReq = ++subtitleRequest;
    on_subs(l, k, 1, (void *)(uintptr_t)P.subReq);
    return;
  }
  if (!builtin_subs_on()) {
    P.extLoading = 0;
    return;
  }
  P.extLoading = 1;
  P.extTry = n;
  P.subReq = ++subtitleRequest;
  subs_list(P.type, P.vid, on_subs, (void *)(uintptr_t)P.subReq);
}
static void load_addon_subs(int n) {
  if (!P.type[0] || !P.vid[0] || P.isTrailer || getenv("SB_PLAY_SUBS"))
    return;
  const char *preferred = store_get("subsProvider", "");
  P.adxUsePreference = !!*preferred;
  P.adxTry = n;
  P.adxReq = ++subtitleRequest;
  if (!n) /* a retry keeps the provider pane the viewer is in; on_adx drops it if that provider is gone */
    P.browseProvider = 0;
  SubQuery q;
  fill_sub_query(&q);
  SubEntry *own = NULL;
  int nown = sb_stream_subs(&P.st, &own);
  P.adxLoading = 1;
  subs_find(&q, own, nown, preferred, on_adx, (void *)(uintptr_t)P.adxReq);
  free(own);
}
/* the file's subtitle tracks: read from the stream itself when it is a Matroska file (named, styled, delayed like the
   others: listed as soon as its head is read, their lines follow); else the ones the TV's pipeline reports, which it
   draws itself (their numbers are the same: the order among the file's subtitle tracks). Asked every second until
   settled; the tray is redrawn only when the list changes */
static void load_emb_tracks(void) {
  int st = mkv ? mkv_state(mkv) : MKV_FALLBACK;
  unsigned sig = 0;
  for (int i = 0; i < P.nEmb; i++)
    sig = sig * 31 + (unsigned)P.emb[i].idx + 7;
  sig = sig * 3 + (unsigned)P.nEmb + (unsigned)P.embKnown * 101;
  if (mkv && st != MKV_FALLBACK && !mkv_listed(mkv))
    return; /* the file's head is still being read */
  if (mkv && st != MKV_FALLBACK) {
    MkvTrack t[EMB_MAX];
    int n = mkv_tracks(mkv, t, EMB_MAX), k = 0;
    for (int i = 0; i < n && k < EMB_MAX; i++) {
      if (!t[i].text && !t[i].pgs)
        continue;
      embSdh[k] = t[i].sdh;
      embKind[k] = t[i].pgs ? EMB_PGS : (strstr(t[i].codec, "ASS") || strstr(t[i].codec, "SSA") ? 2 : 1);
      VidTrack *v = &P.emb[k++];
      memset(v, 0, sizeof *v);
      snprintf(v->lang, sizeof v->lang, "%s", t[i].lang);
      snprintf(v->name, sizeof v->name, "%.*s", (int)sizeof v->name - 1, t[i].name);
      v->idx = t[i].n;
      v->forced = t[i].forced;
    }
    P.nEmb = k;
    P.embKnown = 1;
    P.mkvTracksOk = 1;
  } else {
    P.nEmb = video_text_tracks(P.emb, EMB_MAX);
    memset(embKind, 0, sizeof embKind);
    memset(embSdh, 0, sizeof embSdh);
    P.mkvTracksOk = 0;
    if (P.nEmb || video_live())
      P.embKnown = 1;
  }
  unsigned sig2 = 0;
  for (int i = 0; i < P.nEmb; i++)
    sig2 = sig2 * 31 + (unsigned)P.emb[i].idx + 7;
  sig2 = sig2 * 3 + (unsigned)P.nEmb + (unsigned)P.embKnown * 101;
  if (sig2 != sig)
    fprintf(stderr, "[subs] %d embedded track(s) %s\n", P.nEmb, P.mkvTracksOk ? "read from the file" : "from the TV");
  if (P.subMode == SUB_SEARCH)
    auto_sub();
  if (sig2 != sig)
    refresh_tray(4);
}

/* ---- Auto-sync: the subtitle on (a downloaded one) lined up with the file's own subtitle tracks, read near the
   playhead by the Matroska reader (any language: only when lines are spoken matters). They are waited for while they
   are being read (a P2P stream brings them in as its pieces arrive), up to 45 s; the matching then runs on a thread of
   its own (core/subsync). The answer applies to the lines' original times (running it again never adds up), the manual delay
   stays on top, Reset undoes both. This TV hands its sound to the screen's own decoder, so there is no audio to match
   against: a file with no text tracks (most HTTP and debrid files) is matched against another subtitle made for this
   file instead, found and read by the job itself; nothing of the kind: nothing to sync against. ---- */
static struct {
  SubSync *job;
  int phase; /* 0 idle, 1 waiting for the reference, 2 matching */
  int stage;
  double t0, nextAt, center;
  char st[160];
  double *base;
  int nbase;
  int quiet, autoWant;
  SyncResult map;
  int follow, checks, embedded;
  double nextWindow;
  unsigned autoTok;
  double autoAt; /* quiet: the check of a subtitle the app chose by itself, unseen unless it fixes something */
} SY;
static void sync_stop(int keepTimes) {
  if (SY.job) {
    subsync_drop(SY.job);
    SY.job = NULL;
  }
  SY.phase = SY.follow = 0;
  SY.nextWindow = 0;
  SY.st[0] = 0;
  SY.quiet = 0;
  if (!keepTimes) {
    free(SY.base);
    SY.base = NULL;
    SY.nbase = SY.checks = 0;
    memset(&SY.map, 0, sizeof SY.map);
  }
}
/* the same lines read again (another code page): the times an Auto-sync set are copied onto them, line for line, so
   the sync and its Reset stay. 1 when they were (the caller keeps the sync's original times) */
static int sync_carry(Cue *cues, int n) {
  if (!SY.base || SY.nbase != P.ncues || n != P.ncues)
    return 0;
  for (int i = 0; i < n; i++)
    if (cues[i].s != SY.base[2 * i] || cues[i].e != SY.base[2 * i + 1])
      return 0; /* not the same lines' times (the file changed meanwhile): the new ones stand, Reset has none to go back to */
  for (int i = 0; i < n; i++) {
    cues[i].s = P.cues[i].s;
    cues[i].e = P.cues[i].e;
  }
  cueTimesGen++;
  return 1;
}
/* the check the app makes by itself, not made yet for the subtitle's token was: it follows the same subtitle read again
   (made once the new lines are in) */
static void sync_auto_follow(unsigned was) {
  if (SY.autoWant && SY.autoTok == was)
    SY.autoTok = SL.tok;
}
/* 0: no check under way; 1: the app's own (quiet); 2: the viewer's */
static int sync_running(void) {
  return SY.phase ? (SY.quiet ? 1 : 2) : 0;
}
static void sync_run(void);
static void sync_restart(int was) {
  if (was == 1) { /* the app's own check: made again, quietly, once the new lines have settled */
    SY.autoWant = 1;
    SY.autoTok = SL.tok;
    SY.autoAt = now_();
  } else if (was == 2)
    sync_run(); /* the viewer's: started again, as if pressed */
}
static void sync_end(const char *why) {
  if (SY.job) {
    subsync_drop(SY.job);
    SY.job = NULL;
  }
  SY.phase = SY.follow = 0;
  if (!SY.quiet)
    snprintf(SY.st, sizeof SY.st, "%s", why);
  fprintf(stderr, "[subsync] %s%s\n", SY.quiet ? "(by itself) " : "", why);
  SY.quiet = 0;
  refresh_tray(4);
}
static void sync_undo(void) { /* Reset: the lines' own times again */
  if (SY.base && SY.nbase == P.ncues) {
    for (int i = 0; i < P.ncues; i++) {
      P.cues[i].s = SY.base[2 * i];
      P.cues[i].e = SY.base[2 * i + 1];
    }
    cueTimesGen++;
  }
  SY.autoWant = 0; /* nor does the app's own check come back later */
  sync_stop(0);
}
static void sync_run(void) {
  if (SY.phase && SY.follow)
    sync_stop(1);
  if (SY.phase && SY.quiet) {
    SY.quiet = 0;
    snprintf(SY.st, sizeof SY.st, "%s",
             SY.phase == 2 ? (SY.stage ? T("Looking for a matching subtitle…") : T("Syncing…")) : T("Syncing…"));
    refresh_tray(4);
    return;
  } /* the check the app was making by itself: now shown */
  if (SY.phase) {
    sync_stop(1);
    refresh_tray(4);
    return;
  } /* pressed again while it runs: it stops */
  if (strncmp(P.curSub, "ext:", 4) || P.isTrailer || !P.ncues || SL.wait)
    return;
  SY.nextWindow = 0;
  SY.autoWant = 0; /* the viewer's own sync: the app's check, still to come, is not made after it */
  SY.phase = 1;
  SY.t0 = now_();
  SY.nextAt = 0;
  SY.center = video_time();
  snprintf(SY.st, sizeof SY.st, "%s", T("Syncing…"));
  refresh_tray(4);
  fprintf(stderr, "[subsync] asked at %.0f s\n", SY.center);
}
/* the subtitle's lines with their original times (not the ones a sync before set), for the job to copy */
static Cue *sync_xs(void) {
  Cue *xs = malloc((size_t)(P.ncues ? P.ncues : 1) * sizeof *xs);
  if (!xs)
    return NULL;
  int orig = SY.base && SY.nbase == P.ncues;
  for (int i = 0; i < P.ncues; i++) {
    xs[i] = P.cues[i];
    if (orig) {
      xs[i].s = SY.base[2 * i];
      xs[i].e = SY.base[2 * i + 1];
    }
  }
  return xs;
}
static const char *sync_wait_txt(int stage) {
  return stage ? T("Looking for a matching subtitle…") : T("Syncing…");
}
/* no text track to match against: every other subtitle listed for this video goes to the job, which keeps those made
   for this file (by hash, carried by the stream, by file name) and asks OpenSubtitles with the file's hash */
static void sync_by_ref(const char *why) {
  SY.embedded = 0;
  if (SY.follow) {
    SY.nextWindow = 0;
    sync_end("");
    return;
  }
  int cap = P.nExt + P.nAdx, n = 0;
  SyncRef *rs = calloc((size_t)(cap ? cap : 1), sizeof *rs);
  if (!rs) {
    sync_end(T("Couldn’t sync"));
    return;
  }
  for (int l = 1; l <= 2; l++) {
    const SubEntry *L = l == 1 ? P.ext : P.adx;
    int nl = l == 1 ? P.nExt : P.nAdx;
    for (int i = 0; i < nl; i++) {
      const SubEntry *e = &L[i];
      if (sub_is(l, e))
        continue;
      SyncRef *r = &rs[n++];
      snprintf(r->url, sizeof r->url, "%s", e->url);
      snprintf(r->lang, sizeof r->lang, "%s", e->lang);
      snprintf(r->rel, sizeof r->rel, "%s", e->rel[0] ? e->rel : e->label);
      snprintf(r->from, sizeof r->from, "%s", e->addon);
      r->hm = e->hm;
      r->own = e->from == SUB_STREAM;
      r->fps = e->fps;
    }
  }
  SubQuery q;
  fill_sub_query(&q);
  if (!q.hash[0])
    subs_hash_of(P.url, q.hash, &q.size);
  q.fps = video_fps();
  int canHash = !q.skipOpenSubtitles && (q.hash[0] || q.hashable) && q.type[0] && q.vid[0];
  fprintf(stderr, "[sync] %s: another subtitle made for this file as the reference (%d listed, hash %s)\n", why, n,
          q.hash[0] ? q.hash
          : canHash ? "to work out"
                    : "unknown");
  if (!n && !canHash) {
    free(rs);
    sync_end(T("Nothing to sync against"));
    return;
  }
  Cue *xs = sync_xs();
  if (!xs) {
    free(rs);
    sync_end(T("Couldn’t sync"));
    return;
  }
  SY.job = subsync_start_ref(xs, P.ncues, SY.center, &q, P.curSub + 4, P.pick.list ? P.pick.lang : "", rs, n);
  free(xs);
  free(rs); /* (it keeps its own copies) */
  if (!SY.job) {
    sync_end(T("Couldn’t sync"));
    return;
  }
  SY.phase = 2;
  SY.stage = 1;
  if (!SY.quiet)
    snprintf(SY.st, sizeof SY.st, "%s", sync_wait_txt(1));
  refresh_tray(4);
}
static void sync_auto_arm(void) {
  if (!P.isTrailer) {
    SY.autoWant = 1;
    SY.autoTok = SL.tok;
    SY.autoAt = now_();
  }
}
/* The subtitle the app chose by itself at the start is checked once its lines
   are in and the lists have answered (or 15 s on), quietly; lined up only when clearly out (half a second or more, or
   the wrong speed) and the viewer has set no delay, then said in a toast */
static void sync_auto_tick(void) {
  if (!SY.autoWant || SY.phase)
    return;
  if (!strcmp(store_get("subsAutoSync", "true"), "false")) { /* Settings > Subtitles: the app's own check is off */
    SY.autoWant = 0;
    return;
  }
  if (SL.tok != SY.autoTok || strncmp(P.curSub, "ext:", 4) || P.isTrailer || P.subDelay != 0) {
    SY.autoWant = 0;
    return;
  } /* another choice since, or a delay of the viewer's */
  if (!P.ncues || SL.wait || now_() - SY.autoAt < 3 || ((P.extLoading || P.adxLoading) && now_() - SY.autoAt < 15))
    return;
  SY.autoWant = 0;
  SY.quiet = 1;
  SY.phase = 1;
  SY.t0 = now_();
  SY.nextAt = 0;
  SY.center = video_time();
  fprintf(stderr, "[sync] checking the subtitle chosen at the start, by itself (at %.0f s)\n", SY.center);
}
static void sync_tick(void) {
  sync_auto_tick();
  /* After a successful match against the file, check overlapping windows of
     already cached lines. No provider requests or changes to past offsets. */
  if (!SY.phase && SY.nextWindow > 0 && !SL.wait && video_time() >= SY.nextWindow) {
    SY.nextWindow = 0;
    if (SY.checks < 64 && SY.map.ncuts < SYNC_MAX_CUTS && strcmp(store_get("subsAutoSync", "true"), "false")) {
      SY.checks++;
      SY.phase = SY.follow = SY.quiet = 1;
      SY.t0 = now_();
      SY.nextAt = 0;
      SY.center = video_time();
      SY.nextWindow = SY.center + 150;
    }
  }
  if (!SY.phase)
    return;
  if (SY.phase == 2) {
    SyncResult r;
    if (!subsync_poll(SY.job, &r)) {
      int sg = subsync_stage(SY.job);
      if (sg != SY.stage) {
        SY.stage = sg;
        if (!SY.quiet) {
          snprintf(SY.st, sizeof SY.st, "%s", sync_wait_txt(sg));
          refresh_tray(4);
        }
      }
      return;
    }
    subsync_drop(SY.job);
    SY.job = NULL;
    if (r.st == SYNC_NOREF) {
      sync_end(T("Nothing to sync against"));
      return;
    }
    if (r.st == SYNC_NOSUB) {
      sync_end(T("Couldn’t sync"));
      return;
    }
    if (r.st != SYNC_OK) {
      sync_end(T("Not sure: unchanged"));
      return;
    }
    if (SY.follow) {
      if (SY.base && SY.nbase == P.ncues && subsync_extend(&SY.map, &r)) {
        subsync_apply(&SY.map, P.cues, SY.base, P.ncues);
        cueTimesGen++;
      }
      sync_end("");
      return;
    }
    /* A repeat check inside one already-corrected scene must not flatten
       the confirmed cuts in the rest of the film. */
    if (SY.embedded && SY.map.ncuts && SY.map.f == r.f &&
        fabs(subsync_shift(&SY.map, SY.center) - subsync_shift(&r, SY.center)) < .45) {
      subsync_extend(&SY.map, &r);
      r = SY.map;
    }
    double sh = subsync_shift(&r, video_time());
    int unchanged = SY.quiet && !r.ncuts && fabs(sh) < .5 && fabs(r.f - 1) < .0005;
    if ((SY.quiet && P.subDelay != 0) || (unchanged && !SY.embedded)) {
      sync_end("");
      return;
    }
    if (!SY.base || SY.nbase != P.ncues) {
      free(SY.base);
      SY.base = malloc((size_t)(P.ncues ? P.ncues : 1) * 2 * sizeof *SY.base);
      SY.nbase = SY.base ? P.ncues : 0;
      for (int i = 0; i < SY.nbase; i++) {
        SY.base[2 * i] = P.cues[i].s;
        SY.base[2 * i + 1] = P.cues[i].e;
      }
    }
    if (!SY.base) {
      sync_end(T("Couldn’t sync"));
      return;
    }
    SY.map = r;
    SY.nextWindow = SY.embedded ? SY.center + 150 : 0;
    if (unchanged) {
      sync_end("");
      return;
    }
    subsync_apply(&r, P.cues, SY.base, P.ncues);
    cueTimesGen++;
    char n[24];
    snprintf(n, sizeof n, "%s%.1f", sh >= 0 ? "+" : "", sh);
    char st[160];
    snprintf(st, sizeof st, "%s %s%s%s", T("Synced"), T1("{n} s", "n", n), fabs(r.f - 1) > 0.001 ? "  ·  " : "",
             fabs(r.f - 1) > 0.001 ? T("speed fixed") : "");
    if (r.ncuts)
      snprintf(st, sizeof st, "%s", T("Synced across cuts"));
    int q = SY.quiet && !r.ncuts;
    SY.quiet = 0;
    sync_end(st);
    toast(q ? T1("Subtitles synced {n} s", "n", n) : SY.st, 3000, NULL);
    return;
  }
  if (now_() < SY.nextAt)
    return;
  SY.nextAt = now_() + 0.5;
  /* waiting for the file's own lines near the playhead */
  int st = mkv ? mkv_state(mkv) : MKV_FALLBACK, listed = mkv && st != MKV_FALLBACK && mkv_listed(mkv);
  if (st == MKV_FALLBACK) {
    sync_by_ref("not a file whose tracks can be read");
    return;
  }
  MkvTrack tr[16];
  int nt = listed ? mkv_tracks(mkv, tr, 16) : 0, ntext = 0;
  double lo = SY.center - SYNC_BEHIND_S, hi = SY.center + SYNC_AHEAD_S;
  int best = -1, bestN = 0;
  for (int i = 0; i < nt; i++) {
    if (!tr[i].text)
      continue;
    ntext++;
    int c = mkv_lines_in(mkv, tr[i].n, lo, hi, NULL, 0, NULL, 0);
    if (c > bestN) {
      bestN = c;
      best = tr[i].n;
    }
  }
  if (listed && !ntext) {
    sync_by_ref("no text track in the file");
    return;
  } /* the file has no text tracks at all */
  if (bestN >= 12) {
    int cap = bestN < 3000 ? bestN : 3000, tcap = cap * 96;
    MkvLine *ml = malloc((size_t)cap * sizeof *ml);
    char *tb = malloc((size_t)tcap);
    SyncLine *rl = malloc((size_t)cap * sizeof *rl);
    Cue *xs = sync_xs();
    if (!ml || !tb || !rl || !xs) {
      free(ml);
      free(tb);
      free(rl);
      free(xs);
      sync_end(T("Couldn’t sync"));
      return;
    }
    int k = 0;
    mkv_snapshot(mkv, best, lo, hi, ml, cap, tb, tcap, &k, NULL);
    SY.embedded = 1;
    for (int i = 0; i < k; i++) {
      rl[i].s = ml[i].s;
      rl[i].e = ml[i].e;
      rl[i].t = ml[i].t;
    }
    fprintf(stderr, "[subsync] reference: track #%d, %d lines near %.0f s after %.1f s\n", best, bestN, SY.center,
            now_() - SY.t0);
    SY.job = SY.follow ? subsync_follow(xs, P.ncues, rl, k, SY.center)
                       : subsync_start(xs, P.ncues, rl, k, SY.center);
    free(ml);
    free(tb);
    free(rl);
    free(xs); /* (it keeps its own copies) */
    if (!SY.job) {
      sync_end(T("Couldn’t sync"));
      return;
    }
    SY.phase = 2;
    return;
  }
  /* its own tracks are the best reference by far: while they are being read keep waiting, up to 45 s */
  double limit = listed && st == MKV_HARVESTING ? 45 : 12;
  if (now_() - SY.t0 > limit) {
    fprintf(stderr, "[subsync] reference: %d lines near %.0f s after %.0f s\n", bestN, SY.center, now_() - SY.t0);
    if (ntext)
      sync_end(T("Still reading the film’s subtitles: try again in a minute"));
    else
      sync_by_ref("the file's tracks were not read in time");
  }
}

/* ---- audio ---- */
#define FILE_AUDIO_ID 1000
typedef struct {
  MkvAudio file[AUDIO_MAX];
  VidTrack native[AUDIO_MAX];
#if SB_WEBOS
  VidTrack report; /* one audioInfo snapshot for the whole menu */
#endif
  int nFile, nNative;
  int map[AUDIO_MAX]; /* file ordinal to position in native[], -1 if absent or ambiguous */
} AudioTracks;

static void audio_clear_status(void) {
  P.dts.immersiveAt = P.healthAt = 0;
  P.dts.dvInfo[0] = P.health[0] = P.healthFormat[0] = P.infoKey[0] = 0;
  P.nchip = 0; /* don't crossfade stale Atmos text into the next report */
}
static int aud_atmos_named(const char *name) {
  char label[128];
  best_fold_label(name, label, sizeof label);
  return sound_atmos_label(label, 1);
}
static int aud_main_name(const char *name) {
  char s[128];
  best_fold_label(name, s, sizeof s);
  return !strstr(s, "comment") && !strstr(s, "descrip") && !strstr(s, "described") &&
         !has_word(s, "director") && !has_word(s, "ad") && !has_word(s, "visually impaired");
}
#if SB_WEBOS
static int audio_label_language(const MkvAudio *tracks, int n, int ord) {
  const char *lang = tracks[ord].lang;
  const char *name = subs_lang_name(lang);
  if (!name || !*name || !strcasecmp(lang, "und"))
    return 0;
  for (int i = 0; i < n; i++)
    if (i != ord && sound_codec(tracks[i].codec) == SOUND_EAC3 && aud_main_name(tracks[i].name) &&
        (!tracks[i].lang[0] || !strcasecmp(tracks[i].lang, "und") || lang_match(lang, tracks[i].lang)))
      return 0;
  char language[64];
  best_fold_label(name, language, sizeof language);
  const char *fields[] = { P.st.name, P.st.addon, P.st.title, P.st.labelTitle, P.st.filename };
  for (unsigned i = 0; i < sizeof fields / sizeof fields[0]; i++) {
    char label[1200], *save;
    best_fold_label(fields[i], label, sizeof label);
    for (char *part = strtok_r(label, "/|;\n[]", &save); part; part = strtok_r(NULL, "/|;\n[]", &save)) {
      part += strspn(part, " \t");
      size_t len = strlen(language);
      if (strncmp(part, language, len) || !strchr(" \t:", part[len]) || !part[len])
        continue;
      char fmt[48];
      best_audio_of(part + len, fmt, sizeof fmt);
      if (sound_codec(fmt) != SOUND_EAC3 || !strstr(fmt, "Atmos"))
        continue;
      int ambiguous = 0;
      for (int j = 0; j < n; j++) {
        const char *other = subs_lang_name(tracks[j].lang);
        if (j == ord || !other || !*other || lang_match(lang, tracks[j].lang))
          continue;
        char folded[64];
        best_fold_label(other, folded, sizeof folded);
        ambiguous |= has_word(part + len, folded);
      }
      if (!ambiguous)
        return 1;
    }
  }
  return 0;
}

static int audio_file_atmos(const MkvAudio *tracks, int n, int ord) {
  if (ord < 0 || ord >= n || sound_codec(tracks[ord].codec) != SOUND_EAC3)
    return VID_ATMOS_UNPROVEN;
  if (aud_atmos_named(tracks[ord].name))
    return VID_ATMOS_NAME;
  if (!aud_main_name(tracks[ord].name))
    return VID_ATMOS_UNPROVEN;
  for (int i = 0; i < n; i++)
    if (i != ord && sound_codec(tracks[i].codec) == SOUND_EAC3 && aud_main_name(tracks[i].name))
      return audio_label_language(tracks, n, ord) ? VID_ATMOS_LABEL : VID_ATMOS_UNPROVEN;
  const StreamFormat *fmt = &P.sourceFormat;
  if ((sound_codec(fmt->audio) == SOUND_EAC3 && strstr(fmt->audio, "Atmos")) ||
      (sound_codec(fmt->companion) == SOUND_EAC3 && strstr(fmt->companion, "Atmos")))
    return VID_ATMOS_LABEL;
  return VID_ATMOS_UNPROVEN;
}
static void audio_hint_file(int idx, const MkvAudio *tracks, int n, int ord) {
  if (ord < 0 || ord >= n)
    video_audio_atmos_hint(-1, 0, VID_ATMOS_UNPROVEN);
  else
    video_audio_atmos_hint(idx, sound_codec(tracks[ord].codec) == SOUND_EAC3, audio_file_atmos(tracks, n, ord));
}
#endif
static int set_audio(int i, int fileOrd) {
#if SB_WEBOS
  if (!video_select_audio(i))
    return 0;
#else
  video_select_audio(i);
#endif
  audio_clear_status();
  P.curAud = i;
  P.audioFilePick = fileOrd + 1;
  P.autoAudDone = 1;
  P.dts.pickAlt = P.dts.lateList = P.dts.noAlt = 0; /* (a track picked: no other chosen after a fallback) */
  P.dts.warned = 0;
#if SB_WEBOS
  MkvAudio tracks[AUDIO_MAX];
  int n = fileOrd >= 0 ? mkv_audio_tracks(mkv, tracks, AUDIO_MAX) : 0;
  audio_hint_file(i, tracks, n, fileOrd);
#endif
  if (P.dts.nativeOrd) {
    P.dts.nativeOrd = 0;
    video_play();
  }
  return 1;
}
static int aud_kind(const char *codec) { /* the platform's "dts" and Matroska's "A_DTS" */
  char c[32];
  lower(codec, c, sizeof c);
  return strstr(c, "dts") ? 1 : (strstr(c, "truehd") || strstr(c, "mlp")) ? 2 : 0;
}
static int dts_allowed(int kind) {
  return kind == 2 || (kind == 1 && best_dts_mode() != 2);
}
static int extra_audio(const char *codec) {
  return SB_WEBOS && !P.isP2p && !P.altTried && mkv_listed(mkv) && sb_audio_extra_decoder(codec);
}
static int aud_convert_needed(const char *codec) {
  int mode = best_dts_mode();
  return sound_codec_bad(sound_codec(codec), best_audio_passthrough(), mode, best_learned("dts") == 0,
                         mode != 2 && getenv("SB_DTS_CONVERT") != NULL);
}
static const char *aud_codec_name(const char *codec) {
  return !strncmp(codec, "A_", 2) ? codec + 2 : codec;
}
#if SB_WEBOS
/* LG can reorder a Matroska track list even when it doesn't omit any tracks.
   Missing metadata alone is not a reason to discard a matching file order. */
static int audio_tv_codec(const MkvAudio *f, const VidTrack *v) {
  if (!*v->codec || !*f->codec)
    return 1;
  int fc = sound_codec(f->codec), vc = sound_codec(v->codec);
  if (fc != SOUND_OTHER || vc != SOUND_OTHER)
    return fc == vc || (aud_kind(f->codec) == 1 && aud_kind(v->codec) == 1);
  const char *codec = aud_codec_name(f->codec), *tv = aud_codec_name(v->codec);
  size_t len = strcspn(codec, "/");
  return len == strcspn(tv, "/") && !strncasecmp(codec, tv, len);
}

static int audio_tagged(const char *lang) {
  return *lang && strcasecmp(lang, "und") && strcasecmp(lang, "unknown") && strcasecmp(lang, "(null)");
}
static int audio_tv_compatible(const MkvAudio *f, const VidTrack *v) {
  return (!audio_tagged(f->lang) || !audio_tagged(v->lang) || lang_match(f->lang, v->lang)) &&
         (!f->channels || !v->channels || f->channels == v->channels) && audio_tv_codec(f, v);
}
/* When LG reorders or omits tracks, pair named languages before using blank
   entries. Channel counts can describe the output mix. Use them to separate
   variants, but don't reject a unique language on that basis alone. */
static void audio_map_unordered(AudioTracks *a) {
  int taken[AUDIO_MAX] = { 0 };
  for (int i = 0; i < a->nFile; i++)
    a->map[i] = -1;
  enum { EXACT, LANGUAGE, SPARSE };
  for (int pass = EXACT; pass <= SPARSE; pass++) {
    int candidates[AUDIO_MAX] = { 0 }, owners[AUDIO_MAX] = { 0 }, match[AUDIO_MAX];
    for (int i = 0; i < a->nFile; i++) {
      const MkvAudio *f = &a->file[i];
      if (a->map[i] >= 0)
        continue;
      for (int j = 0; j < a->nNative; j++) {
        const VidTrack *v = &a->native[j];
        if (taken[j] || (!*v->codec && aud_kind(f->codec)))
          continue;
        if (pass != SPARSE && (!audio_tagged(f->lang) || !audio_tagged(v->lang)))
          continue;
        if (pass == LANGUAGE ? !lang_match(f->lang, v->lang) || !audio_tv_codec(f, v)
                             : !audio_tv_compatible(f, v))
          continue;
        candidates[i]++;
        owners[j]++;
        match[i] = j;
      }
    }
    for (int i = 0; i < a->nFile; i++) {
      if (candidates[i] != 1 || owners[match[i]] != 1)
        continue;
      a->map[i] = match[i];
      taken[match[i]] = 1;
    }
  }
  /* If just one entry remains on each side and LG omitted its language,
     the output mix may still have a different channel count. */
  if (a->nNative != a->nFile || a->nFile < 2)
    return;
  int file = -1, tv = -1;
  for (int i = 0; i < a->nFile; i++) {
    if (a->map[i] < 0) {
      if (file >= 0)
        return;
      file = i;
    }
    if (!taken[i])
      tv = i;
  }
  if (file >= 0 && tv >= 0) {
    const MkvAudio *f = &a->file[file];
    const VidTrack *v = &a->native[tv];
    if ((!audio_tagged(f->lang) || !audio_tagged(v->lang)) && *f->codec && *v->codec && audio_tv_codec(f, v))
      a->map[file] = tv;
  }
}
#else
static int audio_matches(const MkvAudio *a, const VidTrack *t) {
  if (t->codec[0]) {
    int ka = aud_kind(a->codec), kt = aud_kind(t->codec);
    if (ka || kt) {
      if (ka != kt)
        return 0;
    } else if (sound_codec(a->codec) != SOUND_EAC3 || sound_codec(t->codec) != SOUND_EAC3) {
      const char *codec = aud_codec_name(a->codec);
      size_t len = strlen(t->codec);
      if (strncasecmp(codec, t->codec, len) || (codec[len] && codec[len] != '/'))
        return 0;
    }
  } else if (aud_kind(a->codec)) {
    return 0; /* TV entries without a codec cannot identify an omitted DTS or TrueHD track */
  }
  return (!a->lang[0] || !t->lang[0] || lang_match(a->lang, t->lang)) && (!t->channels || a->channels == t->channels);
}
#endif
#if SB_TPK
static void audio_map_languages(AudioTracks *a) {
  /* Some Tizen TVs report extra entries. Match a language only when both lists identify a single track. */
  for (int i = 0; i < a->nFile; i++) {
    const char *lang = a->file[i].lang;
    if (a->map[i] >= 0 || !*lang || !strcasecmp(lang, "und"))
      continue;
    int seen = 0;
    for (int k = 0; k < a->nFile; k++)
      seen += lang_match(lang, a->file[k].lang);
    if (seen != 1)
      continue;
    int match = -1;
    seen = 0;
    for (int j = 0; j < a->nNative; j++)
      if (lang_match(lang, a->native[j].lang)) {
        match = j;
        seen++;
      }
    if (seen != 1 || !audio_matches(&a->file[i], &a->native[match]))
      continue;
    int taken = 0;
    for (int k = 0; k < a->nFile; k++)
      taken |= a->map[k] == match;
    if (!taken)
      a->map[i] = match;
  }
}
#endif
static void audio_read(AudioTracks *a) {
  a->nFile = mkv_audio_tracks(mkv, a->file, AUDIO_MAX);
  a->nNative = P.dts.conv ? 0 : video_audio_tracks(a->native, AUDIO_MAX);
  if (!a->nFile && P.dts.nOriginal) {
    a->nFile = P.dts.nOriginal;
    for (int i = 0; i < a->nFile; i++) {
      const VidTrack *v = &P.dts.original[i];
      MkvAudio *t = &a->file[i];
      *t = (MkvAudio){ .channels = v->channels };
      snprintf(t->codec, sizeof t->codec, "%s", v->codec);
      snprintf(t->name, sizeof t->name, "%s", v->name);
      snprintf(t->lang, sizeof t->lang, "%s", v->lang);
    }
  }
  for (int i = 0; i < a->nFile; i++)
    a->map[i] = a->nFile == a->nNative ? i : -1;
#if SB_WEBOS
  if (a->nFile == a->nNative && a->nFile > 1)
    for (int i = 0; i < a->nFile; i++)
      if (!audio_tv_compatible(&a->file[i], &a->native[i])) {
        audio_map_unordered(a);
        return;
      }
  if (a->nNative && a->nNative != a->nFile)
    audio_map_unordered(a);
#else
  if (!a->nNative || a->nNative == a->nFile)
    return;
  if (a->nNative > a->nFile) {
#if SB_TPK
    audio_map_languages(a);
#endif
    return;
  }
  /* For an ordered subset of the file's tracks, a mapping is safe when the earliest and
     latest possible matches agree. The file ordinal is used when the converter reads the source. */
  int first[AUDIO_MAX], i = 0;
  for (int j = 0; j < a->nNative; j++) {
    while (i < a->nFile && !audio_matches(&a->file[i], &a->native[j]))
      i++;
    if (i == a->nFile) {
#if SB_TPK
      audio_map_languages(a);
#endif
      return;
    }
    first[j] = i++;
  }
  i = a->nFile - 1;
  for (int j = a->nNative - 1; j >= 0; j--) {
    while (!audio_matches(&a->file[i], &a->native[j]))
      i--;
    if (i == first[j])
      a->map[i] = j;
    i--;
  }
#if SB_TPK
  audio_map_languages(a);
#endif
#endif
}
/* Refresh a provisional lookup while the file and TV lists load. A late
   reply must never change a track after it has been selected. */
static int want_order(const char *out[4]) {
  if (!P.langsSet || (!P.autoAudDone && P.langVersion != audiolang_version())) {
    audiolang_for(P.type, P.id, P.langPri, P.langFb);
    P.langVersion = audiolang_version();
    P.langsSet = 1;
  }
  int n = 0;
  const char *two[2] = { P.langPri, P.langFb };
  for (int k = 0; k < 2; k++) {
    if (!two[k][0])
      continue;
    out[n++] = two[k];
    const char *f = subs_lang_fallback(two[k]);
    if (f)
      out[n++] = f;
  }
  return n;
}
static int audio_file_main(const AudioTracks *a, int i) {
  int j = a->map[i];
  return aud_main_name(a->file[i].name) && (j < 0 || aud_main_name(a->native[j].name));
}
static int audio_commentary(const char *name) {
  char label[128];
  best_fold_label(name, label, sizeof label);
  return strstr(label, "comment") != NULL || has_word(label, "director");
}
static int audio_role(const MkvAudio *f, const VidTrack *v) {
  if ((f && audio_commentary(f->name)) || (v && audio_commentary(v->name)))
    return SERIES_COMMENTARY;
  if ((f && !aud_main_name(f->name)) || (v && !aud_main_name(v->name)))
    return SERIES_DESCRIPTION;
  return SERIES_MAIN;
}
static const char *audio_choice_lang(const MkvAudio *f, const VidTrack *v) {
  return f && subs_lang_name(f->lang) ? f->lang : v ? v->lang : "";
}
static const char *audio_file_lang(const AudioTracks *a, int i) {
  return audio_choice_lang(&a->file[i], a->map[i] >= 0 ? &a->native[a->map[i]] : NULL);
}
static int audio_native_quality(const VidTrack *track, unsigned pass) {
  return sound_atmos_priority(sound_codec(track->codec), track->atmos || aud_atmos_named(track->name), pass, 0);
}
static int audio_file_quality(const AudioTracks *a, int i, unsigned pass) {
  const MkvAudio *track = &a->file[i];
  int j = a->map[i], codec = sound_codec(track->codec);
  int nativeAtmos = j >= 0 && a->native[j].atmos;
  int atmos = nativeAtmos || aud_atmos_named(track->name);
#if SB_WEBOS
  if (codec == SOUND_EAC3)
    atmos = nativeAtmos || audio_file_atmos(a->file, a->nFile, i) != VID_ATMOS_UNPROVEN;
#endif
  /* Missing channel counts are common until the TV's own list arrives. */
  return track->channels >= 6 || (!track->channels && codec == SOUND_EAC3 && atmos)
             ? sound_atmos_priority(codec, atmos, pass, 0) : 0;
}
static int audio_language_rank(const char *lang, const char *const want[], int n) {
  for (int i = 0; i < n; i++)
    if (lang_match(lang, want[i]))
      return 4 - i;
  return 0;
}
/* Return a position in this file's list (or the native list when that's all we have). A remembered
   language doesn't authorize a conversion or identify a decoder index. Leave both to dts_tick. */
static int aud_copyable(const char *codec);
static int series_audio_pick(const AudioTracks *a) {
  const SeriesPrefs *p = &P.seriesPrefs;
  if (!*p->audio || P.isTrailer || P.dts.fellBack)
    return -1;
  unsigned pass = best_audio_passthrough();
  int best = -1, pick = -1;
  for (int i = 0; i < (a->nFile ? a->nFile : a->nNative); i++) {
    const MkvAudio *f = a->nFile ? &a->file[i] : NULL;
    const VidTrack *v = !f ? &a->native[i] : a->map[i] >= 0 ? &a->native[a->map[i]] : NULL;
    const char *lang = audio_choice_lang(f, v);
    int exact = lang_match(lang, p->audio);
    if ((!exact && !lang_match(lang, subs_lang_fallback(p->audio))) || audio_role(f, v) != p->role)
      continue;
    const char *codec = f ? f->codec : v->codec;
    int hidden = !v && a->nNative;
    int convert = hidden || aud_convert_needed(codec);
    int copy = SB_WEBOS && hidden && !aud_kind(codec) && aud_copyable(codec);
    if (convert && (!f || !SB_HAS_DTS || SB_WINDOWED || !file_source() ||
                    (!copy && (!dts_allowed(aud_kind(codec)) || (hidden && sound_codec_passes(sound_codec(codec), pass))))))
      continue;
    int quality = f ? audio_file_quality(a, i, pass) : audio_native_quality(v, pass);
    /* Prefer exact language, then direct playback, then playable Atmos and the file's default. */
    int score = 16 * exact + 8 * !convert + 2 * quality + (f && f->def);
    if (score > best) {
      best = score;
      pick = i;
    }
  }
  return pick;
}
static int audio_file_default(const AudioTracks *a) {
  if (!a->nFile)
    return 0;
  int remembered = series_audio_pick(a);
  if (remembered >= 0)
    return remembered;
  const char *want[4];
  int nw = want_order(want);
  int haveMain = 0, pick = 0, score = -1;
  int original = nw && !strcmp(store_get("forceOrigAudio", AUDIO_ORIGINAL_DEFAULT), "true");
  for (int i = 0; i < a->nFile; i++)
    haveMain |= audio_file_main(a, i);
  for (int i = 0; i < a->nFile; i++) {
    if (haveMain && !audio_file_main(a, i))
      continue;
    int rank = 2 * audio_language_rank(audio_file_lang(a, i), want, nw) + a->file[i].def;
    if (original && a->file[i].original)
      rank += 10; /* Explicit Matroska FlagOriginal outranks a dubbed default. */
    if (rank > score) {
      score = rank;
      pick = i;
    }
  }
  /* The original selection decides the language. Prefer playable Atmos within that language. */
  int bestQuality = -1, bestChannels = 0, bestCodec = 0, selected = pick;
  int preferCompanion = aud_convert_needed(a->file[pick].codec);
  if (!preferCompanion && !nw && strcmp(store_get("enableDefaultAudioTrack", "true"), "true"))
    return pick;
  unsigned pass = best_audio_passthrough();
  const char *lang = audio_file_lang(a, pick);
  int minChannels = a->file[pick].channels < 6 ? a->file[pick].channels : 6;
  for (int i = 0; i < a->nFile; i++) {
    const MkvAudio *track = &a->file[i];
    if (aud_convert_needed(track->codec) || (haveMain && !audio_file_main(a, i)) ||
        (i != pick && (!*lang || !lang_match(audio_file_lang(a, i), lang))))
      continue;
    int codec = sound_codec(track->codec);
    int quality = audio_file_quality(a, i, pass);
    if (i != pick && track->channels < (preferCompanion ? minChannels : 6) && !quality)
      continue;
    int channels = preferCompanion ? track->channels : 0;
    int codecRank = preferCompanion ? (codec == SOUND_EAC3 ? 2 : codec == SOUND_AC3) : 0;
    if (quality > bestQuality ||
        (quality == bestQuality && (channels > bestChannels ||
                                    (channels == bestChannels && (codecRank > bestCodec ||
                                                                 (codecRank == bestCodec && i == pick)))))) {
      bestQuality = quality;
      bestChannels = channels;
      bestCodec = codecRank;
      selected = i;
    }
  }
  return selected;
}
static int audio_native_current(void) {
  return P.curAud >= 0 ? P.curAud : video_audio_current();
}
/* Diagnostic strings are fixed, even if firmware or file metadata contains control characters or URLs. */
static const char *audio_codec_label(const char *codec) {
  const char *label = sound_codec_label(codec);
  return label ? label : codec && *codec ? "other" : "unreported";
}
static const char *audio_immersive_label(const char *value) {
  SoundImmersive kind = sound_immersive(value);
  return kind == SOUND_IMMERSIVE_ATMOS ? "Atmos" : kind == SOUND_IMMERSIVE_NONE ? "none" : "unreported";
}
static const char *dv_range_label(const char *value) {
  const char *range = fmtfacts_tv_range(value);
  static const char *const names[] = { "Dolby Vision", "SDR", "HDR", "HDR10", "HDR10+", "HLG", "Technicolor" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    if (!strcasecmp(range, names[i]))
      return names[i];
  return "";
}
#if SB_WEBOS
static VidTrack audio_current_report(void) {
  VidTrack report;
  if (!video_audio_report(&report) || (P.curAud >= 0 && report.idx != P.curAud) ||
      (P.dts.conv && (P.dts.conv != 2 || !P.dts.copyA || report.idx != 0)))
    return (VidTrack){ .idx = -1 };
  int codec = sound_codec(report.codec);
  if (report.codec[0] && codec != SOUND_EAC3 && codec != SOUND_TRUEHD &&
      sound_immersive(report.immersive) == SOUND_IMMERSIVE_ATMOS) {
    report.immersive[0] = 0;
    report.atmos = 0;
  }
  return report;
}
/* The picker can be opened after a track switch or a decoder fallback.
   Only the running source gets these observations. All strings are static. */
void player_source_playback(FmtFactsInput *in) {
  if (!P.live || P.dts.conv == 1)
    return;
  char hdr[32] = "";
  video_hdr(hdr, sizeof hdr);
  const char *range = dv_range_label(hdr);
  VidTrack report = audio_current_report();
  SoundImmersive kind = sound_immersive(report.immersive);
  int converted = P.dts.conv == 2 && !P.dts.copyA;
  const char *audio = !converted ? NULL : P.dts.outCh == 6 ? "AC3 5.1" : P.dts.outCh == 2 ? "AC3 2.0" : "AC3";
  int immersive = converted ? 0 : kind == SOUND_IMMERSIVE_ATMOS ? 1 :
                  kind == SOUND_IMMERSIVE_NONE && P.liveT0 && now_() - P.liveT0 >= 5 ? 0 : -1;
  fmtfacts_set_playback(in, P.dts.conv == 2 ? FMT_ROUTE_LOCAL : FMT_ROUTE_DIRECT, immersive,
                        *range ? range : NULL, audio);
}
#endif
static VidTrack audio_playing_report(void) {
  VidTrack report = { 0 };
#if SB_WEBOS
  report = audio_current_report();
  int idx = report.idx >= 0 ? report.idx : audio_native_current();
#else
  int idx = audio_native_current();
#endif
  if (!report.codec[0] || !report.channels) {
    VidTrack tracks[AUDIO_MAX];
    int n = video_audio_tracks(tracks, AUDIO_MAX);
    for (int i = 0; i < n; i++)
      if (tracks[i].idx == idx) {
        if (!report.codec[0])
          snprintf(report.codec, sizeof report.codec, "%s", tracks[i].codec);
        if (!report.channels)
          report.channels = tracks[i].channels;
#if SB_PREVIEW && !SB_WEBOS
        snprintf(report.immersive, sizeof report.immersive, "%s", tracks[i].immersive);
#endif
        break;
      }
  }
  if (P.dts.conv == 2 && !P.dts.copyA) {
    snprintf(report.codec, sizeof report.codec, "AC3");
    if (P.dts.outCh > 0)
      report.channels = P.dts.outCh;
    report.immersive[0] = 0; /* the converter's AC-3 output isn't a TV observation */
    report.atmos = 0;
  }
  return report;
}
static int audio_file_current(const AudioTracks *a) {
  if (P.dts.conv)
    return P.dts.convOrd;
  if (P.dts.nativeOrd)
    return P.dts.nativeOrd - 1;
  if (P.audioFilePick)
    return P.audioFilePick - 1;
  int sel = audio_native_current();
  for (int i = 0; i < a->nFile; i++)
    if (a->map[i] >= 0 && a->native[a->map[i]].idx == sel)
      return i;
  return -1;
}
#if SB_WEBOS
/* sourceInfo can fill in Atmos after the initial language selection. Revisit
   only the current language's main mix, once, while playback is starting. */
static int audio_late_atmos(const AudioTracks *a) {
  if (!P.autoAudDone || P.audioManual || P.atmosSwitched || P.audioRestarts || P.isTrailer || P.isP2p ||
      !strcmp(P.type, "tv") || !P.live || !P.liveT0 || now_() - P.liveT0 > 10 || P.dts.conv || P.dts.nativeOrd ||
      P.dts.fellBack || P.dts.pickAlt || P.dts.rescue || P.mode > 1 || P.seekT >= 0 || P.metrics.seeks ||
      P.ended || resume_pending() || video_state() != VID_PLAYING || video_settling() || video_pause_intent() ||
      video_audio_unsupported() || partyapp_active() || a->nNative < 2 ||
      strcmp(store_get("enableDefaultAudioTrack", "true"), "true") || sound_path_atmos(best_sound_path()) == 0)
    return 0;
  int idx = audio_native_current(), current = -1;
  for (int j = 0; j < a->nNative; j++)
    if (a->native[j].idx == idx)
      current = j;
  int ord = audio_file_current(a);
  if (current < 0 || (a->nFile && (ord < 0 || ord >= a->nFile || a->map[ord] != current)))
    return 0;
  const MkvAudio *f = ord >= 0 && ord < a->nFile ? &a->file[ord] : NULL;
  const VidTrack *v = &a->native[current];
  const char *lang = audio_choice_lang(f, v);
  if (!*lang || !strcasecmp(lang, "und") || audio_role(f, v) != SERIES_MAIN ||
      (*P.seriesPrefs.audio && P.seriesPrefs.role != SERIES_MAIN))
    return 0;
  VidTrack report = audio_current_report();
  if (report.idx == idx && sound_immersive(report.immersive) == SOUND_IMMERSIVE_ATMOS)
    return 0;
  unsigned pass = best_audio_passthrough();
  int quality = f ? audio_file_quality(a, ord, pass) : audio_native_quality(v, pass);
  if (quality && (now_() - P.liveT0 < 5 || report.idx != idx ||
                  sound_immersive(report.immersive) != SOUND_IMMERSIVE_NONE))
    return 0;
  int pick = -1, best = 0;
  for (int i = 0; i < (a->nFile ? a->nFile : a->nNative); i++) {
    int j = a->nFile ? a->map[i] : i;
    if (j < 0 || j == current)
      continue;
    f = a->nFile ? &a->file[i] : NULL;
    v = &a->native[j];
    if (audio_role(f, v) != SERIES_MAIN || !lang_match(lang, audio_choice_lang(f, v)) ||
        (!v->atmos && !aud_atmos_named(v->name) && !(f && aud_atmos_named(f->name))) ||
        (v->channels && v->channels < 6) || aud_convert_needed(f ? f->codec : v->codec))
      continue;
    int q = f ? audio_file_quality(a, i, pass) : audio_native_quality(v, pass);
    if (q > best) {
      best = q;
      pick = i;
    }
  }
  if (pick < 0)
    return 0;
  int next = a->native[a->nFile ? a->map[pick] : pick].idx;
  fprintf(stderr, "[sound] late Atmos candidate source=%u track=%d to=%d\n", loadGen, idx, next);
  P.atmosSwitched = 1;
  cancel_playback_probe();
  return set_audio(next, a->nFile ? pick : -1);
}
static const char *dv_named_audio(void) {
  if (P.dts.conv == 2)
    return P.dts.jocNamed ? "yes" : "no";
  MkvAudio tracks[AUDIO_MAX];
  int ord = P.audioFilePick - 1;
  int n = ord >= 0 ? mkv_audio_tracks(mkv, tracks, AUDIO_MAX) : 0;
  return ord >= 0 && ord < n ? (aud_atmos_named(tracks[ord].name) ? "yes" : "no") : "?";
}
static const char *dv_sound_path(void) {
  const SoundPath *path = best_sound_path();
  if (path->link == SOUND_LINK_INACTIVE ||
      (path->out == SOUND_OUT_UNKNOWN && !strcmp(store_get("soundSystem", "auto"), "auto")))
    return "unknown";
  return best_tv_decodes_audio() ? "TV decode expected" :
         best_audio_passthrough() & SOUND_PASS_TRUEHD ? "TrueHD passthrough allowed" : "receiver expected";
}
static const char *dv_release(const char *dev) {
  return !strncmp(dev, "LG webOS ", 9) && dev[9] && !dev[9 + strspn(dev + 9, "0123456789.")] ? dev : "unreported";
}
static const char *dv_lesson_value(const char *key) {
  int v = best_learned(key);
  return v < 0 ? "?" : v ? "yes" : "no";
}
static void dv_lesson_lines(char video[120], char audio[120]) {
  snprintf(video, 120, "dv81Fmp4=%s dv5Fmp4=%s dv81Hls=%s dv5Hls=%s hlsHevcOk=%s",
           dv_lesson_value("dv81Fmp4"), dv_lesson_value("dv5Fmp4"), dv_lesson_value("dv81Hls"),
           dv_lesson_value("dv5Hls"), dv_lesson_value("hlsHevcOk"));
  snprintf(audio, 120, "dv81Fmp4Atmos=%s dv5Fmp4Atmos=%s dv81TsAtmos=%s dv5TsAtmos=%s",
           dv_lesson_value("dv81Fmp4Atmos"), dv_lesson_value("dv5Fmp4Atmos"), dv_lesson_value("dv81TsAtmos"),
           dv_lesson_value("dv5TsAtmos"));
}
static const char *dv_observed_at(double seconds, char out[24]) {
  if (seconds < 0)
    return "unreported";
  snprintf(out, 24, "%.1f s", seconds);
  return out;
}
#endif
static void aud_format(const char *codec, int channels, char *out, size_t cap) {
  char c[32], ch[16] = "";
  snprintf(c, sizeof c, "%s", aud_codec_name(codec));
  if (!strcasecmp(c, "TRUEHD"))
    snprintf(c, sizeof c, "TrueHD");
  else
    for (char *p = c; *p; p++)
      *p = (char)toupper((unsigned char)*p);
  if (channels == 6 || channels == 8)
    snprintf(ch, sizeof ch, "%d.1", channels - 1);
  else if (channels == 1 || channels == 2)
    snprintf(ch, sizeof ch, "%d.0", channels);
  else if (channels > 0)
    snprintf(ch, sizeof ch, "%d ch", channels);
  snprintf(out, cap, "%s%s%s", c, c[0] && ch[0] ? " " : "", ch);
}
static void aud_label(const VidTrack *t, char *out, size_t cap) {
  aud_format(t->codec, t->channels, out, cap);
}
/* Give an in-flight title lookup the opening seconds to settle. Direct
   playback continues meanwhile. A saved or manual choice always wins. */
static int audio_wait_original(void) {
  return !P.autoAudDone && !P.isTrailer && !P.dts.nativeOrd && !P.dts.fellBack && !P.seriesPrefs.audio[0] &&
         now_() - P.openedAt < 2 && audiolang_pending(P.type, P.id);
}
static void auto_audio(void) {
  if (P.autoAudDone || P.dts.conv || P.dts.nativeOrd || P.dts.pickAlt || audio_wait_original())
    return; /* after a fallback dts_tick chooses */
  if (!*P.seriesPrefs.audio && strcmp(store_get("enableDefaultAudioTrack", "true"), "true"))
    return;
  if (!SB_WINDOWED && (video_audio_unsupported() || (mkv && (mkv_listed(mkv) || mkv_state(mkv) != MKV_FALLBACK))))
    return; /* dts_tick uses the file's tracks, including any the TV omits */
  const char *want[4];
  int nw = want_order(want);
  if (!nw && !*P.seriesPrefs.audio)
    return;
  AudioTracks a;
  a.nFile = 0;
  VidTrack *ts = a.native;
  int n = a.nNative = video_audio_tracks(ts, AUDIO_MAX);
  int remembered = series_audio_pick(&a);
  if (remembered >= 0) {
    set_audio(ts[remembered].idx, -1);
    return;
  }
  if (!nw)
    return;
  unsigned pass = best_audio_passthrough();
  for (int k = 0; k < nw; k++) {
    int pick = -1, hi = -1;
    for (int i = 0; i < n; i++)
      if (lang_match(ts[i].lang, want[k]) && (!*P.seriesPrefs.audio || aud_main_name(ts[i].name))) {
        int quality = audio_native_quality(&ts[i], pass);
        if (SB_WEBOS && aud_main_name(ts[i].name))
          quality += 8 + 4 * !aud_convert_needed(ts[i].codec);
        if (quality > hi) {
          hi = quality;
          pick = i;
        }
      }
    if (pick >= 0) {
      set_audio(ts[pick].idx, -1);
      return;
    }
  }
  for (int i = 0; SB_WINDOWED && i < n; i++)
    if (lang_match(ts[i].lang, "eng") && (!*P.seriesPrefs.audio || aud_main_name(ts[i].name))) {
      set_audio(ts[i].idx, -1);
      return;
    }
}
static int aud_copyable(const char *codec) {
  static const char *const formats[] = { "AC3", "EAC3", "AAC", "DTS", "TRUEHD", "MPEG/L3", "MPEG/L2", "MP3", "MP2" };
  if (sound_codec(codec) == SOUND_EAC3)
    return 1;
  codec = aud_codec_name(codec);
  for (size_t i = 0; i < sizeof formats / sizeof formats[0]; i++)
    if (!strncasecmp(codec, formats[i], strlen(formats[i])))
      return 1;
  return 0;
}
static int dv7_wanted(void);
enum { DV_AUTO, DV_DIRECT, DV_TS, DV_FMP4, DV_DVH1, DV_MUXED, DV_SUPPLEMENTAL };
static const char *const dvRouteNames[] = { "auto", "direct", "ts", "fmp4", "dvh1", "muxed", "supplemental" };
static int dv_route(void) {
  const char *v = store_get("dvRoute", "auto");
  for (int i = DV_DIRECT; i <= DV_SUPPLEMENTAL; i++)
    if (!strcmp(v, dvRouteNames[i]))
      return i;
  return DV_AUTO;
}
static int dv_auto_learns(void) {
  return dv_route() == DV_AUTO && !strcmp(store_get("atmosDeclaration", "auto"), "auto");
}
static void dv_fmp4_result(int yes) {
  if (P.dts.fmp4 != DV_FMP4 || !dv_auto_learns() || (!yes && P.dts.fmp4Refused))
    return;
  P.dts.fmp4Refused |= !yes;
  best_fmp4_result(P.dts.dv, yes);
}
static const char *dv_route_label(int route) {
  switch (route) {
  case DV_DVH1:
    return "fMP4 (dvh1)";
  case DV_MUXED:
    return "fMP4 (muxed audio)";
  case DV_SUPPLEMENTAL:
    return "fMP4 (8.1 signalling)";
  case DV_FMP4:
    return "fMP4 (dvhe)";
  default:
    return "TS";
  }
}
static void dv_profile(char out[20], int p) {
  int compat = p == 8 ? mkv_dovi_compat(mkv) : 0;
  if (p == 7 && P.dts.conv == 2 && P.dts.dvOut == 8)
    snprintf(out, 20, "7 → 8.1");
  else if (p == 8 && (compat == 1 || compat == 4))
    snprintf(out, 20, "8.%d", compat);
  else if (p > 0)
    snprintf(out, 20, "%d", p);
  else
    snprintf(out, 20, "?");
}
static void dv_report_tick(void) {
  if (P.isTrailer || !P.live || P.dts.conv == 1)
    return;
  int p = mkv_dovi(mkv, NULL);
  char hdr[32] = "";
  video_hdr(hdr, sizeof hdr);
  const char *range = dv_range_label(hdr);
  if (p <= 0 && strcmp(range, "Dolby Vision")) {
    P.dts.dvInfo[0] = 0;
    return;
  }
  char profile[20];
  dv_profile(profile, p);
  const char *route = P.dts.conv == 2 ? dv_route_label(P.dts.fmp4) : "Direct";
  VidTrack audio = audio_playing_report();
  const char *codec = audio.codec;
  if (P.dts.conv == 2)
    codec = P.dts.copyA ? P.dts.copiedCodec : "AC3";
  char line[sizeof P.dts.dvInfo];
  char source[48] = "";
  if (p > 0)
    snprintf(source, sizeof source, "DV profile %s · ", profile);
  const char *signal = P.dts.conv != 2 ? "" : P.dts.dvOut ? "DV signalled · " : "base only · ";
  snprintf(line, sizeof line, "%s · %s%sTV %s · %s · Immersive %s", route, source, signal,
           *range ? range : "unreported", audio_codec_label(codec), audio_immersive_label(audio.immersive));
  if (strcmp(P.dts.dvInfo, line)) {
    snprintf(P.dts.dvInfo, sizeof P.dts.dvInfo, "%s", line);
    fprintf(stderr, "[dv] display source=%u %s\n", loadGen, line);
  }
}
static const char *dv_lesson(int profile) {
  return profile == 5 ? "dv5Hls" : "dv81Hls";
}
static const char *dv_fmp4_lesson(int profile) {
  return profile == 5 ? "dv5Fmp4" : "dv81Fmp4";
}
static int dv_ts_allowed(int profile) {
  return dv_route() != DV_AUTO || (best_learned("hlsHevcOk") != 0 && best_learned(dv_lesson(profile)) != 0);
}
static int dv_fmp4_allowed(int profile) {
  int route = dv_route();
  return route >= DV_FMP4 || (route == DV_AUTO && best_learned(dv_fmp4_lesson(profile)) != 0);
}
static const char *audio_error(void) {
  return T("This TV can’t play this video’s sound (DTS or TrueHD)");
}
static double audio_position(void) {
  if (P.dts.conv == 1)
    return P.dts.convAt;
  if (video_has_media() && P.didResume) {
    double at = video_time();
    if (P.loadAt > 0 && at < P.loadAt - fmin(30, P.loadAt / 2))
      at = P.loadAt; /* (asked at the load, the first position not reported yet: the place is the one asked) */
    return at > 0 ? at : -1;
  }
  return P.startAt;
}
static void audio_reload_at(double at) {
  P.startAt = at;
  P.live = 0;
  P.liveT0 = 0;
  P.didResume = 0;
  P.loadAt = 0; /* (this load carries no place: try_resume jumps to P.startAt) */
  P.curAud = -1;
  audio_clear_status();
}
#if SB_WEBOS
static int audio_restart_available(void) {
  if (!P.open || !P.started || !P.live || P.closing || P.failed || P.ended || P.isTrailer || !strcmp(P.type, "tv") ||
      P.resolving || P.dts.suspended || P.dts.conv == 1 || P.dts.nativeOrd || P.dts.deferUntil ||
      P.seekT >= 0 || resume_pending() || partyapp_active() || !video_live() || !video_has_media() || video_settling())
    return 0;
  double d = dur();
  VidState state = video_state();
  return isfinite(d) && d > 0 && (state == VID_PLAYING || state == VID_PAUSED);
}
static int audio_restart_here(void) {
  /* Recheck at activation: a party can start with the Audio tray already open. */
  if (!audio_restart_available())
    return 0;
  double at = video_time();
  if ((!resume_sane(at) && at != 0) || at >= dur() || !video_restart_here(at))
    return 0;
  /* The backend owns the actual URL, pause intent and native tracks. Keep the
     file ordinal, subtitle readers, choices and delays on this same player. */
  P.autoAudDone = 1;
  P.startAt = at > 0 ? at : -1;
  P.lastPos = at;
  verify_target(at);
  P.live = 0;
  P.liveT0 = 0;
  P.reopeningNative = !P.dts.conv;
  lw_reset(&P.nl);
  if (P.dts.conv) {
    P.dts.convAt = at;
    P.dts.convT0 = now_();
    if (!P.dts.sw.done)
      sw_reset(&P.dts.sw);
    if (P.r81.on)
      P.r81.target = at;
  }
  audio_clear_status();
  fprintf(stderr, "[sound] restart=%u position=%.1f paused=%d fileTrack=%d revision=%u\n",
          ++P.audioRestarts, at, video_pause_intent(), P.dts.conv ? P.dts.convOrd : P.audioFilePick - 1,
          P.soundRevision);
  return 1;
}
#if SB_STARFISH
/* A fallback is still the same source. Preserve pictured so that a second
   failure cannot silently advance to another source. Watch the replacement
   load and verify the clock before writing progress again. */
static void native_after_starfish(double at) {
  P.nlGaveUp = 0;
  P.errAt = P.liveT0 = P.steadyAt = 0;
  lw_reset(&P.nl);
  P.reopeningNative = P.pictured;
  P.diagFallback = "Starfish to native";
  P.metricsNext = 0;
  P.metrics.running = P.metrics.buffering = 0;
  P.live = 0;
  if (at > 0 || P.pictured)
    P.didResume = 1;
  verify_target(at);
  audio_clear_status();
}
#endif
/* The original opening watchdog retires once the film has shown a picture.
   Manual restarts and automatic decoder changes need a fresh timeout. */
static int native_restart_timed_out(VidState state) {
  if (!P.reopeningNative)
    return 0;
  if (P.failed || P.dts.conv || video_live() || state == VID_ERROR || state == VID_ENDED) {
    P.reopeningNative = 0;
    return 0;
  }
  return lw_tick(&P.nl, now_(), video_load_generation(), video_buffered_end(),
                 state == VID_PAUSED || video_pause_intent());
}
#endif
static HlsConvStats dv_proxy_stats(void) {
  HlsConvStats s = hls_conv_stats();
  s.playlists += P.dts.priorProxy.playlists;
  s.inits += P.dts.priorProxy.inits;
  s.video += P.dts.priorProxy.video;
  s.audio += P.dts.priorProxy.audio;
  s.cuts += P.dts.priorProxy.cuts;
  if (!s.packError[0])
    snprintf(s.packError, sizeof s.packError, "%s", P.dts.priorProxy.packError);
  return s;
}
static int dv_container_flags(int route) {
  if (route < DV_FMP4)
    return 0;
  return HC_FMP4 | (route == DV_DVH1 ? HC_DVH1 : route == DV_MUXED ? HC_MUXED :
                    route == DV_SUPPLEMENTAL ? HC_SUPPLEMENTAL : 0);
}
static void audio_open_conversion(void) {
  P.dts.priorProxy = dv_proxy_stats();
  if (P.r81.on) { /* (#81: the file has Cues, only out of LG's reach; one stream, never segments) */
    hls_conv_start(P.url, P.dts.convOrd, HC_CONTINUOUS | (P.dts.copyA ? HC_COPYAUDIO : 0));
    return;
  }
  int flags =
      (mkv_has_index(mkv) == 0 ? HC_NOINDEX : 0) | (P.dts.dv == 7 ? HC_DV81 : 0) | (P.dts.copyA ? HC_COPYAUDIO : 0);
  if (P.dts.keepDv81 && !P.dts.baseOnly)
    flags |= HC_KEEP_DV81;
  /* A TV that has already refused HEVC segments can still read continuous TS. */
  if (P.dts.rescue && P.dts.hevc && best_learned("hlsHevcOk") == 0)
    flags |= HC_CONTINUOUS;
  if (P.dts.rescue && mkv_file_kind(mkv) == MKV_FILE_MP4) {
    /* The TV can fail before it reports any audio, or omit a track. FFmpeg
       knows the actual codec once it reads the sample table. */
    unsigned pass = best_audio_passthrough();
    int mode = best_dts_mode(), force = getenv("SB_DTS_CONVERT") != NULL;
    flags |= HC_AUTOAUDIO;
    if (sb_rescue_convert_audio("DTS", pass, mode, force))
      flags |= HC_CONVERT_DTS;
    if (sb_rescue_convert_audio("TRUEHD", pass, mode, force))
      flags |= HC_CONVERT_TRUEHD;
  }
  if (P.dts.fmp4) {
    flags |= dv_container_flags(P.dts.fmp4);
    fprintf(stderr, "[dv] trying %s for profile %d\n", dv_route_label(P.dts.fmp4), P.dts.dv);
  }
  hls_conv_start(P.url, P.dts.convOrd, flags);
}
static void live_reload(void);
static void live_hold(void);
static void play_or_resume(void) {
  if (stop_blocked_playback(P.altTried ? P.alt : P.url))
    return;
  if (P.lv.state == LV_HELD) { /* its connection went while it was paused: back to the live edge */
    lv_go(&P.lv, now_());
    live_reload();
    return;
  }
  if (!P.dts.suspended) {
    video_play();
    return;
  }
  P.dts.suspended = 0;
  P.dts.conv = 1;
  P.dts.convT0 = now_();
  P.r81.paused = 0;
  P.r81.clkGen = 0;
  video_unload();
  audio_reload_at(P.dts.convAt);
  audio_open_conversion();
}
static void r81_fail(const char *why);
/* 8.1 already has the right picture. A sound-only conversion may carry its
   verified signal through TS without entering the profile 7 conversion path. */
static int keep_dv81(int route, int profile, int compat, int el, int display) {
  return display && profile == 8 && compat == 1 && !el && route != DV_DIRECT && !P.r81.on && !P.dts.rescue &&
         !P.dts.baseOnly && (route != DV_AUTO || (!best_dv_prefer() && dv_ts_allowed(8)));
}
static int audio_convert_start(int ord, int copy, int dv, const char *why, int ddCompat) {
  if (ord < 0 || P.dts.fellBack || !file_source() || strncmp(P.url, "http", 4) || !hls_conv_available())
    return 0;
  char vc[32] = "";
  if (P.r81.on || P.dts.rescue)
    dv = 0; /* copy the picture, no Dolby Vision retries */
  if (P.prompt.k == PR_DV_ATMOS)
    dismiss_prompt();
  int route = dv_route(), fmp4 = 0;
  int prepared = 0;
#if SB_WEBOS
  prepared = dv == 8 && copy && P.probe81 == ord + 1;
  if (prepared) {
    fmp4 = P.probeRoute == DV_TS ? 0 : P.probeRoute;
    P.probe81 = 0;
  } else if (ddCompat) {
    prepared = 1;
    P.probeDD = 0;
  } else
    cancel_playback_probe();
#endif
  if (dv == 8 && !copy)
    dv = 0; /* an explicit switch to converted audio uses the sound-only TS policy below */
  if (!prepared && dv && copy && mkv_has_index(mkv) != 0 && dv_fmp4_allowed(dv))
    fmp4 = route == DV_AUTO ? DV_FMP4 : route;
  if (dv && !fmp4 && !dv_ts_allowed(dv)) {
    if (copy)
      return 0;
    dv = 0;
  }
  int hevc = dv || (mkv_video_codec(mkv, vc, sizeof vc) ? strstr(vc, "HEVC") != NULL
                                                       : !strcmp(P.sourceFormat.codec, "HEVC"));
  /* (Convert in Settings tries the sound anyway; Auto and a sound copied for Dolby Vision keep the "no") */
  int forced = hevc && best_learned("hlsHevcOk") == 0 && !P.r81.on && !P.dts.rescue && !fmp4;
  if (forced && !(dv && route != DV_AUTO) && (copy || best_dts_mode() != 1))
    return 0;
  if (P.r81.on)
    P.r81.paused = video_pause_intent();
  int el = 0, profile = mkv_dovi(mkv, &el);
  char hdr[32] = "";
  if (video_has_media())
    video_hdr(hdr, sizeof hdr);
  const char *before = dv_range_label(hdr);
  const TvCaps *caps = best_caps();
  P.dts.keepDv81 = dv == 8 || (!dv && keep_dv81(route, profile, mkv_dovi_compat(mkv), el,
                                                (caps && caps->dv) || !strcmp(before, "Dolby Vision")));
  if (profile > 0)
    fprintf(stderr, "[dv] input source=%u file=%d compat=%d before=%s route=%s keep81=%d\n", loadGen, profile,
            mkv_dovi_compat(mkv), *before ? before : "unreported", dvRouteNames[route], P.dts.keepDv81);
  P.dts.forced = forced && mkv_has_index(mkv) == 1; /* (one stream, not segments: not what the "no" is about) */
  P.dts.ddCompat = ddCompat;
  P.dts.convAt = P.dts.rescue && P.loadAt > 0 ? P.loadAt : audio_position();
  P.dts.conv = 1;
  P.dts.deferUntil = 0;
  P.dts.convOrd = ord;
  P.dts.hevc = hevc;
  P.dts.convT0 = now_();
  P.dts.dv = dv;
  P.dts.fmp4 = fmp4;
  P.dts.joc = 0;
  P.dts.copiedCodec[0] = 0;
  P.dts.copyA = copy;
  P.dts.outCh = 0;
  P.dts.indexed = P.dts.played = 0;
  P.dts.dvOut = 0;
  P.dts.dvTried = 1;
  P.autoAudDone = 1;
  if (video_state() != VID_IDLE)
    video_unload();
  audio_reload_at(P.dts.convAt);
  P.dts.nativeOrd = 0;
  if (!prepared)
    audio_open_conversion();
  const char *pic = dv == 7 ? ", Dolby Vision 7 as 8.1" : "";
  if (dv == 8)
    pic = ", Dolby Vision 8.1";
  if (dv == 5)
    pic = ", Dolby Vision 5";
  fprintf(stderr, "[dts] audio track %d %s (%s%s) at %.0f s\n", ord, copy ? "copied" : "converted", why, pic,
          P.dts.convAt);
  if (P.dts.rescue && !P.pictured)
    toast(T("Trying compatibility playback…"), 3000, NULL);
  else if (!copy)
    toast(T("Converting the sound for this TV…"), 4000, NULL);
  refresh_tray(3);
  return 1;
}
static int audio_convert(int ord, int copy, int dv, const char *why) {
  return audio_convert_start(ord, copy, dv, why, 0);
}
/* ---- Dolby Vision profile 7 (Blu-ray remuxes: a base layer, an enhancement layer and the RPU in one track). A TV
   with Dolby Vision shows such a file as HDR10 only; converted here to single-layer profile 8.1 (the enhancement
   layer dropped, each RPU rewritten, the base layer as it is) it shows as Dolby Vision, through the same pipeline from
   local HLS, with the audio track copied (converted when this TV can't decode it). Only for an http file whose head
   says profile 7, on a TV with Dolby Vision, with the setting on, and unless this TV has shown that HEVC from local
   HLS fails or that the converted picture still shows as HDR10. Anything that fails plays the file as before.
   A profile 5 picture (web copies, no enhancement layer) goes the same way with its RPU as it is: it has no HDR10
   base layer to fall back on, so a TV that doesn't read Dolby Vision from Matroska shows it as a plain picture with
   wrong colours (washed out, green). Profile 5 has a lesson of its own, "dv5Hls": what the TV did with a profile 7
   picture says nothing about it, and the other way round. dv7_wanted gives the profile to send (7, 5) or 0 ---- */
/* what the TV says of the original stream playing now: 1 Dolby Vision, 0 anything else, -1 not known (nothing playing
   from the file, the TV doesn't report it, or the local stream is what plays) */
static int native_shows_dv(void) {
  char h[32];
  if (P.dts.conv || video_state() != VID_PLAYING || !video_live() || !video_hdr(h, sizeof h))
    return -1;
  return strcasestr(h, "dolby") != NULL;
}
static int dv7_wanted(void) {
  if (!file_source() || strncmp(P.url, "http", 4) || !hls_conv_available())
    return 0;
  int route = dv_route();
  if (route == DV_DIRECT)
    return 0;
  const TvCaps *c = best_caps();
  if (!c || !c->dv)
    return 0;
  int el = 0, p = mkv_dovi(mkv, &el);
  if (p != 7 && !(p == 5 && !el))
    return 0;
  if (route != DV_AUTO)
    return p;
  if (p == 5 && best_native_dv_mkv(plat_device_name()))
    return 0;
  if (p == 7 && (!strcmp(store_get("dv7Convert", "true"), "false") || best_dv_prefer()))
    return 0; /* (a profile 7 picture stays as it is: HDR10 on the TV) */
  if (p == 5) {
    /* (a profile 5 picture that already shows as Dolby Vision stays as it is; when the TV doesn't say, only
       "dv5Convert" sends it through the local stream) */
    int shown = native_shows_dv();
    if (shown == 1 || (shown < 0 && strcmp(store_get("dv5Convert", "false"), "true")))
      return 0;
  }
  return dv_ts_allowed(p) || dv_fmp4_allowed(p) ? p : 0;
}
static int dv7_convert(const AudioTracks *a, int ord, const char *why) {
  int dv = P.dts.dvTried ? 0 : dv7_wanted();
  if (!dv)
    return 0;
  P.dts.dvTried = 1;
  const MkvAudio *track = &a->file[ord];
  int codec = sound_codec(track->codec);
  if (codec == SOUND_TRUEHD && sound_codec_passes(codec, best_audio_passthrough()))
    return 0; /* TrueHD passthrough uses native playback */
  if (dv == 7 && dv_route() == DV_AUTO && best_tv_decodes_audio() && codec == SOUND_EAC3 &&
      aud_atmos_named(track->name) && !strcmp(store_get("dvAtmosPreference", "auto"), "atmos"))
    return 0;
  int kind = aud_kind(track->codec);
  int copy = !aud_convert_needed(track->codec) && aud_copyable(track->codec);
  return (copy || dts_allowed(kind)) && audio_convert(ord, copy, dv, why);
}
#if SB_WEBOS
/* An 8.1 MKV can play as HDR10 even on a Dolby Vision TV. Keep the original
   decoder running while the converter verifies the base layer, RPU and index.
   Only one attempt, early in playback. No picture or sound re-encoding. */
static int dv81_route(void) {
  if (P.dts.conv || P.dts.fellBack || P.dts.rescue || P.dts.nativeOrd || P.dts.deferUntil ||
      P.r81.on || P.altTried || P.viaApp || P.isTrailer || P.isHls || P.isP2p || !strcmp(P.type, "tv") ||
      P.failed || !P.live || !P.autoAudDone || !P.liveT0 || P.audioRestarts || P.metrics.seeks ||
      P.mode > 1 || P.ended || P.closing || SL.tv || resume_pending() || P.seekT >= 0 || P.audioManual)
    return 0;
  double age = now_() - P.liveT0;
  if (age < 3 || age > 12 || video_state() != VID_PLAYING || !video_live() || video_settling() ||
      video_pause_intent() || !resume_sane(video_time()) || partyapp_active())
    return 0;
  int el = 0;
  if (mkv_dovi(mkv, &el) != 8 || el || mkv_dovi_compat(mkv) != 1 || mkv_has_index(mkv) != 1 ||
      strncmp(P.url, "http", 4) || !hls_conv_available())
    return 0;
  int route = dv_route();
  const TvCaps *caps = best_caps();
  if (!caps || !caps->dv || route == DV_DIRECT)
    return 0;
  if (route != DV_AUTO)
    return route;
  VidDolbyReport tv;
  video_dolby_report(&tv);
  const char *range = dv_range_label(tv.hdr);
  if (best_dv_prefer() || tv.firstDolbyAt >= 0 || (strcmp(range, "HDR10") && strcmp(range, "HDR")))
    return 0;
  int ts = dv_ts_allowed(8);
  if (ts && best_learned("dv81Hls") == 1 && best_learned("dv81Fmp4") != 1)
    return DV_TS;
  return dv_fmp4_allowed(8) ? DV_FMP4 : ts ? DV_TS : 0;
}
static int dv81_track(const AudioTracks *a, int route) {
  int ord = audio_file_current(a);
  if (ord < 0 || ord >= a->nFile || a->map[ord] < 0)
    return -1;
  const VidTrack *native = &a->native[a->map[ord]];
  if (audio_native_current() != native->idx || video_audio_unsupported())
    return -1;
  const MkvAudio *track = &a->file[ord];
  int codec = sound_codec(track->codec);
  if (codec == SOUND_EAC3 && dv_route() == DV_AUTO) {
    const char *pref = store_get("dvAtmosPreference", "auto");
    if (!strcmp(pref, "atmos"))
      return -1;
    if (!strcmp(pref, "auto") && best_learned(route == DV_TS ? "dv81TsAtmos" : "dv81Fmp4Atmos") == 0) {
      VidTrack report = audio_current_report();
      if (native->atmos || sound_immersive(report.immersive) == SOUND_IMMERSIVE_ATMOS ||
          aud_atmos_named(track->name))
        return -1; /* don't trade away working Atmos on a known-bad route */
    }
  }
  return codec == SOUND_EAC3 || codec == SOUND_AC3 || !strncasecmp(aud_codec_name(track->codec), "AAC", 3) ? ord : -1;
}
/* #14: some webOS 5.6 sets lose sound on plain DD+ 5.1 while Direct video
   keeps playing. Only consider an early switch with explicit TV evidence.
   Keep Direct playing until the converter confirms the actual file and track. */
static int audio_copy_route(const MkvAudio *track);
static int dd_compat_track(AudioTracks *a) {
  if (!P.liveT0 || now_() - P.liveT0 > 8 || !file_source() || !mkv || P.isP2p || P.viaApp || P.altTried ||
      P.dts.conv || P.dts.fellBack || P.dts.rescue || P.dts.pickAlt || P.r81.on || P.probe81 || P.reopeningNative ||
      P.audioManual || P.audioRestarts || P.metrics.seeks || P.mode > 1 || SL.tv || strncmp(P.url, "http", 4))
    return -1;
  const char *device = plat_device_name();
  if (!device || strncmp(device, "LG webOS 5.6.", sizeof "LG webOS 5.6." - 1) ||
      !audio_restart_available() || video_state() != VID_PLAYING || video_pause_intent() ||
      video_audio_unsupported() || !resume_sane(video_time()) || !hls_conv_available() ||
      strcmp(store_get("soundSystem", "auto"), "auto") || best_dts_mode() == 2)
    return -1;
#if SB_STARFISH
  if (video_starfish_active())
    return -1;
#endif
  char hdr[32] = "";
  VidTrack t = audio_playing_report();
  const TvCaps *caps = best_caps();
  if (t.idx < 0 || t.idx != audio_native_current() || sound_codec(t.codec) != SOUND_EAC3 || t.channels != 6 ||
      sound_immersive(t.immersive) != SOUND_IMMERSIVE_NONE || t.atmos || (caps && caps->noac3) ||
      !video_hdr(hdr, sizeof hdr) || strcmp(dv_range_label(hdr), "SDR") || aud_atmos_named(P.sourceFormat.audio))
    return -1;
  audio_read(a);
  int mp4 = mkv_file_kind(mkv) == MKV_FILE_MP4;
  int ord = mp4 ? 0 : audio_file_current(a);
  if (mp4) {
    if (a->nNative != 1 || a->nFile)
      return -1;
  } else if (!P.autoAudDone || ord < 0 || ord >= a->nFile || a->map[ord] < 0 ||
             sound_codec(a->file[ord].codec) != SOUND_EAC3 || audio_copy_route(&a->file[ord]) != 0 ||
             audio_file_atmos(a->file, a->nFile, ord) != VID_ATMOS_UNPROVEN)
    return -1;
  const VidTrack *v = &a->native[mp4 ? 0 : a->map[ord]];
  return v->idx == t.idx && !v->atmos && !aud_atmos_named(v->name) &&
         sound_immersive(v->immersive) != SOUND_IMMERSIVE_ATMOS ? ord : -1;
}
static void dd_compat_tick(void) {
  if (P.probe81 || (!P.probeDD && (P.ddTried || !P.live || !P.liveT0 || now_() - P.liveT0 > 8)))
    return;
  AudioTracks a;
  int ord = dd_compat_track(&a);
  if (ord < 0 || (P.probeDD && (P.probeDD != ord + 1 || P.probeGen != video_load_generation() ||
                                now_() - P.probeAt > 5))) {
    if (P.probeDD)
      cancel_playback_probe();
    return;
  }
  if (!P.probeDD) {
    P.ddTried = 1;
    P.probeDD = ord + 1;
    P.probeGen = video_load_generation();
    P.probeAt = now_();
    fprintf(stderr, "[sound] source=%u checking DD+ 5.1 compatibility track=%d\n", loadGen, ord);
    hls_conv_start(P.url, ord, 0);
    return;
  }
  HlsConvInfo ci;
  char url[256];
  int st = hls_conv_poll(url, sizeof url, NULL, 0, &ci);
  if (!st)
    return;
  /* MP4 has no independent file-to-TV mapping here. Never guess an ordinal
     if the file contains an additional soundtrack the TV didn't list. */
  if (st < 0 || ci.audioTracks != (a.nFile ? a.nFile : 1) || ci.dvIn || ci.joc || ci.copiedAudio ||
      ci.inCh != 6 || ci.outCh != 6 || sound_codec(ci.acodec) != SOUND_EAC3 || ci.dur <= video_time() + 5 ||
      (!strcmp(ci.vcodec, "hevc") && best_learned("hlsHevcOk") == 0)) {
    fprintf(stderr, "[sound] source=%u keeping Direct after DD+ check\n", loadGen);
    cancel_playback_probe();
    return;
  }
  if (!audio_convert_start(ord, 0, 0, "webOS 5.6 DD+ compatibility", 1)) {
    hls_conv_stop();
    P.probeDD = 0;
    return;
  }
  P.dts.prevPick = ord + 1;
  if (!a.nFile) {
    P.dts.nOriginal = 1;
    P.dts.original[0] = a.native[0];
  }
  P.metricsNext = 0;
}
/* Called from the once-per-second player tick. A seek, track change, late
   Dolby report or new load abandons the probe without touching playback. */
static int dv81_ready(void) {
  if (P.dts.dvTried && !P.probe81)
    return 0;
  int route = dv81_route();
  if (!route) {
    cancel_playback_probe();
    return 0;
  }
  AudioTracks a;
  audio_read(&a);
  int ord = dv81_track(&a, route);
  if (ord < 0) {
    cancel_playback_probe();
    return 0;
  }
  if (!P.probe81) {
    P.dts.dvTried = 1;
    P.probe81 = ord + 1;
    P.probeGen = video_load_generation();
    P.probeRoute = route;
    P.probeAt = now_();
    int flags = HC_COPYAUDIO | HC_KEEP_DV81 | dv_container_flags(route);
    fprintf(stderr, "[dv] input source=%u checking 8.1 via %s track=%d\n", loadGen, dv_route_label(route), ord);
    hls_conv_start(P.url, ord, flags);
    return 0;
  }
  if (P.probeGen != video_load_generation() || P.probe81 != ord + 1 || route != P.probeRoute || now_() - P.probeAt > 6) {
    cancel_playback_probe();
    return 0;
  }
  HlsConvInfo ci;
  char url[256];
  int status = hls_conv_poll(url, sizeof url, NULL, 0, &ci);
  if (status > 0 && ci.indexed && !ci.continuous && ci.dvIn == 8 && ci.dvOut == 8 && ci.copiedAudio &&
      ci.dur > video_time() + 5)
    return 1;
  if (status) {
    fprintf(stderr, "[dv] output source=%u keeping Direct, 8.1 probe=%d sent=%d\n", loadGen, status,
            status > 0 ? ci.dvOut : 0);
    cancel_playback_probe();
  }
  return 0;
}
#endif
/* A stream whose text says Dolby Vision from a Blu-ray (a remux, FEL / MEL) on a TV with Dolby Vision: the first load
   waits for the file's head (a moment), so a profile 7 picture starts converted instead of switching after a second */
static int dv7_defer_wanted(void) {
  if (!file_source() || strncmp(P.url, "http", 4) || !hls_conv_available())
    return 0;
  /* (the profile isn't known yet: waiting pays when either profile could start converted) */
  int route = dv_route();
  if (route == DV_DIRECT)
    return 0;
  int p7 = (route != DV_AUTO || (strcmp(store_get("dv7Convert", "true"), "false") && !best_dv_prefer())) &&
           (dv_ts_allowed(7) || dv_fmp4_allowed(7));
  int modern = best_native_dv_mkv(plat_device_name());
  int p5 = (route != DV_AUTO || (!modern && !strcmp(store_get("dv5Convert", "false"), "true"))) &&
           (dv_ts_allowed(5) || dv_fmp4_allowed(5));
  if (!p7 && !p5)
    return 0;
  const TvCaps *c = best_caps();
  if (!c || !c->dv)
    return 0;
  return (p7 && P.sourceFormat.dv7Hint) || (p5 && P.sourceFormat.dvProfile == 5);
}
static void audio_restore_native(int ord, double at) {
  if (P.r81.on) {
    r81_fail("the converted stream did not play");
    return;
  }
  P.dts.priorProxy = dv_proxy_stats();
#if SB_WEBOS || SB_PREVIEW
  P.diagFallback = "Direct file";
#endif
  hls_conv_stop();
  if (P.prompt.k == PR_DV_ATMOS)
    dismiss_prompt();
  P.dts.saveAudio = 0;
  int fromDD = P.dts.ddCompat;
  P.dts.ddCompat = 0;
  int restoring = P.dts.ordinalCopy;
  if (restoring) {
    /* Never pause the original file waiting for an index known to be absent. */
    ord = P.dts.prevPick - 1;
    P.dts.ordinalCopy = 0;
    P.dts.prevPick = 0;
    P.dts.fellBack = 1;
    P.audioFilePick = ord + 1;
    if (!P.dts.played && !resume_sane(at))
      at = P.dts.convAt;
    toast(T("Audio track unavailable"), 4000, NULL);
  }
  int from81 = P.dts.dv == 8;
  if (from81 && !resume_sane(at))
    at = P.dts.convAt;
  P.dts.conv = 0;
  P.dts.dv = P.dts.fmp4 = P.dts.joc = 0;
  P.dts.nativeOrd = ord + 1;
  P.dts.nativeUntil = now_() + 20;
  audio_reload_at(at);
  if (P.dts.fellBack || from81) {
    P.dts.pickAlt = !fromDD && (restoring || !P.dts.copyA);
    P.dts.pickAltAt = now_();
    pl_load_resume(P.url); /* protect the position until the native load confirms it */
#if SB_WEBOS
    if ((from81 || fromDD) && !P.failed) {
      lw_reset(&P.nl);
      P.reopeningNative = 1;
    }
#endif
  } else
    pl_load(P.url);
  if (P.dts.nativeOrd && !restoring && !fromDD)
    video_pause(); /* wait for the chosen track before resuming the original container */
  refresh_tray(3);
}
static int dv_retry_ts(void) {
  if (!P.dts.fmp4 || P.dts.dv == 8)
    return 0;
  int retry = dv_ts_allowed(P.dts.dv);
#if SB_WEBOS || SB_PREVIEW
  if (!P.diagError)
    P.diagError = DIAG_ERROR_CONVERSION;
  P.diagFallback = retry ? "MPEG-TS" : "Direct file";
#endif
  fprintf(stderr, "[dv] %s failed, trying %s\n", dv_route_label(P.dts.fmp4),
          retry ? "MPEG-TS" : "the original file");
  if (!retry)
    return 0;
  double at = audio_position();
  if (P.prompt.k == PR_DV_ATMOS)
    dismiss_prompt();
  video_unload();
  audio_reload_at(at);
  P.dts.conv = 1;
  P.dts.fmp4 = P.dts.joc = P.dts.played = P.dts.indexed = 0;
  P.dts.convAt = at;
  P.dts.convT0 = now_();
  audio_open_conversion();
  return 1;
}
static void audio_unavailable(void) {
  toast(T("Audio track unavailable"), 4000, NULL);
}
/* The sound couldn't be converted (refused, the converter failed or took too long): the original stream the TV's own
   way rather than no film. Its decoder may play the track after all; else dts_tick picks one of the file's tracks the
   TV plays; else the picture runs without sound. Once per playback, and nothing is converted again in it. reload: the
   original isn't playing (unloaded for the conversion, or not loaded yet) and is loaded at `at`; else it plays on */
static void dts_fallback_native(int reload, double at, const char *why) {
  if (P.r81.on) {
    r81_fail(why);
    return;
  }
  if (P.dts.fellBack)
    return; /* (once: nothing converts after a fallback, so nothing calls it again) */
#if SB_WEBOS || SB_PREVIEW
  P.diagFallback = "Direct file";
  if (!P.diagError)
    P.diagError = DIAG_ERROR_CONVERSION;
#endif
  P.dts.priorProxy = dv_proxy_stats();
  hls_conv_stop(); /* (a converter's late answer is dropped with it) */
  P.dts.conv = 0;
  P.dts.dv = P.dts.fmp4 = P.dts.joc = 0;
  P.dts.copyA = 0;
  P.dts.nativeOrd = 0;
  P.dts.deferUntil = 0;
  P.dts.fellBack = 1;
  P.dts.pickAlt = 1;
  P.dts.pickAltAt = now_();
  P.dts.warned = 1; /* this toast says it: not the TV's refusal on top */
  fprintf(stderr, "[dts] falling back to native audio%s\n", reload ? "" : ", in the current session");
  toast(T("Playing the sound as it is: it may be silent on this TV"), 6000, NULL);
  if (reload) {
    P.autoAudDone = 0;
    P.audioFilePick = P.dts.prevPick; /* a track picked in Audio failed: the one before it */
    if (video_state() != VID_IDLE)
      video_unload();
    audio_reload_at(at);
    pl_load_resume(P.url);
  }
  P.dts.prevPick = 0;
  P.dts.saveAudio = 0;
  refresh_tray(3);
}
/* Only native tracks and supported passthrough formats are candidates after a converter failure. */
static int audio_fallback_codec(const char *codec, unsigned pass) {
  return codec[0] && (!aud_kind(codec) || sound_codec_passes(sound_codec(codec), pass));
}
static int audio_native_playable(const AudioTracks *a) {
  const char *want[4];
  unsigned pass = best_audio_passthrough();
  int nw = want_order(want), pick = -1, score = -1, haveMain = 0;
  for (int i = 0; i < a->nNative; i++)
    haveMain |= audio_fallback_codec(a->native[i].codec, pass) && aud_main_name(a->native[i].name);
  for (int i = 0; i < a->nNative; i++) {
    const VidTrack *track = &a->native[i];
    if (!audio_fallback_codec(track->codec, pass) || (haveMain && !aud_main_name(track->name)))
      continue;
    int rank = 4 * audio_language_rank(track->lang, want, nw) + audio_native_quality(track, pass);
    if (rank > score) {
      score = rank;
      pick = track->idx;
    }
  }
  return pick;
}
static int audio_file_rank(const AudioTracks *a, int i, unsigned pass, const char *const want[], int nw) {
  return 8 * audio_language_rank(audio_file_lang(a, i), want, nw) + 2 * audio_file_quality(a, i, pass) + a->file[i].def;
}
static int audio_file_playable(const AudioTracks *a) {
  const char *want[4];
  unsigned pass = best_audio_passthrough();
  int nw = want_order(want), pick = -1, score = -1, haveMain = 0;
  for (int i = 0; i < a->nFile; i++)
    haveMain |= a->map[i] >= 0 && audio_fallback_codec(a->file[i].codec, pass) && audio_file_main(a, i);
  for (int i = 0; i < a->nFile; i++) {
    const MkvAudio *track = &a->file[i];
    if (a->map[i] < 0 || !audio_fallback_codec(track->codec, pass) || (haveMain && !audio_file_main(a, i)))
      continue;
    int rank = audio_file_rank(a, i, pass, want, nw);
    if (rank > score) {
      score = rank;
      pick = i;
    }
  }
  return pick;
}
static void remember_audio(const MkvAudio *f, const VidTrack *v) {
  seriesprefs_audio(&P.seriesPrefs, audio_choice_lang(f, v), audio_role(f, v));
}
static void manual_audio_begin(void) {
#if SB_WEBOS
  P.audioManual = 1;
  cancel_playback_probe();
#endif
}
static int manual_audio(const MkvAudio *f, const VidTrack *v, int ord) {
  manual_audio_begin();
  if (!set_audio(v->idx, ord))
    return 0;
  remember_audio(f, v);
  return 1;
}
static void audio_picture_started(void) {
  if (P.dts.played || video_state() == VID_ERROR || video_audio_unsupported())
    return;
  if (P.dts.saveAudio) {
    if (video_state() != VID_PLAYING)
      return;
    P.dts.saveAudio = 0;
    MkvAudio tracks[AUDIO_MAX];
    int n = mkv_audio_tracks(mkv, tracks, AUDIO_MAX);
    if (P.dts.convOrd >= 0 && P.dts.convOrd < n)
      remember_audio(&tracks[P.dts.convOrd], NULL);
  }
  P.dts.played = 1;
}
#if SB_WEBOS
/* Use the original MKV ordinal when LG hides the
   track or reports contradictory metadata. Only carry through formats
   supported by the existing copy path. Never guess another language. */
static int audio_copy_route(const MkvAudio *track) {
  char codec[32];
  if (!file_source() || P.isP2p || P.altTried || P.dts.fellBack || P.dts.nativeOrd || P.dts.deferUntil ||
      P.dts.conv || !P.live || !P.didResume || P.seekT >= 0 || video_settling() || partyapp_active() ||
      !mkv_listed(mkv) || !aud_copyable(track->codec) || aud_kind(track->codec) ||
      !mkv_video_codec(mkv, codec, sizeof codec) || (!strstr(codec, "AVC") && !strstr(codec, "HEVC")))
    return -1;
  int el = 0, profile = mkv_dovi(mkv, &el);
  if (profile <= 0)
    return 0;
  if (dv_route() == DV_DIRECT)
    return -1;
  if (profile == 8 && !el && mkv_dovi_compat(mkv) == 1 && mkv_has_index(mkv) == 1)
    return 8;
  int dv = dv7_wanted();
  return dv ? dv : -1;
}
#endif
static int audio_previous_file(const AudioTracks *a) {
  int sel = audio_native_current();
  for (int i = 0; i < a->nFile; i++)
    if (a->map[i] >= 0 && a->native[a->map[i]].idx == sel)
      return i + 1;
  return 0;
}
#if SB_WEBOS
/* The wanted track is out of reach: the listed one nearer to the wanted languages than the one the TV began with. */
static int audio_listed_instead(const AudioTracks *a) {
  const char *want[4];
  int nw = want_order(want), alt = audio_file_playable(a), cur = audio_previous_file(a) - 1;
  int now = cur >= 0 ? audio_language_rank(audio_file_lang(a, cur), want, nw) : 0;
  return alt >= 0 && audio_language_rank(audio_file_lang(a, alt), want, nw) > now ? alt : -1;
}
static int audio_copy_file(const AudioTracks *a, int ord, int manual) {
  int dv = audio_copy_route(&a->file[ord]);
  if (dv < 0)
    return 0;
  int prev = audio_previous_file(a);
  int alt = manual ? -1 : audio_listed_instead(a);
  if (alt >= 0)
    prev = alt + 1; /* (nobody chose what the TV began with) */
  if (!audio_convert(ord, 1, dv, manual ? "manual file track without native match" : "preferred file track hidden"))
    return 0;
  if (manual)
    manual_audio_begin();
  P.dts.prevPick = prev;
  P.dts.ordinalCopy = 1;
  P.dts.saveAudio = manual;
  return 1;
}
#endif
static void audio_file_select(int ord) {
  AudioTracks a;
  audio_read(&a);
  if (ord < 0 || ord >= a.nFile)
    return;
  int kind = aud_kind(a.file[ord].codec), j = a.map[ord];
  const VidTrack *v = j >= 0 ? &a.native[j] : NULL;
#if SB_WEBOS
  const char *lang = subs_lang_name(audio_choice_lang(&a.file[ord], v));
  fprintf(stderr, "[sound] manual source=%u file=%d/%d language=%s codec=%s channels=%d native=%d count=%d\n",
          loadGen, ord, a.nFile, lang ? lang : "unknown", audio_codec_label(a.file[ord].codec),
          a.file[ord].channels, v ? v->idx : -1, a.nNative);
  if (!v && !P.dts.conv)
    for (int i = 0; i < a.nNative && i < 8; i++) {
      const VidTrack *t = &a.native[i];
      const char *tag = subs_lang_name(t->lang);
      fprintf(stderr, "[sound] candidate index=%d language=%s codec=%s channels=%d\n",
              t->idx, tag ? tag : "unknown", audio_codec_label(t->codec), t->channels);
    }
#endif
  if (P.dts.conv && ord == P.dts.convOrd) {
    manual_audio_begin();
    if (P.dts.played)
      remember_audio(&a.file[ord], v);
    else
      P.dts.saveAudio = 1;
    return;
  }
  if (SB_HAS_DTS && !SB_WINDOWED && !P.dts.fellBack &&
      (aud_convert_needed(a.file[ord].codec) ||
       (j < 0 && (dts_allowed(kind) || extra_audio(a.file[ord].codec)) &&
        !sound_codec_passes(sound_codec(a.file[ord].codec), best_audio_passthrough())))) {
    int prev = P.dts.conv ? P.dts.prevPick : audio_previous_file(&a);
    if (!audio_convert(ord, 0, P.dts.dv ? P.dts.dv : dv7_wanted(), "selected in Audio")) {
      audio_unavailable();
      return;
    }
    P.dts.ordinalCopy = 0;
    P.dts.prevPick = prev;
  } else if (P.dts.conv) {
    if (!aud_copyable(a.file[ord].codec) || !audio_convert(ord, 1, P.dts.dv, "selected in Audio")) {
      if (P.r81.on || P.dts.rescue || P.dts.ordinalCopy) {
        audio_unavailable(); /* keep playing the working stream */
        return;
      }
      manual_audio_begin();
      audio_restore_native(ord, audio_position());
      return;
    }
  } else {
    if (v && manual_audio(&a.file[ord], v, ord))
      return;
#if SB_WEBOS
    if (audio_copy_file(&a, ord, 1))
      return;
#endif
    audio_unavailable();
    return;
  }
  manual_audio_begin();
  P.dts.saveAudio = 1;
}
static void audio_select(int id) {
  if (id >= FILE_AUDIO_ID) {
    audio_file_select(id - FILE_AUDIO_ID);
  } else if (!P.dts.conv) {
    VidTrack tracks[AUDIO_MAX];
    int n = video_audio_tracks(tracks, AUDIO_MAX);
    for (int i = 0; i < n; i++)
      if (tracks[i].idx == id) {
        if (!manual_audio(NULL, &tracks[i], -1))
          audio_unavailable();
        return;
      }
  }
}
static int audio_selected_id(const AudioTracks *a) {
  if (!a->nFile)
    return audio_native_current();
  int ord = audio_file_current(a);
  return ord >= 0 ? FILE_AUDIO_ID + ord : -1;
}
static void audio_id(int key, char *out, size_t cap) {
  if (key >= FILE_AUDIO_ID)
    snprintf(out, cap, "file:%d", key - FILE_AUDIO_ID);
  else
    snprintf(out, cap, "%d", key);
}
static TrackOrder audio_order_key(const AudioTracks *a, int i, const char *const want[], int nw) {
  const MkvAudio *f = a->nFile ? &a->file[i] : NULL;
  const VidTrack *v = !f ? &a->native[i] : a->map[i] >= 0 ? &a->native[a->map[i]] : NULL;
  const char *lang = audio_choice_lang(f, v);
  const char *name = f && *f->name ? f->name : v ? v->name : "";
  int codec = sound_codec(f ? f->codec : v->codec);
  int immersive = (v && (v->atmos || sound_immersive(v->immersive) == SOUND_IMMERSIVE_ATMOS)) ||
                  aud_atmos_named(name);
  int atmos = immersive && (codec == SOUND_EAC3 ||
                            (codec == SOUND_TRUEHD && sound_codec_passes(codec, best_audio_passthrough())));
  return (TrackOrder){ .role = audio_role(f, v), .language = audio_language_rank(lang, want, nw),
                       .atmos = atmos };
}
static const char *audio_converted_label(void) {
  return P.dts.outCh == 6 ? T("Dolby Digital 5.1 (converted)") :
         P.dts.outCh == 2 ? T("Dolby Digital 2.0 (converted)") : T("Dolby Digital (converted)");
}
static int audio_row(const AudioTracks *a, int i, char *label, size_t cap, char *detail, size_t detailCap) {
  const MkvAudio *file = a->nFile ? &a->file[i] : NULL;
  const VidTrack *v = !file ? &a->native[i] : a->map[i] >= 0 ? &a->native[a->map[i]] : NULL;
  const char *lang = audio_choice_lang(file, v);
  if (!*lang && file && strcasecmp(file->lang, "und"))
    lang = file->lang;
  const char *name = file && file->name[0] ? file->name : v ? v->name : "";
  const char *ln = lang_name(lang);
  if (*ln || *lang)
    snprintf(label, cap, "%s", *ln ? ln : lang);
  else
    snprintf(label, cap, "%s %d", T("Audio"), i + 1);
  char fmt[48];
  if (file)
    aud_format(file->codec, file->channels, fmt, sizeof fmt);
  else
    aud_label(v, fmt, sizeof fmt);
  TrackOrder key = audio_order_key(a, i, NULL, 0);
  const char *codec = file ? file->codec : v->codec;
  int converted = file && P.dts.conv == 2 && !P.dts.copyA && i == P.dts.convOrd;
  int named = key.atmos || aud_atmos_named(name);
  int immersive = key.atmos ? 1 : -1;
#if SB_WEBOS
  /* Names, sourceInfo and declarations can guide selection. Only audioInfo
     for this playing track can confirm what LG currently reports. */
  immersive = -1;
  if (a->report.idx >= 0 && ((v && v->idx == a->report.idx) ||
                             (file && P.dts.conv == 2 && P.dts.copyA && i == P.dts.convOrd))) {
    SoundImmersive actual = sound_immersive(a->report.immersive);
    immersive = actual == SOUND_IMMERSIVE_ATMOS ? 1 : actual == SOUND_IMMERSIVE_NONE ? 0 : -1;
  }
#endif
  FmtChip format;
  fmtfacts_track(codec, file ? file->channels : v->channels, immersive, named, &format);
  const char *shown = format.text[0] ? format.text : fmt; /* "DD 5.1", never a raw codec id such as "ac3" */
  if (converted)
    snprintf(detail, detailCap, "%s · %s", audio_converted_label(), T("No Atmos"));
#if SB_WEBOS
  else if (sound_codec(codec) == SOUND_TRUEHD && aud_convert_needed(codec) && file_source() && !P.dts.fellBack &&
           (named || (sound_codec(P.sourceFormat.audio) == SOUND_TRUEHD && strstr(P.sourceFormat.audio, "Atmos"))))
    snprintf(detail, detailCap, "TrueHD · %s", T("AC-3 conversion removes Atmos"));
#endif
  else if (key.role == 2 || named || immersive == 1) {
    int commentary = key.role == 2;
    snprintf(detail, detailCap, "%s%s%s", commentary ? T("Commentary") : "", commentary && *shown ? " · " : "",
             shown);
  }
  else if (!*name || !strcasecmp(name, label) || (file && !strcasecmp(name, aud_codec_name(file->codec))) ||
           (*fmt && !strncasecmp(name, fmt, strlen(fmt))))
    snprintf(detail, detailCap, "%s", shown); /* a name that only repeats the format */
  else if (!*shown)
    snprintf(detail, detailCap, "%s", name);
  else
    snprintf(detail, detailCap, "%s · %s", name, shown);
  return file ? FILE_AUDIO_ID + i : v->idx;
}
#if SB_WEBOS
static int dv_immersive_stable(const VidTrack *track, unsigned gen, double now) {
  if (sound_immersive(track->immersive) == SOUND_IMMERSIVE_UNKNOWN) {
    P.dts.immersiveAt = 0;
    return 0; /* An absent field says nothing about what the TV rendered. */
  }
  if (!P.dts.immersiveAt || gen != P.dts.immersiveGen || track->idx != P.dts.immersiveTrack ||
      strcasecmp(P.dts.immersive, track->immersive)) {
    P.dts.immersiveAt = now;
    P.dts.immersiveGen = gen;
    P.dts.immersiveTrack = track->idx;
    snprintf(P.dts.immersive, sizeof P.dts.immersive, "%s", track->immersive);
    return 0;
  }
  return now - P.dts.immersiveAt >= 3;
}
#endif
static void dv_immersive_tick(void) {
#if SB_WEBOS
  if (P.dts.ordinalCopy || !dv_auto_learns() || !P.dts.dv || !P.dts.copyA || !P.liveT0 || now_() - P.liveT0 < 5 ||
      !best_tv_decodes_audio())
    return;
  if (!P.dts.joc || video_state() != VID_PLAYING || !video_live())
    return;
  VidTrack track = audio_current_report();
  if (!dv_immersive_stable(&track, video_load_generation(), now_()))
    return;
  int profile5 = P.dts.dv == 5;
  const char *lesson =
      P.dts.fmp4 ? (profile5 ? "dv5Fmp4Atmos" : "dv81Fmp4Atmos") : (profile5 ? "dv5TsAtmos" : "dv81TsAtmos");
  int atmos = sound_immersive(track.immersive) == SOUND_IMMERSIVE_ATMOS;
  if (best_learned(lesson) != atmos)
    best_learn(lesson, atmos);
  if (atmos || profile5 || P.mode > 1 || P.seekT >= 0 || P.ended || P.prompt.k || P.ssOn || partyapp_active())
    return;
  const char *pref = store_get("dvAtmosPreference", "auto");
  if (!strcmp(pref, "atmos"))
    audio_restore_native(P.dts.convOrd, audio_position());
  else if (!strcmp(pref, "auto") && !P.dismissed[PR_DV_ATMOS])
    dv_ask_preference();
#endif
}
static void rescue_failed(void) {
  fprintf(stderr, "[player] compatibility playback failed during %s\n", P.dts.conv == 1 ? "open" : "playback");
  P.dts.priorProxy = dv_proxy_stats();
  hls_conv_stop();
  P.dts.conv = P.dts.copyA = 0;
  P.dts.fellBack = 1;
  fail(T("This TV couldn’t play this video. Try another source"));
}
/* The range reader already renewed the redirect and retried the request. Changing
   audio or picture formats cannot fix an unreachable destination. */
static int conversion_input_exhausted(HlsConvStats s) {
  return (P.dts.inputRetried && s.inputError) ||
         ((s.inputError == NR_NET || s.inputError == NR_TIMEOUT) && redirect_status(s.inputHttp));
}
static void conversion_disconnected(void) {
  P.dts.priorProxy = dv_proxy_stats();
  fprintf(stderr, "[dts] input unavailable source=%u result=%d http=%d played=%d\n", loadGen,
          P.dts.priorProxy.inputError, P.dts.priorProxy.inputHttp, P.dts.played);
  streams_invalidate_cache();
  hls_conv_stop();
  P.dts.conv = 0;
  fail(T("The connection to the stream dropped"));
}
/* While converting, every retry keeps the same source audio ordinal. */
static void dts_conv_tick(void) {
  if (P.dts.conv == 1) {
    char url[256], why[160];
    HlsConvInfo ci;
    /* the whole opening, a Dolby Vision retry included (convT0 is set once for it); P2P: the file's parts come slower
     */
    if (now_() - P.dts.convT0 > (P.isP2p ? 60 : 30) / (P.dts.forced ? 2 : 1)) {
      const char *whyTimeout = "the converter took too long to open the file";
      if (!P.r81.on && !P.dts.ordinalCopy && conversion_input_exhausted(hls_conv_stats())) {
        conversion_disconnected();
        return;
      }
#if SB_WEBOS || SB_PREVIEW
      P.diagError = DIAG_ERROR_TIMEOUT;
#endif
      if (P.dts.rescue) {
        rescue_failed();
        return;
      }
      if (dv_retry_ts())
        return;
      if (P.dts.copyA && (P.dts.dv || P.dts.ordinalCopy)) {
        audio_restore_native(P.dts.convOrd, P.dts.convAt);
        return;
      }
      dts_fallback_native(1, P.dts.convAt, whyTimeout);
      return;
    }
    int st = hls_conv_poll(url, sizeof url, why, sizeof why, &ci);
    if (!st)
      return;
    if (st < 0 && P.r81.on) {
      r81_fail(why);
      return;
    }
    if (st > 0 && P.r81.on && (!ci.indexed || P.dts.convAt >= ci.dur)) { /* (#81: seeks need the file's index) */
      r81_fail(!ci.indexed ? "the converter found no index" : "the place is past the converted stream's end");
      return;
    }
    if (st < 0) {
      if (!P.dts.ordinalCopy && conversion_input_exhausted(hls_conv_stats())) {
        conversion_disconnected();
        return;
      }
#if SB_WEBOS || SB_PREVIEW
      P.diagError = DIAG_ERROR_CONVERSION;
#endif
      if (P.dts.rescue) {
        rescue_failed();
        return;
      }
      fprintf(stderr, "[dts] converter failed to open audio track %d\n", P.dts.convOrd);
      if (dv_retry_ts())
        return;
      if (P.dts.copyA) {
        audio_restore_native(P.dts.convOrd, P.dts.convAt);
      } else if (P.dts.dv == 7) { /* (profile 5 has no such retry: the stream would be the same) */
#if SB_WEBOS || SB_PREVIEW
        P.diagFallback = "Re-stream without Dolby Vision conversion";
#endif
        P.dts.dv = 0;
        audio_open_conversion();
      } else {
        dts_fallback_native(1, P.dts.convAt, why);
      }
      return;
    }
    if ((P.dts.ordinalCopy && !ci.copiedAudio) ||
        (P.dts.dv == 8 && (!ci.indexed || ci.continuous || ci.dvIn != 8 || ci.dvOut != 8 || !ci.copiedAudio))) {
      audio_restore_native(P.dts.convOrd, P.dts.convAt);
      return;
    }
    P.dts.conv = 2;
    sw_reset(&P.dts.sw);
    P.dts.sw.done = ci.dvIn == 5; /* profile 5 has no HDR10 base picture */
    P.dts.copyA = ci.copiedAudio;
    P.dts.joc = P.dts.jocNamed = P.dts.jocComplexity = 0;
    if (P.dts.copyA) {
      snprintf(P.dts.copiedCodec, sizeof P.dts.copiedCodec, "%s", ci.acodec);
      MkvAudio tracks[AUDIO_MAX];
      int n = mkv_audio_tracks(mkv, tracks, AUDIO_MAX);
      P.dts.jocNamed = sound_codec(ci.acodec) == SOUND_EAC3 && P.dts.convOrd >= 0 && P.dts.convOrd < n &&
                      aud_atmos_named(tracks[P.dts.convOrd].name);
      P.dts.jocComplexity = ci.joc;
      P.dts.joc = P.dts.jocComplexity || P.dts.jocNamed;
    }
    P.dts.outCh = ci.outCh;
    P.dts.indexed = ci.indexed && !ci.continuous; /* (HLS segments) */
    P.dts.played = 0;
    refresh_tray(3);
    P.dts.hevc = strstr(ci.vcodec, "hevc") != NULL;
#if SB_WEBOS || SB_PREVIEW
    snprintf(P.diagVideoCodec, sizeof P.diagVideoCodec, "%s", ci.vcodec);
#endif
    /* (the codec the converter found decides: HEVC known only now clears the "no" all the same when its picture runs;
       a name that said HEVC for H.264, or one stream rather than segments (not what the "no" is about): the usual
       wait) */
    P.dts.forced = !P.dts.fmp4 && P.dts.hevc && P.dts.indexed && best_dts_mode() == 1 && best_learned("hlsHevcOk") == 0;
    P.dts.convT0 = now_();
    P.dts.okAt = 0;
    fprintf(stderr, "[dts] track=%d %s input=%s output=%s channels=%d at=%.1f\n", P.dts.convOrd,
            P.dts.indexed ? "segments" : "continuous", audio_codec_label(ci.acodec),
            P.dts.copyA ? "copy" : "AC3 (no Atmos)", ci.outCh, P.dts.convAt);
    P.dts.dvOut = ci.dvOut;
    if (ci.dvIn)
      fprintf(stderr, "[dv] output source=%u route=%s file=%d sent=%d audio=%s->%s\n", loadGen,
              dv_route_label(P.dts.fmp4), ci.dvIn, ci.dvOut, audio_codec_label(ci.acodec),
              P.dts.copyA ? "copy" : "AC3");
    P.dts.dvSeen = 0;
    P.dts.dvAt = 0;
    if (P.r81.on) { /* (#81: begins at the place itself; held as asked until the stream's clock says so) */
      pl_buffer();
      video_load_timed_at(url, ci.dur, P.dts.convAt, P.r81.paused);
      P.didResume = 1;
      verify_target(P.dts.convAt);
      fprintf(stderr, "[player] #81: one converted stream (picture copied, %s) from %.0f s\n",
              P.dts.copyA ? "sound copied" : "sound converted", P.dts.convAt);
    } else if (P.dts.indexed)
      pl_load(url);
    else
      pl_load_timed(url, ci.dur);
#if SB_WEBOS
    video_audio_atmos_hint(0, P.dts.copyA && sound_codec(ci.acodec) == SOUND_EAC3,
                           ci.joc ? VID_ATMOS_PACKET : P.dts.joc ? VID_ATMOS_NAME : VID_ATMOS_UNPROVEN);
#endif
    return;
  }
  if (P.dts.conv == 2 && video_state() == VID_PLAYING && video_live())
    audio_picture_started();
  char why[160];
  if ((P.dts.rescue || P.dts.ddCompat || P.dts.ordinalCopy || (P.dts.copyA && P.dts.dv)) && hls_conv_pack_failure(why, sizeof why)) {
    dts_conv_failed(why, 0);
    return;
  }
  if (P.dts.conv == 2 && !P.dts.fmp4 && P.dts.hevc && P.dts.indexed && dv_auto_learns() &&
      best_learned("hlsHevcOk") != 1) { /* HEVC in local HLS: plays here or not, learned once (a conversion that
                                           plays replaces the "no") */
    if (video_state() == VID_PLAYING && video_live()) {
      if (!P.dts.okAt)
        P.dts.okAt = now_();
      else if (now_() - P.dts.okAt >= 3) {
        best_learn("hlsHevcOk", 1);
        P.dts.forced = 0;
      }
    } else
      P.dts.okAt = 0;
  }
  if (P.dts.conv == 2 && P.dts.dv && !P.dts.dvSeen) { /* the converted picture: Dolby Vision on screen, or HDR10 all the
                                                         same (then not converted again here) */
    if (video_state() == VID_PLAYING && video_live()) {
      if (!P.dts.dvAt)
        P.dts.dvAt = now_();
      else if (now_() - P.dts.dvAt >= 3) {
        char h[32];
        if (video_hdr(h, sizeof h)) {
          P.dts.dvSeen = 1;
          int yes = !strcmp(dv_range_label(h), "Dolby Vision");
          fprintf(stderr, "[dv] the TV shows the converted picture as %s\n", dv_range_label(h));
          /* (profile 5 is learned only when the stream went out signalled as profile 5; shown as anything but Dolby
             Vision, "none" too, it brings nothing on this TV) */
          if (P.dts.fmp4) {
            dv_fmp4_result(yes);
            if (!yes && dv_route() == DV_AUTO) {
              if (!dv_retry_ts())
                audio_restore_native(P.dts.convOrd, audio_position());
              return;
            }
          } else if (dv_auto_learns() && (P.dts.dv == 5 ? P.dts.dvOut == 5 : (yes || strcasestr(h, "hdr"))))
            best_learn(dv_lesson(P.dts.dv), yes);
          if (!P.dts.fmp4 && !yes && P.dts.copyA && (P.dts.dv == 5 || dv_route() == DV_AUTO))
            audio_restore_native(P.dts.convOrd, audio_position());
        } else if (now_() - P.dts.dvAt >= 15)
          P.dts.dvSeen = 1;
      }
    } /* (this TV doesn't say) */
    else
      P.dts.dvAt = 0;
  }
  dv_immersive_tick();
}
/* the TV's player refused the HLS segments' video format (webOS: 201, or a codec named); any other error says nothing
   about the TV. videoErr: the TV's player gave an error (not a timeout, not the sound refused) */
static int hls_video_refused(const char *why, int videoErr) {
  if (!videoErr || video_audio_unsupported())
    return 0;
  if (tv_code(why, 201, 201))
    return 1;
  if (P.dts.fmp4 || P.dts.dv == 5)
    return strcasestr(why, "video codec or format not supported") || strcasestr(why, "unsupported video codec") ||
           strcasestr(why, "video codec not supported");
  return strcasestr(why, "codec") != NULL;
}
static void retry_conversion(double at) {
  video_unload();
  audio_reload_at(at);
  P.errAt = 0;
  P.dts.conv = 1;
  P.dts.convAt = at;
  P.dts.convT0 = now_();
  P.dts.played = 0;
  audio_open_conversion();
}
static int retry_input(double at, int result) {
  return result != NR_CHANGED && P.dts.played && !P.dts.inputRetried && !P.isP2p && !P.altTried && resume_sane(at) &&
         !video_pause_intent() && !partyapp_active() && strcmp(P.type, "tv");
}
static void dts_conv_failed(const char *why, int videoErr) {
#if SB_WEBOS || SB_PREVIEW
  if (videoErr)
    diag_remember_native_error();
  else
    P.diagError = DIAG_ERROR_CONVERSION;
#endif
  if (P.dts.ddCompat) {
    double at = P.dts.played ? audio_position() : P.dts.convAt;
    P.dts.fellBack = 1;
    fprintf(stderr, "[sound] source=%u DD+ compatibility failed, returning to Direct\n", loadGen);
    audio_restore_native(P.dts.convOrd, resume_sane(at) ? at : P.lastPos);
    return;
  }
  if (P.dts.rescue) {
    rescue_failed();
    return;
  }
  if (P.r81.on) { /* (#81: no retry, no original stream) */
    r81_fail(why);
    return;
  }
  double at = audio_position();
  HlsConvStats proxy = hls_conv_stats();
  if (P.dts.ordinalCopy && !P.dts.played && proxy.inputError) {
    audio_restore_native(P.dts.convOrd, P.dts.convAt);
    return;
  }
  if (!P.dts.played && conversion_input_exhausted(proxy)) {
    conversion_disconnected();
    return;
  }
  if (P.dts.dv == 8 && !P.dts.played && proxy.inputError) {
    audio_restore_native(P.dts.convOrd, P.dts.convAt);
    return;
  }
  if (proxy.inputError && !video_audio_unsupported()) {
    if (P.loadAt > 0 || !resume_sane(at))
      at = P.loadAt > 0 ? P.loadAt : P.lastPos;
    int retry = retry_input(at, proxy.inputError);
    fprintf(stderr, "[dts] range interrupted source=%u result=%d http=%d at=%.1f played=%d retry=%d\n", loadGen,
            proxy.inputError, proxy.inputHttp, at, P.dts.played, retry);
    if (retry) {
      P.dts.inputRetried = 1;
      retry_conversion(at);
    } else
      conversion_disconnected();
    return;
  }
  fprintf(stderr, "[dts] local stream failed source=%u track=%d played=%d audioRefused=%d\n", loadGen, P.dts.convOrd,
          P.dts.played, video_audio_unsupported());
  char packError[160];
  int codecRefused = hls_video_refused(why, videoErr) && !hls_conv_pack_failure(packError, sizeof packError);
  if (!P.dts.copyA && P.dts.keepDv81 && !P.dts.baseOnly && P.dts.dvOut == 8 && !P.dts.played && codecRefused) {
    fprintf(stderr, "[dv] output source=%u TV refused DV 8.1, retrying base picture\n", loadGen);
    P.dts.baseOnly = 1;
    retry_conversion(at);
    return;
  }
  int refused = dv_auto_learns() && codecRefused;
  if (P.dts.fmp4) {
    if (refused)
      dv_fmp4_result(0);
    if (!dv_retry_ts())
      audio_restore_native(P.dts.convOrd, at);
    return;
  }
  if ((P.dts.dv == 7 || P.dts.dv == 8) && refused)
    best_learn("dv81Hls", 0);
  /* (profile 5 only when the TV refused the picture before any: a sound refused, another error or a timeout is this
     film's trouble, not the TV's) */
  else if (P.dts.dv == 5 && P.dts.dvOut == 5 && !P.dts.played && refused &&
           best_learned("dv5Hls") != 1)
    best_learn("dv5Hls", 0);
  if (P.dts.copyA) {
    audio_restore_native(P.dts.convOrd, at);
    return;
  }
  if (P.dts.dv == 7) {
#if SB_WEBOS || SB_PREVIEW
    P.diagFallback = "Re-stream without Dolby Vision conversion";
#endif
    P.dts.dv = 0;
    retry_conversion(at);
    return;
  }
  /* HEVC from local HLS doesn't play here: learned only when the TV's player refused the HLS segments' video format
     before any picture (webOS: 201, or a codec named). Any other error (a source that broke off, a file it couldn't
     open, a timeout) says nothing about the TV */
  if (P.dts.hevc && P.dts.indexed && !P.dts.played && !P.dts.dv && refused)
    best_learn("hlsHevcOk", 0);
  dts_fallback_native(1, at, why);
}
/* A stall is not a decoder failure. Keep the conversion if we cannot resume the original with a usable soundtrack.
   The TV's current track list belongs to the converter, so choose an ordinal from the original file. */
static int dts_stall_track(const AudioTracks *a) {
  int ord = P.dts.convOrd;
  if (P.dts.ddCompat)
    return ord;
  if (ord < 0 || ord >= a->nFile)
    return -1;
  int mode = best_dts_mode();
  int forceDts = mode == 1 || (mode != 2 && getenv("SB_DTS_CONVERT"));
  if (forceDts && aud_kind(a->file[ord].codec) == 1)
    return -1;
  const TvCaps *c = best_caps();
  unsigned pass = best_audio_passthrough();
  const char *want[4];
  int nw = want_order(want), pick = -1, score = -1;
  for (int i = 0; i < a->nFile; ++i) {
    if (P.dts.copyA ? i != ord : (i == ord || !audio_file_main(a, i)))
      continue;
    const char *codec = a->file[i].codec;
    int kind = sound_codec(codec);
    if (!aud_copyable(codec) || !audio_fallback_codec(codec, pass) || (forceDts && aud_kind(codec) == 1) ||
        (c && ((kind == SOUND_AC3 && c->noac3) || (kind == SOUND_EAC3 && c->noeac3))))
      continue;
    if (P.dts.copyA || i + 1 == P.dts.prevPick)
      return i;
    int rank = audio_file_rank(a, i, pass, want, nw);
    if (rank > score) {
      score = rank;
      pick = i;
    }
  }
  return pick;
}
/* Only optional conversions can return to the original file. In particular, #81 and startup rescue already know
   the TV could not play it. No stalls teach a codec lesson or trigger another converter attempt. */
static int dts_stall_tick(VidState vs) {
  if (P.dts.conv != 2 || P.dts.sw.done || P.failed || P.dts.fellBack || P.r81.on || P.dts.rescue ||
      !P.dts.indexed || P.isP2p || P.altTried || P.dts.dv == 5 || P.dts.dvOut == 5)
    return -1;
  int excused = (vs != VID_PLAYING && vs != VID_BUFFERING) || !P.live || !P.didResume || P.loadAt > 0 ||
                P.seekT >= 0 || video_settling() || video_pause_intent() || !video_live() || !video_clock_seen();
  if (!sw_tick(&P.dts.sw, now_(), vs == VID_BUFFERING, excused))
    return -1;
  int index = mkv_index_kind(mkv);
  if (P.dts.forced || index == MKV_IDX_CHAINED || index == MKV_IDX_ABSENT || !video_has_media() ||
      (P.dts.dv && (!dv_auto_learns() || !strcmp(store_get("dvAtmosPreference", "auto"), "vision"))))
    return -1;
  AudioTracks a;
  audio_read(&a);
  int track = dts_stall_track(&a);
  double at = audio_position();
  if (track < 0 || !resume_sane(at))
    return -1;
  P.dts.fellBack = 1; /* also locks out conversion when the TV reports its native tracks late */
  P.lastPos = at;
  return track;
}
/* the TV's own DTS track is surely the one playing, so what it does says what the TV decodes: Origin picked it itself
   (what the TV first reports isn't reliable) and the file has no DTS or TrueHD track the TV leaves out of its list
   (webOS reports a hidden one as its first track) */
static int dts_native_sure(const AudioTracks *a, int j) {
  if (j < 0 || P.curAud < 0 || P.curAud != a->native[j].idx || !mkv || !mkv_listed(mkv) || !a->nFile)
    return 0; /* (and the file's own track list read: without it a hidden track can't be ruled out) */
  for (int i = 0; i < a->nFile; i++)
    if (a->map[i] < 0 && aud_kind(a->file[i].codec))
      return 0;
  return 1;
}
static void dts_tick(void) {
  if (P.failed || P.isTrailer)
    return;
#if SB_WEBOS
  if (P.reopeningNative && !P.dts.nativeOrd)
    return; /* The new decoder's empty list doesn't mean the selected track is missing. */
#endif
  int listed = mkv_listed(mkv);
  if (listed != P.audioFileListed) {
    P.audioFileListed = listed;
    P.infoKey[0] = 0;
    refresh_tray(3);
  }
  if (P.dts.conv) {
    dts_conv_tick();
    return;
  }
  /* A startup error belongs to #81 and the bounded rescue below. A late track list mustn't
     start a normal conversion that would send us back to the failed file. */
  if (SB_WEBOS && !P.pictured && !P.isP2p && !P.altTried &&
      (video_state() == VID_ERROR || P.r81.holding || P.r81.release))
    return;
  if (SB_WINDOWED || P.dts.deferUntil || audio_wait_original() || (mkv && !listed && mkv_state(mkv) != MKV_FALLBACK))
    return;
  AudioTracks a;
  audio_read(&a);
  if (a.nNative != P.audioNativeCount) {
    P.audioNativeCount = a.nNative;
    refresh_tray(3);
  }
#if SB_WEBOS
  if (audio_late_atmos(&a)) {
    refresh_tray(3);
    return;
  }
#endif
  int ord = a.nFile ? audio_file_current(&a) : -1;
  if (a.nFile && !P.autoAudDone && !P.dts.nativeOrd && !P.audioFilePick)
    ord = audio_file_default(&a);
  if (ord >= a.nFile)
    ord = -1;
  int j = ord >= 0 ? a.map[ord] : -1, unsup = video_audio_unsupported();
  int initial = !P.autoAudDone || P.dts.nativeOrd;
  if (ord < 0) {
    for (int i = 0, sel = audio_native_current(); i < a.nNative; i++)
      if (a.native[i].idx == sel) {
        j = i;
        break;
      }
  }
  const char *codec = ord >= 0 ? a.file[ord].codec : j >= 0 ? a.native[j].codec : "";
  int kind = aud_kind(codec), pass = sound_codec_passes(sound_codec(codec), best_audio_passthrough());
  /* the TV listed its tracks only after the 15 s below, with none chosen then: chosen now, once */
  int late = P.dts.lateList && a.nNative;
  if (late) {
    P.dts.lateList = 0;
    P.dts.pickAlt = 1;
  }
  /* after a fallback, once the TV lists its tracks (15 s at most; the picture doesn't wait for it) */
  if (P.dts.pickAlt && (a.nNative || now_() - P.dts.pickAltAt > 15)) {
    P.dts.pickAlt = 0;
    /* the sound that couldn't be converted, or a track the TV doesn't list: one it plays (a late list always: webOS
       may report a hidden track as its first, so the one shown as current proves nothing) */
    if ((kind && !pass) || j < 0 || late) {
      int alt = a.nFile ? audio_file_playable(&a) : -1, idx = alt >= 0 ? a.native[a.map[alt]].idx : -1;
      if (alt < 0) /* (none of the file's matched surely: the TV's own list, by its codecs) */
        idx = audio_native_playable(&a);
      if (idx >= 0) {
        fprintf(stderr, "[dts] after the fallback: track %d, which the TV plays\n", alt >= 0 ? alt : idx);
        set_audio(idx, alt);
        refresh_tray(3);
        return;
      }
      P.autoAudDone = 1; /* none: the TV's own choice stays (not switched below to the track that failed) */
      P.audioFilePick = 0;
      if (P.dts.noAlt != 2)
        P.dts.noAlt = 1;
      P.dts.lateList = !a.nNative; /* (the TV's list not there yet: looked at again when it comes) */
      refresh_tray(3);
      return;
    }
  }
  /* no track the TV plays in its list, and the TV says so with the picture running: the film plays on without sound
     (the TV's own choice may still play, on a receiver too: only its refusal says it doesn't) */
  if (P.dts.noAlt == 1 && !P.dts.lateList && unsup && video_live() && video_state() == VID_PLAYING) {
    P.dts.noAlt = 2;
    fprintf(stderr, "[dts] no sound this TV plays: the picture plays on\n");
    toast(T("This TV can’t play this film’s sound. The picture plays on"), 6000, NULL);
  }
  int hidden = ord >= 0 && j < 0 && (a.nNative || video_live() || unsup);
  int rejected = !P.dts.nativeOrd && unsup && (hidden || (j >= 0 && audio_native_current() == a.native[j].idx));
  if (SB_HAS_DTS && !P.dts.fellBack &&
      ((dts_allowed(kind) && (aud_convert_needed(codec) || (hidden && !pass) || rejected)) ||
       (rejected && extra_audio(codec)))) {
    if (kind == 1 && !pass && !best_dts_mode() && rejected && dts_native_sure(&a, j) && dv_auto_learns())
      best_learn("dts", 0); /* (only the TV's own DTS track, surely the one playing, refused) */
    if (ord < 0 && !a.nFile) {
      ord = j; /* the platform supplied the complete list for this container */
      P.dts.nOriginal = a.nNative;
      memcpy(P.dts.original, a.native, a.nNative * sizeof a.native[0]);
    }
    if (!audio_convert(ord, 0, dv7_wanted(), rejected ? "native audio refused" : "selected track needs conversion"))
      dts_fallback_native(0, 0, "conversion refused"); /* (nothing was unloaded: the original plays on) */
    return;
  }
  if (ord >= 0 && (kind != 1 || j >= 0) && !P.dts.nativeOrd && dv7_convert(&a, ord, "read from the file"))
    return;
#if SB_WEBOS
  /* Some LG decoders never list the preferred mix. Wait for the TV's own
     list (it can come after the picture) and resume to settle, then try the actual file ordinal once.
     Never trigger a late change or a reload just for an unknown language. */
  if (initial && hidden && a.nNative && !kind && !P.dts.nativeOrd && !P.dts.pickAlt && !P.dts.fellBack &&
      !P.audioManual && P.live && P.didResume && P.liveT0 && now_() - P.liveT0 >= 1) {
    const char *want[4];
    int nw = want_order(want);
    int preferred = series_audio_pick(&a) == ord ||
                    (nw && (audio_language_rank(a.file[ord].lang, want, nw) ||
                            (a.file[ord].original && !strcmp(store_get("forceOrigAudio", AUDIO_ORIGINAL_DEFAULT), "true"))));
    if (preferred && a.nFile > 1 && now_() - P.liveT0 < 5 && !P.metrics.seeks && !video_pause_intent() &&
        audio_copy_file(&a, ord, 0))
      return;
    P.autoAudDone = 1;
    int alt = audio_listed_instead(&a);
    if (alt >= 0)
      set_audio(a.native[a.map[alt]].idx, alt);
    refresh_tray(3);
  }
#endif
  if (initial && ord >= 0 && j >= 0) {
    if (P.dts.nativeOrd || unsup || audio_native_current() != a.native[j].idx) {
      if (set_audio(a.native[j].idx, ord)) {
        refresh_tray(3);
        return;
      }
      if (!P.dts.nativeOrd)
        P.autoAudDone = 1;
    } else {
#if SB_WEBOS
      audio_hint_file(a.native[j].idx, a.file, a.nFile, ord);
#endif
      P.autoAudDone = 1;
      P.audioFilePick = ord + 1;
      refresh_tray(3);
    }
  }
  if (P.dts.nativeOrd && now_() >= P.dts.nativeUntil) { /* the track never came: the film plays on with the TV's */
    P.dts.nativeOrd = 0;
    P.autoAudDone = 1;
    audio_unavailable();
    video_play();
    refresh_tray(3);
    return;
  }
  if (unsup && (kind != 1 || dts_allowed(kind)) && !P.dts.warned && !P.dts.fellBack) {
    P.dts.warned = 1;
    toast(audio_error(), 6000, NULL);
  }
  /* (no "yes" is learned from a DTS track playing: the TV doesn't confirm that the track asked for is the one it plays,
     so 3 s of another one could pass for it. A refusal can't come from a track it plays: that "no" stays) */
}

/* ---- skips: intro / recap / credits. Sources, best first, merged per segment: the file's own chapters (a reader
   hooks in below), TheIntroDB and IntroDB by IMDb id, AniSkip for anime from Kitsu-based addons. A segment that
   doesn't fit this file's length is dropped and the next source's is used. One source with something useful
   gives the others 2.5 s more; whatever answered by 14 s is used. API answers are kept 6 h; errors never ---- */
void (*player_chapters_hook)(const char *url, int p2p);
enum { SK_TIDB, SK_IDB, SK_KITSU, SK_ANI };
static struct {
  char url[440];
  double at;
  char *body;
} skCache[120];
static int skCacheN;
static unsigned skTok;
static const char *sk_cached(const char *u) {
  for (int i = 0; i < skCacheN; i++)
    if (!strcmp(skCache[i].url, u))
      return now_() - skCache[i].at < 6 * 3600 ? skCache[i].body : NULL;
  return NULL;
}
static void sk_keep(const char *u, const char *body) {
  int i = 0;
  for (; i < skCacheN; i++)
    if (!strcmp(skCache[i].url, u))
      break;
  if (i == skCacheN) {
    if (skCacheN < 120)
      skCacheN++;
    else {
      free(skCache[0].body);
      memmove(skCache, skCache + 1, sizeof skCache[0] * 119);
      i = 119;
      skCache[i].body = NULL;
    }
  }
  free(skCache[i].body);
  snprintf(skCache[i].url, sizeof skCache[i].url, "%s", u);
  skCache[i].body = strdup(body);
  skCache[i].at = now_();
}
static int sk_fits(int k, double s0, double e0) {
  double d = P.sk.d;
  if (!d)
    return 1;
  if (s0 >= d || e0 > d + 30)
    return 0;
  return k == 2 ? s0 >= d * 0.5 : s0 < d * 0.4 && e0 - s0 >= 3 && e0 - s0 <= 420;
}
static void sk_seg(int *has, double *s, double *e, double a, double b) {
  *has = a >= 0 && b > a;
  if (*has) {
    *s = a;
    *e = b;
  }
}
static void sk_add(int rank, const int has[3], const double ss[3], const double ee[3]) {
  if (P.sk.nsrc >= 4)
    return;
  int i = P.sk.nsrc++;
  P.sk.src[i].rank = rank;
  int any = 0;
  for (int k = 0; k < 3; k++) {
    P.sk.src[i].g[k].has = has[k];
    P.sk.src[i].g[k].s = ss[k];
    P.sk.src[i].g[k].e = ee[k];
    any |= has[k];
  }
  for (int j = i; j > 0 && P.sk.src[j - 1].rank > P.sk.src[j].rank; j--) {
    __typeof__(P.sk.src[0]) t = P.sk.src[j];
    P.sk.src[j] = P.sk.src[j - 1];
    P.sk.src[j - 1] = t;
  }
  if (any && !P.sk.quickAt)
    P.sk.quickAt = now_() + 2.5;
}
static void sk_finish(void) {
  if (P.sk.sent)
    return;
  P.sk.sent = 1;
  P.sk.tok = 0;
  double d = P.sk.d;
  int has[3] = { 0 };
  double ss[3] = { 0 }, ee[3] = { 0 };
  for (int k = 0; k < 3; k++)
    for (int j = 0; j < P.sk.nsrc; j++) {
      const __typeof__(P.sk.src[0].g[0]) *g = &P.sk.src[j].g[k];
      if (g->has && sk_fits(k, g->s, g->e)) {
        has[k] = 1;
        ss[k] = g->s;
        ee[k] = g->e;
        break;
      }
    }
  if (has[2] && d && ee[2] > d)
    ee[2] = d;
  /* credits learned from this show's other episodes: how long before the end they start */
  if (episodic()) {
    char lk[96];
    snprintf(lk, sizeof lk, "creditsOff_%s", P.id);
    if (has[2] && d && d - ss[2] > 10 && d - ss[2] < 600) {
      char v[16];
      snprintf(v, sizeof v, "%d", (int)(d - ss[2] + 0.5));
      store_set(lk, v);
    } else if (!has[2] && d > 600) {
      double off = atof(store_get(lk, "0"));
      if (off > 10) {
        has[2] = 1;
        ss[2] = d - episode_credit_lead(off);
        ee[2] = d;
      }
    }
  }
  fprintf(stderr, "[player] skips from %d sources: intro %.0f-%.0f recap %.0f-%.0f credits %.0f-%.0f\n", P.sk.nsrc,
          has[0] ? ss[0] : -1, ee[0], has[1] ? ss[1] : -1, ee[1], has[2] ? ss[2] : -1, ee[2]);
  if (!has[0] && !has[1] && !has[2])
    return;
  P.intro.has = has[0];
  P.intro.s = ss[0];
  P.intro.e = ee[0];
  P.recap.has = has[1];
  P.recap.s = ss[1];
  P.recap.e = ee[1];
  P.outro.has = has[2];
  P.outro.s = ss[2];
  P.outro.e = ee[2];
  P.skipsOk = 1;
}
static void sk_done(void) {
  if (--P.sk.pending <= 0)
    sk_finish();
}
static void sk_ask(int i);
/* v4 resolves an IMDb query to TVDB. The response echoes the requested
   coordinates. We have no explicit DVD/absolute order on a normal Stremio
   episode, so leave mapping unset (the provider's default order). */
static int sk_v4_matches(const cJSON *j, int episodic, int season, int episode, double duration) {
  const cJSON *id = cJSON_GetObjectItemCaseSensitive(j, "tvdb_id");
  const cJSON *type = cJSON_GetObjectItemCaseSensitive(j, "type");
  const cJSON *se = cJSON_GetObjectItemCaseSensitive(j, "season");
  const cJSON *ep = cJSON_GetObjectItemCaseSensitive(j, "episode");
  const cJSON *ms = cJSON_GetObjectItemCaseSensitive(j, "duration_ms");
  if (!cJSON_IsNumber(id) || id->valueint <= 0 || id->valuedouble != id->valueint)
    return 0;
  if (type && (!cJSON_IsString(type) || strcmp(type->valuestring, episodic ? "tv" : "movie")))
    return 0;
  if (ms && !cJSON_IsNull(ms) &&
      (!cJSON_IsNumber(ms) || ms->valuedouble <= 0 || (duration > 0 && fabs(ms->valuedouble / 1000 - duration) > 30)))
    return 0;
  if (!episodic)
    return (!ep || cJSON_IsNull(ep)) && (!se || cJSON_IsNull(se));
  return episode > 0 && season >= 0 && cJSON_IsNumber(se) && cJSON_IsNumber(ep) &&
         se->valuedouble == season && ep->valuedouble == episode;
}
static double sk_ms(const cJSON *a, const char *k, double nul) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(a, k);
  return !v || cJSON_IsNull(v) ? nul : cJSON_IsNumber(v) ? v->valuedouble / 1000 : -1;
}
static double sk_sec(const cJSON *o, const char *k, double nul) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  return !v || cJSON_IsNull(v) ? nul
         : cJSON_IsNumber(v)   ? v->valuedouble
         : cJSON_IsString(v)   ? atof(v->valuestring)
                               : -1;
}
/* one source's answer (j NULL: nothing usable) */
static void sk_answer(int i, const cJSON *j) {
  int kind = P.sk.job[i].kind, has[3] = { 0 };
  double ss[3] = { 0 }, ee[3] = { 0 }, d = P.sk.d;
  if (kind == SK_TIDB) {
    if (!sk_v4_matches(j, P.sk.isEp, P.sk.se, P.sk.en, d)) {
      sk_done();
      return;
    }
    static const char *K[3] = { "intro", "recap", "credits" };
    for (int k = 0; k < 3; k++) {
      const cJSON *list = js_arr(j, K[k]), *a;
      cJSON_ArrayForEach(a, list) {
        if (!cJSON_IsObject(a))
          continue;
        double start = sk_ms(a, "start_ms", 0);
        double end = sk_ms(a, "end_ms", k == 2 ? (d ? d : start + 600) : -1);
        if (start < 0 || end <= start || !isfinite(end) || (k == 2 && !start) || !sk_fits(k, start, end))
          continue;
        sk_seg(&has[k], &ss[k], &ee[k], start, end);
        break;
      }
    }
    sk_add(1, has, ss, ee);
  } else if (kind == SK_IDB) {
    if (!j) {
      sk_done();
      return;
    }
    static const char *K[3] = { "intro", "recap", "outro" };
    for (int k = 0; k < 3; k++) {
      const cJSON *o = js_obj(j, K[k]);
      if (!o)
        continue;
      double s0 = sk_sec(o, "start_sec", -1);
      sk_seg(&has[k], &ss[k], &ee[k], s0, sk_sec(o, "end_sec", k == 2 ? (d ? d : s0 + 600) : -1));
    }
    sk_add(2, has, ss, ee);
  } else if (kind == SK_KITSU) { /* the MyAnimeList id, then its skip times (the same job) */
    const cJSON *dt = js_arr(j, "data"), *m0 = dt ? cJSON_GetArrayItem(dt, 0) : NULL;
    const char *mal = js_str(js_obj(m0, "attributes"), "externalId", NULL);
    if (!mal) {
      sk_done();
      return;
    }
    char enc[64];
    size_t o = 0;
    for (const char *c = mal; *c && o + 4 < sizeof enc; c++) {
      if (isalnum((unsigned char)*c) || strchr("-_.~", *c))
        enc[o++] = *c;
      else
        o += snprintf(enc + o, sizeof enc - o, "%%%02X", (unsigned char)*c);
    }
    enc[o] = 0;
    P.sk.job[i].kind = SK_ANI;
    P.sk.job[i].tries = 0;
    snprintf(
        P.sk.job[i].url, sizeof P.sk.job[i].url,
        "https://api.aniskip.com/v2/skip-times/%s/%d?types=op&types=ed&types=recap&types=mixed-op&types=mixed-ed&episodeLength=0",
        enc, P.sk.en);
    sk_ask(i);
    return;
  } else {
    const cJSON *r = js_bool(j, "found", 0) ? js_arr(j, "results") : NULL, *x;
    if (r)
      cJSON_ArrayForEach(x, r) {
        const cJSON *iv = js_obj(x, "interval");
        const char *t = js_str(x, "skipType", "");
        int hs;
        double a, b;
        sk_seg(&hs, &a, &b, sk_sec(iv, "startTime", -1), sk_sec(iv, "endTime", -1));
        if (!hs)
          continue;
        int k = (!strcmp(t, "op") || !strcmp(t, "mixed-op"))   ? 0
                : (!strcmp(t, "ed") || !strcmp(t, "mixed-ed")) ? 2
                : !strcmp(t, "recap")                          ? 1
                                                               : -1;
        if (k >= 0 && !has[k]) {
          has[k] = 1;
          ss[k] = a;
          ee[k] = b;
        }
      }
    sk_add(3, has, ss, ee);
  }
  sk_done();
}
/* a real answer, or a real "nothing for this title" (kept too); anything else is asked again twice, 1.5 s apart */
static void on_sk(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  unsigned v = (unsigned)(uintptr_t)ud;
  int i = v & 3;
  if (!P.open || !P.sk.tok || v >> 2 != P.sk.tok || !P.sk.job[i].live)
    return;
  cJSON *j = st > 0 ? net_json(body) : NULL;
  const cJSON *err = cJSON_GetObjectItemCaseSensitive(j, "error");
  int real = st == 200 && cJSON_IsObject(j) && !err &&
             (P.sk.job[i].kind == SK_TIDB ? sk_v4_matches(j, P.sk.isEp, P.sk.se, P.sk.en, P.sk.d) :
              cJSON_GetObjectItemCaseSensitive(j, "imdb_id") || cJSON_GetObjectItemCaseSensitive(j, "tmdb_id") ||
              cJSON_GetObjectItemCaseSensitive(j, "found") || (P.sk.job[i].kind == SK_KITSU && js_arr(j, "data")));
  int miss = 0;
  if (cJSON_IsString(err)) {
    char e[96];
    lower(err->valuestring, e, sizeof e);
    miss = strstr(e, "not found") != NULL;
  }
  if (P.sk.job[i].kind == SK_TIDB && st == 200 && j && !real && !err) {
    P.sk.job[i].live = 0;
    sk_done(); /* a different episode/cut won't become valid after a retry */
    cJSON_Delete(j);
    return;
  }
  if (!real && !miss && ++P.sk.job[i].tries < 3) {
    cJSON_Delete(j);
    P.sk.job[i].retryAt = now_() + 1.5;
    return;
  }
  if (real || miss)
    sk_keep(P.sk.job[i].url, real ? (const char *)body : "{}");
  P.sk.job[i].live = 0;
  sk_answer(i, real ? j : NULL);
  cJSON_Delete(j);
}
static void sk_ask(int i) {
  const char *c = sk_cached(P.sk.job[i].url);
  if (c) {
    cJSON *j = cJSON_Parse(c);
    P.sk.job[i].live = 0;
    int ok = cJSON_IsObject(j) && cJSON_GetArraySize(j) > 0;
    sk_answer(i, ok ? j : NULL);
    cJSON_Delete(j);
    return;
  }
  P.sk.job[i].live = 1;
  P.sk.job[i].retryAt = 0;
  net_get(P.sk.job[i].url, on_sk, (void *)(uintptr_t)((P.sk.tok << 2) | (unsigned)i));
}
static void sk_job(const char *url, int kind) {
  int i = 0;
  while (i < 3 && P.sk.job[i].url[0])
    i++;
  if (i >= 3)
    return;
  size_t len = strlen(url);
  if (len >= sizeof P.sk.job[i].url)
    return;
  memcpy(P.sk.job[i].url, url, len + 1);
  P.sk.job[i].kind = kind;
  P.sk.pending++;
  sk_ask(i);
}
static void sk_tick(void) {
  if (!P.sk.tok || P.sk.sent)
    return;
  double n = now_();
  for (int i = 0; i < 3; i++)
    if (P.sk.job[i].live && P.sk.job[i].retryAt && n >= P.sk.job[i].retryAt)
      sk_ask(i);
  if (!P.sk.sent && ((P.sk.quickAt && n >= P.sk.quickAt) || n >= P.sk.endAt))
    sk_finish();
}
typedef struct {
  char url[440];
  int kind;
} SkipQuery;
static int skip_queries(const char *type, const char *id, const char *vid, SkipQuery queries[3], int *isEp, int *se,
                        int *en) {
  char u[440];
  int n = 0;
  int ne = 0;
  const char *c = vid;
  while ((c = strchr(c, ':'))) {
    ne++;
    c++;
  }
  if (!strncmp(vid, "kitsu:", 6)) {
    const char *a = vid + 6;
    const char *b = strchr(a, ':');
    *en = b ? atoi(b + 1) : 1;
    char kid[32];
    snprintf(kid, sizeof kid, "%.*s", b ? (int)(b - a) : (int)strlen(a), a);
    if (atoi(kid) > 0) {
      snprintf(u, sizeof u,
               "https://kitsu.io/api/edge/anime/%d/mappings?filter%%5BexternalSite%%5D=myanimelist%%2Fanime",
               atoi(kid));
      queries[n].kind = SK_KITSU;
    snprintf(queries[n++].url, sizeof queries[0].url, "%s", u);
    }
  }
  const char *imdb = !strncmp(id, "tt", 2) ? id : !strncmp(vid, "tt", 2) ? vid : NULL;
  if (imdb) {
    char im[24];
    int k = 2;
    while (k < 22 && isdigit((unsigned char)imdb[k]))
      k++;
    if (k == 2 || (imdb[k] && imdb[k] != ':') || (!strcmp(type, "series") && ne < 2))
      return n;
    snprintf(im, sizeof im, "%.*s", k, imdb);
    *isEp = !strcmp(type, "series") && ne >= 2;
    if (*isEp) {
      const char *l = strrchr(vid, ':'), *pp = l - 1;
      while (pp > vid && *pp != ':')
        pp--;
      if (l == pp + 1 || strspn(pp + 1, "0123456789") != (size_t)(l - pp - 1) ||
          !l[1] || strspn(l + 1, "0123456789") != strlen(l + 1) || l - pp > 8 || strlen(l + 1) > 7)
        return n;
      *se = atoi(pp + 1);
      *en = atoi(l + 1);
      if (!*en)
        return n;
    }
    if (*isEp)
      snprintf(u, sizeof u, "https://api.theintrodb.org/v4/media?imdb_id=%s&season=%d&episode=%d", im, *se,
               *en);
    else
      snprintf(u, sizeof u, "https://api.theintrodb.org/v4/media?imdb_id=%s", im);
    queries[n].kind = SK_TIDB;
    snprintf(queries[n++].url, sizeof queries[0].url, "%s", u);
    if (*isEp)
      snprintf(u, sizeof u, "https://api.introdb.app/segments?imdb_id=%s&season=%d&episode=%d", im, *se, *en);
    else
      snprintf(u, sizeof u, "https://api.introdb.app/segments?imdb_id=%s&is_movie=true", im);
    queries[n].kind = SK_IDB;
    snprintf(queries[n++].url, sizeof queries[0].url, "%s", u);
  }
  return n;
}

static SkipQuery warmSkip[4];
static unsigned warmSkipGen;
static int warmSkipEp, warmSkipSe, warmSkipIsEp;
static int warm_skip_slot(unsigned tag) {
  return (tag >> 2) == warmSkipGen ? (int)(tag & 3) : -1;
}
static void on_warm_skip(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  int i = warm_skip_slot((unsigned)(uintptr_t)ud);
  if (i < 0 || st != 200 || !body)
    return;
  cJSON *j = net_json(body);
  const cJSON *err = cJSON_GetObjectItemCaseSensitive(j, "error");
  int real = cJSON_IsObject(j) && !err &&
             (warmSkip[i].kind == SK_TIDB ? sk_v4_matches(j, warmSkipIsEp, warmSkipSe, warmSkipEp, 0) :
              cJSON_GetObjectItemCaseSensitive(j, "imdb_id") || cJSON_GetObjectItemCaseSensitive(j, "tmdb_id") ||
              cJSON_GetObjectItemCaseSensitive(j, "found") || (warmSkip[i].kind == SK_KITSU && js_arr(j, "data")));
  if (real)
    sk_keep(warmSkip[i].url, (const char *)body);
  if (real && warmSkip[i].kind == SK_KITSU) {
    const cJSON *m = cJSON_GetArrayItem(js_arr(j, "data"), 0);
    const char *mal = js_str(js_obj(m, "attributes"), "externalId", "");
    if (*mal && strspn(mal, "0123456789") == strlen(mal) && strlen(mal) < 24) {
      snprintf(warmSkip[3].url, sizeof warmSkip[3].url,
               "https://api.aniskip.com/v2/skip-times/%s/%d?types=op&types=ed&types=recap&types=mixed-op&types=mixed-ed&episodeLength=0",
               mal, warmSkipEp);
      warmSkip[3].kind = SK_ANI;
      if (!sk_cached(warmSkip[3].url))
        prefetch_get(warmSkip[3].url, 32 * 1024, on_warm_skip, (void *)(uintptr_t)((warmSkipGen << 2) | 3));
    }
  }
  net_json_free(j);
}
void player_warm_skips(const char *type, const char *id, const char *vid) {
  if (getenv("SB_PLAY_SKIPS"))
    return;
  warmSkipGen = (warmSkipGen + 1) & 0x3fffffffu;
  warmSkipIsEp = warmSkipSe = warmSkipEp = 0;
  int n = skip_queries(type, id, vid, warmSkip, &warmSkipIsEp, &warmSkipSe, &warmSkipEp);
  for (int i = 0; i < n; i++)
    if (!sk_cached(warmSkip[i].url))
      prefetch_get(warmSkip[i].url, 32 * 1024, on_warm_skip, (void *)(uintptr_t)((warmSkipGen << 2) | (unsigned)i));
}
static void load_skips(void) {
  if (live_channel() || P.isTrailer || P.skipsAsked || !P.id[0])
    return;
  P.skipsAsked = 1;
  const char *ts = getenv("SB_PLAY_SKIPS"); /* development: "intro:s-e,recap:s-e,outro:s-e" instead of the sources (the
                                               page's skipsForTest) */
  if (ts) {
    for (const char *c = ts; c && *c; c = strchr(c, ',') ? strchr(c, ',') + 1 : NULL) {
      double a = 0, b = 0;
      if (sscanf(strchr(c, ':') ? strchr(c, ':') + 1 : c, "%lf-%lf", &a, &b) < 2)
        continue;
      __typeof__(P.intro) *g = !strncmp(c, "intro", 5) ? &P.intro : !strncmp(c, "recap", 5) ? &P.recap : &P.outro;
      g->has = 1;
      g->s = a;
      g->e = b;
    }
    P.skipsOk = 1;
    return;
  }
  memset(&P.skOn, 0, sizeof P.skOn);
  P.sk.tok = ++skTok & 0x3fffffff;
  if (!P.sk.tok)
    P.sk.tok = ++skTok;
  P.sk.d = (int)(dur() + 0.5);
  P.sk.endAt = now_() + 14;
  P.sk.pending = 1; /* 1 = still adding jobs */
  /* 0. the file's own chapters, when a reader is there */
  if (player_chapters_hook && !P.isHls) {
    P.sk.chapWait = 1;
    P.sk.pending++;
    player_chapters_hook(P.url, P.isP2p);
  }
  SkipQuery queries[3];
  int n = skip_queries(P.type, P.id, P.vid, queries, &P.sk.isEp, &P.sk.se, &P.sk.en);
  for (int i = 0; i < n; i++)
    sk_job(queries[i].url, queries[i].kind);
  if (P.sk.tok)
    sk_done();
}
/* the chapters a reader found in this file: the best skip source ("Opening", "Recap", "End Credits"...); n <= 0: none
 */
static int ch_word(const char *n, const char *const *w) {
  for (; *w; w++) {
    size_t l = strlen(*w);
    for (const char *p = n; (p = strstr(p, *w)); p++) {
      int a = p == n || !(isalnum((unsigned char)p[-1]) || p[-1] == '_'),
          b = !(isalnum((unsigned char)p[l]) || p[l] == '_');
      if (a && b)
        return 1;
    }
  }
  return 0;
}
void player_chapters(const char *url, const PlayerChapter *list, int n) {
  if (!P.open || !P.sk.chapWait || P.sk.sent || strcmp(url, P.url))
    return;
  P.sk.chapWait = 0;
  static const char *const IN[] = { "intro",       "opening",    "op",        "title sequence", "main title",
                                    "main titles", "theme song", "générique", "generique",      "genérique",
                                    "génerique",   "vorspann",   NULL };
  static const char *const RE[] = { "recap",  "previously", "résumé",    "resume",  "résume",
                                    "resumé", "rückblick",  "ruckblick", "summary", NULL };
  static const char *const CR[] = {
    "credit",  "credits",   "end credits", "endcredits",       "ending",           "ed",      "outro",
    "closing", "end title", "end titles",  "générique de fin", "generique de fin", "abspann", NULL
  };
  int has[3] = { 0 };
  double ss[3] = { 0 }, ee[3] = { 0 };
  for (int i = 0; i < n; i++) {
    char nm[128];
    lower(list[i].name, nm, sizeof nm);
    if (!strcmp(P.type, "movie")) {
      if (strstr(nm, "mid-credit") || strstr(nm, "mid credit"))
        P.stingers |= TMDB_STINGER_MID;
      if (strstr(nm, "post-credit") || strstr(nm, "post credit") || strstr(nm, "after credit") ||
          strstr(nm, "stinger"))
        P.stingers |= TMDB_STINGER_POST;
    }
    if (list[i].e <= list[i].s)
      continue;
    const char *q = nm;
    static const char *const NUM[] = { "chapter",  "chapitre", "kapitel",   "capítulo",
                                       "capitulo", "capitolo", "hoofdstuk", NULL };
    for (int k = 0; NUM[k]; k++)
      if (!strncmp(q, NUM[k], strlen(NUM[k]))) {
        q += strlen(NUM[k]);
        break;
      }
    while (*q == ' ' || *q == '\t')
      q++;
    if (*q) {
      const char *d = q;
      while (isdigit((unsigned char)*d))
        d++;
      if (d > q && !*d)
        continue;
    } /* "Chapter 3": no name */
    if (strstr(nm, "cold open") || strstr(nm, "teaser"))
      continue;
    int k = ch_word(nm, IN) && !has[0] ? 0 : ch_word(nm, RE) && !has[1] ? 1 : ch_word(nm, CR) && !has[2] ? 2 : -1;
    if (k < 0)
      continue;
    has[k] = 1;
    ss[k] = list[i].s;
    ee[k] = list[i].e;
    if (k == 2 && i + 1 < n) {
      char nx[128];
      lower(list[i + 1].name, nx, sizeof nx);
      const char *pc = strstr(nx, "post"); /* credits, then a preview / post-credits scene: stop there */
      if (strstr(nx, "preview") || strstr(nx, "next episode") || strstr(nx, "next time") || strstr(nx, "stinger") ||
          strstr(nx, "bonus") || (pc && (!strncmp(pc + 4, "credits", 7) || (pc[4] && !strncmp(pc + 5, "credits", 7)))))
        ee[k] = list[i + 1].s;
    }
  }
  if (n > 0)
    sk_add(0, has, ss, ee);
  sk_done();
}

/* ---- buttons ---- */
static void build_btns(void) {
  const char *fid = P.nbtn && P.bIdx < P.nbtn ? P.btns[P.bIdx].id
                                              : NULL; /* the focus stays on the same button when the row changes */
  P.nbtn = 0;
  int i = 0;
#define B(ID, IC, LB, BIG)                \
  do {                                    \
    P.btns[i].id = ID;                    \
    P.btns[i].icon = IC;                  \
    snprintf(P.btns[i].lb, 48, "%s", LB); \
    P.btns[i].big = BIG;                  \
    P.btns[i].nx = 0;                     \
    i++;                                  \
  } while (0)
  B("pp", "p_pause", "", 1);
  if (!P.isTrailer && P.next.has) {
    B("nxt", "p_next", next_episode_label(), 0);
    P.btns[i - 1].nx = 1;
  }
  if (!P.isTrailer) {
    B("beg", "restart", T("Play from the beginning"), 0);
    P.btns[i - 1].nx = 1;
  } /* films and episodes alike */
  P.nL = i;
  if (!P.isTrailer && (!strcmp(P.type, "movie") || !strcmp(P.type, "series")) && partyapp_enabled())
    B("party", "set_acct", T("Watch Together"), 0);
  if (!P.isTrailer && episodic() && P.videos && cJSON_GetArraySize(P.videos))
    B("eps", "p_eps", T("Episodes"), 0);
  if (!P.isTrailer)
    B("src", "p_src", T("Sources"), 0);
  if (P.isTrailer) {
    if (trSubsN)
      B("cc", "p_subs", T("Subtitles"), 0);
  } /* a trailer's captions: one press on, one off */
  else
    B("subs", "p_subs", T("Subtitles"), 0);
  if (!P.isTrailer)
    B("aud", "p_aud", T("Audio"), 0);
  const char *am = !strcmp(P.aspect, "fill") ? "Fill the screen" : !strcmp(P.aspect, "zoom") ? "Zoom" : "Original";
  B("asp", "p_asp", T(am), 0);
  if (!P.isTrailer && !form_touch())
    B("tools", "ph_more", T("More"), 0);
  if (!P.isTrailer)
    B("health", "info", T("Playback diagnostics"), 0);
#undef B
  P.nbtn = i;
  if (P.bIdx >= i)
    P.bIdx = 0;
  if (fid)
    for (int k = 0; k < i; k++)
      if (!strcmp(P.btns[k].id, fid))
        P.bIdx = k;
  const OsdGeom og = osd_geom();
  for (int k = 0; k < i; k++) {
    P.btns[k].lw = P.btns[k].lb[0] && !MAC_UI ? text_width(P.btns[k].lb, 24, 700, 0) + 22 : 0;
    P.btns[k].w = MAC_UI ? (P.btns[k].big ? 64 : 52) : P.btns[k].big ? 94 : 78;
  }
  /* where they sit before any slides aside (76 / 92 plus a 1 px edge): the left group from the left, the right group
   * from the right */
  float x = og.bx;
  for (int k = 0; k < P.nL; k++) {
    if (P.btns[k].nx)
      x += MAC_UI ? 4 : 8;
    P.btns[k].x0 = x;
    P.btns[k].y = og.rowTop + (og.rowH - P.btns[k].w) / 2;
    x += P.btns[k].w + (P.btns[k].big ? (MAC_UI ? 10 : 20) : 0);
  }
  x = og.timeR;
  for (int k = i - 1; k >= P.nL; k--) {
    x -= P.btns[k].w;
    P.btns[k].x0 = x;
    P.btns[k].y = MAC_UI ? og.rowTop + (og.rowH - P.btns[k].w) / 2 : SB_H - 54 - 94 + 8;
    x -= MAC_UI ? 8 : 18;
  }
  for (int k = 0; k < i; k++) {
    P.btns[k].x = P.btns[k].x0 + P.btns[k].dx.v;
  }
}
static int btn_index(const char *id) {
  for (int i = 0; i < P.nbtn; i++)
    if (!strcmp(P.btns[i].id, id))
      return i;
  return -1;
}

/* ---- OSD ---- */
static void arm_hide(void) {
  P.hideAt = now_() + 5;
}
/* Leave the paused frame clear after eight idle seconds. Keep pausedShown
   latched so the pause transition cannot reopen the controls every frame. */
static int controls_expired(double now, int pausedFrame) {
  return P.mode == 1 && now >= P.hideAt + (pausedFrame ? 3 : 0) && P.seekT < 0 && !P.menu && !P.scrub;
}
static void chips_in(void);
static void show_osd(int keepFocus) {
  if (P.locked)
    return; /* locked: the controls stay away until the chip is tapped */
  if (P.mode == 0) {
    P.mode = 1;
    if (!keepFocus) {
      P.row = 0;
      P.bIdx = 0;
    }
  }
  int was = P.osd;
  P.skm = 0;
  P.osd = 1;
  arm_hide();
  if (!was)
    chips_in(); /* the info chips come in again, one after the other */
}
static void hide_osd(void) {
  P.mode = 0;
  P.osd = 0;
  P.menu = 0;
}
static void toggle(void) {
  if (lv_active(&P.lv)) {
    live_hold();
    return;
  }
  if (paused())
    play_or_resume();
  else {
    video_pause();
    save_progress(1);
  }
}

/* ---- seeking: presses add up and commit 1.2 s after the last one ---- */
static void seek_by(int dir) {
  double d = dur();
  if (d <= 0) {
    if (tlog())
      fprintf(stderr, "[touch] seek %+d NOT done: the length is unknown (dur %.1f)\n", dir, d);
    return;
  }
  double n = now_();
  int step = atoi(store_get("seekStep", "10"));
  if (!step)
    step = 10;
  P.rep = (n - P.lastKeyAt < 0.4 && dir == P.seekDir) ? P.rep + 1 : 0;
  P.lastKeyAt = n;
  P.seekDir = dir;
  step *= P.rep < 4 ? 1 : P.rep < 10 ? 3 : 6;
  double base = P.seekT >= 0 ? P.seekT : video_time();
  if (P.seekT < 0 || !P.skOn || P.scrub || P.barDown)
    P.seekFrom = base; /* the movie keeps playing until this run of taps is committed */
  P.seekT = base + dir * step;
  if (P.seekT < 0)
    P.seekT = 0;
  if (P.seekT > d - 1)
    P.seekT = fmax(0, d - 1);
  if (P.mode == 0)
    P.skm = 1;
  else
    arm_hide();
  int dd = (int)round(P.seekT - P.seekFrom), a = dd < 0 ? -dd : dd;
  char m[16], s[16];
  snprintf(m, sizeof m, "%d", a / 60);
  snprintf(s, sizeof s, "%d", a % 60);
  if (a >= 60)
    snprintf(P.seekTxt, sizeof P.seekTxt, "%s%s%s%s", dd >= 0 ? "+" : "-", T1("{m}m", "m", m), a % 60 ? " " : "",
             a % 60 ? T1("{s}s", "s", s) : "");
  else
    snprintf(P.seekTxt, sizeof P.seekTxt, "%s%s", dd >= 0 ? "+" : "-", T1("{s}s", "s", s));
  P.skOn = 1; /* the pill stays put while it is up: only its number changes */
  P.seekTxtUntil = 0;
  P.seekCommitAt = n + 1.2;
}
static void end_replay(void) {
  if (P.replayUntil > 0) {
    clear_captions();
    P.subMode = P.replayMode;
  }
}
static void viewer_seek(double target) {
#if SB_WEBOS || SB_PREVIEW
  pm_seek(&P.metrics, now_(), target);
#endif
  video_seek(target);
}
static void commit_seek_kind(int replay) {
  if (P.seekT < 0)
    return;
#if SB_SEEK_PREVIEW
  seek_preview_clear();
#endif
  if (!replay)
    end_replay();
  double t = P.seekT, was = video_time();
  partyapp_user_seek(was, t);
  P.seekT = -1;
  resume_drop();
  viewer_seek(t);
  if (tlog()) {
    fprintf(stderr, "[touch] seek sent: %.1f -> %.1f\n", was, t);
    tlogTarget = t;
    tlogCheckAt = now_() + 1.5;
  }
  P.seekTxtUntil = now_() + 0.9;
}
static void commit_seek(void) {
  commit_seek_kind(0);
}
static void cancel_seek(void) {
#if SB_SEEK_PREVIEW
  seek_preview_clear();
#endif
  P.seekT = -1;
  P.skm = 0;
  P.skOn = 0;
  P.seekTxtUntil = 0;
}

/* ---- picture size, three states always in this order: Original (the whole picture), Fill (fills the screen: a file
   of another shape is cropped to it; a 16:9 file, which already fills it, gets a light crop) and Zoom (a 16:9 file
   with cinema bars baked in loses them; any other shape is cropped further). Chosen per title (a show keeps it from
   episode to episode), else the default from Settings ---- */
static void aspect_key(char *k, size_t cap) {
  snprintf(k, cap, "aspect_%.*s", (int)strcspn(P.id, ":"), P.id);
}
static void aspect_load(void) {
  char k[96];
  aspect_key(k, sizeof k);
  const char *a = store_get(k, "");
  if (!*a)
    a = store_get("aspectMode", "fit");
  snprintf(P.aspect, sizeof P.aspect, "%s", strcmp(a, "stretch") ? a : "fit");
}
/* the web sizes the picture's box (Fill / Zoom go past the screen); a TV's plane blanks for a rectangle that leaves
   the screen, so the part of that box on the screen is shown as a crop of the frame instead */
static void apply_aspect(void) {
  int vw = video_width(), vh = video_height();
  float W = SB_W, H = SB_H;
  P.lastVw = vw;
  P.lastVh = vh;
  P.layoutW = W;
  P.layoutH = H;
  P.picture = (PicRect){ 0, 0, W, H };
  if (!vw || !vh) {
    video_set_window(0, 0, W, H);
    return;
  }
  float fit = fminf(W / vw, H / vh), fill = fmaxf(W / vw, H / vh), k = fit;
  int wide = fabsf((float)vw / vh - W / H) < 0.03f;
  if (!strcmp(P.aspect, "fill"))
    k = wide ? fit * 1.12f : fill;
  else if (!strcmp(P.aspect, "zoom"))
    k = wide ? fit * 2.39f / (W / H) : fill * 1.15f;
  float fw = roundf(vw * fit), fh = roundf(vh * fit), fx = roundf((W - fw) / 2), fy = roundf((H - fh) / 2);
  P.picture = (PicRect){ fx, fy, fw, fh };
  if (k == fit) {
    video_set_window(fx, fy, fw, fh);
    return;
  }
  float w = roundf(vw * k), h = roundf(vh * k), x = roundf((W - w) / 2), y = roundf((H - h) / 2);
  float dx = fmaxf(0, x), dy = fmaxf(0, y), dw = fminf(W, x + w) - dx, dh = fminf(H, y + h) - dy;
  int sx = (int)roundf((dx - x) / k), sy = (int)roundf((dy - y) / k), sw = (int)roundf(dw / k),
      sh = (int)roundf(dh / k);
  if (sx + sw > vw)
    sw = vw - sx;
  if (sy + sh > vh)
    sh = vh - sy;
  video_crop_fallback(fx, fy, fw, fh);
  if (video_set_crop(sx, sy, sw, sh, dx, dy, dw, dh))
    P.picture = (PicRect){ dx, dy, dw, dh };
  else
    video_set_window(fx, fy, fw, fh); /* no crop on this TV: the picture stays whole */
}
static int aspect_index(void) {
  static const char *A[3] = { "fit", "fill", "zoom" };
  for (int k = 0; k < 3; k++)
    if (!strcmp(A[k], P.aspect))
      return k;
  return 0;
}
/* the size by its name ("fit", "fill" or "zoom"): kept for the title and applied */
static void set_aspect(const char *name) {
  static const char *A[3] = { "fit", "fill", "zoom" };
  static const char *N[3] = { "Original", "Fill the screen", "Zoom" };
  int n = 0;
  for (int k = 0; k < 3; k++)
    if (!strcmp(A[k], name))
      n = k;
  char key[96];
  aspect_key(key, sizeof key);
  snprintf(P.aspect, sizeof P.aspect, "%s", A[n]);
  store_set(key, P.aspect);
  apply_aspect();
  /* paused: the TV shows the new size with its next frame, when play resumes (asking for the same frame again was a
     seek: the stream buffered, a trailer jumped back) */
  int b = btn_index("asp");
  if (b >= 0) {
    snprintf(P.btns[b].lb, 48, "%s", T(N[n]));
    P.btns[b].lw = text_width(P.btns[b].lb, 24, 700, 0) + 22;
  } /* the button names the mode it is in */
}
static void next_aspect(void) {
  static const char *A[3] = { "fit", "fill", "zoom" };
  set_aspect(A[(aspect_index() + 1) % 3]);
}

/* ---- prompts: skip intro / recap, the credits card ---- */
static int in_seg(int has, double s, double e, double t, double tail) {
  return has && t >= s && t < e - tail;
}
static void paint_prompt(void) {
  if (P.prompt.k)
    P.shown = P.prompt;
}
static char (*shuffleIds)[80];
static int shuffleCount, shufflePos;
static void shuffle_clear(void) {
  free(shuffleIds);
  shuffleIds = NULL;
  shuffleCount = shufflePos = 0;
}
/* the queue follows whatever episode is loaded: a queued one moves the position, any other leaves the shuffle */
static void shuffle_follow(const char *vid) {
  for (int i = 0; shuffleIds && i < shuffleCount; i++)
    if (!strcmp(vid, shuffleIds[i])) {
      shufflePos = i;
      return;
    }
  shuffle_clear();
}
static void choose_prepared(const char *vid, int fromStart);
static void go_next(void);
static void next_auto(void);
static int next_autoplay_enabled(void) {
  return strcmp(store_get("bingeWatch", "true"), "false") &&
         strcmp(store_get("enableNextVideo", "true"), "false");
}
static void dismiss_prompt(void) {
  if (P.prompt.k)
    P.dismissed[P.prompt.k] = 1;
  P.prompt.k = 0;
  P.prompt.autoN = 0;
  if (P.mode == 3)
    P.mode = 0;
  paint_prompt();
}
#if SB_WEBOS
static void dv_ask_preference(void) {
  hide_osd();
  P.prompt = (PPrompt){ .k = PR_DV_ATMOS, .big = 1, .nbtn = 2, .idx = 1 };
  snprintf(P.prompt.b[0].lb, sizeof P.prompt.b[0].lb, "%s", T("Prefer Atmos"));
  snprintf(P.prompt.b[1].lb, sizeof P.prompt.b[1].lb, "%s", T("Prefer Dolby Vision"));
  P.mode = 3;
  paint_prompt();
}
#endif
static void prompt_go(int i) {
  if (!P.prompt.k || i < 0 || i >= P.prompt.nbtn)
    return;
  if (P.prompt.k == PR_DV_ATMOS) {
    store_set("dvAtmosPreference", i == 0 ? "atmos" : "vision");
    dismiss_prompt();
    if (i == 0 && dv_route() == DV_AUTO && P.dts.conv == 2)
      audio_restore_native(P.dts.convOrd, audio_position());
    return;
  }
  const char *id = P.prompt.b[i].id;
  if (!strcmp(id, "skip")) {
    P.dismissed[P.prompt.k] = 1;
    double to = P.prompt.b[i].to;
    P.prompt.k = 0;
    if (P.mode == 3)
      P.mode = 0;
    paint_prompt();
    resume_drop();
    end_replay();
    partyapp_user_seek(video_time(), to);
    viewer_seek(to);
  } else if (!strcmp(id, "credits"))
    dismiss_prompt();
  else
    go_next();
}
static void check_stingers(double t, double d) {
  if (P.isTrailer || P.stingerShown || strcmp(P.type, "movie"))
    return;
  if (P.stingerCheck >= 0 && now_() >= P.stingerCheck) {
    int flags = tmdb_stingers(P.id);
    if (flags > 0)
      P.stingers |= flags;
    P.stingerCheck = flags < 0 ? now_() + 2 : -1;
  }
  if (P.stingers && (P.outro.has ? t >= P.outro.s : d > 600 && t >= d * .93)) {
    P.stingerShown = 1;
    toast(tmdb_stinger_label(P.stingers), 6500, NULL);
  }
}
static void check_prompt(void) {
  if (P.prompt.k == PR_DV_ATMOS)
    return;
  double d = dur();
  if (d <= 0 || P.seekT >= 0 || !r81_place_sure())
    return; /* (#81: the credits card and its autoplay wait for the stream's own clock) */
  double t = video_time();
  check_stingers(t, d);
  int guest = partyapp_guest();
  int hold = P.stingers || P.sleep.minutes < 0 || guest || (mix.queue.count && !next_autoplay_enabled());
  if (hold && P.prompt.k == 3 && P.prompt.autoN) {
    P.prompt.autoN = 0;
    paint_prompt();
  }
  int want = 0, big = 0;
  if (in_seg(P.intro.has, P.intro.s, P.intro.e, t, 2) && !P.dismissed[1])
    want = 1;
  else if (in_seg(P.recap.has, P.recap.s, P.recap.e, t, 2) && !P.dismissed[2])
    want = 2;
  else if (!guest && !P.dismissed[3] && (P.next.has || P.sim)) {
    int credits = credit_prompt_due(d, t, episodic(), P.outro.has, P.outro.s);
    if (credits) {
      want = 3;
      big = 1;
    }
  }
  if (want == P.prompt.k)
    return;
  P.prompt.k = want;
  P.prompt.big = big;
  P.prompt.autoN = 0;
  P.prompt.nbtn = 0;
  if (want == 1 || want == 2) {
    P.prompt.b[0].id = "skip";
    snprintf(P.prompt.b[0].lb, 48, "%s", T(want == 1 ? "Skip intro" : "Skip recap"));
    P.prompt.b[0].to = want == 1 ? P.intro.e : P.recap.e;
    P.prompt.b[0].main = 0;
    P.prompt.nbtn = 1;
    /* with "Skip intros by themselves" on, the pill fills up and skips by itself when full (about 6 s, less when the
     * part ends sooner); OK skips now, a pause stops it. Off (the default, #9): it skips only when pressed */
    if (!guest && !paused() && !strcmp(store_get("autoSkipIntro", "false"), "true")) {
      double e = want == 1 ? P.intro.e : P.recap.e, dd = e - t - 1;
      P.prompt.autoN = 1;
      P.prompt.t0 = now_();
      P.prompt.adur = dd < 2.5 ? 2.5 : dd > 6 ? 6 : dd;
    }
  } else if (want == 3) {
    P.prompt.b[0].id = "credits";
    snprintf(P.prompt.b[0].lb, 48, "%s", T("Watch credits"));
    P.prompt.b[0].main = 0;
    P.prompt.b[1].id = P.next.has ? "next" : "sim";
    snprintf(P.prompt.b[1].lb, 48, "%s", P.next.has ? next_episode_label() : T("Something similar"));
    P.prompt.b[1].main = 1;
    P.prompt.nbtn = 2;
    /* credits + autoplay on: "Next episode" fills up and plays by itself unless you pick something */
    if (!hold && !paused() && P.next.has && next_autoplay_enabled()) {
      P.prompt.autoN = 1;
      P.prompt.t0 = now_();
      P.prompt.adur = 10;
    }
  }
  P.prompt.idx = P.prompt.nbtn ? P.prompt.nbtn - 1 : 0;
  if (want && big && P.mode == 0)
    P.mode = 3; /* the credits card takes the focus */
  if (!want && P.mode == 3)
    P.mode = 0;
  paint_prompt();
}

/* ---- next episode: keep the season pack or release when it has the next file ---- */
static char closeVid[80];
static void play_stream(const Stream *s, const char *vid, double startAt);
static void prepare(const char *vid, double startAt, int keepSubs);
static void ph_rate_sync(void);
static int can_play(const Stream *s) {
  return !(s->p2p || !strncmp(s->url, "p2p://", 6)) || p2p_available();
} /* P2P streams need the engine library beside the app */
static void info_hash(const char *u, char *out) {
  out[0] = 0;
  const char *p = NULL;
  if (!strncmp(u, "p2p://", 6))
    p = u + 6;
  else if ((p = strstr(u, "ih=")))
    p += 3;
  else if ((p = strstr(u, "/torrents/")))
    p += 10;
  if (!p)
    return;
  int n = 0;
  while (n < 40 && isxdigit((unsigned char)p[n]))
    n++;
  if (n == 40) {
    for (int i = 0; i < 40; i++)
      out[i] = (char)tolower((unsigned char)p[i]);
    out[40] = 0;
  }
}
/* Compare the name on either side of SxxExx, including the encoding and release group when supplied. */
static void episode_release(const Stream *s, char out[512]) {
  const char *name = s->filename[0] ? s->filename : s->title;
  if (s->filename[0]) {
    const char *sep = strrchr(name, '/');
    if (sep)
      name = sep + 1;
  }
  size_t len = strcspn(name, "\r\n");
  snprintf(out, 512, "%.*s", (int)len, name);
  char *ext = strrchr(out, '.');
  if (ext && (!strcasecmp(ext, ".mkv") || !strcasecmp(ext, ".mp4") || !strcasecmp(ext, ".avi")))
    *ext = 0;
  size_t n = strlen(out);
  for (size_t i = 1; i + 6 < n; i++) {
    char *p = out + i;
    if (isalnum((unsigned char)p[-1]) || (p[0] != 's' && p[0] != 'S') ||
        !isdigit((unsigned char)p[1]) || !isdigit((unsigned char)p[2]) || (p[3] != 'e' && p[3] != 'E') ||
        !isdigit((unsigned char)p[4]) || !isdigit((unsigned char)p[5]))
      continue;
    size_t end = i + 6;
    while (end < n && isdigit((unsigned char)out[end]))
      end++;
    if (end < n && !isalnum((unsigned char)out[end])) {
      memmove(p + 4, out + end, n - end + 1);
      return;
    }
  }
  out[0] = 0;
}
static int next_release(const Stream *s) {
  const Stream *prev = &P.previousEpisode;
  if (!strcmp(prev->url, s->url))
    return 0;
  if (!strncmp(prev->url, "p2p://", 6) && !strncmp(s->url, "p2p://", 6) &&
      !strncasecmp(prev->url, s->url, strcspn(prev->url, "?")) &&
      strcspn(prev->url, "?") == strcspn(s->url, "?"))
    return 0; /* the same torrent file with different trackers is still the previous episode */

  int sameAddon = prev->addonKey && s->addonKey ? prev->addonKey == s->addonKey
                                               : prev->addon[0] && !strcmp(prev->addon, s->addon);
  char a[41], b[41];
  info_hash(prev->url, a);
  info_hash(s->url, b);
  if (*a && !strcmp(a, b))
    return sameAddon ? 3 : 2;
  if (!sameAddon)
    return 0;
  if (prev->binge[0] && !strcmp(prev->binge, s->binge))
    return 1;

  char first[512], next[512];
  episode_release(prev, first);
  episode_release(s, next);
  return *first && !strcasecmp(first, next);
}
static void go_next(void) {
  if (mix.queue.count) {
    next_auto();
    return;
  }
  if (P.next.has && !P.nextTried) {
    P.nextTried = 1;
    next_auto();
  } else if (P.next.has) {
    mark_watched();
    snprintf(closeVid, sizeof closeVid, "%s", P.next.vid);
    close_player(1, 0);
  } else if (P.sim)
    close_player(0, 1);
}

/* ---- trays ---- */
static int focusable(const TItem *it) {
  return it && it->k != 0 && it->k != 1;
}
static int first_on(const TItem *l, int n) {
  for (int i = 0; i < n; i++)
    if (l[i].on && focusable(&l[i]))
      return i;
  for (int i = 0; i < n; i++)
    if (focusable(&l[i]))
      return i;
  return -1;
}
static int season_of(const char *vid) {
  const char *c = strrchr(vid, ':');
  if (!c)
    return 1;
  const char *p = c - 1;
  while (p > vid && *p != ':')
    p--;
  return *p == ':' ? atoi(p + 1) : 1;
}
static TItem *add_item(TItem *list, int *n, int max, int k) {
  if (*n >= max)
    return NULL;
  TItem *it = &list[(*n)++];
  memset(it, 0, sizeof *it);
  it->k = k;
  return it;
}
static TItem *col_add(TCol *c, int k) {
  c->items = realloc(c->items, (c->n + 1) * sizeof *c->items);
  TItem *it = &c->items[c->n++];
  memset(it, 0, sizeof *it);
  it->k = k;
  return it;
}
static void cols_clear(void) {
  for (int i = 0; i < 4; i++) {
    free(P.tray.cols[i].items);
    P.tray.cols[i].items = NULL;
    P.tray.cols[i].n = 0;
  }
  P.tray.ncols = 0;
}
/* ---- the sources tray: a header per addon serving the video, in the user's order; each addon is asked only when its
   header comes into view or is opened (no wait for the slowest), and everything is let go when the tray closes ---- */
typedef struct {
  int k; /* 0 a note, 1 waiting, 3 a stream, 5 an addon's header */
  int g, i;
  float y, h;
} SRow;
static struct {
  SRow *r;
  int n, cap, idx;
  int focusPlaying, playingGroup, playingItem;
  Mo y, plY, plH, plA;
  float tot;
} SR;
static unsigned srcAsk;
/* the trays' small motions, all tweens on quads already drawn: the tab pill gliding (and lighting up when focused),
   the contents swapping tabs (out and in, sliding the way of the move), the column's backdrop following the focus,
   a list fading in when what it lists changes, the tick fading in where the choice went, a value fading up when it
   changes, the lit dot of a value that cycles gliding to its place */
static const float C_GLIDE[4] = { .25f, 1, .5f, 1 }; /* GLIDE_EASE's curve, for the Mo motions */
static struct {
  Mo tabX, tabW, tabF;
  int tabSeen;
  Mo swA;
  int swDir, swPend;
  Mo colBX, colBA;
  int colBSeen;
  int quiet;
  unsigned colSig[4], rowSig;
  Mo colA[4], rowA;
  int onIdx[4], rowOn;
  Mo chkA[4], rowChk;
  int vkC;
  char vkU[8];
  Mo vkA;
  Mo dot[4];
  int dotSeen[4]; /* 0 the picture size, 1 subtitle size, 2 colour, 3 background */
  Mo swK[2];
  int swFrom[2], swCur[2],
      swSeen[2]; /* the colour and background swatches: the one before, the one now, how far it has come */
} TM;
static void tm_tick(float dt) {
  Mo *m[] = { &TM.tabX, &TM.tabW,   &TM.tabF,   &TM.swA,    &TM.colBX,  &TM.colBA,  &TM.rowA,  &TM.rowChk,
              &TM.vkA,  &TM.dot[0], &TM.dot[1], &TM.dot[2], &TM.dot[3], &TM.swK[0], &TM.swK[1] };
  for (size_t i = 0; i < sizeof m / sizeof *m; i++)
    mo_tick(m[i], dt);
  for (int i = 0; i < 4; i++) {
    mo_tick(&TM.colA[i], dt);
    mo_tick(&TM.chkA[i], dt);
  }
}
static void tm_reset(void) { /* a tray opening: everything where it is, nothing gliding in from an old place */
  TM.tabSeen = TM.colBSeen = TM.swPend = 0;
  mo_set(&TM.swA, 1);
  mo_set(&TM.colBA, 0);
  mo_set(&TM.tabF, 0);
  mo_set(&TM.vkA, 1);
  TM.vkU[0] = 0;
  for (int i = 0; i < 4; i++) {
    mo_set(&TM.colA[i], 1);
    mo_set(&TM.chkA[i], 1);
    TM.onIdx[i] = -2;
    TM.colSig[i] = 0;
  }
  mo_set(&TM.rowA, 1);
  mo_set(&TM.rowChk, 1);
  TM.rowOn = -2;
  TM.rowSig = 0;
  for (int i = 1; i < 4; i++)
    TM.dotSeen[i] = 0;
  TM.swSeen[0] = TM.swSeen[1] = 0;
}
static unsigned str_sig(unsigned h, const char *s) {
  while (*s)
    h = h * 31 + (unsigned char)*s++;
  return h * 31 + 7;
}
static int sub_filter(const TItem *it) {
  return !strncmp(it->u, "lang:", 5) || !strncmp(it->u, "provider:", 9);
}
static void browse_subs(const TItem *it) {
  P.browseProvider = 0;
  if (!strncmp(it->u, "lang:", 5))
    snprintf(P.subLang, sizeof P.subLang, "%s", it->u + 5);
  else
    P.browseProvider = it->i + 1;
}
static int item_on(const TItem *it) {
  return !sub_filter(it) ? it->on && !it->tool : it->d > 0;
}
/* after each rebuild: a list whose items changed fades in, a tick that moved fades in at its new place */
static void tm_after(void) {
  for (int c = 0; c < 4; c++) {
    unsigned h = 1;
    int on = -1;
    const TCol *col = &P.tray.cols[c];
    if (c < P.tray.ncols)
      for (int i = 0; i < col->n; i++) {
        h = str_sig(h * 13 + (unsigned)col->items[i].k, col->items[i].lb);
        if (!col->items[i].tool)
          h = str_sig(h, col->items[i].sub); /* (a tool's line under it is its state, not the list) */
        if (on < 0 && item_on(&col->items[i]))
          on = i;
      }
    if (!TM.quiet && TM.colSig[c] && h != TM.colSig[c]) {
      mo_set(&TM.colA[c], 0);
      mo_to(&TM.colA[c], 1, .22f, C_OUT, 0);
    }
    if (!TM.quiet && TM.onIdx[c] != -2 && on != TM.onIdx[c] && on >= 0) {
      mo_set(&TM.chkA[c], 0);
      mo_to(&TM.chkA[c], 1, .2f, C_EASE, 0);
    }
    TM.colSig[c] = h;
    TM.onIdx[c] = on;
  }
  unsigned h = 1;
  int on = -1;
  for (int i = 0; i < P.tray.n; i++) {
    h = str_sig(h * 13 + (unsigned)P.tray.row[i].k, P.tray.row[i].lb);
    if (on < 0 && P.tray.row[i].on)
      on = i;
  }
  if (!TM.quiet && TM.rowSig && h != TM.rowSig) {
    mo_set(&TM.rowA, 0);
    mo_to(&TM.rowA, 1, .22f, C_OUT, 0);
  }
  if (!TM.quiet && TM.rowOn != -2 && on != TM.rowOn && on >= 0) {
    mo_set(&TM.rowChk, 0);
    mo_to(&TM.rowChk, 1, .2f, C_EASE, 0);
  }
  TM.rowSig = h;
  TM.rowOn = on;
}
/* a value that cycles (the picture size, the subtitles' style): one dot per choice, the lit one gliding to the current
 */
static void cycle_dots(int which, int n, int cur, float x, float y, float gap, float r, uint32_t dim, uint32_t lit,
                       int alignRight) {
  /* the current choice is a short pill, the others dots; as the choice moves the pill flows from one into the next
     (each dot's length follows how near the gliding choice is to it), the row staying centred on x (or ending at x) */
  if (!TM.dotSeen[which]) {
    mo_set(&TM.dot[which], (float)cur);
    TM.dotSeen[which] = 1;
  } else
    mo_to(&TM.dot[which], (float)cur, GLIDE_DUR * .9f, C_GLIDE, 0);
  float d = 2 * r, L = 3.4f * d, sp = gap - d, w[8], tot = 0;
  if (n > 8)
    n = 8;
  for (int i = 0; i < n; i++) {
    float k = 1 - fabsf(i - TM.dot[which].v);
    k = k < 0 ? 0 : k;
    w[i] = d + (L - d) * k;
    tot += w[i] + (i ? sp : 0);
  }
  float xx = alignRight ? x - tot : x - tot / 2;
  for (int i = 0; i < n; i++) {
    float k = 1 - fabsf(i - TM.dot[which].v);
    k = k < 0 ? 0 : k;
    gfx_rrect(xx, y - r, w[i], d, r, k > 0.01f ? col_mix(dim, lit, k) : dim);
    xx += w[i] + sp;
  }
}
/* the subtitles' colour and background as a round swatch: the colour itself; no background a small checkerboard, that
   checkerboard darker as the background does, at the last step plain black. A new choice comes in over the old one,
   growing a little into place as the old one fades (one short ease, nothing that repeats) */
static GLuint checkTex;
static void swatch_one(int which, int v, float cx, float cy, float r, float a) {
  if (a <= 0.004f)
    return;
  uint32_t A = (uint32_t)(a * 255 + .5f) << 24;
  if (which == 0)
    gfx_circle(cx, cy, r, (hexcol(SUB_COLORS[v]) & 0xffffff) | A);
  else if (v >= SUBBG_N - 1)
    gfx_circle(cx, cy, r, A);
  else {
    if (!checkTex) {
      unsigned char px[4 * 4 * 4];
      for (int i = 0; i < 16; i++) {
        unsigned char g = ((i & 3) + (i >> 2)) & 1 ? 150 : 236;
        px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = g;
        px[i * 4 + 3] = 255;
      }
      checkTex = gfx_tex_create(px, 4, 4, 4, 0);
    }
    int g = (int)(255 * (1 - subbg_alpha(v)) + 0.5f);
    uint32_t tint = RGB(g, g, g); /* (the black over it, as dark as the background is) */
    gfx_image(checkTex, cx - r, cy - r, 2 * r, 2 * r, r, (tint & 0xffffff) | A, 0, 0, 1, 1);
  }
}
static void swatch_draw(int which, int v, float cx, float cy, float r) {
  if (!TM.swSeen[which]) {
    TM.swSeen[which] = 1;
    TM.swCur[which] = TM.swFrom[which] = v;
    mo_set(&TM.swK[which], 1);
  } else if (v != TM.swCur[which]) {
    TM.swFrom[which] = TM.swCur[which];
    TM.swCur[which] = v;
    mo_set(&TM.swK[which], 0);
    mo_to(&TM.swK[which], 1, .22f, C_OUT, 0);
  }
  float k = TM.swK[which].v;
  if (k < 1)
    swatch_one(which, TM.swFrom[which], cx, cy, r, 1 - k);
  swatch_one(which, v, cx, cy, r * (.84f + .16f * k), k < 1 ? fminf(1, k * 1.6f) : 1);
  gfx_ring(cx - r, cy - r, 2 * r, 2 * r, r, 1.5f, WHITE_A(64)); /* its edge, so black shows on the dark tray */
}
#define SRC_W 1000.0f /* the tray */
#define SRC_RW (SRC_W - 62) /* a row */
#define SRC_LH 600.0f /* the list's window at most */
#define SRC_VH      \
  (fminf(           \
      SRC_LH,       \
      fmaxf(150.0f, \
            SR.tot - 10))) /* the list's window: as tall as what is in it (groups folded, it shrinks), up to SRC_LH */
static int src_tray(void) {
  int ak = P.tray.kind < 0 ? -P.tray.kind : P.tray.kind;
  return ak == 2 || ak == 5;
}
static void srcs_free(void) {
  for (int i = 0; i < P.srcs.ng; i++) {
    free(P.srcs.g[i].items);
    free(P.srcs.g[i].rows);
  }
  memset(&P.srcs, 0, sizeof P.srcs);
  free(SR.r);
  SR.r = NULL;
  SR.n = SR.cap = 0;
  SR.idx = -1;
}
static void src_rows(void);
static int src_same_addon(unsigned long long key, const char *name) {
  if (P.st.addonKey && key)
    return P.st.addonKey == key;
  return P.st.addon[0] && !strcmp(name, P.st.addon);
}
static int src_match(const Stream *s) {
  if (!s->url[0])
    return 0;
  int sameAddon = src_same_addon(s->addonKey, s->addon);
  if (!sameAddon && (P.st.addonKey || P.st.addon[0]))
    return 0;
  if (!strcmp(s->url, P.st.url) || !strcmp(s->url, P.url) || (P.altTried && !strcmp(s->url, P.alt)))
    return 3;
  if (s->p2p && P.st.p2p) {
    size_t n = strcspn(s->url, "?");
    if (strcspn(P.st.url, "?") == n && !strncasecmp(s->url, P.st.url, n))
      return 3;
  }
  if (sameAddon && P.st.hash[0] && !strcmp(s->hash, P.st.hash))
    return 2;
  if (sameAddon && P.st.filename[0] && !strcmp(s->filename, P.st.filename))
    return 1;
  if (sameAddon && P.st.title[0] && !strcmp(s->title, P.st.title) && !strcmp(s->name, P.st.name))
    return 1;
  return 0;
}
static int src_playing_group(void) {
  if (strcmp(P.srcs.vid, P.vid))
    return -1;
  for (int i = 0; i < P.srcs.ng; i++) {
    const StreamAddon *addon = &P.srcs.g[i].addon;
    if (src_same_addon(addon->key, addon->name))
      return i;
  }
  return -1;
}
static int src_find(unsigned tok) {
  if (!tok)
    return -1;
  for (int i = 0; i < P.srcs.ng; i++)
    if (P.srcs.g[i].tok == tok)
      return i;
  return -1;
}
static void on_src_part(StreamGroup *g, int gi, void *ud) {
  (void)gi;
  int k = P.open ? src_find((unsigned)(uintptr_t)ud) : -1;
  if (k < 0) {
    free(g->items);
    return;
  } /* a list for a tray since closed: dropped */
  /* "Sources in these languages only": the tray lists no other audio language (the stream playing stays) */
  g->n = best_hide_filter(g->items, g->n, k == src_playing_group() && P.st.url[0] ? src_match : NULL);
  free(P.srcs.g[k].items);
  free(P.srcs.g[k].rows);
  P.srcs.g[k].items = g->items;
  P.srcs.g[k].n = g->n;
  P.srcs.g[k].rows =
      calloc(g->n ? g->n : 1, sizeof(SourceLayout)); /* the list is ours now; its rows measured once, as they come */
  if (!P.srcs.g[k].rows) {
    free(g->items);
    P.srcs.g[k].items = NULL;
    P.srcs.g[k].n = 0;
  }
}
static void on_src_done(int total, void *ud) {
  (void)total;
  int k = P.open ? src_find((unsigned)(uintptr_t)ud) : -1;
  if (k < 0)
    return;
  P.srcs.g[k].tok = 0;
  __typeof__(P.srcs.g[0]) *g = &P.srcs.g[k];
  /* A refreshed or shortened list may omit the stream whose file is still playing. */
  if (k == src_playing_group() && P.st.url[0]) {
    int found = 0;
    for (int i = 0; i < g->n && !found; i++)
      found = src_match(&g->items[i]);
    if (!found) {
      Stream *items = realloc(g->items, (g->n + 1) * sizeof *items);
      if (items) {
        g->items = items;
        SourceLayout *rows = realloc(g->rows, (g->n + 1) * sizeof *rows);
        if (rows) {
          g->rows = rows;
          g->rows[g->n] = (SourceLayout){ 0 };
          g->items[g->n++] = P.st;
        }
      }
    }
  }
  g->st = g->n ? 2 : 3;
  int any = 0;
  for (int i = 0; i < g->n; i++)
    if (g->items[i].url[0])
      any = 1;
  if (!any && g->open && !g->touched) {
    g->open = 0;
    g->leaving = g->seen;
    if (g->seen)
      mo_to(&g->fa, 0, .2f, C_EASE, 0);
  } /* nothing from it: its header alone, folded (opened again on OK) */
  else if (g->seen) {
    mo_set(&g->ia, 0);
    mo_to(&g->ia, 1, .24f, C_OUT, 0);
  } /* its rows fade in where the waiting ones were */
  if (src_tray())
    src_rows();
}
/* a folded list's rows go once it has closed */
static void src_tick(float dt) {
  int gone = 0;
  for (int i = 0; i < P.srcs.ng; i++) {
    __typeof__(P.srcs.g[0]) *g = &P.srcs.g[i];
    mo_tick(&g->fa, dt);
    mo_tick(&g->bh, dt);
    mo_tick(&g->ia, dt);
    if (g->leaving && !g->fa.on && !g->bh.on) {
      g->leaving = 0;
      gone = 1;
    }
  }
  if (gone && src_tray())
    src_rows();
}
static void src_ask(int k) {
  if (k < 0 || k >= P.srcs.ng || P.srcs.g[k].st)
    return;
  P.srcs.g[k].st = 1;
  if (!++srcAsk)
    ++srcAsk;
  P.srcs.g[k].tok = srcAsk;
  src_rows();
  sb_streams_one(P.type, P.srcs.vid, k, on_src_part, on_src_done, (void *)(uintptr_t)srcAsk);
} /* (an addon that is gone answers at once: empty) */
static void srcs_begin(const char *vid) {
  if (P.srcs.on && !strcmp(P.srcs.vid, vid))
    return;
  srcs_free();
  StreamAddon *addons = malloc(ADDONS_MAX * sizeof *addons);
  if (!addons)
    return;
  snprintf(P.srcs.vid, sizeof P.srcs.vid, "%s", vid);
  P.srcs.on = 1;
  int n = sb_stream_addons(P.type, vid, addons, ADDONS_MAX);
  for (int i = 0; i < n; i++) {
    P.srcs.g[i].addon = addons[i];
    if (!P.srcs.g[i].addon.name[0])
      snprintf(P.srcs.g[i].addon.name, sizeof P.srcs.g[i].addon.name, "%s", T("Addon"));
    P.srcs.g[i].open = 1;
  }
  free(addons);
  P.srcs.ng = n;
}
/* Same three lines as the title sheet, measured only when results arrive. */
#define SN_PX 27
#define SN_LH 34.0f
#define SD_PX 24
#define SD_LH 33.0f
#define SRC_CACHE_ICO 24.0f
static void src_measure(SourceLayout *row, const Stream *s, const FmtFactsInput *in) {
  source_label(&row->label, s, in, 0);
  float cacheW = stream_cache_icon(s) ? SRC_CACHE_ICO + 10 : 0;
  int nl = text_wrap_count(row->label.name, SRC_RW - 44 - 150 - cacheW, 2, SN_PX, 700, 0);
  int lines = !!row->label.badges[0] + !!row->label.caption[0];
  row->height = 36 + (nl ? nl : 1) * SN_LH + (lines ? 8 + lines * SD_LH : 0);
}
static SRow *sr_add(int k, int g, int i) {
  if (SR.n >= SR.cap) {
    int c = SR.cap ? SR.cap * 2 : 64;
    SRow *r = realloc(SR.r, c * sizeof *r);
    if (!r)
      return NULL;
    SR.r = r;
    SR.cap = c;
  }
  SRow *x = &SR.r[SR.n++];
  memset(x, 0, sizeof *x);
  x->k = k;
  x->g = g;
  x->i = i;
  return x;
}
static int src_focusable(int i) {
  return i >= 0 && i < SR.n && (SR.r[i].k == 5 || (SR.r[i].k == 3 && P.srcs.g[SR.r[i].g].open));
} /* (a folding list's rows are only drawn) */
static void src_rows(void) {
  int fk = -1, fg = -1, fi = -1;
  if (src_focusable(SR.idx)) {
    fk = SR.r[SR.idx].k;
    fg = SR.r[SR.idx].g;
    fi = SR.r[SR.idx].i;
  }
  SR.playingGroup = SR.playingItem = -1;
  if (!strcmp(P.srcs.vid, P.vid)) {
    int quality = 0;
    for (int g = 0; g < P.srcs.ng; g++)
      for (int i = 0; i < P.srcs.g[g].n; i++) {
        int match = src_match(&P.srcs.g[g].items[i]);
        if (match > quality) {
          quality = match;
          SR.playingGroup = g;
          SR.playingItem = i;
        }
      }
    if (SR.focusPlaying && SR.playingGroup >= 0 && !P.srcs.g[SR.playingGroup].open) {
      __typeof__(P.srcs.g[0]) *g = &P.srcs.g[SR.playingGroup];
      g->open = 1;
      g->leaving = 0;
      mo_to(&g->fa, 1, .26f, C_OUT, 0);
    }
  }
  SR.n = 0;
  for (int g = 0; g < P.srcs.ng; g++) {
    sr_add(5, g, -1);
    if (!P.srcs.g[g].open && !P.srcs.g[g].leaving)
      continue;
    int st = P.srcs.g[g].st;
    if (st <= 1) {
      sr_add(1, g, 0);
      sr_add(1, g, 1);
    } else {
      int any = 0;
      for (int i = 0; i < P.srcs.g[g].n; i++)
        if (P.srcs.g[g].items[i].url[0]) {
          sr_add(3, g, i);
          any = 1;
        }
      if (!any)
        sr_add(0, g, 0);
    }
  }
  if (!P.srcs.ng)
    sr_add(0, -1, 0);
  FmtFactsInput in = fmtfacts_setup(best_dur(P.meta, P.type), P.langPri);
  in.title = P.name;
  /* where each row ends up; a folding list's rows stay under their header (they take no room) */
  float y = 0, body = 0;
  int bg = -1;
  for (int i = 0; i <= SR.n; i++) {
    SRow *r = i < SR.n ? &SR.r[i] : NULL;
    if ((!r || r->k == 5) && bg >= 0) {
      __typeof__(P.srcs.g[0]) *g = &P.srcs.g[bg];
      g->bhT = g->open ? body : 0;
      if (g->open)
        y += body;
      if (!g->seen) {
        mo_set(&g->bh, g->bhT);
        mo_set(&g->fa, g->open);
        mo_set(&g->ia, 1);
        g->seen = 1;
      } else
        mo_to(&g->bh, g->bhT, GLIDE_DUR, C_GLIDE, 0);
      bg = -1;
    }
    if (!r)
      break;
    if (r->k == 5 && i)
      y += 14;
    if (r->k == 3) {
      SourceLayout *row = &P.srcs.g[r->g].rows[r->i];
      if (row->height <= 0)
        src_measure(row, &P.srcs.g[r->g].items[r->i], &in);
      r->h = row->height;
    } else
      r->h = r->k == 5 ? 60 : r->k == 1 ? 18 + SN_LH + 8 + SD_LH + 18 : 60;
    if (r->k == 5) {
      r->y = y;
      y += r->h + 10;
      bg = r->g;
      body = 0;
    } else if (bg >= 0) {
      r->y = y + body;
      body += r->h + 10;
    } else {
      r->y = y;
      y += r->h + 10;
    }
  }
  SR.tot = y;
  SR.idx = -1;
  if (SR.focusPlaying && SR.playingGroup >= 0)
    for (int i = 0; i < SR.n; i++)
      if (SR.r[i].k == 3 && SR.r[i].g == SR.playingGroup && SR.r[i].i == SR.playingItem) {
        SR.idx = i;
        SR.focusPlaying = 0;
        break;
      }
  if (SR.idx < 0 && fk >= 0)
    for (int i = 0; i < SR.n; i++)
      if (SR.r[i].k == fk && SR.r[i].g == fg && SR.r[i].i == fi) {
        SR.idx = i;
        break;
      }
  if (SR.idx < 0 && fg >= 0)
    for (int i = 0; i < SR.n; i++)
      if (SR.r[i].k == 5 && SR.r[i].g == fg) {
        SR.idx = i;
        break;
      } /* its row went: its addon's header */
  if (SR.idx < 0 && SR.focusPlaying) {
    int group = src_playing_group();
    if (group >= 0)
      for (int i = 0; i < SR.n; i++)
        if (SR.r[i].k == 5 && SR.r[i].g == group) {
          SR.idx = i;
          break;
        }
  } /* the source is still loading: wait on its addon's header */
  if (SR.idx < 0)
    for (int i = 0; i < SR.n; i++)
      if (src_focusable(i)) {
        SR.idx = i;
        break;
      }
}
static void close_tray(void);
static void alt_choose(const Stream *source) {
  if (!sb_playback_allows(source)) {
    toast(T("P2P playback is disabled in Debrid only mode"), 2500, NULL);
    return;
  }
  if (!strncmp(source->url, "http://", 7) || !strncmp(source->url, "https://", 8)) {
    char local[SB_URL_MAX] = "";
    int wantsProxy = source->hdrs[0] || source->rhdrs[0];
    const char *url = source->url;
    if (wantsProxy && hproxy_url(url, source->hdrs, source->rhdrs, local, sizeof local))
      url = local;
    if ((!wantsProxy || local[0]) && tizen_audio_source_start(url)) {
      P.altDelay = 0;
      P.altAudioP2p = sb_playback_p2p(source);
      tizen_audio_source_sync(0);
      close_tray();
      toast(T("Opening alternate audio"), 2500, NULL);
      return;
    }
  }
  toast(T("This source cannot be used for alternate audio"), 3000, NULL);
}
static void src_choose(int i) {
  if (!src_focusable(i))
    return;
  SRow r = SR.r[i];
  if (r.k == 5) {
    __typeof__(P.srcs.g[0]) *g = &P.srcs.g[r.g];
    g->open = !g->open;
    g->touched = 1;
    g->leaving = !g->open; /* a header: its list slides and fades open or folds away, the rows below glide */
    mo_to(&g->fa, g->open, g->open ? .26f : .2f, g->open ? C_OUT : C_EASE, 0);
    if (g->open)
      src_ask(r.g);
    src_rows();
    return;
  }
  int same = P.tray.kind == 2;
  char v[80];
  snprintf(v, sizeof v, "%s", same ? P.vid : P.tray.epvid);
  Stream s = P.srcs.g[r.g].items[r.i];
  if (P.altPicking) {
    alt_choose(&s);
    return;
  }
  autoPick = autoFromStart = 0; /* (picked from the tray) */
  play_stream(&s, v, same ? video_time() : 0);
}
/* alternate audio rows of the Audio tray (none unless the platform offers it) */
static void alt_tray_rows(void) {
  if (tizen_audio_source_available() && !P.isTrailer && dur() > 0) {
    TItem *x = add_item(P.tray.row, &P.tray.n, MAXROW, 4);
    if (x) {
      snprintf(x->lb, sizeof x->lb, "%s", T("Audio from another source"));
      snprintf(x->u, sizeof x->u, "alt-pick");
    }
    if (tizen_audio_source_status() > 0) {
      static const char *const labels[] = { "Original audio", "Sync alternate audio", "Audio earlier", "Audio later" };
      static const char *const ids[] = { "alt-original", "alt-sync", "alt-earlier", "alt-later" };
      for (int i = 0; i < 4; i++) {
        x = add_item(P.tray.row, &P.tray.n, MAXROW, 4);
        if (!x)
          break;
        snprintf(x->lb, sizeof x->lb, "%s", T(labels[i]));
        snprintf(x->u, sizeof x->u, "%s", ids[i]);
        if (i > 1)
          snprintf(x->vl, sizeof x->vl, "%+.2f s", P.altDelay / 1000.0);
      }
    }
  }
}
/* one "provider:N" shortcut in the Addons tab; returns whether it is the provider being browsed */
static int provider_shortcut(TCol *c1, TCol *c2, const char *name, int order) {
  TItem *x = col_add(c1, 4);
  snprintf(x->lb, sizeof x->lb, "%s", name);
  snprintf(x->u, sizeof x->u, "provider:%d", order);
  x->i = order;
  x->on = P.browseProvider == order + 1;
  if (x->on)
    snprintf(c2->title, sizeof c2->title, "%s", name);
  return x->on;
}
static int second_tab(void) {
  return !P.isTrailer && P.tray.tab >= P.tray.ntabs / 2 && P.tray.ntabs > 0;
}
enum { TOOLS = 7, TIMER, SCENES, REMOVE_SCENES };
static TItem *tool_item(const char *id, const char *label, int value) {
  /* The longest tray has at most SCENE_MAX + 2 items. */
  TItem *x = add_item(P.tray.row, &P.tray.n, MAXROW, 4);
  x->i = value;
  x->tool = 1;
  snprintf(x->u, sizeof x->u, "%s", id);
  snprintf(x->lb, sizeof x->lb, "%s", label);
  return x;
}
static const char *timer_label(int minutes) {
  if (minutes <= 0)
    return minutes ? T("End of video") : T("Off");
  char n[16];
  snprintf(n, sizeof n, "%d", minutes);
  return T1("{m}m", "m", n);
}
static int seekable_video(void) {
  return !P.isTrailer && strcmp(P.type, "tv") && dur() > 0 && r81_place_sure();
}
static void tools_rows(int kind) {
  const char *title = kind == TIMER ? T("Sleep timer") : kind == SCENES ? T("Saved scenes")
                      : kind == REMOVE_SCENES ? T("Remove scene") : T("More");
  snprintf(P.tray.title, sizeof P.tray.title, "%s", title);
  if (kind == TOOLS) {
    if (seekable_video())
      tool_item("replay", T("Replay 10 seconds"), 0);
    TItem *x = tool_item("sleep", T("Sleep timer"), 0);
    int left = P.sleep.minutes;
    if (left > 0)
      left = (int)fmax(1, ceil((P.sleep.deadline - now_()) / 60));
    snprintf(x->sub, sizeof x->sub, "%s", timer_label(left));
    if (seekable_video()) {
      tool_item("search", T("Search dialogue"), 0);
      if (P.scenes.key[0]) {
        tool_item("save", T("Save scene"), 0);
        x = tool_item("scenes", T("Saved scenes"), 0);
        snprintf(x->vl, sizeof x->vl, "%d", P.scenes.n);
      }
    }
    tool_item("captions", T("Toggle subtitles"), 0);
  } else if (kind == TIMER) {
    static const int times[] = { 0, 15, 30, 45, 60, 90, -1 };
    for (size_t i = 0; i < sizeof times / sizeof *times; i++) {
      if (times[i] < 0 && !strcmp(P.type, "tv"))
        continue;
      TItem *x = tool_item("timer", timer_label(times[i]), times[i]);
      x->tool = 0;
      x->on = P.sleep.minutes == times[i];
    }
  } else {
    for (int i = 0; i < P.scenes.n; i++) {
      char label[24];
      fmt_time(P.scenes.at[i], label, sizeof label);
      tool_item(kind == REMOVE_SCENES ? "remove" : "jump", label, P.scenes.at[i]);
    }
    if (kind == SCENES) {
      tool_item("save", T("Save scene"), 0);
      if (P.scenes.n)
        tool_item("edit", T("Remove scene"), 0);
    }
  }
}
static void tray_data(void) {
  struct {
    int kind;
  } t = { P.tray.kind };
  int oldTabs = P.tray.ntabs;
  P.tray.ntabs = 0;
  P.tray.n = 0;
  cols_clear();
  P.tray.title[0] = 0;
  if (t.kind >= TOOLS) {
    tools_rows(t.kind);
    return;
  }
  if (t.kind == 4) { /* subtitles: four columns; with subtitles addons installed (or subtitles the stream carried), a
                        second tab lists theirs by language */
    TCol *c1 = &P.tray.cols[0], *c2 = &P.tray.cols[1], *c3 = &P.tray.cols[2], *c4 = &P.tray.cols[3];
    P.tray.ncols = 4;
    int addons = P.nAdxSources > 0 || P.nAdx > 0;
    if (!P.isTrailer) {
      P.tray.ntabs = addons ? 4 : 2;
      if (oldTabs == 2 && addons && P.tray.tab == 1)
        P.tray.tab = 2;
      if (oldTabs == 4 && !addons)
        P.tray.tab /= 2;
      snprintf(P.tray.tabs[0], 48, "%s", T("Subtitles"));
      if (addons) {
        snprintf(P.tray.tabs[1], 48, "%s", T("Addons"));
        snprintf(P.tray.tabs[3], 48, "%s", T("Second add-ons"));
      }
      snprintf(P.tray.tabs[addons ? 2 : 1], 48, "%s", T("Second subtitles"));
    }
    if (P.tray.tab >= P.tray.ntabs)
      P.tray.tab = 0;
    int addonsTab = addons && (P.tray.tab & 1), second = second_tab();
    int loading = second ? secondSub.wait : SL.wait;
    snprintf(c3->title, 64, "%s", T("Style"));
    snprintf(c4->title, 64, "%s", T("Delay"));
    {
      char dl[24];
      snprintf(dl, sizeof dl, "%s%.2f", P.subDelay > 0 ? "+" : "", P.subDelay);
      snprintf(c4->vl, 32, "%s", T1("{n} s", "n", dl));
    }
    TItem *x;
    if (!addonsTab) {
      snprintf(c1->title, 64, "%s", P.isTrailer ? T("Subtitles") : T("In the file"));
      snprintf(c2->title, 64, "%s", P.isTrailer ? T("Languages") : "OpenSubtitles");
      x = col_add(c1, 4);
      snprintf(x->lb, 200, "%s", T("Off"));
      x->on = second ? secondSub.embedded < 0 && !secondSub.list : !strcmp(P.curSub, "off");
      snprintf(x->u, 1024, "off");
      if (!P.isTrailer) {
        if (!P.embKnown && !P.nEmb) {
          col_add(c1, 1);
          col_add(c1, 1);
        } /* the file's head is still being read */ else if (!P.nEmb) {
          x = col_add(c1, 0);
          snprintf(x->lb, 200, "%s", T("None in this file"));
        } else {
          TrackOrder keys[EMB_MAX];
          int order[EMB_MAX];
          const char *wanted = want_sub();
          for (int i = 0; i < P.nEmb; i++) {
            const char *name = lang_name(P.emb[i].lang);
            keys[i] = (TrackOrder){ .language = lang_match(P.emb[i].lang, wanted),
                                   .label = *name ? name : P.emb[i].lang };
          }
          track_order(keys, order, P.nEmb);
          for (int j = 0; j < P.nEmb; j++) {
            int i = order[j];
            char k[16];
            snprintf(k, sizeof k, "emb:%d", P.emb[i].idx);
            int selected = second ? secondSub.embedded == P.emb[i].idx : !strcmp(P.curSub, k);
            if ((second && (!P.mkvTracksOk || embKind[i] == EMB_PGS)) ||
                (!sub_lang_shown(P.emb[i].lang) && !selected))
              continue; /* (Subtitles shown: the one on stays) */
            x = col_add(c1, 4);
            emb_language(i, x->lb, sizeof x->lb);
            if (embKind[i] == EMB_PGS)
              snprintf(x->sub, sizeof x->sub, "PGS");
            subtitle_flags(x->sub, sizeof x->sub, emb_flags(i));
            x->i = P.emb[i].idx;
            x->on = selected;
            x->spin = (x->on && loading) || subNext[second].emb == P.emb[i].idx;
            snprintf(x->u, 1024, "%s", k);
          }
        }
        if (P.nEmb && c1->n == 1) { /* only Off: the file's tracks are all in other languages */
          x = col_add(c1, 0);
          snprintf(x->lb, 200, "%s", T("None in your languages"));
        }
      }
      /* the built-in OpenSubtitles list (the addons' are in their own tab) */
      int onExt = second ? second_row(1, P.ext, P.nExt) : sub_row(1, P.ext, P.nExt);
      for (int i = 0; i < P.nExt; i++) {
        if (!sub_lang_shown(P.ext[i].lang) && i != onExt)
          continue;
        int same = 0;
        for (int j = 0; j < P.nExt; j++)
          if (!strcmp(P.ext[j].lang, P.ext[i].lang))
            same++;
        x = col_add(c2, 4);
        if (same > 1)
          snprintf(x->lb, 200, "%s %d", T(P.ext[i].name), P.ext[i].n); /* the page's two spaces show as one */
        else
          snprintf(x->lb, 200, "%s", T(P.ext[i].name));
        subtitle_flags(x->sub, sizeof x->sub, track_subtitle_flags(P.ext[i].rel) | track_subtitle_flags(P.ext[i].label));
        x->on = i == onExt;
        x->spin = (x->on && loading) || sub_next_is(second, 1, &P.ext[i]);
        x->ls = 1;
        x->i = i;
        snprintf(x->u, 1024, "%s", P.ext[i].url);
      }
      if (!c2->n) {
        if (P.extLoading && !P.isTrailer) {
          col_add(c2, 1);
          col_add(c2, 1);
          col_add(c2, 1);
        } else {
          x = col_add(c2, 0);
          snprintf(x->lb, 200, "%s", T(P.nExt ? "None in your languages" : "None found"));
        }
      }
    } else {
      /* the addons' tab: their languages (the one you read first, then by name), and the chosen language's subtitles
         from every addon, each with its addon's name */
      const char *w = want_sub();
      char keys[64][24], names[64][64], onKey[24] = "";
      int cnt[64], nk = 0, onAdx = second ? second_row(2, P.adx, P.nAdx) : sub_row(2, P.adx, P.nAdx);
      if (onAdx >= 0)
        snprintf(onKey, sizeof onKey, "%s", P.adx[onAdx].lang);
      for (int i = 0; i < P.nAdx; i++) {
        const SubEntry *e = &P.adx[i];
        const char *k = e->lang;
        if (!sub_lang_shown(k) && i != onAdx)
          continue; /* (Subtitles shown; the language of the one on stays) */
        int f = -1;
        for (int q = 0; q < nk; q++)
          if (!strcmp(keys[q], k))
            f = q;
        if (f < 0 && nk < 64) {
          f = nk++;
          snprintf(keys[f], 24, "%s", k);
          snprintf(names[f], 64, "%s", T(e->name));
          cnt[f] = 0;
        }
        if (f >= 0)
          cnt[f]++;
      }
      for (int a = 1; a < nk; a++)
        for (int b = a; b > 0; b--) {
          int pa = lang_match(keys[b - 1], w), pb = lang_match(keys[b], w);
          if (pb > pa || (pb == pa && strcasecmp(names[b - 1], names[b]) > 0)) {
            char t1[24], t2[64];
            int tc = cnt[b];
            memcpy(t1, keys[b], sizeof t1);
            memcpy(t2, names[b], sizeof t2);
            memcpy(keys[b], keys[b - 1], sizeof t1);
            memcpy(names[b], names[b - 1], sizeof t2);
            cnt[b] = cnt[b - 1];
            memcpy(keys[b - 1], t1, sizeof t1);
            memcpy(names[b - 1], t2, sizeof t2);
            cnt[b - 1] = tc;
          } else
            break;
        }
      int have = 0;
      for (int q = 0; q < nk; q++)
        if (!strcmp(keys[q], P.subLang))
          have = 1;
      if (!have) {
        int pick = -1; /* the language of the subtitle on, else the one you read, else the first */
        if (onKey[0])
          for (int q = 0; q < nk; q++)
            if (!strcmp(keys[q], onKey))
              pick = q;
        if (pick < 0 && nk)
          pick = 0;
        if (pick >= 0)
          memcpy(P.subLang, keys[pick], sizeof P.subLang);
      }
      snprintf(c1->title, 64, "%s", T("Language"));
      c2->title[0] = 0;
      for (int q = 0; q < nk; q++) {
        x = col_add(c1, 4);
        snprintf(x->lb, sizeof x->lb, "%.63s", names[q]);
        snprintf(x->vl, 48, "%d", cnt[q]);
        snprintf(x->u, sizeof x->u, "lang:%.23s", keys[q]);
        x->on = !P.browseProvider && !strcmp(keys[q], P.subLang);
        if (x->on)
          memcpy(c2->title, names[q], sizeof names[q]);
        if (onKey[0] && !strcmp(onKey, keys[q]))
          x->d = 1;
      } /* d: the tick (a subtitle of this language is on); on: the language shown beside */
      int pending = P.browseProvider ? 0 : P.adxLoading;
      for (int i = 0; i < P.nAdxSources; i++)
        if (provider_shortcut(c1, c2, P.adxSources[i].name, P.adxSources[i].order))
          pending = P.adxSources[i].pending;
      if (P.nAdx && P.adx[0].from == SUB_STREAM) /* stream entries sort first, all with order 0 */
        provider_shortcut(c1, c2, P.adx[0].addon, P.adx[0].order);
      if (!nk) {
        if (P.adxLoading) {
          col_add(c1, 1);
          col_add(c1, 1);
          col_add(c1, 1);
        } else {
          x = col_add(c1, 0); /* (results exist but Subtitles shown hides every one: not "None found") */
          snprintf(x->lb, 200, "%s", T(P.nAdx ? "None in your languages" : "None found"));
        }
      }
      if (!c2->title[0])
        snprintf(c2->title, 64, "%s", T("Subtitles"));
      for (int i = 0; i < P.nAdx; i++) {
        const SubEntry *e = &P.adx[i];
        const char *k = e->lang;
        if (P.browseProvider ? P.browseProvider != e->order + 1 : strcmp(k, P.subLang))
          continue;
        x = col_add(c2, 4);
        if (e->label[0])
          snprintf(x->lb, 200, "%s · %s", T(e->name), e->label);
        else if (e->n > 1)
          snprintf(x->lb, 200, "%s %d", T(e->name), e->n);
        else
          snprintf(x->lb, 200, "%s", T(e->name));
        snprintf(x->sub, 120, "%s", P.browseProvider ? T(e->name) : e->addon);
        subtitle_flags(x->sub, sizeof x->sub, track_subtitle_flags(e->label) | track_subtitle_flags(e->rel));
        x->on = i == onAdx;
        x->spin = (x->on && loading) || sub_next_is(second, 2, e);
        x->ls = 2;
        x->i = i;
        snprintf(x->u, 1024, "%s", e->url);
      }
      if (!c2->n && pending) {
        col_add(c2, 1);
        col_add(c2, 1);
      } else if (!c2->n && (nk || P.browseProvider)) {
        x = col_add(c2, 0);
        snprintf(x->lb, 200, "%s", T("None found"));
      }
    }
    int ci = color_idx();
    x = col_add(c3, 4);
    x->tool = 1;
    snprintf(x->lb, 200, "%s", T("Size"));
    snprintf(x->vl, 48, "%d%%", SUB_SIZES[size_idx()]);
    snprintf(x->u, 1024, "size");
    x = col_add(c3, 4);
    x->tool = 1;
    snprintf(x->lb, 200, "%s", T("Colour"));
    snprintf(x->u, 1024, "color"); /* colour and background: shown by their swatch (drawn with the column) */
    x = col_add(c3, 4);
    x->tool = 1;
    snprintf(x->lb, 200, "%s", T("Opacity"));
    snprintf(x->vl, 48, "%d%%", SUB_OPS[op_idx()]);
    snprintf(x->u, 1024, "op");
    x = col_add(c3, 4);
    x->tool = 1;
    snprintf(x->lb, 200, "%s", T("Position"));
    if (pos_idx() == SUBPOS_DEF)
      snprintf(x->vl, 48, "%s", T("Default"));
    else
      snprintf(x->vl, 48, "%+d%%", SUBPOS_PCT[pos_idx()]);
    snprintf(x->u, 1024, "pos");
    x = col_add(c3, 4);
    x->tool = 1;
    snprintf(x->lb, 200, "%s", T("Background"));
    snprintf(x->u, 1024, "bg");
    (void)ci;
    if (!P.isTrailer) {
      x = col_add(c4, 4);
      x->tool = 1;
      snprintf(x->lb, sizeof x->lb, "%s", T("Search dialogue"));
      snprintf(x->u, sizeof x->u, "dialogue");
    }
    if (!P.isTrailer && !second && !strncmp(P.curSub, "ext:", 4)) {
      x = col_add(c4, 4);
      x->tool = 1;
      snprintf(x->lb, 200, "%s", T("Auto-sync"));
      snprintf(x->sub, sizeof x->sub, "%.*s", (int)sizeof x->sub - 1, SY.st);
      snprintf(x->u, 1024, "sync");
      x = col_add(c4, 4);
      x->tool = 1;
      snprintf(x->lb, 200, "%s", T("Encoding"));
      snprintf(x->vl, 48, "%d", enc_page(P.subEnc)); /* the page for text that shows as the wrong letters */
      snprintf(x->u, 1024, "enc");
    } /* a downloaded subtitle: lined up with the file's own */
    x = col_add(c4, 4);
    x->tool = 1;
    snprintf(x->lb, 200, "%s", T("Adjust"));
    snprintf(x->sub, 120, "%s", T("While you watch"));
    snprintf(x->u, 1024, "dlyopen"); /* the small card at the top: the film stays in view */
    x = col_add(c4, 4);
    x->tool = 1;
    x->d = 0;
    snprintf(x->lb, 200, "%s", T("Reset"));
    snprintf(x->u, 1024, "dly");
    if (P.isTrailer || (!addonsTab && !builtin_subs_on() && !P.nExt)) {
      /* One track list when the built-in provider is off; trailers put their languages under Off. */
      TCol *m = c1;
      for (int i = 0; i < c2->n; i++)
        if (c2->items[i].k == 4) {
          TItem *y = col_add(m, 4);
          *y = c2->items[i];
        }
      free(c2->items);
      P.tray.cols[1] = P.tray.cols[2];
      P.tray.cols[2] = P.tray.cols[3];
      memset(&P.tray.cols[3], 0, sizeof P.tray.cols[3]);
      P.tray.ncols = 3;
    }
  } else if (t.kind == 6) {
    PartyInfo in;
    if (!partyapp_info(&in)) {
      snprintf(P.tray.title, sizeof P.tray.title, "%s", T("Watch Together"));
      TItem *x = add_item(P.tray.row, &P.tray.n, MAXROW, 4);
      snprintf(x->lb, sizeof x->lb, "%s", T("Start a party"));
      snprintf(x->u, sizeof x->u, "create");
    } else {
      snprintf(P.tray.title, sizeof P.tray.title, "%s   %s   (%d)%s", T("Watch Together"), in.code, in.nMembers,
               in.connected ? "" : T(" • Connecting…"));
      if (in.isHost || in.behind) {
        TItem *x = add_item(P.tray.row, &P.tray.n, MAXROW, 4);
        snprintf(x->lb, sizeof x->lb, "%s", in.isHost ? T("Host controls only") : T("Catch up"));
        snprintf(x->u, sizeof x->u, "%s", in.isHost ? "host" : "catch");
        x->on = in.isHost && in.hostOnly;
      }
      TItem *x = add_item(P.tray.row, &P.tray.n, MAXROW, 4);
      snprintf(x->lb, sizeof x->lb, "%s", T("Leave party"));
      snprintf(x->u, sizeof x->u, "leave");
      if (in.isHost) {
        x = add_item(P.tray.row, &P.tray.n, MAXROW, 4);
        snprintf(x->lb, sizeof x->lb, "%s", T("End party for everyone"));
        snprintf(x->u, sizeof x->u, "end");
      }
      for (int i = 0; i < in.nMembers && P.tray.n < MAXROW; i++) {
        x = add_item(P.tray.row, &P.tray.n, MAXROW, 0);
        snprintf(x->lb, sizeof x->lb, "%s%s", in.members[i].isHost ? "★ " : "", in.members[i].name);
      }
    }
  } else if (t.kind == 3) {
    snprintf(P.tray.title, 300, "%s", T("Audio"));
    AudioTracks a;
    audio_read(&a);
#if SB_WEBOS
    a.report = audio_current_report();
#endif
    int n = a.nFile ? a.nFile : a.nNative, sel = audio_selected_id(&a);
    TrackOrder keys[AUDIO_MAX];
    int order[AUDIO_MAX];
    const char *want[4];
    int nw = want_order(want);
    for (int i = 0; i < n; i++)
      keys[i] = audio_order_key(&a, i, want, nw);
    track_order(keys, order, n);
    for (int i = 0; i < n; i++) {
      TItem *x = add_item(P.tray.row, &P.tray.n, MAXROW, 4);
      x->i = audio_row(&a, order[i], x->lb, sizeof x->lb, x->sub, sizeof x->sub);
      x->on = x->i == sel;
    }
    if (!n) {
      TItem *x = add_item(P.tray.row, &P.tray.n, MAXROW, 0);
      snprintf(x->lb, 200, "%s", T("None"));
    }
#if SB_WEBOS
    P.restartOffered = audio_restart_available();
    if (P.restartOffered) {
      TItem *x = add_item(P.tray.row, &P.tray.n, MAXROW, 4);
      x->i = -1;
      x->tool = 1;
      snprintf(x->lb, sizeof x->lb, "%s", T("Restart playback here"));
      snprintf(x->sub, sizeof x->sub, "%s", T("Try this if only Noir is silent"));
    }
#endif
    alt_tray_rows();
  } else if (t.kind == 1) { /* episodes: seasons on top, episode cards in a row */
    int ss[40], ns = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, P.videos) {
      int sn = cJSON_GetObjectItem(v, "season") ? (int)js_num(v, "season", 1) : 1;
      int f = 0;
      for (int i = 0; i < ns; i++)
        if (ss[i] == sn)
          f = 1;
      if (!f && ns < 40)
        ss[ns++] = sn;
    }
    for (int i = 1; i < ns; i++)
      for (int j = i; j > 0; j--) {
        int a = ss[j - 1], b = ss[j];
        if ((a == 0 && b != 0) || (a != 0 && b != 0 && a > b)) {
          int tmp = ss[j];
          ss[j] = ss[j - 1];
          ss[j - 1] = tmp;
        } else
          break;
      }
    int found = 0;
    for (int i = 0; i < ns; i++)
      if (ss[i] == P.tray.season)
        found = 1;
    if (!found && ns)
      P.tray.season = ss[0];
    for (int i = 0; i < ns; i++) {
      P.tray.seasonList[i] = ss[i];
      if (ss[i] == 0)
        snprintf(P.tray.tabs[i], 48, "%s", T("Specials"));
      else {
        char n[8];
        snprintf(n, sizeof n, "%d", ss[i]);
        snprintf(P.tray.tabs[i], 48, "%s", T1("Season {n}", "n", n));
      }
      if (ss[i] == P.tray.season)
        P.tray.tab = i;
    }
    P.tray.ntabs = ns;
    const cJSON *eps[400];
    int ne = 0;
    cJSON_ArrayForEach(v, P.videos) {
      int sn = cJSON_GetObjectItem(v, "season") ? (int)js_num(v, "season", 1) : 1;
      if (sn == P.tray.season && ne < 400)
        eps[ne++] = v;
    }
    for (int i = 1; i < ne; i++)
      for (int j = i; j > 0 && js_num(eps[j - 1], "episode", 0) > js_num(eps[j], "episode", 0); j--) {
        const cJSON *tmp = eps[j];
        eps[j] = eps[j - 1];
        eps[j - 1] = tmp;
      }
    for (int i = 0; i < ne && P.tray.n < MAXROW; i++) {
      const cJSON *e = eps[i];
      TItem *x = add_item(P.tray.row, &P.tray.n, MAXROW, 2);
      x->v = e;
      int en = (int)js_num(e, "episode", 0);
      const char *nm = js_str(e, "name", js_str(e, "title", NULL));
      if (nm)
        snprintf(x->lb, 200, "%d. %s", en, nm);
      else {
        char n[8];
        snprintf(n, sizeof n, "%d", en);
        snprintf(x->lb, 200, "%d. %s", en, T1("Episode {n}", "n", n));
      }
      const char *rel = js_str(e, "released", js_str(e, "firstAired", ""));
      int y, m, d;
      char ds[32] = "";
      if (sscanf(rel, "%d-%d-%d", &y, &m, &d) == 3)
        snprintf(ds, sizeof ds, "%d/%d/%d", d, m, y);
      if (sb_video_unreleased(e))
        snprintf(x->sub, 120, "%s", *ds ? T1("Upcoming · {d}", "d", ds) : T("Upcoming"));
      else
        snprintf(x->sub, 120, "%s", ds);
      snprintf(x->ov, 300, "%s", js_str(e, "overview", js_str(e, "description", "")));
      const char *th = js_str(e, "thumbnail", NULL);
      if (th && *th)
        snprintf(x->th, 512, "%s", th);
      else if (!strncmp(P.id, "tt", 2) && cJSON_GetObjectItem(e, "episode"))
        snprintf(x->th, 512, "https://episodes.metahub.space/%s/%d/%d/w300.jpg", P.id, P.tray.season, en);
      {
        char *p = strstr(x->th, "image.tmdb.org/t/p/");
        if (p) {
          p += 19;
          char *q = strchr(p, '/');
          if (q) {
            char rest[512];
            snprintf(rest, sizeof rest, "%s", q);
            snprintf(p, 512 - (p - x->th), "w300%s", rest);
          }
        }
      }
      x->on = !strcmp(js_str(e, "id", ""), P.vid);
    }
  } else if (t.kind == 2 || t.kind == 5) {
    if (t.kind == 2)
      snprintf(P.tray.title, 300, "%s",
               P.altPicking ? T("Audio from another source") :
               T("Sources"));
    P.tray.ntabs = 0;
    P.tray.tab = 0;
    srcs_begin(t.kind == 5 ? P.tray.epvid : P.vid);
    src_rows();
    int group = t.kind == 2 ? src_playing_group() : -1;
    src_ask(group >= 0 ? group : 0);
  }
}
static void render_tray(int fresh) {
  if (!P.tray.kind)
    return;
  if (src_tray()) {
    if (fresh) {
      SR.idx = -1;
      SR.focusPlaying = P.tray.kind == 2;
      SR.focusPlaying &= !P.altPicking;
    }
    tray_data();
    P.tray.zone = 0;
    return;
  } /* the sources: their own list */
  char keepU[1024] = "";
  char keepLb[200] = "";
  int keepK = -1, keepId = -1;
  {
    TItem *cur = NULL;
    if (P.tray.ncols)
      cur = P.tray.c < P.tray.ncols && P.tray.r[P.tray.c] >= 0 && P.tray.r[P.tray.c] < P.tray.cols[P.tray.c].n
                ? &P.tray.cols[P.tray.c].items[P.tray.r[P.tray.c]]
                : NULL;
    else
      cur = P.tray.idx >= 0 && P.tray.idx < P.tray.n ? &P.tray.row[P.tray.idx] : NULL;
    if (cur && !fresh) {
      snprintf(keepU, sizeof keepU, "%s", cur->u);
      snprintf(keepLb, sizeof keepLb, "%s", cur->lb);
      keepK = cur->k;
      keepId = cur->i;
    }
  }
  tray_data();
  if (P.tray.ncols) {
    if (fresh)
      for (int i = 0; i < P.tray.ncols; i++)
        P.tray.r[i] = first_on(P.tray.cols[i].items, P.tray.cols[i].n);
    for (int i = 0; i < P.tray.ncols; i++) {
      if (P.tray.r[i] < 0 || P.tray.r[i] >= P.tray.cols[i].n || !focusable(&P.tray.cols[i].items[P.tray.r[i]]))
        P.tray.r[i] = first_on(P.tray.cols[i].items, P.tray.cols[i].n);
      if (!fresh && keepK >= 0)
        for (int j = 0; j < P.tray.cols[i].n; j++)
          if (P.tray.cols[i].items[j].k == keepK && !strcmp(P.tray.cols[i].items[j].u, keepU) &&
              !strcmp(P.tray.cols[i].items[j].lb, keepLb)) {
            P.tray.c = i;
            P.tray.r[i] = j;
          }
    }
    if (fresh || P.tray.c >= P.tray.ncols || P.tray.r[P.tray.c] < 0) {
      P.tray.c = 0;
      for (int i = 0; i < P.tray.ncols; i++)
        if (P.tray.r[i] >= 0) {
          P.tray.c = i;
          break;
        }
    }
    if (P.tray.zone != 1 || !P.tray.ntabs)
      P.tray.zone = 2; /* (on the tabs: they keep it) */
  } else {
    int idx = -1;
    if (!fresh && keepK >= 0)
      for (int i = 0; i < P.tray.n; i++)
        if (P.tray.row[i].k == keepK &&
            (P.tray.kind == 3 ? P.tray.row[i].i == keepId : !strcmp(P.tray.row[i].lb, keepLb)) &&
            (keepK != 3 || (P.tray.row[i].st && !strcmp(P.tray.row[i].st->url, keepU)))) {
          idx = i;
          break;
        }
    if (idx < 0 && !fresh && P.tray.idx >= 0 && P.tray.idx < P.tray.n && focusable(&P.tray.row[P.tray.idx]))
      idx = P.tray.idx;
    if (idx < 0)
      idx = first_on(P.tray.row, P.tray.n);
    P.tray.idx = idx;
    if (P.tray.zone != 1 || !P.tray.ntabs)
      P.tray.zone = idx >= 0 ? 0 : (P.tray.ntabs ? 1 : 0);
  }
  tm_after();
}
static int subTab; /* the subtitle tab last used (kept while the app runs) */
static void switch_source(const Stream *s, const char *vid) {
  if (!P.open || P.closing)
    return;
  int same = !strcmp(vid, P.vid);
  if (same && !strcmp(s->url, P.st.url) && !strcmp(s->hdrs, P.st.hdrs) && !strcmp(s->rhdrs, P.st.rhdrs))
    return;
  if (!same && mix.queue.count)
    save_progress(1);
  autoPick = autoFromStart = 0;
  play_stream(s, vid, same ? video_time() : 0);
}
static void open_tray(int kind) {
  if (kind == 2 && !P.altPicking && !form_touch()) {
    char ep[300] = "";
    if (P.episode > 0)
      snprintf(ep, sizeof ep, "S%d:E%d%s%s", P.season, P.episode, *P.epTitle ? " · " : "", P.epTitle);
    streams_in_video(P.type, P.id, P.vid, P.name, ep, &P.st, switch_source);
    return;
  }
  if (kind != 2 && kind != 5)
    srcs_free();
  else {
    mo_set(&SR.y, 0);
    mo_set(&SR.plA, 0);
  }
  P.mode = 2;
  memset(&P.tray.row, 0, sizeof P.tray.row);
  P.tray.kind = kind;
  P.tray.idx = -1;
  P.tray.zone = 0;
  P.tray.onBtn = 0;
  P.tray.n = 0;
  P.tray.ntabs = 0;
  if (kind == 1)
    P.tray.season = season_of(P.vid);
  if (kind == 4) {
    load_emb_tracks();
    P.tray.tab = subTab;
    P.tray.zone = 1;
  } /* the subtitles open on their tabs (kept when there are any) */
  tm_reset();
  TM.quiet = 1;
  render_tray(1);
  TM.quiet = 0;
  tray_origin();
  /* it starts small at its button and grows (the closing motion is set by the classes, see css()) */
  mo_set(&P.tray.open, 0.12f);
  mo_set(&P.tray.openA, 0);
  mo_set(&P.tray.rowX, 0);
  mo_set(&P.tray.tabsX, 0);
  for (int i = 0; i < 4; i++)
    mo_set(&P.tray.colY[i], 0);
  mo_set(&P.tray.ringA, 0);
  P.tray.ringW = 0;
  for (int i = 0; i < 4; i++)
    mo_set(&P.tray.plA[i], 0);
}
static int ph_item_centre(const char *id, float *x, float *y);
static void tray_origin(void) {
  int ak = P.tray.kind < 0 ? -P.tray.kind : P.tray.kind;
  const char *id = ak == 1 || ak == 5 ? "eps" : ak == 2 ? "src" : ak == 3 ? "aud" : ak == 6 ? "party" : ak >= 7 ? "tools" : "subs";
  if (form_touch() && ph_item_centre(id, &P.tray.ox, &P.tray.oy))
    return; /* a phone: from its item in the row (or the menu's dots, when it moved there) */
  int b = btn_index(id);
  const OsdGeom og = osd_geom();
  P.tray.ox = b >= 0 ? P.btns[b].x0 + P.btns[b].w / 2 : og.timeR - 39;
  P.tray.oy = MAC_UI ? og.py - 20 : SB_H - 54 - 47; /* (the Mac: the tray opens over the panel, not on it) */
} /* its button's centre, measured again on close: the tray may have grown since */
static void dly_open(void);
static void close_tray(void) {
  dialogue_close();
  P.altPicking = 0;
  if (P.tray.kind == 4)
    subTab = P.tray.ntabs == 4 ? (P.tray.tab & 1) : 0;
  SR.focusPlaying = 0;
  P.mode = 1;
  P.tray.kind = -P.tray.kind;
  tray_origin();
  arm_hide();
}
/* Search is a subview of the subtitle tray. Never request another file, or keep
   borrowed pointers after leaving the reader's lock. */
static struct {
  int open, index;
  unsigned primary, secondary, times;
  double delay;
  Osk keyboard;
  char query[DIALOGUE_QUERY];
  Dialogue matches;
} DS;
static void dialogue_close(void) {
  if (DS.open)
    memset(&DS, 0, sizeof DS);
}
static int dialogue_active(void) {
  return DS.open && P.mode == 2 && P.tray.kind == 4;
}
static int dialogue_embedded(void) {
  return SL.mkv && !SL.pgs && !strncmp(P.curSub, "emb:", 4) ? atoi(P.curSub + 4) : -1;
}
static void dialogue_search(void) {
  if (!P.ncues && !secondSub.n && dialogue_embedded() < 0 && secondSub.embedded < 0) {
    toast(T("Load text subtitles to search dialogue"), 3000, NULL);
    return;
  }
  if (P.mode != 2 || P.tray.kind != 4) {
    show_osd(1);
    open_tray(4);
  }
  dialogue_close();
  DS.open = 1;
  osk_open(&DS.keyboard);
}
int player_dialogue_text(const char *utf8) {
  if (!dialogue_active() || !DS.keyboard.open)
    return 0;
  dialogue_append(DS.query, sizeof DS.query, utf8);
  return 1;
}
static void dialogue_track(int embedded, const Cue *c, int n) {
  if (embedded < 0) {
    for (int i = 0; i < n; i++)
      if (c[i].e > c[i].s)
        dialogue_add(&DS.matches, c[i].s, P.subDelay, c[i].t);
    return;
  }
  enum { MAX_LINES = 20000, MAX_BYTES = 2 << 20 };
  int cap = mkv_lines_in(mkv, embedded, -1e6, 1e6, NULL, 0, NULL, 0);
  if (cap > MAX_LINES)
    cap = MAX_LINES;
  MkvLine *lines = cap ? malloc((size_t)cap * sizeof *lines) : NULL;
  char *buffer = lines ? malloc(MAX_BYTES) : NULL;
  int copied = 0, complete = 0;
  if (buffer)
    mkv_snapshot(mkv, embedded, -1e6, 1e6, lines, cap, buffer, MAX_BYTES, &copied, &complete);
  for (int i = 0; i < copied; i++)
    dialogue_add(&DS.matches, lines[i].s, P.subDelay, lines[i].t);
  DS.matches.partial |= !complete;
  free(buffer);
  free(lines);
}
static void dialogue_submit(void) {
  if (!dialogue_begin(&DS.matches, DS.query))
    return;
  dialogue_track(dialogue_embedded(), P.cues, P.ncues);
  dialogue_track(secondSub.embedded, secondSub.cues, secondSub.n);
  DS.matches.partial |= SL.wait || secondSub.wait || subNext[1].tok;
  dialogue_sort(&DS.matches);
  DS.delay = P.subDelay;
  DS.primary = SL.tok;
  DS.secondary = secondSub.token;
  DS.times = cueTimesGen;
  DS.index = 0;
  osk_close(&DS.keyboard);
}
static void dialogue_key(int key, int pointer) {
  if (key == K_BACK) {
    if (DS.keyboard.open)
      dialogue_close();
    else
      osk_open(&DS.keyboard);
  } else if (DS.keyboard.open) {
    if ((!pointer && key == K_OK && plat_text_input()) ||
        osk_key(&DS.keyboard, key, DS.query, sizeof DS.query) == 2)
      dialogue_submit();
  } else if (key == K_UP && DS.index > 0)
    DS.index--;
  else if (key == K_DOWN && DS.index + 1 < DS.matches.count)
    DS.index++;
  else if (key == K_LEFT || (key == K_UP && !DS.index) || (key == K_OK && !DS.matches.count))
    osk_open(&DS.keyboard);
  else if (key == K_OK) {
    if (DS.delay != P.subDelay || DS.primary != SL.tok || DS.secondary != secondSub.token || DS.times != cueTimesGen) {
      dialogue_submit(); /* sync, delay or a remote choice changed the displayed times */
      return;
    }
    double at = DS.matches.hits[DS.index].time;
    if (dur() <= 0 || at >= dur()) {
      toast(T("Can’t jump to this scene"), 3000, NULL);
      return;
    }
    cancel_seek();
    P.seekT = at;
    commit_seek();
    close_tray();
    hide_osd();
  }
}
static void dialogue_focus(int i, int unused) {
  (void)unused;
  if (i >= 0 && i < DS.matches.count)
    DS.index = i;
}
static void dialogue_back(int unused, int unused2) {
  (void)unused;
  (void)unused2;
  dialogue_key(K_BACK, 1);
}
static void dialogue_draw(void) {
  float scale = fminf(1, fminf(SB_W / 960.f, SB_H / 640.f));
  float x = SB_W / 2 - 416, y = SB_H / 2 - 254;
  noir_scrim(0.72f);
  hit_shield(0, 0, SB_W, SB_H);
  gfx_scale_push(scale, scale, SB_W / 2, SB_H / 2);
  noir_card_frame(NULL, x - 40, y - 32, 912, 576, 30);
  text_draw(T("Search dialogue"), x, y, 32, TEXT_DISPLAY, WHITE_A(255), -0.5f, 596, ALIGN_LEFT);
  text_draw(T("Back"), x + 832, y + 4, 24, 600, ACC2, 0, 200, ALIGN_RIGHT);
  hit_act(x + 660, y - 12, 180, 56, dialogue_back, 0, 0);
  gfx_rrect(x, y + 56, 832, 60, 16, WHITE_A(20));
  gfx_ring(x, y + 56, 832, 60, 16, 1.2f, WHITE_A(36));
  text_draw(*DS.query ? DS.query : T("Enter a phrase"), x + 18, y + 69, 26, 600, WHITE_A(*DS.query ? 255 : 154),
            0, 796, ALIGN_LEFT);
  if (DS.keyboard.open) {
    osk_draw(&DS.keyboard, x, y + 156, 832);
  } else {
    hit_act(x, y + 56, 832, 60, dialogue_back, 0, 0);
    const Dialogue *d = &DS.matches;
    if (d->partial)
      text_draw(T("Partial results · Only loaded lines are searched"), x, y + 128, 22, 600, ACC2, 0, 660, ALIGN_LEFT);
    if (!d->count)
      text_draw(T("No matches"), x + 416, y + 286, 28, 600, WHITE_A(210), 0, 800, ALIGN_CENTER);
    else {
      char count[48];
      snprintf(count, sizeof count, "%d / %d", DS.index + 1, d->count);
      text_draw(count, x + 832, y + 128, 22, 600, WHITE_A(180), 0, 164, ALIGN_RIGHT);
    }
    int first = DS.index > 5 ? DS.index - 5 : 0;
    for (int i = first; i < first + 6 && i < d->count; i++) {
      float top = y + 166 + (i - first) * 58;
      int focus = i == DS.index;
      char stamp[32];
      fmt_time(d->hits[i].time, stamp, sizeof stamp);
      if (focus)
        noir_cta(x, top, 832, 54, 14, 1, 1);
      else
        gfx_rrect(x, top, 832, 54, 14, WHITE_A(10));
      text_draw(stamp, x + 14, top + 12, 23, 700, focus ? ACC_FG : ACC2, 0, 124, ALIGN_LEFT);
      text_draw(d->hits[i].line, x + 148, top + 12, 24, 600, focus ? ACC_FG : WHITE_A(232), 0, 666, ALIGN_LEFT);
      hit_add(x, top, 832, 54, dialogue_focus, NULL, i, 0);
    }
  }
  gfx_scale_pop();
}
static void tray_back(void) {
  if (P.tray.kind == REMOVE_SCENES) {
    open_tray(SCENES);
    return;
  }
  if (dialogue_active()) {
    dialogue_key(K_BACK, 0);
    return;
  }
  if (P.tray.onBtn) {
    close_tray();
    return;
  }
  if (P.tray.zone == 1 && P.tray.idx >= 0) {
    P.tray.zone = 0;
    return;
  }
  if (P.tray.kind == 5) {
    srcs_free();
    P.tray.kind = 1;
    P.tray.tab = P.tray.backTab;
    P.tray.season = P.tray.seasonList[P.tray.tab];
    P.tray.zone = 0;
    render_tray(1);
    P.tray.idx = P.tray.backIdx;
    return;
  }
  close_tray();
}
static void adjust(const char *k) {
  if (!strcmp(k, "size")) {
    char v[4];
    snprintf(v, sizeof v, "%d", subsize_next(size_idx()));
    store_set("subtitleSize", v);
  } else if (!strcmp(k, "color")) {
    int ci = color_idx();
    store_set("subsColor", SUB_COLORS[((ci < 0 ? 0 : ci) + 1) % NSUBCOL]);
  } else if (!strcmp(k, "op")) {
    char v[8];
    snprintf(v, sizeof v, "%d", SUB_OPS[(op_idx() + 1) % NSUBOP]);
    store_set(hdr_sub_opacity() ? "subsHdrOpacity" : "subsOpacity", v);
  } else if (!strcmp(k, "pos")) {
    char v[8];
    snprintf(v, sizeof v, "%d", SUBPOS_PCT[subpos_next(pos_idx())]);
    store_set("subsPos", v);
  } else if (!strcmp(k, "bg")) {
    char v[8];
    subbg_value((bg_idx() + 1) % SUBBG_N, v, sizeof v);
    store_set("subsBgStyle", v);
  }
  render_tray(0);
}
/* a tapped alternate-audio row: 1 when it was handled here */
static int alt_tray_choose(const TItem *it) {
  if (!strcmp(it->u, "alt-pick")) {
    P.altPicking = 1;
    open_tray(2);
    return 1;
  }
  if (!strcmp(it->u, "alt-original")) {
    tizen_audio_source_stop();
    render_tray(0);
    return 1;
  }
  if (!strncmp(it->u, "alt-", 4)) {
    if (!strcmp(it->u, "alt-earlier") && P.altDelay > -5000)
      P.altDelay -= 250;
    if (!strcmp(it->u, "alt-later") && P.altDelay < 5000)
      P.altDelay += 250;
    tizen_audio_source_sync(P.altDelay);
    render_tray(0);
    return 1;
  }
  return 0;
}
/* Replay borrows a track. Only a deliberate subtitle choice updates series
   preferences. Using the playback clock lets a pause preserve the captions. */
static int captions_on(int temporary) {
  load_emb_tracks();
  if (strcmp(P.curSub, "off"))
    return 1;
  sub_next_drop(0);
  const char *want = want_sub();
  if (!*want)
    want = store_get("audioLang", "eng");
  for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < P.nEmb; i++) {
      if ((!pass && !lang_match(P.emb[i].lang, want)) ||
          (emb_pref_flags(i) & (TRACK_FORCED | SERIES_SUB_COMMENTARY)))
        continue;
      if (temporary)
        set_emb_sub(P.emb[i].idx, SUB_MANUAL);
      else
        choose_emb_sub(P.emb[i].idx);
      return 1;
    }
    if (!pass)
      for (int list = 1; list <= 2; list++) {
        const SubEntry *entries = list == 1 ? P.ext : P.adx;
        int n = list == 1 ? P.nExt : P.nAdx;
        for (int i = 0; i < n; i++)
          if (auto_candidate(&entries[i], want) && !(ext_pref_flags(&entries[i]) & TRACK_FORCED)) {
            set_ext_sub(list, &entries[i], temporary);
            P.subMode = SUB_MANUAL;
            return 1;
          }
      }
  }
  return 0;
}
static void toggle_captions(void) {
  if (strcmp(P.curSub, "off")) {
    subs_off();
    toast(T("Subtitles off"), 1800, NULL);
  } else if (captions_on(0))
    toast(T("Subtitles on"), 1800, NULL);
  else
    toast(T("No subtitles available"), 2300, NULL);
}
static void replay_ten(void) {
  double t = video_time();
  if (t < .5)
    return;
  if (!strcmp(P.curSub, "off")) {
    P.replayMode = P.subMode;
    if (captions_on(1)) {
      P.replayUntil = t;
      P.replayWait = now_() + 4;
    }
  }
  cancel_seek();
  P.seekT = fmax(0, t - 10);
  commit_seek_kind(1);
  toast(T("Replay 10 seconds"), 1500, NULL);
}
static int captions_focused(void) {
  return P.live && !P.closing && !P.failed && P.mode == 1 && P.row == 0 && P.bIdx >= 0 &&
         P.bIdx < P.nbtn && !strcmp(P.btns[P.bIdx].id, "subs");
}
static void player_tools_tick(void) {
  if (P.subHold) {
    if (!app_ok_down() || !captions_focused())
      P.subHold = 0;
    else if (now_() - P.subHold >= .6) {
      P.subHold = 0;
      toggle_captions();
    }
  }
  if (P.replayUntil > 0) {
    double pos = video_time();
    if (pos < P.replayUntil)
      P.replayWait = 0;
    else if (now_() >= P.replayWait) {
      end_replay();
      refresh_tray(4);
    }
  }
  if (sleep_expired(&P.sleep, now_()) && video_state() != VID_ENDED) {
    sleep_set(&P.sleep, 0, 0);
    /* Leave before pausing so this timer cannot pause someone else's film. */
    if (partyapp_active())
      partyapp_leave();
    P.endGoAt = 0;
    if (P.prompt.k)
      dismiss_prompt();
    video_pause();
    save_progress(1);
    toast(T("Sleep timer finished"), 3500, NULL);
  }
}
static void play_action(const char *action, int value) {
  if (!strcmp(action, "none"))
    return;
  if (!strcmp(action, "sleep")) {
    show_osd(1);
    open_tray(TIMER);
  } else if (!strcmp(action, "timer")) {
    sleep_set(&P.sleep, value, now_());
    if (value < 0) {
      if (P.prompt.k == 3)
        dismiss_prompt();
    }
    char msg[128];
    snprintf(msg, sizeof msg, "%s · %s", T("Sleep timer"), timer_label(value));
    toast(msg, 2500, NULL);
  } else if (!strcmp(action, "captions"))
    toggle_captions();
  else if (!seekable_video())
    toast(T("Can’t jump to this scene"), 2300, NULL);
  else if (!strcmp(action, "replay"))
    replay_ten();
  else if (!strcmp(action, "search"))
    dialogue_search();
  else if (!strcmp(action, "scenes") || !strcmp(action, "edit")) {
    show_osd(1);
    open_tray(!strcmp(action, "edit") ? REMOVE_SCENES : SCENES);
  } else if (!strcmp(action, "save")) {
    double pos = video_time();
    int ok = pos >= 0 && pos < 86400 && scenes_change(&P.scenes, (int)pos, 0);
    toast(ok ? T("Scene saved") : T("Could not save scene"), 2200, NULL);
  } else if (!strcmp(action, "remove")) {
    if (!scenes_change(&P.scenes, value, 1))
      toast(T("Could not remove scene"), 2200, NULL);
    open_tray(SCENES);
  } else if (!strcmp(action, "jump")) {
    if (value < 0 || value >= dur()) {
      toast(T("Can’t jump to this scene"), 2300, NULL);
      return;
    }
    cancel_seek();
    P.seekT = value;
    commit_seek();
    hide_osd();
  }
}
static void choose(TItem *it) {
  if (!it)
    return;
  if (P.tray.kind >= TOOLS) {
    char action[24];
    snprintf(action, sizeof action, "%.23s", it->u);
    int value = it->i;
    close_tray();
    play_action(action, value);
    return;
  }
  if (P.tray.kind == 6) {
    if (!strcmp(it->u, "create"))
      partyapp_create(partyapp_result, NULL);
    else if (!strcmp(it->u, "host"))
      partyapp_set_host_only(!it->on);
    else if (!strcmp(it->u, "catch"))
      partyapp_catch_up();
    else if (!strcmp(it->u, "leave"))
      partyapp_leave();
    else if (!strcmp(it->u, "end"))
      partyapp_end();
    close_tray();
    return;
  }
  if (it->k == 4 && P.tray.kind == 4) {
    if (sub_filter(it)) {
      browse_subs(it);
      render_tray(0);
      if (P.tray.ncols > 1) {
        int r = first_on(P.tray.cols[1].items, P.tray.cols[1].n);
        if (r >= 0) {
          P.tray.c = 1;
          P.tray.r[1] = r;
        }
      }
    } /* its subtitles: the focus goes over */
    else if (!strcmp(it->u, "dialogue"))
      dialogue_search();
    else if (second_tab() && !strcmp(it->u, "off"))
      second_choose(-1, 0, NULL);
    else if (second_tab() && !strncmp(it->u, "emb:", 4))
      second_choose(it->i, 0, NULL);
    else if (!strcmp(it->u, "off"))
      subs_off();
    else if (!strncmp(it->u, "emb:", 4))
      choose_emb_sub(it->i);
    else if (it->tool) {
      if (strcmp(it->u, "sync")) {
        TM.vkC = P.tray.c;
        snprintf(TM.vkU, sizeof TM.vkU, "%.*s", (int)sizeof TM.vkU - 1, it->u);
        mo_set(&TM.vkA, 0);
        mo_to(&TM.vkA, 1, .2f, C_OUT, 0);
      }
      if (!strcmp(it->u, "sync"))
        sync_run();
      else if (!strcmp(it->u, "enc")) {
        set_sub_enc(P.subEnc == SUBS_CS_1250 ? SUBS_CS_1251 : P.subEnc == SUBS_CS_1251 ? SUBS_CS_1252 : SUBS_CS_1250);
        render_tray(0);
      } else if (!strcmp(it->u, "dlyopen")) {
        dly_open();
        return;
      } else if (!strcmp(it->u, "dly")) {
        P.subDelay =
            it->d ? (double)((int)((P.subDelay + it->d) * 10 + (P.subDelay + it->d >= 0 ? 0.5 : -0.5))) / 10 : 0;
        if (!it->d && !second_tab())
          sync_undo();
        render_tray(0);
      } else
        adjust(it->u);
    } else if (it->ls) {
      const SubEntry *l = it->ls == 1 ? P.ext : P.adx;
      int n = it->ls == 1 ? P.nExt : P.nAdx,
          k = it->i; /* the row's entry (found again by its file if the list moved) */
      if (k < 0 || k >= n || strcmp(l[k].url, it->u))
        for (k = 0; k < n && strcmp(l[k].url, it->u); k++)
          ;
      if (k < n) {
        if (second_tab())
          second_choose(-1, it->ls, &l[k]);
        else
          set_ext_sub(it->ls, &l[k], 0);
      }
    }
  } else if (it->k == 4 && P.tray.kind == 3) {
#if SB_WEBOS
    if (it->i == -1) {
      if (audio_restart_here())
        close_tray();
      else {
        toast(T("Couldn’t restart playback here"), 3000, NULL);
        render_tray(0);
      }
      return;
    }
#endif
    if (alt_tray_choose(it))
      return;
    tizen_audio_source_stop(); /* a no-op unless alternate audio is running */
    audio_select(it->i);
    render_tray(0);
  } else if (it->k == 2) { /* an episode: its sources, right here */
    const cJSON *v = it->v;
    if (!form_touch()) {
      const char *vid = js_str(v, "id", "");
      char ep[300];
      snprintf(ep, sizeof ep, "S%d:E%d  ·  %s", (int)js_num(v, "season", 0), (int)js_num(v, "episode", 0),
               js_str(v, "name", js_str(v, "title", "")));
      if (*vid)
        streams_in_video(P.type, P.id, vid, P.name, ep, !strcmp(vid, P.vid) ? &P.st : NULL, switch_source);
      return;
    }
    P.tray.backIdx = P.tray.idx;
    P.tray.backTab = P.tray.tab;
    P.tray.kind = 5;
    snprintf(P.tray.epvid, sizeof P.tray.epvid, "%s", js_str(v, "id", ""));
    P.tray.idx = -1;
    P.tray.tab = 0;
    P.tray.zone = 0;
    snprintf(P.tray.title, 300, "S%d:E%d  ·  %s", (int)js_num(v, "season", 0), (int)js_num(v, "episode", 0),
             js_str(v, "name", js_str(v, "title", "")));
    render_tray(1);
  } else if (it->k == 3) {
    int same = P.tray.kind == 2;
    const char *vid = same ? P.vid : P.tray.epvid;
    Stream s = *it->st;
    autoPick = autoFromStart = 0; /* (picked from the tray) */
    play_stream(&s, vid, same ? video_time() : 0);
  }
}
static TItem *tray_cur(void) {
  if (P.tray.ncols)
    return P.tray.c < P.tray.ncols && P.tray.r[P.tray.c] >= 0 && P.tray.r[P.tray.c] < P.tray.cols[P.tray.c].n
               ? &P.tray.cols[P.tray.c].items[P.tray.r[P.tray.c]]
               : NULL;
  return P.tray.idx >= 0 && P.tray.idx < P.tray.n ? &P.tray.row[P.tray.idx] : NULL;
}
static int step_in(const TItem *l, int n, int from, int d) {
  for (int i = from + d; i >= 0 && i < n; i += d)
    if (focusable(&l[i]))
      return i;
  return -1;
}
/* another tab: the pill glides there at once; what it shows slides out the other way, then the new one slides in */
static void tray_tab(int to) {
  if (to == P.tray.tab || to < 0 || to >= P.tray.ntabs)
    return;
  TM.swDir = to > P.tray.tab ? 1 : -1;
  P.tray.tab = to;
  if (P.tray.kind == 1)
    P.tray.season = P.tray.seasonList[to];
  P.tray.idx = -1;
  TM.swPend = 1;
  mo_to(&TM.swA, 0, .1f, C_EASE, 0);
}
static void tray_swap_step(void) {
  if (!TM.swPend || TM.swA.on || TM.swA.v > 0.001f)
    return;
  TM.swPend = 0;
  if (P.tray.kind <= 0) {
    mo_set(&TM.swA, 1);
    return;
  }
  int z = P.tray.zone;
  TM.quiet = 1;
  render_tray(1);
  TM.quiet = 0;
  if (z == 1 && P.tray.ntabs)
    P.tray.zone = 1;
  mo_to(&TM.swA, 1, .18f, C_OUT, 0);
}
static int tray_key(int k) {
  if (dialogue_active()) {
    dialogue_key(k, 0);
    return 1;
  }
  if (P.tray.onBtn) {
    if (k == K_OK)
      close_tray();
    else if (k == K_UP)
      P.tray.onBtn = 0;
    else if (k == K_LEFT || k == K_RIGHT) {
      close_tray();
      P.bIdx = k == K_RIGHT ? (P.bIdx + 1 < P.nbtn ? P.bIdx + 1 : P.bIdx) : (P.bIdx > 0 ? P.bIdx - 1 : 0);
    } else if (k == K_BACK)
      close_tray();
    return 1;
  }
  if (src_tray()) {
    if (k == K_UP || k == K_DOWN || k == K_OK)
      SR.focusPlaying = 0;
    if (k == K_UP || k == K_DOWN) {
      int d = k == K_DOWN ? 1 : -1, j = -1;
      for (int i = SR.idx + d; i >= 0 && i < SR.n; i += d)
        if (src_focusable(i)) {
          j = i;
          break;
        }
      if (j >= 0) {
        SR.idx = j;
        if (SR.r[j].k == 5 && P.srcs.g[SR.r[j].g].open)
          src_ask(SR.r[j].g);
      } else if (k == K_DOWN)
        P.tray.onBtn = 1;
      else
        nudge_start(&P.nudge, k);
    } else if (k == K_OK)
      src_choose(SR.idx);
    else if (k == K_BACK)
      tray_back();
    else
      nudge_start(&P.nudge, k);
    return 1;
  }
  if (P.tray.zone == 1) {
    if ((k == K_LEFT && P.tray.tab > 0) || (k == K_RIGHT && P.tray.tab < P.tray.ntabs - 1))
      tray_tab(P.tray.tab + (k == K_RIGHT ? 1 : -1));
    else if ((k == K_DOWN || k == K_OK) && P.tray.ncols)
      P.tray.zone = 2;
    else if ((k == K_DOWN || k == K_OK) && P.tray.idx >= 0)
      P.tray.zone = 0;
    else if (k == K_BACK)
      tray_back();
    else if (k != K_OK)
      nudge_start(&P.nudge, k);
    return 1;
  }
  if (P.tray.zone == 2) {
    TCol *col = &P.tray.cols[P.tray.c];
    if (k == K_UP || k == K_DOWN) {
      int n = step_in(col->items, col->n, P.tray.r[P.tray.c], k == K_DOWN ? 1 : -1);
      if (n >= 0)
        P.tray.r[P.tray.c] = n;
      else if (k == K_DOWN)
        P.tray.onBtn = 1;
      else if (P.tray.ntabs)
        P.tray.zone = 1;
      else
        nudge_start(&P.nudge, k);
      if (n >= 0 && P.tray.kind == 4 && sub_filter(&col->items[n])) {
        browse_subs(&col->items[n]);
        render_tray(0);
      }
    } /* the language under the focus: its subtitles beside it */
    else if (k == K_LEFT || k == K_RIGHT) {
      int c0 = P.tray.c;
      for (int c = P.tray.c + (k == K_RIGHT ? 1 : -1); c >= 0 && c < P.tray.ncols; c += k == K_RIGHT ? 1 : -1)
        if (P.tray.r[c] >= 0) {
          P.tray.c = c;
          break;
        }
      if (P.tray.c == c0)
        nudge_start(&P.nudge, k);
    } else if (k == K_OK)
      choose(tray_cur());
    else if (k == K_BACK)
      tray_back();
    return 1;
  }
  if (k == K_LEFT) {
    int a = step_in(P.tray.row, P.tray.n, P.tray.idx, -1);
    if (a >= 0)
      P.tray.idx = a;
    else
      nudge_start(&P.nudge, k);
  } else if (k == K_RIGHT) {
    int b = step_in(P.tray.row, P.tray.n, P.tray.idx, 1);
    if (b >= 0)
      P.tray.idx = b;
    else
      nudge_start(&P.nudge, k);
  } else if (k == K_UP) {
    if (P.tray.ntabs)
      P.tray.zone = 1;
    else
      nudge_start(&P.nudge, k);
  } else if (k == K_DOWN)
    P.tray.onBtn = 1;
  else if (k == K_OK && tray_cur())
    choose(tray_cur());
  else if (k == K_BACK)
    tray_back();
  return 1;
}

/* ---- keys ---- */
/* from the very start: the skips and the credits card are offered again */
static void from_start(void) {
  end_replay();
  partyapp_user_seek(video_time(), 0);
  cancel_seek();
  memset(P.dismissed, 0, sizeof P.dismissed);
  P.prompt.k = 0;
  paint_prompt();
  P.ended = 0;
  P.endGoAt = 0;
  resume_drop();
  P.lastPos = 0;
  viewer_seek(0);
  if (paused())
    play_or_resume();
  if (P.live)
    show_osd(1);
}
static struct {
  float x[4], y, w[4], h;
} DG; /* the card's buttons, for the pointer */
static void dly_draw(void);
/* ---- the delay card: the subtitles' timing set while watching. A small card at the top with - and + (a quarter of a
   second each), the delay between them, play / pause and Done; the picture and the lines stay in view, so a change is
   seen at once. Back or Done closes it (mode 4) ---- */
#define DLY_STEP 0.25
static void dly_open(void) {
  close_tray();
  P.osd = 0;
  P.mode = 4;
  P.dlyF = 0;
  mo_set(&P.dlyR, 0);
  mo_to(&P.dlyA, 1, .28f, C_OUT, 0);
}
static void dly_close(void) {
  P.mode = 0;
  mo_to(&P.dlyA, 0, .2f, C_EASE, 0);
}
static void dly_change(double d) {
  double v = P.subDelay + d;
  v = floor(v / DLY_STEP + 0.5) * DLY_STEP;
  if (v > 120)
    v = 120;
  if (v < -120)
    v = -120;
  P.subDelay = fabs(v) < 1e-6 ? 0 : v;
  P.dlyAt = now_();
}
static void dly_act(int i) {
  P.dlyF = i;
  mo_to(&P.dlyR, (float)i, .18f, C_OUT, 0);
  if (i == 0)
    dly_change(-DLY_STEP);
  else if (i == 1)
    dly_change(DLY_STEP);
  else if (i == 2)
    toggle();
  else
    dly_close();
}
static void dly_key(int k) {
  if (k == K_LEFT) {
    if (P.dlyF > 0) {
      P.dlyF--;
      mo_to(&P.dlyR, (float)P.dlyF, .18f, C_OUT, 0);
    } else
      nudge_start(&P.nudge, k);
  } else if (k == K_RIGHT) {
    if (P.dlyF < 3) {
      P.dlyF++;
      mo_to(&P.dlyR, (float)P.dlyF, .18f, C_OUT, 0);
    } else
      nudge_start(&P.nudge, k);
  } else if (k == K_OK)
    dly_act(P.dlyF);
  else if (k == K_UP || k == K_DOWN)
    nudge_start(&P.nudge, k);
}
static void act(const char *id) {
  if (!strcmp(id, "pp"))
    toggle();
  else if (!strcmp(id, "party"))
    open_tray(6);
  else if (!strcmp(id, "tools"))
    open_tray(7);
  else if (!strcmp(id, "beg"))
    from_start();
  else if (!strcmp(id, "asp"))
    next_aspect();
  else if (!strcmp(id, "nxt"))
    next_auto();
  else if (!strcmp(id, "cc"))
    cc_toggle();
  else if (!strcmp(id, "health"))
    P.healthStats = !P.healthStats;
  else
    open_tray(!strcmp(id, "eps") ? 1 : !strcmp(id, "src") ? 2 : !strcmp(id, "aud") ? 3 : 4);
  arm_hide();
}
static void back(void) {
  if (P.closing)
    return;
  if (P.healthStats) {
    P.healthStats = 0;
    return;
  }
  if (P.locked) {
    ph_chip_show();
    return;
  } /* locked: Back shows the chip, it doesn't leave */
  if (P.menu) {
    P.menu = 0;
    return;
  }
  if (P.mode == 2) {
    tray_back();
    return;
  }
  if (P.mode == 4) {
    dly_close();
    return;
  }
  if (P.prompt.k && P.prompt.autoN) {
    P.prompt.autoN = 0;
    paint_prompt();
    return;
  } /* a countdown running (skip, next episode): Back stops it, the controls up or not; the prompt stays */
  if (P.mode == 3) {
    dismiss_prompt();
    return;
  }
  if (P.seekT >= 0) {
    cancel_seek();
    return;
  }
  if (P.mode == 0 && P.prompt.k && P.prompt.big) {
    dismiss_prompt();
    return;
  } /* the credits card, still up after the controls went: "Back: Watch credits" */
  if (P.mode == 1 && !paused()) {
    hide_osd();
    return;
  }
  close_player(0, 0);
}
static void ss_exit(void) {
  P.ssOn = 0;
  P.lastAct = now_();
}
static void try_next(void);
static void live_retry(void);
static int live_key(int k);
/* Backgrounding can pause a new pipeline before its first picture. Keep the
   native audio-selection gate intact until the requested track is ready. */
static int loading_play_key(int k) {
  return P.started && !P.live && !P.failed && !P.closing && !P.dts.nativeOrd &&
         (k == K_PLAY || k == K_PLAYPAUSE || k == K_OK) && video_pause_intent();
}
/* A first Back keeps its usual action. Only a separate press after release
   can skip the remaining layers, even if the first closed Sources. */
static int double_back(int k, int down, int repeat) {
  if (!down) {
    if (k == K_BACK)
      P.backReleased = 1;
    return 0;
  }
  if (k != K_BACK || repeat || P.closing || P.locked || P.ssOn) {
    P.backUntil = 0;
    return 0;
  }
  double now = now_();
  int exit = P.backReleased && P.backUntil > now;
  P.backReleased = 0;
  P.backUntil = exit ? 0 : now + 0.75;
  return exit;
}
void player_key(int k, int down) {
  if (!form_touch() && double_back(k, down, app_key_held())) {
    app_touch();
    close_player(0, 0);
    return;
  }
  if (streams_over_video() && app_overlay && k != K_PLAY && k != K_PAUSE && k != K_PLAYPAUSE && k != K_STOP &&
      k != K_EXIT) {
    if (down) {
      app_touch();
      app_overlay->key(app_mirror_key(k));
    }
    return;
  }
  if (P.subHold && (down || k == K_OK)) {
    P.subHold = 0;
    if (!down && P.open && captions_focused())
      act("subs");
  }
  if (!down || !P.open)
    return;
  if (!P.failed && !P.closing)
    stop_blocked_playback(P.altTried ? P.alt : P.url);
  app_touch();
  P.lastAct = now_();
  if (P.ssOn) {
    ss_exit();
    return;
  } /* the key that wakes the screensaver does nothing else */
  if (P.dts.suspended) {
    if (k == K_PLAY || k == K_PLAYPAUSE || k == K_OK)
      play_or_resume();
    else if (k == K_BACK || k == K_STOP || k == K_EXIT)
      close_player(0, 0);
    return;
  }
  if ((k == K_CH_UP || k == K_CH_DOWN) && !strcmp(P.type, "tv") && !P.closing) {
    /* Channel + / -: the next or previous channel of the row it was picked from, its best source, as a TV zaps (also
       while this one loads or has failed) */
    Item it;
    if (board_channel_step(P.id, k == K_CH_UP ? 1 : -1, &it)) {
      char id[sizeof it.id];
      snprintf(id, sizeof id, "%s", it.id);
      player_choose_best("tv", id, id);
    }
    return;
  }
  if (P.failed && P.liveOver && k == K_OK) {
    live_retry();
    return;
  }
  if (P.failed && P.canNext && k == K_OK) {
    try_next();
    return;
  }
  if (live_key(k))
    return;
  if (loading_play_key(k)) {
    video_play();
    return;
  }
  if (!P.started || !P.live || P.failed) {
    if (k == K_BACK || k == K_EXIT)
      close_player(0, 0);
    return;
  } /* the art is up (resolving): only Back does anything */
  P.hvOn = 0;
  if (P.prompt.k == PR_DV_ATMOS) {
    if (k == K_LEFT || k == K_RIGHT)
      P.prompt.idx = k == K_RIGHT;
    else if (k == K_OK)
      prompt_go(P.prompt.idx);
    else if (k == K_BACK)
      dismiss_prompt();
    else if (k == K_STOP || k == K_EXIT)
      close_player(0, 0);
    return;
  }
  /* Desktops map Space, comma and period to transport keys as well as text. */
  if (dialogue_active() && DS.keyboard.open && plat_text_input() &&
      (k == K_PLAYPAUSE || k == K_FF || k == K_REW))
    return;
  if (!P.locked && !P.closing && P.mode <= 1 && !P.isTrailer && k >= K_RED && k <= K_BLUE) {
    int i = k - K_RED;
    if (!app_key_held())
      play_action(store_get(play_key_name(i), play_key_default(i)), 0);
    return;
  }
  if (P.mode == 4 && (k == K_PLAY || k == K_PAUSE || k == K_PLAYPAUSE)) {
    if (k == K_PLAYPAUSE || (k == K_PLAY) == paused())
      toggle();
    return;
  } /* the card stays: the controls don't come */
  if (k == K_PLAY) {
    if (paused())
      play_or_resume();
    if (P.live)
      show_osd(1);
    return;
  }
  if (k == K_PAUSE) {
    if (!paused()) {
      video_pause();
      save_progress(1);
    }
    show_osd(1);
    return;
  }
  if (k == K_PLAYPAUSE) {
    toggle();
    if (P.live)
      show_osd(1);
    return;
  }
  if (k == K_STOP || k == K_EXIT) {
    close_player(0, 0);
    return;
  }
  if (k == K_REW) {
    seek_by(-1);
    return;
  }
  if (k == K_FF) {
    seek_by(1);
    return;
  }
  if (k == K_BACK) {
    back();
    return;
  }
  if (P.mode == 2) {
    tray_key(k);
    return;
  }
  if (P.mode == 4) {
    dly_key(k);
    return;
  }
  if (P.mode == 3) {
    if (P.prompt.k == 3 && P.next.has && (k == K_LEFT || k == K_RIGHT)) {
      nudge_start(&P.nudge, k);
      return;
    } /* the card: OK or BACK */
    if ((k == K_LEFT && P.prompt.idx == 0) || (k == K_RIGHT && P.prompt.idx >= P.prompt.nbtn - 1))
      nudge_start(&P.nudge, k);
    else if (k == K_LEFT)
      P.prompt.idx--;
    else if (k == K_RIGHT)
      P.prompt.idx++;
    else if (k == K_OK)
      prompt_go(P.prompt.idx);
    else if (k == K_UP || k == K_DOWN) {
      P.mode = 0;
      show_osd(0);
    }
    return;
  }
  if (P.mode == 0) {
    if (k == K_OK) {
      if (P.seekT >= 0)
        commit_seek();
      else if (P.prompt.k)
        prompt_go(P.prompt.idx);
      else {
        toggle();
        show_osd(0);
      }
      return;
    }
    if (k == K_LEFT) {
      seek_by(-1);
      return;
    }
    if (k == K_RIGHT) {
      seek_by(1);
      return;
    }
    if (k == K_UP || k == K_DOWN) {
      if (P.seekT >= 0)
        commit_seek();
      show_osd(0);
      return;
    }
    return;
  }
  arm_hide();
  if (P.row == 1) {
    if (k == K_LEFT)
      seek_by(-1);
    else if (k == K_RIGHT)
      seek_by(1);
    else if (k == K_OK) {
      if (P.seekT >= 0)
        commit_seek();
      else
        toggle();
    } else if (k == K_DOWN) {
      if (P.seekT >= 0)
        commit_seek();
      P.row = 0;
    } else if (k == K_UP) {
      if (P.prompt.k) {
        P.mode = 3;
      } else
        nudge_start(&P.nudge, k);
    }
    return;
  }
  if ((k == K_LEFT && P.bIdx == 0) || (k == K_RIGHT && P.bIdx == P.nbtn - 1))
    nudge_start(&P.nudge, k); /* the row's end */
  else if (k == K_LEFT)
    P.bIdx--;
  else if (k == K_RIGHT)
    P.bIdx++;
  else if (k == K_UP)
    P.row = 1;
  else if (k == K_DOWN)
    hide_osd();
  else if (k == K_OK && !form_touch() && !app_ptr_pressing() && captions_focused())
    P.subHold = now_();
  else if (k == K_OK)
    act(P.btns[P.bIdx].id);
}

/* ---- open / start / close ---- */
static const TvMixEntry *mix_upcoming(int *position, int recheck) {
  if (!mix.queue.count || mix.scope != store_scope_serial() || partyapp_active())
    return NULL;
  for (int i = mix.at + 1; i < mix.queue.count; i++) {
    const TvMixEntry *entry = &mix.queue.entries[i];
    const TvMixTitle *title = &mix.queue.titles[entry->title];
    const cJSON *item = lib_get(title->id);
    if (!tvmix_saved(item, title->type))
      continue;
    if (recheck) {
      const cJSON *meta = sb_meta_cached(title->type, title->id);
      if (meta && !tvmix_still_eligible(title, item, js_arr(meta, "videos"), entry->video.vid, time(NULL)))
        continue;
    }
    if (position)
      *position = i;
    return entry;
  }
  return NULL;
}

static void mix_fill_next(void) {
  memset(&P.next, 0, sizeof P.next);
  P.sim = 0;
  const TvMixEntry *entry = mix_upcoming(NULL, 0);
  if (!entry)
    return;
  const TvMixTitle *title = &mix.queue.titles[entry->title];
  const cJSON *cached = sb_meta_cached(title->type, title->id);
  const cJSON *item = lib_get(title->id);
  P.next.has = 1;
  snprintf(P.next.vid, sizeof P.next.vid, "%s", entry->video.vid);
  snprintf(P.next.title, sizeof P.next.title, "%s", js_str(item, "name", title->id));
  snprintf(P.next.thumb, sizeof P.next.thumb, "%s", js_str(cached, "background", js_str(item, "background", "")));
  const cJSON *video;
  cJSON_ArrayForEach(video, js_arr(cached, "videos")) {
    if (strcmp(js_str(video, "id", ""), entry->video.vid))
      continue;
    int season = (int)js_num(video, "season", -1), episode = (int)js_num(video, "episode", -1);
    if (season > 0 && episode > 0)
      snprintf(P.next.se, sizeof P.next.se, "S%d · E%d", season, episode);
    else if (episode > 0)
      snprintf(P.next.se, sizeof P.next.se, "E%d", episode);
    const char *name = js_str(video, "name", js_str(video, "title", ""));
    snprintf(P.next.ov, sizeof P.next.ov, "%s", name);
    const char *thumb = js_str(video, "thumbnail", "");
    if (*thumb)
      snprintf(P.next.thumb, sizeof P.next.thumb, "%s", thumb);
    break;
  }
}

static void fill_from_meta_order(int savedOrder) {
  P.orderPending = 0;
  if (mix.queue.count)
    mix_fill_next();
  if (shuffleIds && shufflePos + 1 < shuffleCount) {
    P.next.has = 1;
    snprintf(P.next.vid, sizeof P.next.vid, "%s", shuffleIds[shufflePos + 1]);
  }
  const cJSON *m = P.meta;
  if (!m)
    return;
  const char *name = js_str(m, "name", NULL);
  if (name && *name)
    snprintf(P.name, sizeof P.name, "%s", name);
  const char *lg = js_str(m, "logo", NULL);
  if (lg && *lg)
    snprintf(P.logo, sizeof P.logo, "%s", lg);
  if (!P.poster[0])
    snprintf(P.poster, sizeof P.poster, "%s", js_str(m, "poster", ""));
  snprintf(P.year, sizeof P.year, "%.4s", js_str(m, "releaseInfo", js_str(m, "year", "")));
  const cJSON *gs = js_arr(m, "genres");
  if (gs && cJSON_GetArraySize(gs) && cJSON_IsString(cJSON_GetArrayItem(gs, 0)))
    snprintf(P.genre, sizeof P.genre, "%s", cJSON_GetArrayItem(gs, 0)->valuestring);
  {
    const cJSON *vv = js_arr(m, "videos");
    if (!strcmp(P.type, "series") || mix.queue.count ||
        (vv && cJSON_GetArraySize(vv) > 1 && strcmp(P.type, "movie") && strcmp(P.type, "other") &&
         strcmp(P.type, "tv")))
      P.videos = (cJSON *)vv;
  }
  if (P.videos && strcmp(P.vid, P.id)) {
    P.season = P.episode = -1; /* from the video's own numbers; a series' id ("tt..:s:e") as the fallback (an anime id
                                  like "kitsu:123:5" is no season) */
    {
      const char *c = strrchr(P.vid, ':');
      if (c && !strcmp(P.type, "series")) {
        const char *p = c - 1;
        while (p > P.vid && *p != ':')
          p--;
        if (*p == ':') {
          P.season = atoi(p + 1);
          P.episode = atoi(c + 1);
        }
      }
    }
    const cJSON *cur = NULL;
    {
      const cJSON *v0;
      cJSON_ArrayForEach(v0, P.videos)
        if (!strcmp(js_str(v0, "id", ""), P.vid)) {
          cur = v0;
          snprintf(P.epTitle, sizeof P.epTitle, "%s", js_str(cur, "name", js_str(cur, "title", "")));
          if (js_num(v0, "season", -1) >= 0)
            P.season = (int)js_num(v0, "season", 0);
          if (js_num(v0, "episode", -1) >= 0)
            P.episode = (int)js_num(v0, "episode", 0);
          break;
        }
    }
    if (mix.queue.count)
      return;
    const cJSON *nxt = NULL, *first = NULL, *v;
    cJSON_ArrayForEach(v, P.videos) {
      int s = (int)js_num(v, "season", -1), e = (int)js_num(v, "episode", -1);
      if (s == P.season && e == P.episode + 1)
        nxt = v;
      if (P.season >= 0 && s == P.season + 1 && (!first || e < (int)js_num(first, "episode", 0)))
        first = v;
    }
    if (!nxt && first)
      nxt = first; /* last episode of a season -> first of the next one */
    if (cur && !nxt &&
        js_num(cur, "season", -1) <
            0) { /* no seasons (anime, channels): the next in the list, by episode number when given, else in order */
      int ce = (int)js_num(cur, "episode", -1), seen = 0;
      const cJSON *after = NULL;
      cJSON_ArrayForEach(v, P.videos) {
        if (ce >= 0 && (int)js_num(v, "episode", -1) == ce + 1) {
          nxt = v;
          break;
        }
        if (seen && !after)
          after = v;
        if (v == cur)
          seen = 1;
      }
      if (!nxt)
        nxt = after;
    }
    if (shuffleIds) {
      nxt = NULL;
      if (shufflePos + 1 < shuffleCount)
        cJSON_ArrayForEach(v, P.videos)
          if (!strcmp(js_str(v, "id", ""), P.next.vid)) {
            nxt = v;
            break;
          }
    }
    if (!shuffleIds && !strcmp(P.type, "series") && !P.isTrailer) {
      memset(&P.next, 0, sizeof P.next);
      if (savedOrder) {
        P.trackOrderUpdates = *eporder_saved(P.id) == 'g';
        if (P.trackOrderUpdates)
          P.orderRev = tmdb_episode_orders_revision();
        P.orderPending = eporder_next(P.id, P.videos, P.vid, &nxt) == EPORDER_NEXT_PENDING;
        if (P.orderPending)
          return;
      }
    }
    const char *nextId = js_str(nxt, "id", "");
    if (nxt && (!*nextId || strlen(nextId) >= sizeof P.next.vid || sb_video_unreleased(nxt))) {
      P.next.has = 0; /* refreshed metadata can also invalidate a queued shuffle pick */
      nxt = NULL;
    }
    if (nxt) {
      P.next.has = 1;
      snprintf(P.next.vid, sizeof P.next.vid, "%s", nextId);
      if (js_num(nxt, "season", -1) >= 0)
        snprintf(P.next.se, 32, "S%d · E%d", (int)js_num(nxt, "season", 0), (int)js_num(nxt, "episode", 0));
      else if (js_num(nxt, "episode", -1) >= 0)
        snprintf(P.next.se, 32, "E%d", (int)js_num(nxt, "episode", 0));
      else
        P.next.se[0] = 0;
      snprintf(P.next.title, 256, "%s", js_str(nxt, "name", js_str(nxt, "title", "")));
      snprintf(P.next.thumb, 512, "%s", js_str(nxt, "thumbnail", ""));
      snprintf(P.next.ov, 600, "%s", js_str(nxt, "overview", js_str(nxt, "description", "")));
    }
  } else if (!mix.queue.count && P.type[0] && strcmp(P.type, "other"))
    P.sim = 1;
}
static void fill_from_meta(void) {
  fill_from_meta_order(1);
}
static int schedule_end_next(double now) {
  if (!next_autoplay_enabled() || (!P.next.has && !P.orderPending))
    return 0;
  P.endGoAt = now + 0.6;
  return 1;
}
static int end_next_ready(double now) {
  if (now < P.endGoAt)
    return 0;
  if (P.orderPending && !mix.queue.count && !shuffleIds) {
    /* Give the saved group four more seconds after the usual transition delay. */
    if (now < P.endGoAt + 4.0)
      return 0;
    fill_from_meta_order(0);
  }
  return 1;
}
/* the title's metadata: from memory at once, else from the disk cache (that answer can come back before the player
   is open) or the network; a series still missing its episodes or next episode asks again 20 s later */
static unsigned metaTok;
static void on_meta(cJSON *m, void *ud) {
  if ((unsigned)(uintptr_t)ud != metaTok || !m)
    return;
  if (P.meta && P.videos)
    return; /* nothing missing (and the open tray points into this copy) */
  if (P.meta)
    cJSON_Delete(P.meta);
  P.meta = cJSON_Duplicate(m, 1);
  fill_from_meta();
  if (!P.bg[0]) { /* (it opened with nothing but its id) */
    Item it = lib_item();
    snprintf(it.background, sizeof it.background, "%s", js_str(P.meta, "background", ""));
    sb_bg_mid(&it, P.bg, sizeof P.bg);
  }
  if (P.started)
    build_btns();
}
static void ask_meta(void) {
  metaTok++;
  if (!metaTok)
    metaTok++;
  sb_meta(P.type, P.id, on_meta, (void *)(uintptr_t)metaTok);
}
static void set_size(double b) {
  P.size = b;
  char n[16];
  if (b >= 1e9) {
    snprintf(n, sizeof n, "%.*f", b >= 1e10 ? 0 : 1, b / 1e9);
    snprintf(P.sizeTxt, sizeof P.sizeTxt, "%s", T1("{n} GB", "n", n));
  } else {
    snprintf(n, sizeof n, "%d", (int)(b / 1e6 + 0.5));
    snprintf(P.sizeTxt, sizeof P.sizeTxt, "%s", T1("{n} MB", "n", n));
  }
}
static void on_size(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if (!P.open || (unsigned)(uintptr_t)ud != P.sizeTok || st < 0)
    return;
  P.sizeReq = 0;
  P.sizeAns = 1;
  P.httpSt = st;
  if (st >= 400)
    fprintf(stderr, "[player] the stream's server answers %d\n", st);
  if (st <= 0)
    return;
  double b = atof((const char *)body);
  if (b <= 0)
    return;
  set_size(b);
}
/* The size label and the server's answer come from the file reader's first read (mkv_open asks for the same link
 * anyway): the player sends no request of its own at the start. Only when a failure needs the server's answer and the
 * reader has none yet is a request sent (net_size), once, at that moment. */
static void size_from_reader(void) {
  long long sz;
  int st;
  if (!P.size && mkv && mkv_first_read(mkv, &sz, &st) && sz > 0)
    set_size((double)sz);
}
static int status_from_reader(void) {
  long long sz;
  int st;
  if (!mkv || !mkv_first_read(mkv, &sz, &st))
    return 0;
  P.sizeAns = 1;
  P.httpSt = st;
  if (st >= 400)
    fprintf(stderr, "[player] the stream's server answers %d\n", st);
  return 1;
}
static void ask_status(void) {
  if (P.sizeTok || !file_source() || P.isP2p || strncmp(P.url, "http", 4))
    return;
  static unsigned szTok;
  P.sizeTok = ++szTok; /* (what fail_reason() reads as "an http stream whose answer was asked for") */
  if (!status_from_reader())
    P.sizeReq = net_size(P.url, on_size, (void *)(uintptr_t)P.sizeTok);
}
static void status_wait(void) {
  if (!P.sizeTok || P.sizeAns)
    return;
  if (status_from_reader()) {
    if (P.sizeReq)
      net_cancel(P.sizeReq);
    P.sizeReq = 0;
  } else if (now_() - P.errAt > 4) {
    if (P.sizeReq)
      net_cancel(P.sizeReq);
    P.sizeReq = 0;
    P.sizeTok = 0;
  }
}
/* Wait briefly for a likely unsupported soundtrack, so its first load can use the file's chosen track. */
static int dts_defer_wanted(void) {
  if (!file_source() || strncmp(P.url, "http", 4) || !hls_conv_available())
    return 0;
  return aud_convert_needed(P.sourceFormat.audio);
}
static void dts_defer_tick(void) {
  int listed = mkv_listed(mkv);
  if (now_() < P.dts.deferUntil && ((!listed && mkv_state(mkv) != MKV_FALLBACK) || audio_wait_original()))
    return;
  P.dts.deferUntil = 0;
  AudioTracks a;
  audio_read(&a);
  if (a.nFile) {
    int ord = audio_file_default(&a);
    int kind = aud_kind(a.file[ord].codec);
    if (aud_convert_needed(a.file[ord].codec)) {
      if (!audio_convert(ord, 0, dv7_wanted(), "before loading the file"))
        dts_fallback_native(1, P.startAt, "conversion refused before loading the file");
      return;
    }
    if (kind != 1 && dv7_convert(&a, ord, "before loading the file"))
      return;
  }
  pl_load_resume(P.url);
}
/* #81: the film through the converter, from the place asked; 0 when it can't (then the TV's error stands, and nothing
   the switch would have changed is changed). Only a file the converter can take as it is: H.264 or HEVC, its chosen
   sound one the TV decodes (copied), no Dolby Vision conversion wanted */
static int r81_start(void) {
  char vc[32] = "";
  if (!mkv || !mkv_listed(mkv) || !hls_conv_available() || P.dts.conv || P.dts.fellBack ||
      !mkv_video_codec(mkv, vc, sizeof vc) || (!strstr(vc, "AVC") && !strstr(vc, "HEVC")) || dv7_wanted())
    return 0;
  AudioTracks a;
  audio_read(&a);
  int ord = a.nFile ? audio_file_default(&a) : -1;
  if (ord < 0 || !aud_copyable(a.file[ord].codec) || aud_kind(a.file[ord].codec))
    return 0; /* (DTS and TrueHD: the conversion's own rules, not this switch) */
  double startAt = P.startAt; /* (put back if it declines) */
  P.r81.on = 1;
  P.r81.paused = video_pause_intent();
  P.startAt = P.r81.target; /* (where audio_position puts the conversion) */
  P.didResume = 0;
  P.loadAt = 0;
  if (!audio_convert(ord, 1, 0, "#81: the TV can't resume this file")) {
    P.r81.on = 0;
    P.startAt = startAt;
    P.didResume = 1; /* (as the failed load left them: the error is handled as before) */
    P.loadAt = P.r81.target;
    return 0;
  }
  P.dts.convAt = P.r81.target;
  P.r81.clkGen = 0;
  /* a subtitle track the TV was drawing: read from the file instead, else off (the converted stream carries none) */
  if (!strncmp(P.curSub, "emb:", 4) && SL.tv) {
    int n = atoi(P.curSub + 4);
    if (P.mkvTracksOk && mkv)
      set_emb_sub(n, P.subMode);
    else {
      video_select_text(-1);
      SL.tv = 0;
      second_off();
      snprintf(P.curSub, sizeof P.curSub, "off");
      if (mkv)
        mkv_select(mkv, -1);
      toast(T("This subtitle can’t be shown here"), 4000, NULL);
      refresh_tray(4);
    }
  }
  return 1;
}
static void r81_fail(const char *why) {
  (void)why;
  fprintf(stderr, "[player] #81: the converted stream failed: the TV's error stands\n");
  P.dts.priorProxy = dv_proxy_stats();
  hls_conv_stop();
  P.r81.on = P.r81.armed = P.r81.holding = 0;
  P.dts.conv = 0;
  P.dts.copyA = 0;
  P.dts.dv = 0;
  P.dts.fellBack = 1; /* (nothing converts again in this film) */
  P.loadAt = P.r81.target; /* (the saved place stays) */
  char m[300];
  snprintf(m, sizeof m, "%s (%s)", T("This TV couldn’t play this video from the saved place"),
           P.r81.err[0] ? P.r81.err : "702 Resume error");
  fail(m);
}
/* the converted stream's place is its own clock's: not while a seek waits or its reload has not reported yet (saving,
   marking watched, the credits card and autoplay read it); always 1 off the #81 stream */
static int r81_place_sure(void) {
  return !P.r81.on || (P.dts.conv == 2 && P.seekT < 0 && video_clock_seen() && !video_settling());
}
/* the #81 stream's wait for a picture: restarted for each load of it (a seek is a reload) and while it is paused
   before a picture; every frame right after video_pump, before the no-picture check reads it */
static void r81_watch(void) {
  if (!P.r81.on || P.dts.conv != 2)
    return;
  unsigned g = video_load_generation();
  if (g != P.r81.clkGen) {
    P.r81.clkGen = g;
    P.dts.convT0 = now_();
  }
  if (!video_live() && video_pause_intent())
    P.dts.convT0 = now_();
}
/* the native resume load stops being watched for a 702 (a seek by the viewer, the place confirmed, another load) */
static void r81_retire(void) {
  P.r81.armed = P.r81.holding = 0;
}
/* each frame, with the state the error handling after it reads (one snapshot): 1 when that handling waits this frame
   (the TV's 702 held, or the #81 stream's own failure dealt with) */
static int r81_tick(VidState vs) {
  if (!SB_WEBOS || P.failed)
    return 0;
  if (P.r81.on) {
    r81_watch();
    if (!r81_place_sure()) { /* (a seek or an audio reload on its way, live or not: no automatic step meanwhile) */
      if (P.prompt.autoN)
        P.prompt.t0 = now_();
      if (P.endGoAt) {
        P.endGoAt = 0;
        P.ended = 0;
      }
    }
    if (P.dts.conv == 2) { /* its failure, latched: a pause after it can't hide it */
      unsigned eg;
      char et[160];
      int code = video_take_load_error(&eg, et, sizeof et);
      if (vs == VID_ERROR || (code && eg == video_load_generation())) {
        r81_fail(et[0] ? et : "error");
        return 1;
      }
    }
    if (P.dts.conv == 2 && vs == VID_ENDED && !video_clock_seen() && !video_settling() && P.seekT < 0) { /* ended before its clock ran: a failure, not the end */
      r81_fail("ended before playing");
      return 1;
    }
    return 0;
  }
  if (!P.r81.armed)
    return 0;
  if (video_load_generation() != P.r81.gen || P.dts.conv) {
    r81_retire(); /* (another load took its place) */
    return 0;
  }
  if (P.seekT >= 0) { /* the viewer's seek, queued: it supersedes the resume (a held or latched error goes to the usual
                        handling, whatever the state says now) */
    unsigned g;
    char et[160];
    int code = video_take_load_error(&g, et, sizeof et);
    if (P.r81.holding || (code && g == P.r81.gen))
      P.r81.release = 1;
    r81_retire();
    return 0;
  }
  int fresh = 0;
  if (!P.r81.holding) {
    unsigned g;
    char et[160];
    int code = video_take_load_error(&g, et, sizeof et); /* (latched: a pause or a later event can't hide it) */
    if (!code && vs != VID_ERROR)
      return 0; /* (retired when its place is confirmed or the viewer seeks) */
    if (g != P.r81.gen || code != 702) {
      r81_retire(); /* (another error: the usual handling reads it from the state) */
      return 0;
    }
    fresh = 1;
    P.r81.holding = 1;
    snprintf(P.r81.err, sizeof P.r81.err, "%s", et);
    fprintf(stderr, "[player] #81: the TV's 702 at %.0f s: held while the file's index is read\n", P.r81.target);
  }
  /* the deadline, 6 s from the load: a 702 that comes later recovers at once when the answer is already there; a
     held 702 whose answer comes after it is not switched for */
  int k = mkv_index_kind(mkv);
  if (now_() - P.r81.t0 >= 6) {
    if (k == MKV_IDX_PENDING || (k == MKV_IDX_CHAINED && !fresh))
      k = -1;
  } else if (k == MKV_IDX_PENDING && mkv)
    return 1;
  r81_retire();
  if (k == MKV_IDX_CHAINED && r81_start()) {
    fprintf(stderr, "[player] #81: Cues only through a second SeekHead: through the converter from %.0f s\n",
            P.r81.target);
    return 1;
  }
  static const char *const kn[] = { "pending", "unknown", "direct", "chained", "absent" };
  fprintf(stderr, "[player] #81: index %s: the TV's error stands\n",
          k < 0 ? "not known in time" : k <= 4 ? kn[k] : "?");
  P.r81.release = 1; /* (handled as any stream's error from here, even if the TV's state has moved on) */
  return 0;
}
/* Only the original file's probe can authorize this retry. The status request can finish
   before the reader has identified the file, so share the existing four-second deadline. */
static int startup_rescue(void) {
  if (live_channel())
    return 0;
#if SB_WEBOS
  if (!mkv || !P.sizeAns || (P.httpSt != 200 && P.httpSt != 206) || !hls_conv_available())
    return 0;
  SbStartup p = { .pictured = P.pictured || video_live(), .trailer = P.isTrailer, .hls = P.isHls,
                  .p2p = P.isP2p || sb_playback_p2p(&P.st), .alternate = P.altTried,
                  .converted = P.dts.conv || P.dts.dvTried || P.dts.fellBack || P.dts.rescue,
                  .seeking = P.seekT >= 0 || video_settling() || P.r81.armed || P.r81.holding ||
                             P.r81.on || P.r81.release };
  if (!sb_playback_rescue_candidate(p, P.url, video_error()))
    return 0;
  int file = mkv_file_kind(mkv);
  if (file == MKV_FILE_PENDING)
    return now_() - P.errAt < 4;
  long long size;
  if (!mkv_first_read(mkv, &size, &P.httpSt) || !sb_playback_rescue_file(P.httpSt, file))
    return 0;

  char vc[32];
  if (file == MKV_FILE_MATROSKA &&
      (!mkv_video_codec(mkv, vc, sizeof vc) || (strcmp(vc, "V_MPEG4/ISO/AVC") && strcmp(vc, "V_MPEGH/ISO/HEVC"))))
    return 0;
  /* For MP4/MOV keep the TV's inventory if present. Otherwise the converter validates
     the first audio track and the H.264/HEVC picture before publishing a local URL. */
  if (file == MKV_FILE_MP4)
    P.dts.nOriginal = video_audio_tracks(P.dts.original, AUDIO_MAX);
  AudioTracks a;
  audio_read(&a);
  int ord = 0, copy = 1;
  if (a.nFile) {
    ord = P.autoAudDone ? audio_file_current(&a) : -1;
    if (ord < 0 || ord >= a.nFile)
      ord = audio_file_default(&a);
    const char *codec = a.file[ord].codec;
    if (sb_rescue_convert_audio(codec, best_audio_passthrough(), best_dts_mode(), getenv("SB_DTS_CONVERT") != NULL))
      copy = 0;
    else if (file == MKV_FILE_MATROSKA && !aud_copyable(codec))
      return 0;
  } else if (file == MKV_FILE_MATROSKA)
    return 0;
  int native = diag_native_code();
  P.dts.rescue = 1;
  if (!audio_convert(ord, copy, 0, "native startup failed")) {
    P.dts.rescue = 0;
    return 0;
  }
  P.diagError = DIAG_ERROR_NATIVE;
  P.diagVideoError = native;
  P.diagFallback = "Compatibility stream";
  fprintf(stderr, "[player] compatibility playback: native %d, HTTP %d, %s, audio %s\n", native, P.httpSt,
          file == MKV_FILE_MP4 ? "MP4/MOV" : "Matroska", file == MKV_FILE_MP4 ? "auto" : copy ? "copied" : "converted");
  return 1;
#else
  return 0;
#endif
}
/* Use the same field precedence as the source list until the decoder reports the actual dimensions. */
static void read_source_format(void) {
  best_stream_format(&P.st, &P.sourceFormat);
  P.res = P.sourceFormat.res;
}
static void start_video(void) {
  if (stop_blocked_playback(P.url))
    return;
  read_source_format();
  P.started = 1;
  P.isTrailer = !strcmp(P.type, "other");
  audiolang_prefetch(P.type, P.id); /* Resume can skip both Details and Sources. */
  seriesprefs_load(&P.seriesPrefs, P.type, P.id, P.vid);
  P.isHls = strcasestr(P.url, ".m3u8") != NULL || strcasestr(P.st.url, ".m3u8") != NULL;
  best_caps_probe(NULL, NULL); /* (once: kept) */
  if (dts_defer_wanted() || dv7_defer_wanted())
    P.dts.deferUntil = now_() + 4;
  else
    pl_load_resume(P.url);
  build_btns();
  apply_aspect();
  if ((episodic() || (strcmp(P.type, "movie") && strcmp(P.type, "other") && strcmp(P.vid, P.id))) && !P.isTrailer &&
      (!P.next.has || !P.videos)) {
    ask_meta();
    P.metaRetryAt = now_() + 20;
  }
  asssubs_close();
  if (mkv) {
    mkv_close(mkv);
    mkv = NULL;
  }
  if (file_source() && !strncmp(P.url, "http", 4)) {
    int fl, idx = SB_WEBOS && !P.isP2p && hls_conv_available() &&
                  (P.r81.armed || (P.dts.deferUntil && resume_sec(&fl) > 0)); /* (#81) */
    mkv = mkv_open_index(P.url, P.startAt > 0 ? P.startAt : 0, P.isP2p, idx); /* not Matroska: it gives up after one
                                                                                   small read */
  }
  load_ext_subs(0);
  load_addon_subs(0);
  load_emb_tracks();
  P.subAutoReady = 1;
  auto_sub();
}
static char nextAlt[SB_URL_MAX];
void player_fallback(const char *url) {
  snprintf(nextAlt, sizeof nextAlt, "%s", url ? url : "");
}
/* a new source / episode: the state starts over behind the title art (the art crossfades in when already playing) */
/* ---- the seek pill's time as a rolling clock: each character keeps a slot (digits as wide as the widest), only the
   ones that change roll: the old one slides down and fades, the new one comes in from above (the other way seeking
   back). A change coming faster than the roll shortens it rather than queueing ---- */
#define ROLL_MAX 24
typedef struct {
  char c[ROLL_MAX][5];
  float w[ROLL_MAX];
  int n;
  float tot;
} RollStr;
static struct {
  char key[48];
  RollStr cur, prev;
  Mo t;
  int dir;
  double at;
  float dw;
} RL;
static void roll_split(const char *s, RollStr *o) {
  o->n = 0;
  o->tot = 0;
  while (*s && o->n < ROLL_MAX) {
    int k = 1;
    unsigned char b = (unsigned char)*s;
    if (b >= 0xf0)
      k = 4;
    else if (b >= 0xe0)
      k = 3;
    else if (b >= 0xc0)
      k = 2;
    char *c = o->c[o->n];
    int i = 0;
    for (; i < k && s[i]; i++)
      c[i] = s[i];
    c[i] = 0;
    s += i;
    o->w[o->n] = c[0] >= '0' && c[0] <= '9' && !c[1] ? RL.dw : text_width(c, 25, 600, 0) + .2f;
    o->tot += o->w[o->n];
    o->n++;
  }
}
static float roll_layout(const char *txt, int dir) {
  if (RL.dw <= 0)
    for (char d = '0'; d <= '9'; d++) {
      char b[2] = { d, 0 };
      float w = text_width(b, 25, 600, 0) + .2f;
      if (w > RL.dw)
        RL.dw = w;
    }
  if (strcmp(RL.key, txt)) {
    int first = !RL.key[0];
    double now = now_();
    float d = first ? 0 : (float)fmin(.18, fmax(.07, now - RL.at)); /* held keys: the roll keeps up */
    RL.prev = RL.cur;
    snprintf(RL.key, sizeof RL.key, "%s", txt);
    roll_split(txt, &RL.cur);
    RL.dir = dir < 0 ? -1 : 1;
    RL.at = now;
    if (first) {
      RL.prev = RL.cur;
      mo_set(&RL.t, 1);
    } else {
      mo_set(&RL.t, 0);
      mo_to(&RL.t, 1, d, C_OUT, 0);
    }
  }
  return RL.cur.tot;
}
static void roll_draw(float cx, float y, float lh, uint32_t col) {
  float x = cx + RL.cur.tot / 2, t = RL.t.v, dy = lh * .55f * RL.dir;
  int n = RL.cur.n > RL.prev.n ? RL.cur.n : RL.prev.n;
  for (int j = 0; j < n; j++) {
    int ic = RL.cur.n - 1 - j, ip = RL.prev.n - 1 - j; /* slots counted from the right: the seconds stay put */
    const char *a = ic >= 0 ? RL.cur.c[ic] : NULL, *b = ip >= 0 ? RL.prev.c[ip] : NULL;
    float w = a ? RL.cur.w[ic] : RL.prev.w[ip], mx = x - w / 2;
    x -= w;
    if (t >= 1 || (a && b && !strcmp(a, b))) {
      if (a)
        text_draw(a, mx, y, 25, 600, col, 0, 0, ALIGN_CENTER);
      continue;
    }
    if (b)
      text_draw(b, mx, y + dy * t, 25, 600, col_alpha(col, 1 - t), 0, 0, ALIGN_CENTER);
    if (a)
      text_draw(a, mx, y - dy * (1 - t), 25, 600, col_alpha(col, t), 0, 0, ALIGN_CENTER);
  }
}
int player_health_stats(void) {
  return P.open && !P.closing && P.healthStats;
}

static void draw_osd(void);
static void draw_tray(void);
static float tdp(void);
static void ph_shades(void);
static void ph_osd_draw(void);
static void ph_gest_draw(void);
static void ph_gest_tick(float dt);
static void ph_gest_restore(void);
/* another source or episode from inside the player: the controls as they are on screen at that moment, taken ONCE as
   a picture, fade off as the controls do (.2 s) while the art comes back over them (.45 s); freed once gone */
static GfxTarget handSnap;
static Mo handA;
static void hand_snap(void) {
  int w, h;
  gfx_screen_target_size(1280, 720, &w, &h);
  if (handSnap.fbo && (handSnap.w != w || handSnap.h != h))
    gfx_target_free(&handSnap);
  if (!handSnap.fbo && !gfx_target_create(&handSnap, w, h))
    return;
  gfx_target_begin(&handSnap, RGBA(0, 0, 0, 0));
  draw_osd();
  draw_tray();
  gfx_target_end();
  mo_set(&handA, 1);
  mo_to(&handA, 0, .2f, C_EASE, 0);
}
static void hand_tick(float dt) {
  mo_tick(&handA, dt);
  if (handSnap.fbo && !handA.on && handA.v <= 0.001f)
    gfx_target_free(&handSnap);
}
static void hand_draw(void) {
  if (handSnap.fbo && handA.v > 0.001f)
    gfx_image(handSnap.tex, 0, 0, SB_W, SB_H, 0, WHITE_A((int)(255 * handA.v + .5f)), 0, 1, 1, 0);
}
static void prepare(const char *vid, double startAt, int keepSubs) {
  if (streams_over_video())
    streams_close(1);
#if SB_SEEK_PREVIEW
  seek_preview_clear(); /* Even the outgoing player's transition snapshot must omit the thumbnail. */
#endif
  double requested = now_();
  resumeMsg[0] = 0;
#if SB_WEBOS || SB_PREVIEW
  playback_totals("switch");
#endif
  loadGen++;
  int again = P.open;
  if (!castSubsNew && (!again || !vid || strcmp(vid, P.vid)))
    castSubsN = -1; /* (it never got as far as asking for its subtitles) */
  castSubsNew = 0;
  if (form_touch()) {
    player_touch_cancel();
    if (!again || strcmp(vid, P.vid))
      ph_gest_restore(); /* (another film: the system's brightness again; the same one loaded again keeps the user's) */
  }
  char type[16];
  snprintf(type, sizeof type, "%s", P.type);
  float artWas = again ? P.artA.v : 1; /* the art comes back from where it is (the page's .45 s), never at once */
  if (again && P.live && artWas < 0.999f)
    hand_snap();
  if (again) {
    video_unload();
    hls_conv_stop();
    P.live = 0;
    asssubs_close();
    if (mkv) {
      mkv_close(mkv);
      mkv = NULL;
    }
    if (P.isP2p || P.resolving)
      p2p_player_closed();
  }
  SubEntry *keep = NULL;
  int nkeep = 0;
  if (again && keepSubs && !strcmp(vid, P.vid) && P.nExt && builtin_subs_on()) {
    keep = P.ext;
    nkeep = P.nExt;
    P.ext = NULL;
  }
  cJSON *meta = P.meta;
  P.meta = NULL;
  subs_free(P.cues, P.ncues);
  free(P.ext);
  free(P.adx);
  srcs_free();
  cols_clear();
  char id[64];
  snprintf(id, sizeof id, "%s", P.id);
  char name[256];
  snprintf(name, sizeof name, "%s", P.name);
  char poster[512];
  snprintf(poster, sizeof poster, "%s", P.poster);
  char bg[512];
  snprintf(bg, sizeof bg, "%s", P.bg);
  char logo[512];
  snprintf(logo, sizeof logo, "%s", P.logo);
  char v[80];
  snprintf(v, sizeof v, "%s", vid && *vid ? vid : id);
  SleepTimer timer = P.sleep;
  if (!again || (timer.minutes < 0 && strcmp(v, P.vid)))
    timer = (SleepTimer){ 0 };
  int keepRate = form_touch() && again && !strcmp(v, P.vid) ? P.rateI : 0; /* the same title keeps its speed */
  sync_stop(0);
  memset(&P, 0, sizeof P);
  P.rateI = keepRate;
  P.sleep = timer;
  ph_rate_sync(); /* (the player's side agrees: load() reapplies what it holds) */
  sub_reset();
  P.open = 1;
  P.openedAt = now_();
  P.playRequested = P.sourceReady = requested;
  tlogCheckAt = 0; /* (a seek's check from the last film) */
  P.seekT = -1;
  P.curAud = -1;
  snprintf(P.curSub, sizeof P.curSub, "off");
  snprintf(P.type, sizeof P.type, "%s", type);
  snprintf(P.id, sizeof P.id, "%s", id);
  snprintf(P.vid, sizeof P.vid, "%s", v);
  scenes_open(&P.scenes, type, id, v);
  shuffle_follow(P.vid);
  if (mix.queue.count && !mix_current())
    mix.queue.count = 0;
  snprintf(P.name, sizeof P.name, "%s", name);
  snprintf(P.poster, sizeof P.poster, "%s", poster);
  snprintf(P.bg, sizeof P.bg, "%s", bg);
  snprintf(P.logo, sizeof P.logo, "%s", logo);
  P.meta = meta;
  P.ext = keep;
  P.nExt = nkeep;
  P.startAt = startAt;
  aspect_load();
  set_status("");
  if (!strcmp(P.type, "series")) {
    const char *c = strrchr(P.vid, ':');
    if (c && c > P.vid) {
      const char *q = c - 1;
      while (q > P.vid && *q != ':')
        q--;
      if (*q == ':') {
        P.season = atoi(q + 1);
        P.episode = atoi(c + 1);
      }
    }
  } /* known from the id, the metadata or not */
  memset(&P.pg.g, 0, sizeof P.pg.g);
  P.pg.age = 0;
  P.pg.certAge = -1;
  P.pg.guideIn = P.pg.certIn = 0;
  P.pg.asked = 0;
  P.pg.sess++;
  P.pg.at = P.pg.askAt = 0;
  mo_set(&P.pgA, 0);
  mo_set(&P.pgY, -10);
  mo_set(&P.artA, artWas);
  mo_set(&P.in, again ? 1 : 0);
  mo_set(&P.lnA, 1);
  mo_set(&P.prB, 104);
  mo_set(&P.subB, sub_rest());
  mo_set(&P.ttlX, -30);
  mo_set(&P.barY, 18);
  mo_set(&P.btnY, 24);
  mo_set(&P.topY, -12);
  mo_set(&P.prY, 20);
  mo_set(&P.skS, 0);
  mo_set(&P.ccS, 1);
  fill_from_meta();
  if (!P.logo[0] && !strncmp(P.id, "tt", 2))
    snprintf(P.logo, sizeof P.logo, "https://images.metahub.space/logo/medium/%s/img", P.id);
  if (!P.bg[0]) {
    Item it = lib_item();
    sb_bg_mid(&it, P.bg, sizeof P.bg);
  }
}
static void on_p2p(void *ud, const char *url, const char *err, uint64_t size) {
  if (!P.open || P.closing || (unsigned)(uintptr_t)ud != p2pTok || mix_blocks_start())
    return;
  P.resolving = 0;
  if (!url) {
    fail(err ? err : T("No peers found for this P2P stream"));
    return;
  }
  snprintf(P.url, sizeof P.url, "%s", url);
  P.isP2p = 1;
  set_status("");
  if (size) {
    P.size = (double)size;
    char n[16];
    if (P.size >= 1e9) {
      snprintf(n, sizeof n, "%.*f", P.size >= 1e10 ? 0 : 1, P.size / 1e9);
      snprintf(P.sizeTxt, sizeof P.sizeTxt, "%s", T1("{n} GB", "n", n));
    } else {
      snprintf(n, sizeof n, "%d", (int)(P.size / 1e6 + 0.5));
      snprintf(P.sizeTxt, sizeof P.sizeTxt, "%s", T1("{n} MB", "n", n));
    }
  }
  start_video();
}
static void on_yt(const Trailer *t, const char *err, void *ud) {
  (void)err;
  if (!P.open || P.closing || (unsigned)(uintptr_t)ud != p2pTok || mix_blocks_start())
    return;
  P.resolving = 0;
  P.ytTok = 0;
  if (!t) {
    fail(T("Couldn’t play this YouTube video"));
    fprintf(stderr, "[player] YouTube playback lookup failed\n");
    return;
  }
  snprintf(P.url, sizeof P.url, "%s", t->url);
  snprintf(P.alt, sizeof P.alt, "%s", t->alt);
  start_video();
}
static void play_stream(const Stream *s, const char *vid, double startAt) {
  if (!sb_playback_allows(s)) {
    if (autoPick && !P.closing) {
      prepare(vid, startAt, 1);
      P.st = *s;
      fail(T("P2P playback is disabled in Debrid only mode"));
    } else
      toast(T("P2P playback is disabled in Debrid only mode"), 2500, NULL);
    return;
  }
  if (!s->url[0]) {
    if (s->ext[0])
      app_open_external(s->ext, s->name);
    return;
  } /* a page to open elsewhere: never played here */
  if (!can_play(s)) {
    if (autoPick && !P.closing) { /* the app's pick: a failure like any other, so the next one is tried */
      prepare(vid, startAt, 1);
      P.st = *s;
      fail(T("Couldn’t start the P2P engine"));
      return;
    }
    toast(T("Couldn’t start the P2P engine"), 2500, NULL);
    return;
  }
  if (startAt <= 0 && strcmp(P.type, "other") && app_take_play_from_start(P.id, vid)) {
    startAt = -1;
    autoFromStart = 1;
  }
  prepare(vid, startAt, 1);
  if (!strcmp(P.type, "other")) {
    memcpy(trSubs, trNext, sizeof trSubs);
    trSubsN = trNextN;
    snprintf(P.trName, sizeof P.trName, "%.*s", (int)strcspn(s->name, "\n"), s->name);
  } else
    trSubsN = 0;
  trNextN = 0;
  P.st = *s;
  snprintf(P.url, sizeof P.url, "%s", s->url);
  snprintf(P.alt, sizeof P.alt, "%s", nextAlt);
  nextAlt[0] = 0;
  if ((s->hdrs[0] || s->rhdrs[0]) && !strncmp(s->url, "http", 4)) {
    int proxied = hproxy_url(s->url, s->hdrs, s->rhdrs, P.url, sizeof P.url);
#if SB_WEBOS || SB_PREVIEW
    P.diagHeaderProxy = proxied;
#else
    (void)proxied;
#endif
    fprintf(stderr, "[player] the stream uses the header proxy\n");
  } /* every request for it carries them */
  snprintf(P.saddon, sizeof P.saddon, "%s", s->addon);
  if (!strncmp(P.url, "ytid:", 5)) { /* a YouTube video: found as the trailers are, behind the title art */
    P.resolving = 1;
    set_status("");
    p2pTok++;
    P.ytTok = trailer_find(NULL, P.url + 5, 0, on_yt, (void *)(uintptr_t)p2pTok);
    return;
  }
  if (!strncasecmp(P.url, "p2p://", 6)) { /* the engine resolves it while the title art shows how it goes */
    P.resolving = 1;
    set_status("");
    p2pTok++;
    p2p_resolve(P.url, on_p2p, (void *)(uintptr_t)p2pTok);
    return;
  } /* the loading line alone while it is quick; a reason once it is slow */
  start_video();
}
/* "Play the best stream automatically": the title art comes up at once with one quiet line about the wait, Back
   cancels, and the pick plays through the normal path */
static unsigned bestTok, bestSess;
static void on_best_status(const char *t, void *ud) {
  if (P.open && !P.closing && !P.started && bestTok && (unsigned)(uintptr_t)ud == bestSess)
    set_status(t);
}
static void on_best_done(const Stream *s, const BestRate *r, void *ud) {
  if (!P.open || P.closing || P.started || (unsigned)(uintptr_t)ud != bestSess ||
      mix_blocks_start())
    return;
  bestTok = 0;
  if (!s) {
    if (r && r->sum[0]) {
      /* "Show the list": no stream in the wanted language: straight to the sources of this title / episode (as after
         a stale link), with the line (r->sum, already translated) as a toast there */
      toast(r->sum, 6000, NULL);
      snprintf(closeVid, sizeof closeVid, "%s", P.vid);
      close_player(1, 0);
      return;
    }
    fail(T("No stream suits this TV. Pick one from the list"));
    return;
  }
  if (r)
    set_status(r->sum);
  Stream c = *s;
  double requested = P.playRequested;
  double at = 0;
  if (partyapp_active()) {
    PartyMedia media;
    char key[PARTY_KEY];
    if (player_party_describe(&media)) {
      party_media_key(&media, key);
      at = partyapp_start(key);
    }
  }
  play_stream(&c, P.vid, at ? at : autoFromStart ? -1 : 0);
  /* play_stream prepares a fresh state. Include time spent choosing a
     source and keep earlier failed attempts in the measured interval. */
  if (requested)
    P.playRequested = requested;
}
static void next_best_done(const Stream *s, const BestRate *r, void *ud) {
  if (!s && !r && P.open && !P.closing && (unsigned)(uintptr_t)ud == bestSess) {
    bestTok = 0;
    snprintf(closeVid, sizeof closeVid, "%s", P.vid);
    close_player(1, 0);
    return;
  }
  on_best_done(s, r, ud);
}
static void open_title_impl(const char *type, const char *id);
static void mix_play_entry(void) {
  const TvMixEntry *entry = &mix.queue.entries[mix.at];
  const TvMixTitle *title = &mix.queue.titles[entry->title];
  if (!P.open || strcmp(P.type, title->type) || strcmp(P.id, title->id))
    open_title_impl(title->type, title->id);
  choose_prepared(entry->video.vid, title->mode == TVMIX_SHUFFLE);
}

static void next_auto(void) {
  if (mix.queue.count) {
    if (partyapp_active() || mix_blocks_start())
      return;
    int position;
    if (!mix_upcoming(&position, 1)) {
      memset(&P.next, 0, sizeof P.next);
      dismiss_prompt();
      build_btns();
      toast(T("TV Mix finished"), 2500, NULL);
      if (P.ended)
        close_player(0, 0);
      return;
    }
    if (P.ended || (dur() > 0 && video_time() / dur() > 0.95 && r81_place_sure()))
      mark_watched();
    save_progress(1);
    mix.at = position;
    mix_play_entry();
    return;
  }
  if (!P.next.has) {
    go_next();
    return;
  }
  mark_watched();
  save_progress(1);
  if (shuffleIds && shufflePos + 1 < shuffleCount) {
    choose_prepared(shuffleIds[shufflePos + 1], 1); /* prepare() moves the position */
    return;
  }
  char vid[80];
  snprintf(vid, sizeof vid, "%s", P.next.vid);
  Stream previous = P.st;
  prepare(vid, 0, 0);
  P.previousEpisode = previous;
  autoPick = 1;
  autoTries = autoFromStart = 0;
  set_status(T("Finding the closest source\xe2\x80\xa6"));
  bestSess++;
  bestTok = best_choose_preferred(P.type, P.vid, best_runtime(P.meta), on_best_status, next_best_done,
                                  (void *)(uintptr_t)bestSess, next_release);
}
/* the logo the page showed (its own address, which can differ from the details' one: a translated logo, a board's):
   the player shows that very picture, already loaded, so it always flies in and is never drawn again */
static char pageLogo[512], pageLogoId[64];
static void open_title_impl(const char *type, const char *id) {
  shuffle_clear();
  if (P.open && P.rateI && strcmp(P.id, id)) {
    P.rateI = 0;
    video_set_rate(1);
  } /* another title plays at normal speed (the same one, a source change or a retry, keeps it: prepare() decides) */
  if (bestTok) {
    best_choose_cancel(bestTok);
    bestTok = 0;
  }
  if (!P.open) {
    memset(&P, 0, sizeof P);
    sx_begin_quick(1); /* the page's logo moves into the player */
    char sk[80];
    snprintf(sk, sizeof sk, "logo:%s", id);
    const char *u = img_src_of(sx_from_tex(sk));
    snprintf(pageLogo, sizeof pageLogo, "%s", u ? u : "");
    snprintf(pageLogoId, sizeof pageLogoId, "%s", id);
  }
  if (P.open && (strcmp(P.id, id) || strcmp(P.type, type))) {
    metaTok++;
    P.name[0] = P.poster[0] = P.bg[0] = P.logo[0] = P.epTitle[0] = P.year[0] = P.genre[0] = 0;
    P.season = P.episode = 0;
    P.locked = P.menu = P.scrub = 0;
    if (P.meta) {
      cJSON_Delete(P.meta);
      P.meta = NULL;
    }
    P.videos = NULL;
  } /* another title while it is open (a phone casting): never the last one's art while this one loads */
  snprintf(P.type, sizeof P.type, "%s", type);
  snprintf(P.id, sizeof P.id, "%s", id);
  cJSON *m = sb_meta_cached(type, id);
  if (!m && !strcmp(type, "other")) {
    m = sb_meta_cached("movie", id);
    if (!m)
      m = sb_meta_cached("series", id);
  } /* a trailer: the title's own art */
  if (m) {
    if (P.meta)
      cJSON_Delete(P.meta);
    P.meta = cJSON_Duplicate(m, 1);
  } else if (strcmp(type, "other")) {
    if (P.meta)
      cJSON_Delete(P.meta);
    P.meta = NULL;
    P.videos = NULL;
    ask_meta();
  }
  if (P.meta) {
    snprintf(P.name, sizeof P.name, "%s", js_str(P.meta, "name", ""));
    snprintf(P.poster, sizeof P.poster, "%s", js_str(P.meta, "poster", ""));
    Item it = lib_item();
    snprintf(it.background, sizeof it.background, "%s", js_str(P.meta, "background", ""));
    sb_bg_mid(&it, P.bg, sizeof P.bg);
  } else {
    if (artBg[0])
      snprintf(P.bg, sizeof P.bg, "%s", artBg);
    if (artLogo[0])
      snprintf(P.logo, sizeof P.logo, "%s", artLogo);
    if (artPoster[0])
      snprintf(P.poster, sizeof P.poster, "%s", artPoster);
    if (artName[0] && !P.name[0])
      snprintf(P.name, sizeof P.name, "%s", artName); /* the pictures it was handed (a phone's) */
    Item it = lib_item();
    if (!P.bg[0]) {
      it.background[0] = 0;
      sb_bg_mid(&it, P.bg, sizeof P.bg);
    }
    if (!P.logo[0])
      sb_logo_of(&it, P.logo, sizeof P.logo);
  } /* else its pictures by its id while its details are on their way */
  artName[0] = artPoster[0] = artBg[0] = artLogo[0] = 0;
  {
    char pu[512], lu[512];
    Item it = lib_item();
    sb_poster_of(&it, pu, sizeof pu);
    sb_logo_of(&it, lu, sizeof lu);
    accent_scope(id, pu, lu);
  }
}
static void open_title(const char *type, const char *id) {
  mix.queue.count = 0;
  open_title_impl(type, id);
}

int player_tvmix(const TvMixQueue *queue) {
  if (!queue->count || P.open || partyapp_active() || app_away())
    return 0;
  mix.queue = *queue;
  mix.at = -1;
  mix.party = 0;
  mix.scope = store_scope_serial();
  int position;
  if (!mix_upcoming(&position, 1)) {
    mix.queue.count = 0;
    return 0;
  }
  mix.at = position;
  btr_release();
  mix_play_entry();
  return 1;
}

/* Show the art and status before a stream starts. */
void player_prepare(const char *type, const char *id, const char *vid, const char *trailerName) {
  open_title(type, id);
  prepare(vid, 0, 0);
  snprintf(P.trName, sizeof P.trName, "%s", trailerName ? trailerName : "");
}
void player_status(const char *text) {
  if (P.open && !P.closing)
    set_status(text);
}
void player_fail(const char *text) {
  if (P.open && !P.closing)
    fail(text);
}
void player_close(void) {
  close_player(0, 0);
}
int player_waiting(void) {
  return P.open && !P.closing && !P.started && !P.failed;
}
/* after a failure: the best of the other streams, behind the same art (the failed one is left out) */
static void try_next(void) {
  fprintf(stderr, "[player] trying the next stream\n");
  P.autoNextAt = 0;
  if (autoPick)
    autoTries++; /* (OK during the wait counts as the try the wait was for) */
  double requested = P.playRequested;
  Stream alt;
  int cached = live_channel() && !P.pictured && P.st.url[0] &&
               streams_live_alternative(P.id, P.vid, P.st.url, &alt);
  prepare(P.vid, 0, 0);
  if (requested)
    P.playRequested = requested;
  set_status(T("Trying the next stream…"));
  bestSess++;
  if (cached) {
    on_best_done(&alt, NULL, (void *)(uintptr_t)bestSess);
    return;
  }
  bestTok = best_choose(P.type, P.vid, best_runtime(P.meta), on_best_status, on_best_done, (void *)(uintptr_t)bestSess);
}
/* ---- a live channel that drops (core/livewatch.h decides, this does it) ---- */
static Stream liveLink; /* the link that was playing, while another is looked for */
static int liveAsked; /* what the answer is for: 1 the other link of a drop, 2 the viewer's "try again" */
static void live_status(void) {
  set_status(P.lv.state == LV_HELD ? T("Paused  ·  OK: go live  ·  Back: close") : T("Reconnecting…"));
}
/* The picture gives way to the channel's art with one quiet line. What was open over it is put away: it would come
   back over the picture with the focus somewhere the viewer has forgotten. */
static void live_cover(void) {
  if (P.mode == 2)
    close_tray();
  else if (P.mode == 4)
    dly_close();
  hide_osd();
  P.live = P.pausedShown = P.skm = P.skOn = 0;
  P.liveT0 = P.steadyAt = P.pausedAt = P.errAt = P.seekTxtUntil = 0;
  P.seekT = -1;
}
static void live_reload(void) {
  live_cover();
  P.startAt = P.loadAt = P.lastPos = 0;
  P.didResume = 1; /* the live edge, not the place it dropped */
  P.ended = 0;
  resumeMsg[0] = 0;
  live_status();
#if SB_WEBOS || SB_PREVIEW
  P.diagFallback = "Live channel reconnected";
#endif
  /* the TV starts every load on its first tracks: the viewer's own again, or the usual pick */
#if SB_WEBOS
  P.liveAud = P.audioManual ? P.curAud + 1 : 0;
#endif
  P.autoAudDone = P.liveAud > 0;
  pl_load(P.altTried ? P.alt : P.url);
  if (!P.failed && !strncmp(P.curSub, "emb:", 4))
    video_select_text(atoi(P.curSub + 4));
}
static void live_give_up(void) {
  fprintf(stderr, "[live] given up\n");
#if SB_WEBOS || SB_PREVIEW
  playback_totals("failed");
  P.diagError = DIAG_ERROR_PLAYBACK;
#endif
  if (bestTok) {
    best_choose_cancel(bestTok);
    bestTok = 0;
  }
  live_cover();
  video_unload();
  memset(&P.lv, 0, sizeof P.lv);
  P.failed = P.liveOver = 1;
  P.canNext = 0;
  if (!P.st.url[0])
    P.st = liveLink;
  char s[400];
  if (form_touch())
    snprintf(s, sizeof s, "%s", T("The channel stopped and can’t be reached"));
  else
    snprintf(s, sizeof s, "%s  ·  %s", T("The channel stopped and can’t be reached"), T("OK: try again  ·  Back: close"));
  set_status(s);
}
static void live_play_link(const Stream *s) {
  LiveWatch w = P.lv;
  play_stream(s, P.vid, 0);
  if (P.failed || P.isP2p || P.resolving)
    return; /* (the engine has its own status and waits) */
  if (!P.started) {
    live_give_up();
    return;
  }
  w.at = now_();
  P.lv = w; /* play_stream starts afresh: the drop it belongs to goes on */
  live_status();
}
static void on_live_link(const Stream *s, const BestRate *r, void *ud) {
  (void)r;
  if (!P.open || P.closing || P.started || P.failed || (unsigned)(uintptr_t)ud != bestSess)
    return;
  bestTok = 0;
  if (liveAsked == 2) {
    if (!s && liveLink.url[0])
      s = &liveLink; /* (a channel sent by a phone: no add-on has it) */
    Stream c;
    if (s)
      c = *s;
    on_best_done(s ? &c : NULL, NULL, ud);
    return;
  }
  if (!s) {
    live_give_up();
    return;
  }
  Stream c = *s;
  live_play_link(&c);
}
static void live_ask(int why) {
  liveAsked = why;
  sb_streams_warm_clear(); /* the links of the first answer are as old as the channel's start */
  bestSess++;
  bestTok = best_choose(P.type, P.vid, best_runtime(P.meta), NULL, on_live_link, (void *)(uintptr_t)bestSess);
}
/* The same link is gone: one other of the channel, from the list just loaded or, that being old by now, asked for
   again (a link with a token in it is a new one then). */
static void live_other(void) {
  if (streams_over_video()) { /* the viewer is choosing one */
    live_give_up();
    return;
  }
  Stream alt;
  live_skip(P.st.url);
  int recent = streams_live_alternative(P.id, P.vid, P.st.url, &alt);
  fprintf(stderr, "[live] another link: %s\n", recent ? "from the recent list" : "asking the add-ons");
  LiveWatch w = P.lv;
  liveLink = P.st;
  prepare(P.vid, 0, 0);
  P.lv = w;
  live_status();
  if (recent)
    live_play_link(&alt);
  else
    live_ask(1);
}
/* OK on the failure screen: the channel as if picked again. */
static void live_retry(void) {
  fprintf(stderr, "[live] the viewer tries again\n");
  live_forget();
  if (P.st.url[0])
    liveLink = P.st;
  autoPick = 1;
  autoTries = autoFromStart = 0;
  prepare(P.vid, 0, 0);
  set_status(T("Reconnecting…"));
  live_ask(2);
}
/* The viewer's pause, or the app going away, while it reconnects: nothing goes on until Play. */
static void live_hold(void) {
  if (bestTok) {
    best_choose_cancel(bestTok);
    bestTok = 0;
  }
  live_cover();
  video_unload();
  lv_hold(&P.lv);
  live_status();
}
/* 1: the key is dealt with. Back leaves at once, the controls up or not; channel + and - come before this. */
static int live_key(int k) {
  int covered = P.lv.state == LV_HELD && !P.live && !P.failed;
  if (P.closing || (!lv_active(&P.lv) && !covered))
    return 0;
  if (k == K_BACK || k == K_STOP || k == K_EXIT)
    close_player(0, 0);
  else if (covered && (k == K_PLAY || k == K_PLAYPAUSE || k == K_OK)) {
    if (P.started)
      play_or_resume();
    else
      live_retry(); /* it was held while another link was looked for */
  } else if (!covered && (k == K_PAUSE || k == K_PLAYPAUSE))
    live_hold();
  return 1;
}
/* Once a frame. 1: the rest of the frame has nothing to do. */
static int live_tick(VidState vs) {
  if (!live_channel() || P.failed || P.isTrailer || P.isP2p || P.resolving || partyapp_active())
    return 0;
  if (!P.lv.state && !P.pictured) {
    if (vs != VID_ENDED || !P.started)
      return 0;
    fail(T("The connection to the stream dropped")); /* it ended with nothing shown: no error ever comes */
    return 1;
  }
  double t = video_reported_time();
  LiveSeen seen = {
    .failed = vs == VID_ERROR,
    .ended = vs == VID_ENDED,
    .playing = vs == VID_PLAYING,
    .paused = vs == VID_PAUSED,
    .picture = video_live(),
    .clock = t >= 0 || SB_WEBOS ? t : video_time(),
    .length = dur(),
  };
  static const char *const why[] = { "", "lost", "ended", "stalled", "no picture" };
  int was = P.lv.state;
  switch (lv_tick(&P.lv, now_(), &seen)) {
  case LV_DROPPED:
    fprintf(stderr, "[live] %s (code %d): try %d of %d in %.0f s\n", why[P.lv.why],
#if SB_WEBOS
            video_error_code(),
#else
            0,
#endif
            P.lv.tries, LV_TRIES, lv_delay(P.lv.tries - 1));
    live_status();
    if (was == LV_OPEN)
      video_unload();
    else if (P.live) { /* the last picture stays until the try is made, with nothing over it but the line */
      if (P.mode == 2)
        close_tray();
      hide_osd();
    }
    return 1;
  case LV_RELOAD:
    live_reload();
    return 1;
  case LV_OTHER:
    live_other();
    return 1;
  case LV_GIVE_UP:
    live_give_up();
    return 1;
  case LV_CAME_BACK:
    fprintf(stderr, "[live] back after %d %s\n", P.lv.tries, P.lv.tries == 1 ? "try" : "tries");
    set_status("");
    if (P.liveAud)
      set_audio(P.liveAud - 1, -1);
    P.liveAud = 0;
    return 0;
  default:
    return P.lv.state == LV_WAIT;
  }
}
static void choose_prepared(const char *vid, int fromStart) {
  autoPick = 1;
  autoTries = 0;
  autoFromStart = fromStart;
  prepare(vid, 0, 0);
  set_status(T("Choosing the best stream"));
  bestSess++;
  bestTok = best_choose(P.type, P.vid, best_runtime(P.meta), on_best_status, on_best_done, (void *)(uintptr_t)bestSess);
}
void player_choose_best(const char *type, const char *id, const char *vid) {
  btr_release();
  if (!strcmp(type, "tv"))
    live_forget();
  open_title(type, id);
  choose_prepared(vid, 0);
}
static int compare_episode_ids(const void *a, const void *b) {
  return strcmp(a, b);
}
void player_shuffle_episodes(const char *type, const char *id, const cJSON *videos) {
  int capacity = cJSON_GetArraySize(videos);
  if (capacity < 2)
    return;
  char (*ids)[80] = calloc((size_t)capacity, sizeof *ids);
  if (!ids)
    return;
  int n = 0;
  const cJSON *episode;
  cJSON_ArrayForEach(episode, videos) {
    const char *vid = js_str(episode, "id", "");
    /* Only explicit season zero is a special here. Some add-ons omit seasons for every playable episode. */
    if (*vid && strlen(vid) < sizeof *ids && !sb_video_special(episode) && !sb_video_unreleased(episode))
      snprintf(ids[n++], sizeof *ids, "%s", vid);
  }
  qsort(ids, (size_t)n, sizeof *ids, compare_episode_ids);
  int unique = 0;
  for (int i = 0; i < n; i++) {
    if (unique && !strcmp(ids[unique - 1], ids[i]))
      continue;
    if (unique != i)
      memcpy(ids[unique], ids[i], sizeof *ids);
    unique++;
  }
  if (unique < 2) {
    free(ids);
    toast(T("Not enough released episodes to shuffle"), 2500, NULL);
    return;
  }
  for (int i = unique - 1; i > 0; i--) {
    unsigned r = (unsigned)rand();
    plat_random(&r, sizeof r);
    unsigned j = r % (unsigned)(i + 1);
    char temp[80];
    memcpy(temp, ids[i], sizeof temp);
    memcpy(ids[i], ids[j], sizeof temp);
    memcpy(ids[j], temp, sizeof temp);
  }
  open_title(type, id);
  shuffleIds = ids;
  shuffleCount = unique;
  choose_prepared(shuffleIds[0], 1);
}
void player_play(const Stream *s, const char *type, const char *id, const char *vid, int fromStart) {
  autoPick = app_play_auto_pick; /* Resume's remembered stream; one picked from a list asks first */
  autoTries = 0;
  autoFromStart = fromStart;
  open_title(type, id);
  play_stream(s, vid, fromStart ? -1 : 0);
  castSubsNew = 0;
}
/* ---- cast (core/castlink.c): a phone plays a stream here and drives it ---- */
void player_next_subs(const char *const *urls, const char *const *langs, int n) {
  memset(castSubs, 0, sizeof castSubs);
  if (n > 16)
    n = 16;
  for (int i = 0; i < n; i++) {
    SubEntry *e = &castSubs[i];
    snprintf(e->url, sizeof e->url, "%s", urls[i]);
    snprintf(e->lang, sizeof e->lang, "%s", langs[i] && *langs[i] ? langs[i] : "und");
    snprintf(e->name, sizeof e->name, "%s", e->lang);
    e->n = i + 1;
    e->from = SUB_STREAM;
  }
  castSubsN = n;
  castSubsNew = 1;
}
void player_next_art(const char *name, const char *poster, const char *bg, const char *logo) {
  snprintf(artName, sizeof artName, "%s", name ? name : "");
  snprintf(artPoster, sizeof artPoster, "%s", poster ? poster : "");
  snprintf(artBg, sizeof artBg, "%s", bg ? bg : "");
  snprintf(artLogo, sizeof artLogo, "%s", logo ? logo : "");
}
void player_play_at(const Stream *s, const char *type, const char *id, const char *vid, double pos) {
  if (!sb_playback_allows(s)) {
    castSubsN = -1;
    castSubsNew = 0;
    artName[0] = artPoster[0] = artBg[0] = artLogo[0] = 0;
    toast(T("P2P playback is disabled in Debrid only mode"), 2500, NULL);
    return;
  }
  autoPick = autoFromStart = 0; /* (a phone casting picked it) */
  open_title(type, id);
  play_stream(s, vid, pos > 0 ? pos : 0);
  castSubsNew = 0;
}
/* Corrections from the host must not put a guest into local replay mode. */
void player_party_seek(double pos) {
  if (!P.open || P.closing || !P.live)
    return;
  resume_drop();
  end_replay();
  viewer_seek(pos < 0 ? 0 : pos);
}
void player_cast(int cmd, double pos) {
  if (!P.open || P.closing)
    return;
  if (cmd == 1 && !paused()) {
    video_pause();
    save_progress(1);
  } else if (cmd == 2 && paused())
    play_or_resume();
  else if (cmd == 3 && P.live) {
    double target = pos < 0 ? 0 : pos;
    partyapp_user_seek(video_time(), target);
    player_party_seek(target);
  } else if (cmd == 4)
    close_player(0, 0);
}
/* the subtitles and audio as the trays list them, for a phone: ids it hands back as they are ("off", "emb:<track>",
   "ext1:<n>" the stream's and OpenSubtitles', "ext2:<n>" the addons', audio "<track>" or "file:<ordinal>") */
char *player_cast_tracks(void) {
  if (!P.open || P.closing)
    return NULL;
  cJSON *j = cJSON_CreateObject(), *sl = cJSON_AddArrayToObject(j, "subs"), *al = cJSON_AddArrayToObject(j, "audio");
  char id[48], lb[200];
  cJSON_AddStringToObject(j, "t", "tracks");
  for (int i = 0; i < P.nEmb; i++) {
    cJSON *o = cJSON_CreateObject();
    snprintf(id, sizeof id, "emb:%d", P.emb[i].idx);
    emb_label(i, lb, sizeof lb);
    cJSON_AddStringToObject(o, "id", id);
    cJSON_AddStringToObject(o, "label", lb);
    cJSON_AddStringToObject(o, "lang", P.emb[i].lang);
    cJSON_AddStringToObject(o, "from", T("Embedded"));
    cJSON_AddItemToArray(sl, o);
  }
  char cur[48] = "off";
  if (!strncmp(P.curSub, "emb:", 4))
    snprintf(cur, sizeof cur, "%.*s", (int)sizeof cur - 1, P.curSub);
  for (int li = 1; li <= 2; li++) {
    const SubEntry *l = li == 1 ? P.ext : P.adx;
    int n = li == 1 ? P.nExt : P.nAdx;
    for (int i = 0; i < n; i++) {
      const SubEntry *e = &l[i];
      cJSON *o = cJSON_CreateObject();
      snprintf(id, sizeof id, "ext%d:%d", li, i);
      const char *ln = lang_name(e->lang);
      if (*ln)
        snprintf(lb, sizeof lb, "%s%s%s", ln, e->label[0] ? " · " : "", e->label);
      else
        snprintf(lb, sizeof lb, "%s", T(e->name));
      cJSON_AddStringToObject(o, "id", id);
      cJSON_AddStringToObject(o, "label", lb);
      cJSON_AddStringToObject(o, "lang", e->lang);
      cJSON_AddStringToObject(o, "from", e->addon[0] ? e->addon : "OpenSubtitles");
      cJSON_AddItemToArray(sl, o);
      if (P.pick.list == li && !strncmp(P.curSub, "ext:", 4) && !strcmp(P.curSub + 4, e->url))
        snprintf(cur, sizeof cur, "%s", id);
    }
  }
  cJSON_AddStringToObject(j, "sub", cur);
  AudioTracks a;
  audio_read(&a);
#if SB_WEBOS
  a.report = audio_current_report();
#endif
  int n = a.nFile ? a.nFile : a.nNative;
  for (int i = 0; i < n; i++) {
    char detail[160];
    int key = audio_row(&a, i, lb, sizeof lb, detail, sizeof detail);
    audio_id(key, id, sizeof id);
    if (detail[0]) {
      size_t len = strlen(lb);
      snprintf(lb + len, sizeof lb - len, " · %s", detail);
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "id", id);
    cJSON_AddStringToObject(o, "label", lb);
    cJSON_AddStringToObject(o, "lang", a.nFile ? a.file[i].lang : a.native[i].lang);
    cJSON_AddItemToArray(al, o);
  }
  audio_id(audio_selected_id(&a), id, sizeof id);
  cJSON_AddStringToObject(j, "aud", id);
  cJSON_AddNumberToObject(j, "delay", (int)lround(P.subDelay * 1000));
  char *s = cJSON_PrintUnformatted(j);
  cJSON_Delete(j);
  return s;
}
/* a phone's pick, as the trays make it: kind "sub" (id or "off"), "audio" (id), "subdelay" (ms, absolute) */
void player_cast_track(const char *kind, const char *id, int ms) {
  if (!P.open || P.closing)
    return;
  if (!strcmp(kind, "subdelay")) {
    double v = ms / 1000.0;
    if (v > 120)
      v = 120;
    if (v < -120)
      v = -120;
    P.subDelay = fabs(v) < 1e-6 ? 0 : v;
    P.dlyAt = now_();
    refresh_tray(4);
    return;
  }
  if (!strcmp(kind, "sub")) {
    if (!strcmp(id, "off"))
      subs_off();
    else if (!strncmp(id, "emb:", 4))
      choose_emb_sub(atoi(id + 4));
    else if (!strncmp(id, "ext1:", 5) || !strncmp(id, "ext2:", 5)) {
      int li = id[3] - '0', k = atoi(id + 5);
      const SubEntry *l = li == 1 ? P.ext : P.adx;
      int n = li == 1 ? P.nExt : P.nAdx;
      if (k >= 0 && k < n)
        set_ext_sub(li, &l[k], 0);
    }
    refresh_tray(4);
    return;
  }
  if (!strcmp(kind, "audio")) {
    if (!strncmp(id, "file:", 5) || !strncmp(id, "conv:", 5))
      audio_file_select(atoi(id + 5));
    else
      audio_select(atoi(id));
    refresh_tray(3);
  }
}
int player_cast_state(double *pos, double *du, char *title, int cap) {
  *pos = *du = 0;
  if (title && cap)
    title[0] = 0;
  if (!P.open || P.closing)
    return 0;
  if (title && cap)
    snprintf(title, (size_t)cap, "%s", P.name);
  if (P.failed)
    return 5;
  VidState vs = video_state();
  if (!P.live)
    return vs == VID_ERROR ? 5 : 1;
  *pos = video_time();
  *du = dur();
  return vs == VID_ENDED ? 4 : vs == VID_ERROR ? 5 : paused() ? 3 : vs == VID_LOADING || vs == VID_BUFFERING ? 1 : 2;
}
static float party_rate(void);
int player_party_describe(PartyMedia *m) {
  memset(m, 0, sizeof *m);
  if (!P.open || P.closing || P.failed || P.isTrailer || !P.id[0] ||
      (strcmp(P.type, "movie") && strcmp(P.type, "series")))
    return 0;
  snprintf(m->type, sizeof m->type, "%s", P.type);
  snprintf(m->metaType, sizeof m->metaType, "%s", P.type);
  snprintf(m->metaId, sizeof m->metaId, "%s", P.id);
  snprintf(m->videoId, sizeof m->videoId, "%s", P.vid);
  snprintf(m->title, sizeof m->title, "%s", P.name);
  snprintf(m->episodeTitle, sizeof m->episodeTitle, "%s", P.epTitle);
  m->season = P.episode > 0 ? P.season : -1;
  m->episode = P.episode > 0 ? P.episode : -1;
  char vid[80];
  return party_video_id(m, vid, sizeof vid);
}
void player_party_local(PartyLocal *l) {
  memset(l, 0, sizeof *l);
  PartyMedia m;
  if (!player_party_describe(&m))
    return;
  l->open = 1;
  party_media_key(&m, l->key);
  double pos, duration;
  int state = player_cast_state(&pos, &duration, NULL, 0);
  l->rendered = l->hasPos = P.live;
  l->posMs = pos * 1000;
  l->durMs = duration * 1000;
  l->playing = !paused() && state != 4;
  l->loading = state == 1;
  l->ended = state == 4;
  l->error = state == 5;
  l->seeking = video_settling();
  l->speed = party_rate();
}
int player_party_open(const PartyMedia *m) {
  /* Resolve through this viewer's addons. Never play a URL from a room. */
  char vid[80];
  if (app_away() || !party_video_id(m, vid, sizeof vid))
    return 0;
  if (streams_over_video())
    streams_close(1);
  open_title(m->metaType, m->metaId);
  choose_prepared(vid, 1);
  return 1;
}
static void finish_close(int refresh) {
#if SB_WEBOS || SB_PREVIEW
  playback_totals("closed");
#endif
  if (streams_over_video())
    streams_close(1);
#if SB_SEEK_PREVIEW
  seek_preview_clear(); /* Profile lock also closes the player directly. */
#endif
  shuffle_clear();
  mix.queue.count = 0;
  sync_stop(0);
  gfx_target_free(&handSnap);
  gfx_layer_free(&subLayer);
  mo_set(&handA, 0);
  video_unload();
  asssubs_close();
  if (mkv) {
    mkv_close(mkv);
    mkv = NULL;
  }
  p2p_player_closed();
  p2pTok++;
  metaTok++;
  P.open = 0;
  P.closing = 0;
  live_forget();
  memset(&liveLink, 0, sizeof liveLink);
  if (P.meta)
    cJSON_Delete(P.meta);
  P.meta = NULL;
  subs_free(P.cues, P.ncues);
  free(P.ext);
  free(P.adx);
  srcs_free();
  cols_clear();
  memset(&P, 0, sizeof P);
  sub_reset();
  if (refresh) {
    app_refresh_boards();
    if (SCR == SCR_DETAIL)
      detail_refresh_watched();
  }
}
void player_profile_locked(void) {
  bestSess++;
  partyapp_stop();
  if (!P.open)
    return;
  if (bestTok) {
    best_choose_cancel(bestTok);
    bestTok = 0;
  }
  if (mix.queue.count && P.ytTok)
    trailer_cancel(P.ytTok);
  if (form_touch()) {
    player_touch_cancel();
    ph_gest_restore();
  }
  hls_conv_stop();
  finish_close(0);
}
static int closeNext, closeSim, closeArt;
static double closeAt,
    closeT0; /* closeArt: closed on the loading screen (its line and words fade as the logo flies back) */
static void close_player(int goNext, int goSim) {
  if (!P.open || P.closing)
    return;
#if SB_WEBOS
  if (P.started && !P.isTrailer) {
    VidDolbyReport v;
    video_dolby_report(&v);
    HlsConvStats proxy = dv_proxy_stats();
    const SoundPath *sound = best_sound_path();
    const char *dev = plat_device_name();
    char rc[16] = "unreported", joc[16] = "unreported", picture[120], audio[120], so[24], au[24], hdr[24];
    if (v.hasResult)
      snprintf(rc, sizeof rc, "%d", v.result);
    if (P.dts.jocComplexity)
      snprintf(joc, sizeof joc, "%d", P.dts.jocComplexity);
    dv_lesson_lines(picture, audio);
    const char *route = P.dts.conv == 2 ? dv_route_label(P.dts.fmp4) : "Direct";
#if SB_STARFISH
    if (video_starfish_active())
      route = "Starfish";
#endif
    static const char *const declarations[] = { "auto", "always", "none", "omit", NULL };
    const char *setting = diag_choice(store_get("atmosDeclaration", "auto"), declarations);
    fprintf(stderr,
            "[dv] summary route=%s routeSetting=%s AtmosDeclaration=%s declared=%s evidence=\"%s\" rc=%s "
            "sourceInfo.immersive=\"%s\" at=%s audioInfo.immersive=\"%s\" at=%s JOC=%s namedAtmos=%s "
            "soundOutput=\"%s\" digitalSoundOutput=\"%s\" eArcSupport=\"%s\" path=\"%s\" "
            "release=\"%s\" mkvDolbyVision=%s hdrType=\"%s\" firstDV=%s picture=%dx%d fps=%.3f "
            "playlists=%u inits=%u video=%u audio=%u cuts=%u packFailure=\"%s\" lessons={%s %s}\n",
            route, dvRouteNames[dv_route()],
            setting ? setting : "auto", v.declared, v.evidence, rc, audio_immersive_label(v.sourceImmersive),
            dv_observed_at(v.sourceAt, so), audio_immersive_label(v.audioImmersive), dv_observed_at(v.audioAt, au), joc,
            dv_named_audio(), sound_reported_output(sound), sound_digital_label(sound), sound_earc_label(sound),
            dv_sound_path(), dv_release(dev), best_native_dv_mkv(dev) ? "yes" : "no", dv_range_label(v.hdr),
            dv_observed_at(v.firstDolbyAt, hdr), video_width(), video_height(), video_fps(),
            proxy.playlists, proxy.inits, proxy.video, proxy.audio, proxy.cuts,
            proxy.packError[0] ? "yes" : "no", picture, audio);
  }
#endif
  if (bestTok) {
    best_choose_cancel(bestTok);
    bestTok = 0;
  }
  if (streams_over_video())
    streams_close(1);
  partyapp_stop();
  P.closing = 1;
#if SB_SEEK_PREVIEW
  seek_preview_clear();
#endif
  if (form_touch()) {
    player_touch_cancel();
    ph_gest_restore();
  }
  P.rateI = 0;
  video_set_rate(1); /* (always, on both sides) */
  closeArt = !P.live && P.artA.v > 0.999f;
  closeT0 = now_();
  sx_begin_quick(0); /* the player's logo moves back to the page */
  closeNext = goNext;
  closeSim = goSim;
  P.ssOn = 0;
  P.sk.tok = 0;
  tlogCheckAt = 0;
  if (!P.ended && short_clip()) {
    sb_forget_stream(P.id, P.vid);
    streams_invalidate_cache();
  }
  save_progress(1);
  video_pause();
  /* the title's own picture fades back over the paused frame, the video goes, then the cover fades onto the app */
  closeAt =
      now_() + (closeArt ? 0.01 : 0.26); /* the cover fades back over the paused frame (see css()); from the loading
                                            screen the art fades at once, under the logo on its way back */
}
static void close_step(void) {
  if (!P.closing || now_() < closeAt)
    return;
  if (closeAt > 0) {
    closeAt = 0;
    video_unload();
    hls_conv_stop();
    P.live = 0;
    P.exitFade = 1;
    if (closeNext && closeVid[0]) {
      DetailParams p;
      memset(&p, 0, sizeof p);
      p.it = lib_item();
      snprintf(p.it.videoId, sizeof p.it.videoId, "%s", closeVid);
      p.openStreams = 1;
      p.reopenStreams = 1;
      closeVid[0] = 0;
      app_go(SCR_DETAIL, &p, 0);
    } else if (closeSim) {
      DetailParams p;
      memset(&p, 0, sizeof p);
      p.it = lib_item();
      app_go(SCR_SIM, &p, 0);
    } else
      accent_scope(SCR == SCR_DETAIL ? P.id : NULL, P.poster, P.logo);
  }
  if (P.exitFade && P.in.v <= 0.001f && !P.in.on)
    finish_close(1);
}

/* ---- per frame ---- */
/* the info chips, grouped as the page groups them: [resolution] [HDR · audio format] [size] | [audio language +
   channels] [subtitles]. Kept per place: only a new chip comes in, each 0.05 s after the one before it (the subtitles'
   last); a chip whose words change (another subtitle, another audio track) crossfades them in place, its width gliding
 */
static float chip_delay(int i) {
  return i >= 1 ? 0.05f * (i < 6 ? i : 6) : 0;
}
static void chips_in(void) {
  double n = now_();
  for (int i = 0; i < P.nchip; i++) {
    P.chip[i].at = n;
    P.chip[i].delay = chip_delay(i);
    P.chip[i].xAt = 0;
  }
}
static int health_update(void) {
  if (now_() < P.healthAt)
    return 0;
  P.healthAt = now_() + 0.5;
  char hdr[32] = "";
  video_hdr(hdr, sizeof hdr);
  const char *range = dv_range_label(hdr);
  VidTrack track = audio_playing_report();
  SoundImmersive reported = sound_immersive(track.immersive);
  /* Early audioInfo may change from none to absent to ATMOS as decoding starts.
     Source labels and declarations cannot confirm the selected track. */
  const char *audio = T("Atmos not confirmed");
  int converted = P.dts.conv == 2 && !P.dts.copyA;
  if (converted)
    audio = audio_converted_label();
  else if (reported == SOUND_IMMERSIVE_ATMOS)
    audio = T("TV reports Atmos");
  else if (reported == SOUND_IMMERSIVE_NONE && P.liveT0 && now_() - P.liveT0 >= 5)
    audio = T("TV reports no Atmos");
  snprintf(P.health, sizeof P.health, "%s · %s%s%s", *range ? range : T("Picture mode unknown"), audio,
           converted ? " · " : "", converted ? T("No Atmos") : "");
  FmtChip format;
  const char *sourceCodec = track.codec;
#if SB_WEBOS
  sourceCodec = *track.codec ? audio_codec_label(track.codec) : "";
#endif
  fmtfacts_track(sourceCodec, track.channels, reported == SOUND_IMMERSIVE_ATMOS ? 1 : -1, 0, &format);
  const char *codec = format.state == FMT_EXACT ? format.text :
                      reported == SOUND_IMMERSIVE_ATMOS ? "Atmos" : "";
  char words[sizeof P.healthFormat];
  snprintf(words, sizeof words, "%s%s%s%s%s", range, *range && *codec ? " · " : "", codec,
           converted ? " · " : "", converted ? T("No Atmos") : "");
  if (strcmp(words, P.healthFormat)) {
    snprintf(P.healthFormat, sizeof P.healthFormat, "%s", words);
    P.infoKey[0] = 0;
  }
#if SB_WEBOS
  if (reported != P.reported || track.idx != P.reportIndex) {
    P.reportIndex = track.idx;
    P.reported = reported;
    return 1;
  }
#endif
  return 0;
}
static void info_update(void) {
  if (P.isTrailer) {
    P.nchip = 0;
    return;
  }
  if (health_update())
    refresh_tray(3);
  char key[sizeof P.infoKey];
  snprintf(key, sizeof key, "%.12s|%d|%d%.63s|%.1099s|%.48s|%d|%d", P.res ? P.res : "", P.curAud, P.pick.list,
           P.pick.addon, P.curSub, P.sizeTxt, P.nEmb, SL.tv);
  if (!strcmp(key, P.infoKey))
    return;
  int first = !P.infoKey[0];
  snprintf(P.infoKey, sizeof P.infoKey, "%s", key);
  char aud[96] = "";
  {
    AudioTracks tracks;
    audio_read(&tracks);
    int id = audio_selected_id(&tracks);
    if (id >= FILE_AUDIO_ID && id - FILE_AUDIO_ID < tracks.nFile) {
      const MkvAudio *track = &tracks.file[id - FILE_AUDIO_ID];
      const char *ln = lang_name(track->lang);
      snprintf(aud, sizeof aud, "%s", *ln ? ln : track->lang);
    } else if (!tracks.nFile) {
      for (int i = 0; i < tracks.nNative; i++)
        if (tracks.native[i].idx == id) {
          const char *ln = lang_name(tracks.native[i].lang);
          snprintf(aud, sizeof aud, "%s", *ln ? ln : tracks.native[i].name);
        }
    }
  }
  char sub[140] = "";
  if (!strncmp(P.curSub, "emb:", 4)) {
    int nn = atoi(P.curSub + 4);
    for (int i = 0; i < P.nEmb; i++)
      if (P.emb[i].idx == nn) {
        char lb[120];
        emb_label(i, lb, sizeof lb);
        snprintf(sub, sizeof sub, "%s · %s", lb, SL.tv ? T("TV subtitles") : T("In the file"));
      }
  } else if (!strncmp(P.curSub, "ext:", 4)) {
    int i = sub_row(1, P.ext, P.nExt);
    if (i >= 0) {
      const char *ln = lang_name(P.ext[i].lang);
      snprintf(sub, sizeof sub, "%s · %s", *ln ? ln : T(P.ext[i].name), T("External"));
    }
    if ((i = sub_row(2, P.adx, P.nAdx)) >= 0) {
      const char *ln = lang_name(P.adx[i].lang);
      snprintf(sub, sizeof sub, "%s · %s", *ln ? ln : T(P.adx[i].name), P.adx[i].addon);
    }
  }
  struct {
    const char *t, *icon;
    int bold, sep;
  } nw[8];
  int n = 0;
  if (P.res && *P.res) {
    nw[n].t = P.res;
    nw[n].icon = NULL;
    nw[n].bold = 1;
    nw[n++].sep = 0;
  }
  if (P.healthFormat[0]) {
    nw[n].t = P.healthFormat;
    nw[n].icon = NULL;
    nw[n].bold = 0;
    nw[n++].sep = 0;
  }
  if (P.sizeTxt[0]) {
    nw[n].t = P.sizeTxt;
    nw[n].icon = NULL;
    nw[n].bold = 0;
    nw[n++].sep = 0;
  }
  if (n && (aud[0] || sub[0])) {
    nw[n].t = "|";
    nw[n].icon = NULL;
    nw[n].bold = 0;
    nw[n++].sep = 1;
  }
  if (aud[0]) {
    nw[n].t = aud;
    nw[n].icon = "p_spk";
    nw[n].bold = 0;
    nw[n++].sep = 0;
  }
  if (sub[0]) {
    nw[n].t = sub;
    nw[n].icon = "p_cc";
    nw[n].bold = 0;
    nw[n++].sep = 0;
  }
  double now = now_();
  for (int i = 0; i < n; i++) {
    int kept =
        i < P.nchip && P.chip[i].sep == nw[i].sep && P.chip[i].icon == nw[i].icon && !strcmp(P.chip[i].t, nw[i].t);
    int same = i < P.nchip && P.chip[i].sep == nw[i].sep && P.chip[i].icon == nw[i].icon && !nw[i].sep &&
               P.chip[i].at &&
               now - P.chip[i].at > P.chip[i].delay + .42; /* there and settled: only its words change */
    if (!kept && same) {
      int b = P.chip[i].bold;
      snprintf(P.chip[i].old, sizeof P.chip[i].old, "%s", P.chip[i].t);
      P.chip[i].oldW = text_width(P.chip[i].old, 24, b ? 800 : 600, b ? 0.5f : 0);
      P.chip[i].xAt = now;
      snprintf(P.chip[i].t, sizeof P.chip[i].t, "%s", nw[i].t);
    } else if (!kept) {
      snprintf(P.chip[i].t, sizeof P.chip[i].t, "%s", nw[i].t);
      P.chip[i].icon = nw[i].icon;
      P.chip[i].bold = nw[i].bold;
      P.chip[i].sep = nw[i].sep;
      P.chip[i].at = now;
      P.chip[i].delay = chip_delay(i);
      P.chip[i].xAt = 0;
    }
  }
  P.nchip = n;
  if (first)
    chips_in();
}
/* names and stories of the episodes in the app's language (TMDB), once they are known */
static void loc_apply(void) {
  if (P.locDone || P.isTrailer || strcmp(P.type, "series"))
    return;
  int st = tmdb_state(P.type, P.id, 0);
  if (st == TMDB_PENDING)
    return;
  P.locDone = 1;
  if (st != TMDB_READY)
    return;
  const TmdbLoc *L = tmdb_loc(P.type, P.id, 0);
  if (!L)
    return;
  const char *nm, *ov;
  if (P.season > 0 && P.episode > 0 && tmdb_episode(L, P.season, P.episode, &nm, &ov) && *nm)
    snprintf(P.epTitle, sizeof P.epTitle, "%s", nm);
  if (P.next.has && !mix.queue.count) {
    int s = 0, e = 0;
    const char *c = strrchr(P.next.vid, ':');
    if (c && c > P.next.vid) {
      const char *q = c - 1;
      while (q > P.next.vid && *q != ':')
        q--;
      s = atoi(q + 1);
      e = atoi(c + 1);
    }
    if (tmdb_episode(L, s, e, &nm, &ov)) {
      if (*nm)
        snprintf(P.next.title, sizeof P.next.title, "%s", nm);
      if (*ov)
        snprintf(P.next.ov, sizeof P.next.ov, "%s", ov);
    }
  }
}
/* a picture that stopped while the TV still says "playing": the time runs on between the TV's reports, so a frozen
   playhead shows as the time pulled back by each report (or, where it is not run on, as a time that does not move) */
static int stalled(VidState vs) {
  static double lastT = -1, backAt, sameSince;
  double t = video_time(), n = now_();
  if (vs != VID_PLAYING || P.seekT >= 0) {
    lastT = -1;
    backAt = 0;
    sameSince = 0;
    return 0;
  }
  if (lastT >= 0) {
    if (t < lastT - 0.25 && t > lastT - 5)
      backAt = n; /* (a bigger jump is a seek) */
    if (fabs(t - lastT) < 0.001) {
      if (!sameSince)
        sameSince = n;
    } else
      sameSince = 0;
  }
  lastT = t;
  return (backAt && n - backAt < 0.9) || (sameSince && n - sameSince > 0.5);
}
/* the viewer notice, asked as the picture comes (a trailer has none): IMDb's Parents Guide votes read as an age
   (any severe 16+, three severe 18+, moderate 13+, mild only 7+) and the reasons with how much; when the guide has
   nothing (or cannot be reached), the official rating's age alone (TMDB). Nothing usable within 5 s: no notice. */
static void pg_decide(void) {
  if (P.pg.at || !P.pg.asked || now_() - P.pg.askAt > 5)
    return; /* (shown once; never late) */
  if (P.pg.guideIn && P.pg.g.n) {
    int sev = 0, mod = 0;
    for (int i = 0; i < P.pg.g.n; i++) {
      sev += P.pg.g.lvl[i] == PG_SEVERE;
      mod += P.pg.g.lvl[i] == PG_MODERATE;
    }
    P.pg.age = sev >= 3 ? 18 : sev ? 16 : mod ? 13 : 7;
    P.pg.at = now_();
    return;
  }
  if (P.pg.guideIn && P.pg.certIn && P.pg.certAge >= 0) {
    P.pg.age = P.pg.certAge;
    P.pg.at = now_();
  } /* (the age alone, no reasons) */
}
static void on_pg(const ParGuide *g, void *ud) {
  if (!P.open || P.closing || (unsigned)(uintptr_t)ud != P.pg.sess)
    return;
  if (g)
    P.pg.g = *g;
  P.pg.guideIn = 1;
  fprintf(stderr, "[notice] guide: %d reasons\n", g ? g->n : -1);
  pg_decide();
}
static void on_age(const Rating *r, void *ud) {
  if (!P.open || P.closing || (unsigned)(uintptr_t)ud != P.pg.sess)
    return;
  P.pg.certAge = rating_age(r);
  P.pg.certIn = 1;
  fprintf(stderr, "[notice] rating \"%s\" -> age %d\n", r ? r->rating : "", P.pg.certAge);
  pg_decide();
}
static void pg_ask(void) {
  if (P.pg.asked || live_channel() || P.isTrailer || strncmp(P.id, "tt", 2))
    return;
  P.pg.asked = 1;
  P.pg.askAt = now_();
  parental_get(P.id, on_pg, (void *)(uintptr_t)P.pg.sess);
  rating_get(P.type, P.id, on_age, (void *)(uintptr_t)P.pg.sess);
}
/* the page's classes, as targets: each motion goes there with the duration, curve and delay the page gives that state
 */
static void css(void) {
  int tr = P.mode == 2 && P.tray.kind > 0, ss = P.ssOn, osd = P.osd && !ss, pz = P.pausedShown && osd,
      skm = P.skm && !osd;
  if (osd && !tr) {
    mo_to(&P.ttlA, 1, .42f, C_OUT, 0);
    mo_to(&P.ttlX, 0, .42f, C_OUT, 0);
    mo_to(&P.ttlY, 0, .42f, C_OUT, 0);
  } else if (osd) {
    mo_to(&P.ttlA, 0, .42f, C_OUT, 0);
    mo_to(&P.ttlX, 0, .42f, C_OUT, 0);
    mo_to(&P.ttlY, 10, .42f, C_OUT, 0);
  } /* a tray takes its place: it sinks a little */
  else {
    mo_to(&P.ttlA, 0, .2f, C_EASE, 0);
    mo_to(&P.ttlX, -30, .2f, C_EASE, 0);
    mo_to(&P.ttlY, 0, .2f, C_EASE, 0);
  }
  if (osd) {
    mo_to(&P.barA, tr ? 0 : 1, .36f, C_EASE, .06f);
    mo_to(&P.barY, tr ? 10 : 0, .36f, C_OUT, .06f);
    mo_to(&P.btnA, 1, .36f, C_EASE, .12f);
    mo_to(&P.btnY, 0, .36f, C_OUT, .12f);
  } else {
    mo_to(&P.barA, skm ? 1 : 0, .2f, C_EASE, 0);
    mo_to(&P.barY, skm ? 0 : 18, .2f, C_EASE, 0);
    mo_to(&P.btnA, 0, .2f, C_EASE, 0);
    mo_to(&P.btnY, 24, .2f, C_EASE, 0);
  }
  if (ss)
    mo_to(&P.topR, 0, 1, C_EASE, 0);
  else {
    mo_to(&P.topR, osd ? 1 : 0, .3f, C_EASE, 0);
    mo_to(&P.topY, osd ? 0 : -12, .3f, C_EASE, 0);
  }
  if (ss) {
    mo_to(&P.dim, 0, 1, C_EASE, 0);
    mo_to(&P.dimT, 0, 1, C_EASE, 0);
  } else {
    mo_to(&P.dim, osd || pz ? 1 : skm ? .85f : 0, .3f, C_EASE, 0);
    mo_to(&P.dimT, osd || pz ? 1 : 0, .3f, C_EASE, 0);
  }
  if (form_touch()) {
    int up = osd && !tr && P.mode != 4 && !P.locked; /* a phone's controls: one fade, 0.2 s */
    mo_to(&P.phA, up ? 1 : 0, .2f, C_EASE, 0);
    mo_to(&P.phS, P.scrub ? 0 : 1, .12f, C_EASE, 0);
    mo_to(&P.phC, P.locked && now_() < P.chipUntil ? 1 : 0, .2f, C_EASE, 0);
    mo_to(&P.phM, P.menu && up ? 1 : 0, .15f, C_EASE, 0);
  }
  mo_to(&P.vig, pz ? 1 : 0, .9f, C_EASE, 0);
  mo_to(&P.pzA, pz ? 1 : 0, .3f, C_EASE, 0);
  if (!P.closing && !ss && (!P.live || P.artA.v > 0.02f)) {
    mo_set(&P.dim, 0);
    mo_set(&P.dimT, 0);
    mo_set(&P.vig, 0);
  } /* the title's art fades straight into the picture: the shades come after it */
  if (P.closing)
    mo_to(&P.artA, 1, .2f, C_EASE, 0);
  else if (ss)
    mo_to(&P.artA, 1, 1.4f, C_EASE, 0);
  else
    mo_to(&P.artA, P.live ? 0 : 1, .45f, C_EASE, 0);
  if (P.exitFade)
    mo_to(&P.in, 0, .35f, C_EASE, 0);
  else
    mo_to(&P.in, 1, .22f, C_EASE, 0);
  mo_to(&P.lnA, (P.live || P.lv.state == LV_HELD) && !P.closing ? 0 : 1, .16f, C_EASE,
        0); /* the line runs until the picture runs, then goes with the art */
  /* the spinner: loading, a seek on its way, or a picture that stopped moving; it comes after 0.3 s (a quick seek shows
     none) and goes as soon as the time moves again */
  VidState vs = video_state();
  int wait = P.live && !paused() &&
             (P.lv.state == LV_WAIT || vs == VID_BUFFERING || vs == VID_LOADING || video_settling() || stalled(vs));
  if (wait)
    mo_to(&P.bufA, 1, .2f, C_EASE, .3f);
  else
    mo_to(&P.bufA, 0, .2f, C_EASE, 0);
  mo_to(&P.skA, P.skOn ? 1 : 0, .16f, C_EASE, 0);
  mo_to(&P.skS, P.skOn ? 1 : 0, .2f, C_SEEK, 0);
  mo_to(&P.knA, (P.mode == 1 && P.row == 1) || P.skOn ? 1 : 0, .15f, C_EASE, 0);

  mo_to(&P.prA, P.prompt.k ? 1 : 0, .3f, C_EASE, 0);
  mo_to(&P.prY, P.prompt.k ? 0 : 20, .3f, C_OUT, 0);
  mo_to(&P.prB, P.osd ? (form_touch() ? 200 : 440) : 104, .3f, C_EASE, 0);
  mo_to(&P.subB,
        tr      ? SB_H * 0.62f
        : P.osd ? fmaxf(form_touch() ? 230 : 420, sub_rest())
        : P.skm ? fmaxf(276, sub_rest()) /* (clear of the bar and the bubble on it) */
                : sub_rest(),
        .3f, C_EASE, 0); /* (above the controls, never lower than where the viewer put them) */
  mo_to(&P.hvA, P.hvOn ? 1 : 0, .15f, C_EASE, 0);
  mo_to(&P.ccS, strcmp(P.curSub, "off") ? 0 : 1, .26f, C_OUT, 0);
  mo_to(&P.p2pA, P.isP2p && P.p2pLine[0] && osd ? 1 : 0, .3f, C_EASE, 0);
  {
    int on =
        P.pg.at > 0 && now_() - P.pg.at < 6.0; /* 6 s from when it comes, controls or not, then it fades; once only */
    mo_to(&P.pgA, on ? 1 : 0, on ? .5f : .55f, C_EASE, 0);
    mo_to(&P.pgY, on ? 0 : -14, on ? .6f : .55f, C_OUT, 0);
  }
  if (P.tray.kind > 0) {
    mo_to(&P.tray.open, 1, .38f, C_TRIN, 0);
    mo_to(&P.tray.openA, 1, .18f, C_EASE, 0);
  } else {
    mo_to(&P.tray.open, .12f, .26f, C_TROUT, 0);
    mo_to(&P.tray.openA, 0, .2f, C_EASE, .04f);
  }
}
static void foc_update(void) {
  int fi = P.bIdx;
  if (P.mode == 2 && P.tray.kind) {
    int ak = P.tray.kind < 0 ? -P.tray.kind : P.tray.kind;
    int b = btn_index(ak == 1 || ak == 5 ? "eps" : ak == 2 ? "src" : ak == 3 ? "aud" : ak == 6 ? "party" : ak >= 7 ? "tools" : "subs");
    if (b >= 0)
      fi = b;
  }
  if (fi >= P.nbtn)
    fi = P.nbtn - 1;
  if (fi < 0)
    return;
  /* the focused button opens into a pill with its name: the others slide aside, the pill and the name follow (0.32 s)
   */
  int show = P.live && ((P.mode == 1 && P.row == 0) || P.mode == 2);
  float lw = show && P.btns[fi].lb[0] ? P.btns[fi].lw : 0; /* (the Mac has no pill opening: lw is 0 there) */
  for (int k = 0; k < P.nbtn; k++) {
    float dx = 0;
    if (fi < P.nL && k < P.nL && k > fi)
      dx = lw;
    if (fi >= P.nL && k >= P.nL && k <= fi)
      dx = -lw;
    mo_to(&P.btns[k].dx, dx, .32f, C_OUT, 0);
  }
  float x = P.btns[fi].x0 + (fi >= P.nL ? -lw : 0), y = P.btns[fi].y, sz = P.btns[fi].w / 76;
  float fd = P.focSeen && fabsf(x - P.focX.to) > 260
                 ? .42f
                 : .32f; /* across the gap between the two groups: the same glide, a little longer (never a jump) */
  if (!P.focSeen) {
    mo_set(&P.focX, x);
    mo_set(&P.focY, y);
    mo_set(&P.focW, (76 + lw) * sz);
    mo_set(&P.focH, 76 * sz);
  } else {
    mo_to(&P.focX, x, fd, C_OUT, 0);
    mo_to(&P.focY, y, fd, C_OUT, 0);
    mo_to(&P.focW, (76 + lw) * sz, fd, C_OUT, 0);
    mo_to(&P.focH, 76 * sz, fd, C_OUT, 0);
  }
  P.focSeen = 1;
  mo_to(&P.focA, show ? 1 : 0, .18f, C_EASE, 0);
  if (strcmp(P.tip, P.btns[fi].lb)) {
    snprintf(P.tip, sizeof P.tip, "%s", P.btns[fi].lb);
    P.tipAt = now_();
  } /* a new name: its entrance again */
  mo_to(&P.tipA, lw > 0 || (MAC_UI && show && P.mode != 2 && P.btns[fi].lb[0]) ? 1 : 0, .14f, C_EASE, 0);
}
static void vol_tick(void);
static void vol_draw(void);
#if SB_SEEK_PREVIEW
/* A preview follows the viewer's target. It never moves the playhead or changes the seek timer. */
static double preview_time(void) {
  if ((P.seekT < 0 && (!P.hvOn || !P.osd)) || !P.open || !P.started || !P.live || P.closing || P.failed ||
      P.ssOn || P.mode > 1 || P.isTrailer || P.isHls || P.isP2p || P.dts.conv || P.altTried || !strcmp(P.type, "tv") ||
      strcmp(store_get("seekPreviews", "false"), "true") || sb_playback_p2p(&P.st) || strcasestr(P.url, ".m3u8") ||
      strcasestr(P.url, ".mpd") || form_touch())
    return -1;
  VidState state = video_state();
  if (state != VID_PLAYING && state != VID_PAUSED)
    return -1;
  return P.seekT >= 0 ? P.seekT : P.hvP * dur();
}
static void preview_draw(float x, float bottom) {
  double t = preview_time();
  if (t < 0)
    return;
  unsigned tex = seek_preview(P.url, t);
  if (!tex)
    return;
  float w = fminf(224, fminf(SB_W - 24, (bottom - 12) * 16 / 9)), h = w * 9 / 16;
  if (w < 48)
    return;
  x = fmaxf(12, fminf(x - w / 2, SB_W - 12 - w));
  gfx_rrect(x - 2, bottom - h - 2, w + 4, h + 4, 10, RGBA(12, 12, 18, 230u));
  gfx_image(tex, x, bottom - h, w, h, 8, WHITE_A(255u), 0, 0, 1, 1);
}
#endif
#if SB_WEBOS || SB_PREVIEW
static const char *playback_route(void) {
#if SB_WEBOS && SB_STARFISH
  if (video_starfish_active())
    return "Starfish";
#endif
  if (P.dts.conv == 2)
    return P.dts.indexed ? dv_route_label(P.dts.fmp4) : "Continuous proxy";
  if (P.isP2p)
    return "P2P";
  if (P.diagHeaderProxy && !P.altTried)
    return "Direct through header proxy";
  return P.isHls ? "Direct HLS" : "Direct";
}
static void converter_readout(const HlsConvStats *s, char out[120]) {
  char rate[32] = "measuring", estimate[64] = "";
  out[0] = 0;
  if (!(s->netMbps > 0) && !(s->needMbps > 0))
    return;
  if (s->netMbps > 0)
    snprintf(rate, sizeof rate, "%.1f Mb/s", s->netMbps);
  if (s->needMbps > 0)
    snprintf(estimate, sizeof estimate, " · need ~%.1f Mb/s · %.1fs ahead", s->needMbps, s->aheadSec);
  snprintf(out, 120, "converter input  %s%s", rate, estimate);
}
static void playback_sample(VidState vs) {
  if (!P.started || P.failed || P.isTrailer)
    return;
  double now = now_();
  PlayMetrics *m = &P.metrics;
  int ready = P.live && P.didResume && P.loadAt <= 0 && P.seekT < 0 && P.dts.conv != 1 && !video_pause_intent();
  unsigned stalls = m->stalls;
  int settling = video_settling();
  double gap = pm_tick_gap(m, now, vs, ready, settling);
  if (gap > 0)
    fprintf(stderr, "[playback] source=%u appTickGap=%.0fms position=%.1f\n", loadGen, gap * 1000, video_time());
  int result = pm_tick(m, now, vs, ready, settling, m->pending ? video_reported_time() : -1);
  if (result > 0)
    fprintf(stderr, "[playback] source=%u seek=%u clockConfirmed=%.0fms\n", loadGen, m->seeks, m->lastSeekMs);
  else if (result < 0)
    fprintf(stderr, "[playback] source=%u seek=%u clockUnconfirmed=10s\n", loadGen, m->seeks);
  if (!P.live || (vs != VID_PLAYING && vs != VID_PAUSED && vs != VID_BUFFERING))
    return;
  unsigned rev = 0;
  const char *output = "unreported";
#if SB_WEBOS
  const SoundPath *path = best_sound_path();
  rev = path->revision;
  output = sound_reported_output(path);
#endif
  if (now < P.metricsNext && rev == P.metricsRevision && m->stalls == stalls)
    return;
  P.metricsRevision = rev;
  P.metricsNext = now + 45;
  VidTrack a = audio_playing_report();
  char hdr[32] = "", ahead[24] = "n/a";
  video_hdr(hdr, sizeof hdr);
  const char *range = dv_range_label(hdr);
  double pos = video_time(), end = video_buffered_end();
  if (end > 0 && pos >= 0 && end >= pos)
    snprintf(ahead, sizeof ahead, "%.1fs", end - pos);
  char input[120] = "";
  if (P.dts.conv == 2) {
    HlsConvStats stats = hls_conv_stats();
    converter_readout(&stats, input);
  }
  fprintf(stderr,
          "[playback] source=%u %s route=%s picture=%dx%d fps=%.3f range=%s output=%s revision=%u "
          "audio=%s channels=%d immersive=%s ahead=%s stalls=%u stallTime=%.2fs seeks=%u%s%s\n",
          loadGen, vs == VID_PAUSED ? "paused" : vs == VID_BUFFERING ? "buffering" : "playing",
          playback_route(), video_width(), video_height(), video_fps(), *range ? range : "unreported", output, rev,
          audio_codec_label(a.codec), a.channels, audio_immersive_label(a.immersive), ahead, m->stalls,
          m->stalledSec, m->seeks, *input ? " " : "", input);
}
#endif
void player_tick(float dt) {
  if (mix.queue.count && mix.scope != store_scope_serial()) {
    player_profile_locked();
    return;
  }
  if (mix.queue.count && !P.closing && mix.party != partyapp_active()) {
    mix.party = partyapp_active();
    mix_fill_next();
    if (P.prompt.k == 3)
      dismiss_prompt();
    build_btns();
  }
  static unsigned lastParty;
  if (P.open && P.mode == 2 && P.tray.kind == 6) {
    unsigned serial = partyapp_serial();
    if (lastParty != serial)
      render_tray(0);
    lastParty = serial;
  }
#if SB_SEEK_PREVIEW
  if (preview_time() < 0)
    seek_preview_clear();
#endif
  if (P.altAudioP2p && sb_debrid_only()) {
    P.altAudioP2p = 0;
    tizen_audio_source_stop();
  }
  if (P.open && tizen_audio_source_failed()) {
    toast(T("Alternate audio failed. Original audio restored"), 3500, NULL);
    refresh_tray(3);
  }
  {
    static float lw, lh;
    if (P.open && (SB_W != lw || SB_H != lh)) {
      lw = SB_W;
      lh = SB_H;
      build_btns();
      if (form_touch())
        player_touch_cancel();
    }
  } /* the canvas changed (a phone turning for the film): the buttons placed again */
  hand_tick(dt);
  subs_pump(); /* subtitle files and lists, fetched on their own threads */
  if (!P.open)
    return;
  if (!P.failed && !P.closing && stop_blocked_playback(P.altTried ? P.alt : P.url))
    return;
  video_pump();
#if SB_WEBOS && SB_STARFISH
  double fallbackAt;
  if (video_starfish_take_fallback(&fallbackAt) && P.started && !P.failed && !P.closing)
    native_after_starfish(fallbackAt);
#endif
#if SB_WEBOS
  unsigned revision = best_sound_path()->revision;
  int changed = P.soundRevision != revision;
  if (changed) {
    P.soundRevision = revision;
    audio_clear_status();
    if (P.prompt.k == PR_DV_ATMOS) {
      dismiss_prompt();
      P.dismissed[PR_DV_ATMOS] = 0;
    }
  }
  if (P.tray.kind == 3 && (changed || P.restartOffered != audio_restart_available()))
    refresh_tray(3);
#endif
  r81_watch(); /* (#81: a reload the pump just sent restarts the converted stream's wait for a picture) */
  sync_tick();
  css();
  if (P.failed && !P.closing && P.autoNextAt && now_() >= P.autoNextAt) {
    try_next(); /* an auto-picked stream that failed: the next one, nobody pressing OK */
    return;
  }
  vol_tick();
  Mo *mo[] = { &P.pgA,        &P.pgY,        &P.in,         &P.artA,      &P.ttlA,       &P.ttlX,      &P.ttlY,
               &P.barA,       &P.barY,       &P.btnA,       &P.btnY,      &P.topR,       &P.topY,      &P.dim,
               &P.dimT,       &P.vig,        &P.pzA,        &P.bufA,      &P.lnA,        &P.skA,       &P.skS,
               &P.knA,        &P.prA,        &P.prY,        &P.prB,       &P.subB,       &P.ccS,       &P.dlyA,
               &P.dlyR,       &P.p2pA,       &P.focX,       &P.focY,      &P.focW,       &P.focH,      &P.focA,
               &P.tipA,       &P.hvA,        &P.volA,       &P.tray.open, &P.tray.openA, &P.tray.rowX, &P.tray.tabsX,
               &P.tray.ringX, &P.tray.ringY, &P.tray.ringA, &RL.t,        &P.phA,        &P.phS,       &P.phC,
               &P.phM };
  if (P.skA.v <= 0.001f && !P.skOn)
    RL.key[0] = 0; /* the pill gone: its next time shows at once */
  for (size_t i = 0; i < sizeof mo / sizeof *mo; i++)
    mo_tick(mo[i], dt);
  for (int i = 0; i < 4; i++) {
    mo_tick(&P.tray.colY[i], dt);
    mo_tick(&P.tray.plY[i], dt);
    mo_tick(&P.tray.plA[i], dt);
  }
  for (int i = 0; i < P.nbtn; i++) {
    mo_tick(&P.btns[i].dx, dt);
    P.btns[i].x = P.btns[i].x0 + P.btns[i].dx.v;
  }
  nudge_tick(&P.nudge, dt);
  if (form_touch())
    ph_gest_tick(dt);
  if (P.tray.kind < 0 && !P.tray.openA.on && P.tray.openA.v <= 0.001f) {
    P.tray.kind = 0;
    cols_clear();
    srcs_free();
  } /* put away: its lists go too */
  mo_tick(&SR.y, dt);
  mo_tick(&SR.plY, dt);
  mo_tick(&SR.plH, dt);
  mo_tick(&SR.plA, dt);
  tm_tick(dt);
  tray_swap_step();
  src_tick(dt);
  if (!P.prompt.k && P.prA.v <= 0.001f)
    P.shown.k = 0;
  close_step();
  if (!P.open || P.closing || P.dts.suspended)
    return;
  if (P.resolving) {
    const char *st = p2p_status();
    if (strcmp(st, status))
      set_status(st);
    return;
  } /* the art: nothing for a few seconds, then why it is slow ("Finding peers…", "Getting the file list…") */
  VidState vs = play_state();
#if SB_WEBOS || SB_PREVIEW
  playback_sample(vs);
#endif
#if SB_WEBOS
  if (native_restart_timed_out(vs)) {
    P.reopeningNative = 0;
    P.diagError = DIAG_ERROR_TIMEOUT;
    fail(T("Couldn’t restart playback here"));
    return;
  }
#endif
  if (P.started && !P.failed && !P.pictured && video_live()) {
    P.pictured = 1;
    autoFromStart = 0; /* (it began from the start: a later retry resumes from where it got to) */
    if (!P.isTrailer && !live_channel() && strcmp(P.type, "other"))
      sb_remember_stream(P.id, P.vid, &P.st); /* only a stream that played is Resume's (the P2P one itself, resolved
                                                 again next time) */
  }
  if (live_tick(video_state()))
    return;
  if (P.started && now_() - P.posTick >= 1.0) {
    P.posTick = now_();
    double t = video_time(), b = video_buffered_end();
    if (!resume_pending() && video_live() && !video_settling() && isfinite(t) && t >= 0)
      P.lastPos = t;
    if (mkv)
      mkv_set_pos(mkv, t, b > t ? b - t : -1);
    size_from_reader();
    dts_tick();
#if SB_WEBOS
    dd_compat_tick();
    if (!P.probeDD && dv81_ready() && !audio_convert(P.probe81 - 1, 1, 8, "HDR10 base picture")) {
      hls_conv_stop();
      P.probe81 = 0;
    }
#endif
    dv_report_tick();
    vs = play_state();
    if (!P.isTrailer && (!P.embKnown || !P.mkvTracksOk || mkv_state(mkv) == MKV_FALLBACK))
      load_emb_tracks(); /* until the file's list settles (the TV's own list may come late) */
    if (P.isP2p) {
      int seeking = P.seekT >= 0 || video_settling();
      double ahead = -1;
#if !SB_TPK
      /* The buffered end may be stale during seeks. Tizen reports only whole percentages. */
      if (!seeking && isfinite(t) && isfinite(b) && t >= 0 && b >= t)
        ahead = b - t;
#endif
      p2p_pace(vs == VID_PLAYING, vs == VID_BUFFERING || vs == VID_LOADING || seeking, dur(), ahead);
      char ln[160];
      int has = p2p_peer_line(ln, sizeof ln);
      snprintf(P.p2pLine, sizeof P.p2pLine, "%s", has ? ln : "");
      int waiting = (vs == VID_BUFFERING || vs == VID_LOADING) && !paused();
      const char *why = p2p_wait_reason(waiting); /* one short reason under the ring once the wait is long */
      if (waiting && P.live && !strcmp(why, T("Waiting for the next pieces…")))
        why = ""; /* mid-film the spinner says it alone */
      if (waiting && !P.failed) {
        if (strcmp(why, status))
          set_status(why);
      } else if (vs == VID_PLAYING && status[0] && !P.failed)
        set_status("");
    }
  }
  if (P.chapWant && P.sk.chapWait) {
    MkvChapter mc[64];
    int n = mkv ? mkv_chapters(mkv, mc, 64) : 0; /* the file's chapters, once its head is read */
    if (n >= 0) {
      P.chapWant = 0;
      PlayerChapter pc[64];
      for (int i = 0; i < n; i++) {
        snprintf(pc[i].name, sizeof pc[i].name, "%s", mc[i].name);
        pc[i].s = mc[i].s;
        pc[i].e = mc[i].e < 0 ? dur() : mc[i].e;
      }
      player_chapters(P.url, pc, n);
    }
  }
  if (P.dts.conv == 2 && !P.dts.played && video_live())
    audio_picture_started();
  if (P.dts.conv == 2 && !video_live() && video_pause_intent())
    P.dts.convT0 = now_(); /* a paused reload may not produce a frame until Play */
  if (P.dts.conv == 2 && !P.failed &&
      (vs == VID_ERROR || video_audio_unsupported() ||
       (!video_live() && !(P.r81.on && video_pause_intent()) && now_() - P.dts.convT0 > (P.dts.forced ? 15 : 25)))) {
    dts_conv_failed(vs == VID_ERROR             ? video_error()
                    : video_audio_unsupported() ? "audio refused"
                    : P.dts.forced              ? "no picture after 15 s"
                                                : "no picture after 25 s",
                    vs == VID_ERROR);
    return;
  }
  int nativeTrack = dts_stall_tick(vs);
  if (nativeTrack >= 0) {
    fprintf(stderr, "[dts] %d stalls, %.1f s buffering: original stream at %.1f s, track %d\n",
            P.dts.sw.nStalls, P.dts.sw.bufS, P.lastPos, nativeTrack);
    toast(T("This film stalled when converted: playing the original stream"), 6000, NULL);
    audio_restore_native(nativeTrack, P.lastPos);
    return;
  }
  /* While a conversion is waiting for the converter to open the file, its answer is read every frame: the converted
   * stream then loads at once, not up to a second later with the 1 Hz tick above (hls_conv_poll is one short lock). The
   * same for the moment the file's track list is read (looked for in the first 30 s only, and only on builds with the
   * converter): which sound needs converting is decided then. All the rest of dts_tick stays at 1 Hz. */
  if (SB_HAS_DTS && P.started && !P.failed && !P.isTrailer) {
    if (P.dts.conv == 1)
      dts_conv_tick();
    else if (!P.dts.conv && !P.audioFileListed && mkv && now_() - P.openedAt < 30 && mkv_listed(mkv))
      dts_tick();
  }
  if (P.dts.deferUntil)
    dts_defer_tick();
  vs = play_state(); /* (one snapshot for #81 and the error handling below) */
  if (P.dts.rescue && P.dts.conv == 2 && !P.failed) {
    unsigned gen;
    if (vs == VID_ERROR || (video_take_load_error(&gen, NULL, 0) && gen == video_load_generation()) ||
        (vs == VID_ENDED && !P.dts.played)) {
      dts_conv_failed("compatibility stream failed", vs == VID_ERROR);
      return;
    }
  }
  if (r81_tick(vs))
    return;
  if (vs == VID_ERROR && P.dts.nativeOrd)
    P.dts.nativeOrd = 0; /* the original stream failed: its error is handled as any stream's, below */
  if (vs == VID_ERROR && !P.failed && P.started && P.isP2p && !P.p2pRetried &&
      p2p_moved_recently()) { /* the P2P stream's storage moved (a USB drive pulled out): the same stream once more,
                                 same moment */
    P.p2pRetried = 1;
#if SB_WEBOS || SB_PREVIEW
    P.diagFallback = "Retry after P2P storage moved";
    diag_remember_native_error();
#endif
    P.startAt = P.loadAt > 0 ? P.loadAt : P.lastPos > 0 ? P.lastPos : 0;
    P.didResume = 0;
    P.loadAt = 0;
    P.live = 0;
    fprintf(stderr, "[player] stream error after the P2P stream storage moved: again at %.0f s\n", P.startAt);
    pl_load(P.url);
    vs = video_state();
  }
#if SB_WEBOS
  if (P.nlGaveUp && (P.pictured || video_live() || video_load_generation() != P.nl.gen)) {
    /* a given-up load whose picture came while the server was asked, or that the TV loaded afresh: no failure, and its
       question is dropped before any error below could read it (a new load is watched again from the start) */
    if (P.sizeReq)
      net_cancel(P.sizeReq);
    P.sizeReq = P.sizeTok = 0;
    P.sizeAns = 0;
    P.errAt = 0;
    P.nlGaveUp = 0;
  }
#endif
  if ((vs == VID_ERROR || P.r81.release) && !P.failed && P.started) {
    if (P.alt[0] && !P.altTried && sb_playback_allows_url(P.alt)) {
      P.altTried = 1;
#if SB_WEBOS || SB_PREVIEW
      P.diagFallback = "Alternative source";
      diag_remember_native_error();
#endif
      P.r81.release = 0;
      fprintf(stderr, "[player] error, the fallback URL\n");
      /* the place asked and not yet reached, else the last one reached */
      double at = P.loadAt > 0 ? P.loadAt : P.lastPos;
      P.loadAt = 0;
      if (at > 0) { /* the other URL begins there: try_resume jumps at its first picture, as for any reload */
        P.startAt = at;
        P.didResume = 0;
        P.live = 0;
        P.liveT0 = 0;
      } else
        resumeMsg[0] = 0;
      pl_load(P.alt);
    } else if (vs == VID_ERROR && !P.r81.release && own_connection_retry(video_error())) {
      P.errAt = 0; /* (the TV's player gave an error before any picture: the app's own connection is tried) */
    } else {
      if (!P.errAt) {
        P.errAt = now_();
        ask_status();
      } else
        status_wait();
      if (!P.sizeTok || P.sizeAns) {
        if (startup_rescue())
          return;
        fail(fail_reason());
      }
    }
  } /* the first URL failed: the same file the other way; the reason waits for the server's answer (4 s at most) */
  /* it ended with nothing shown, and no error will come: past its end, else a stream like any other that failed */
  if (vs == VID_ENDED && P.started && !P.failed && !P.pictured && !P.live && !video_live() && !P.dts.conv && !P.r81.on &&
      !resume_past_end()) {
    fail(T("The connection to the stream dropped"));
    return;
  }
#if SB_WEBOS
  /* a load that never ends: no error and no picture from the TV's player. The server is asked as for an error, and
     the stream ends (with the next one tried by itself when the app chose it) rather than the ring turning for ever */
  if (!P.failed && P.started && !P.pictured && vs != VID_ERROR && !P.r81.release &&
      (P.nlGaveUp || native_load_watch(vs))) {
    if (!P.errAt) {
      P.errAt = now_();
      ask_status();
    } else
      status_wait();
    if ((!P.sizeTok || P.sizeAns) && !video_live()) /* (the picture, last looked at just before the stream ends) */
      fail(fail_reason());
  }
#endif
  /* Episode groups may arrive after the original metadata. A late answer must
     also be able to remove Next when this episode ends the chosen order. */
  if (P.trackOrderUpdates && P.videos && !mix.queue.count && !shuffleIds && !P.closing &&
      P.orderRev != tmdb_episode_orders_revision()) {
    char previous[sizeof P.next.vid];
    snprintf(previous, sizeof previous, "%s", P.next.vid);
    fill_from_meta();
    P.locDone = 0;
    if (strcmp(previous, P.next.vid)) {
      if (P.prompt.k == 3) {
        dismiss_prompt();
        P.dismissed[3] = 0;
      }
      build_btns();
    }
  }
  if (P.metaRetryAt && now_() >= P.metaRetryAt) {
    P.metaRetryAt = 0;
    if (!P.next.has || !P.videos)
      ask_meta();
  }
  if (P.extRetryAt && now_() >= P.extRetryAt) {
    P.extRetryAt = 0;
    load_ext_subs(P.extTry + 1);
  }
  if (P.adxRetryAt && now_() >= P.adxRetryAt) {
    P.adxRetryAt = 0;
    load_addon_subs(P.adxTry + 1);
  }
  if (P.embWaitAt && !P.embWaitOver && now_() >= P.embWaitAt) {
    P.embWaitOver = 1;
    auto_sub();
  }
  sub_check();
  if (dialogue_active())
    osk_tick(&DS.keyboard, dt);
  ass_sync();
  sk_tick();
  loc_apply();
  if (P.started && !P.ldd && dur() > 0)
    P.ldd = 1; /* the length is known: the loading line fades before the picture comes */
  /* the art stays until the picture really runs: the resume jump is made behind it, and it fades only once playing has
     been steady for a moment (never a frozen first frame, then a spinner) */
  if (P.liveT0 && !P.autoAudDone && now_() - P.liveT0 < 20) {
    static double audAt;
    if (now_() - audAt > 0.5) {
      audAt = now_();
      auto_audio();
    }
  } /* the TV can list its tracks after the picture starts */
  if (resume_verify()) {
    fail(T("This TV couldn’t play this video from the saved place"));
    return;
  }
  if (!P.live && !P.dts.nativeOrd && video_live()) {
    if (!P.liveT0) {
      P.liveT0 = now_();
      if (P.playRequested && !P.isTrailer) {
#if SB_WEBOS || SB_PREVIEW
        P.measuredPicture = 1;
        P.firstPictureMs = (P.liveT0 - P.playRequested) * 1000;
#endif
        fprintf(stderr, "[player] first picture %.0f ms (selection %.0f ms, load %.0f ms)\n",
                (P.liveT0 - P.playRequested) * 1000, (P.sourceReady - P.playRequested) * 1000,
                (P.liveT0 - P.sourceReady) * 1000);
        P.playRequested = 0;
      }
      P.steadyAt = 0;
      apply_aspect();
      auto_audio();
      load_emb_tracks();
    }
    try_resume();
    int steady = (video_state() == VID_PLAYING || paused()) && !video_settling();
    if (!steady)
      P.steadyAt = 0;
    else if (!P.steadyAt)
      P.steadyAt = now_();
    if ((P.steadyAt && now_() - P.steadyAt > 0.35) || now_() - P.liveT0 > 15) {
      P.live = 1;
      pg_ask();
      fprintf(stderr, "[player] picture running after %.1f s\n", now_() - P.liveT0);
      if (live_channel())
        board_channel_watched(P.id, P.name, P.logo, P.poster);
      say_resume();
    }
  }
  if (!video_live())
    P.liveT0 = 0;
  else if (P.live && P.liveT0) {
    try_resume(); /* (still waiting for the clip check: tried again) */
    say_resume();
  }
  if (P.live && !P.skipsAsked && dur() > 0)
    load_skips(); /* once the length is known: segments are checked against it */
  if (P.live) {
    if (!P.failed && !P.closing)
      player_tools_tick();
    int resized = P.layoutW != SB_W || P.layoutH != SB_H;
    if (resized)
      build_btns();
    if (resized || video_width() != P.lastVw || video_height() != P.lastVh)
      apply_aspect();
    if (P.aspRefreshAt && now_() >= P.aspRefreshAt) {
      P.aspRefreshAt = 0;
      if (paused())
        video_seek(video_time());
    }
    if (paused() && P.prompt.autoN) {
      P.prompt.autoN = 0;
      paint_prompt();
    } /* paused: no skipping by itself */
    /* the screensaver: paused and untouched for the time chosen in Settings, the controls fade away and the title's
     * cover takes the screen */
    if (P.ssOn && !paused())
      ss_exit();
    /* (the player has no screensaver of its own any more: the app's one comes over a paused film) */
    int pz = paused() && P.mode != 2;
    if (pz && !P.pausedShown) {
      if (!P.pausedAt)
        P.pausedAt = now_();
      if (now_() - P.pausedAt > 0.35) {
        P.pausedShown = 1;
        show_osd(1);
      }
    } else if (!pz) {
      P.pausedAt = 0;
      P.pausedShown = 0;
    }
    if (P.seekT >= 0 && now_() >= P.seekCommitAt)
      commit_seek();
    if (tlogCheckAt && now_() >= tlogCheckAt) {
      tlogCheckAt = 0;
      fprintf(stderr, "[touch] seek landed: at %.1f (asked %.1f, settling %d)\n", video_time(), tlogTarget,
              video_settling());
    }
    if (P.seekTxtUntil && now_() >= P.seekTxtUntil) {
      P.seekTxtUntil = 0;
      P.skOn = 0;
      P.skm = 0;
    }
    if (controls_expired(now_(), pz)) {
      hide_osd();
      if (SB_WEBOS)
        app_pointer_rest();
    }
    if (vs == VID_PLAYING && now_() - P.lastSave >= 10) {
      save_progress(0);
      if (dur() > 0 && video_time() / dur() > 0.95 && r81_place_sure())
        mark_watched();
    }
    if (vs == VID_ENDED && !P.ended && r81_place_sure()) { /* (#81: not the end of a stream a seek replaces) */
      P.ended = 1;
      if (short_clip()) {
        /* a stale link's notice clip, not the title: nothing is saved or marked and the next episode does not start;
         * the link is forgotten (Resume would play it again) and the title's page opens the sources of that episode or
         * film */
        toast(T("That link played only a short clip. Pick another source"), 6000, NULL);
        sb_forget_stream(P.id, P.vid);
        streams_invalidate_cache();
        snprintf(closeVid, sizeof closeVid, "%s", P.vid);
        close_player(1, 0);
        return;
      }
      if (short_clip_undecided()) {
        close_player(0, 0);
        return;
      }
      save_progress(1);
      mark_watched();
      if (P.sleep.minutes < 0 || sleep_expired(&P.sleep, now_())) {
        close_player(0, 0);
        return;
      }
      if (partyapp_guest() || (mix.queue.count && partyapp_active()))
        return; /* Keep the room open for its next media event. */
      if (!schedule_end_next(now_())) {
        if (mix.queue.count && !P.next.has)
          toast(T("TV Mix finished"), 2500, NULL);
        close_player(0, 0);
      }
    }
    if (P.endGoAt && (partyapp_guest() || vs != VID_ENDED || !r81_place_sure())) {
      P.endGoAt = 0;
      P.ended = 0;
    }
    if (P.endGoAt) {
      double now = now_();
      if (mix.queue.count && partyapp_active()) {
        P.endGoAt = 0;
        return;
      }
      if (P.sleep.minutes < 0 || sleep_expired(&P.sleep, now) || !next_autoplay_enabled()) {
        close_player(0, 0);
        return;
      }
      if (end_next_ready(now)) {
        P.endGoAt = 0;
        if (P.next.has || mix.queue.count)
          go_next();
        else
          close_player(0, 0);
        if (!P.open || P.closing)
          return;
      } else if (P.orderPending)
        return;
    }
    check_prompt();
    if (P.prompt.autoN && !r81_place_sure())
      P.prompt.t0 = now_(); /* (#81: a seek on its way: the countdown waits for the stream's clock) */
    if (P.prompt.autoN && P.prompt.k == 3 && (P.mode == 2 || P.mode == 4 || streams_over_video()))
      P.prompt.t0 = now_(); /* never from under a panel in use: the count starts again once it is closed */
    if (P.prompt.autoN && clip_suspect())
      P.prompt.autoN = 0; /* (a notice clip is not skipped through, and no credits start the next episode) */
    if (P.prompt.autoN && (P.prompt.k == 1 || P.prompt.k == 2) && now_() - P.prompt.t0 >= P.prompt.adur && !paused())
      prompt_go(0);
    else if (P.prompt.autoN && P.prompt.k == 3 && !paused() && !partyapp_guest() && now_() - P.prompt.t0 >= 10) {
      P.prompt.autoN = 0;
      next_auto();
    }
    if (!P.live)
      return; /* a new episode is being found */
    const char *r = res_of_video(video_width(), video_height());
    if (*r && !P.isTrailer)
      P.res = r;
    info_update();
  }
  foc_update();
}

/* ---- drawing ---- */
/* the drawing's words measured, upper-cased or wrapped once per text (and language), not every frame */
typedef struct {
  char s[640];
  int px, wt, n, lines;
  float tr, w, mw;
  unsigned lg;
} TMemo;
static int tm_same(TMemo *m, const char *s, int px, int wt, float tr) {
  if (m->px == px && m->wt == wt && m->tr == tr && !strcmp(m->s, s))
    return 1;
  snprintf(m->s, sizeof m->s, "%s", s);
  m->px = px;
  m->wt = wt;
  m->tr = tr;
  return 0;
}
static float tm_width(TMemo *m, const char *s, int px, int wt, float tr) {
  if (!tm_same(m, s, px, wt, tr) || m->n != -1) {
    m->n = -1;
    m->w = text_width(s, px, wt, tr);
  }
  return m->w;
}
static int tm_wrap(TMemo *m, const char *s, float maxW, int lines, int px, int wt, float tr) {
  if (!tm_same(m, s, px, wt, tr) || m->mw != maxW || m->lines != lines) {
    m->mw = maxW;
    m->lines = lines;
    m->n = text_wrap_count(s, maxW, lines, px, wt, tr);
  }
  return m->n;
}
typedef struct {
  char src[200], up[200];
  unsigned lg;
} UMemo;
static const char *um_upper(UMemo *m, const char *s) {
  if (m->lg != i18n_gen() || strcmp(m->src, s)) {
    m->lg = i18n_gen();
    snprintf(m->src, sizeof m->src, "%s", s);
    snprintf(m->up, sizeof m->up, "%s", s);
    text_upper(m->up, sizeof m->up);
  }
  return m->up;
}
/* where the last frame put what the pointer can click (the tray's tabs, cards and columns, the prompt) */
static struct {
  int tray;
  float x, y, w, h;
  int ntab;
  float tabX[40], tabW[40], tabY, tabH;
  int nrow;
  float rowX[MAXROW], rowW[MAXROW], rowY, rowH;
  float colX[4], colW, colTop, colBot;
  int nit[4];
  float itY[4][300], itH[4][300];
  int prompt, card, npr;
  float prX[2], prY[2], prW[2], prH[2];
  int src;
  float srcX, srcTop;
} PG;
/* the paused vignette and the art's shade, baked once into small alpha pictures the GPU stretches, as the page draws
   them into tiny canvases: one quad each, no rings or bands */
static GLuint vigTex, shTex;
static void bake(void) {
  if (vigTex)
    return;
  int W = 384, H = 216;
  unsigned char *a = malloc((size_t)W * H);
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      float px = x + .5f, py = y + .5f, dx = (px - .6f * W) / (.744f * W), dy = (py - .4f * H) / (.62f * H),
            r = sqrtf(dx * dx + dy * dy);
      float ra = r <= .45f ? 0
                 : r >= 1  ? .6f
                           : .6f * (r - .45f) / .55f,
            u = px / W, la = u < .55f ? .42f * (1 - u / .55f) : 0;
      a[y * W + x] = (unsigned char)((ra + la - ra * la) * 255 + .5f);
    }
  vigTex = gfx_tex_create(a, W, H, 1, 1);
  W = 256;
  H = 144; /* radial-gradient(ellipse at center): .28 in the middle, .92 from 78 % of the way to the corners */
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      float dx = (x + .5f - W / 2.0f) / (W / 2.0f * 1.41421f), dy = (y + .5f - H / 2.0f) / (H / 2.0f * 1.41421f),
            r = sqrtf(dx * dx + dy * dy);
      a[y * W + x] = (unsigned char)((r >= .78f ? .92f : .28f + .64f * r / .78f) * 255 + .5f);
    }
  shTex = gfx_tex_create(a, W, H, 1, 1);
  free(a);
}
static float txt_sh(const char *t, float x, float y, int px, int wt, uint32_t col, float ls, float maxW, int align,
                    int sa) { /* text-shadow: 0 1px 0 */
  text_draw(t, x, y + 1, px, wt, BLACK_A(sa), ls, maxW, align);
  return text_draw(t, x, y, px, wt, col, ls, maxW, align);
}
static const char *logo_url(void) {
  return pageLogo[0] && !strcmp(pageLogoId, P.id) ? pageLogo : P.logo;
}
static int
name_shown(GLuint logoTex) { /* the name only when there is no text art by 2.5 s (never for a few frames first) */
  const char *lu = logo_url();
  if (logoTex)
    return 0;
  if (lu[0] && !img_failed(lu) && now_() - P.openedAt < 2.5)
    return 0;
  if (!P.nameAt)
    P.nameAt = now_();
  return 1;
}
static GLuint logo_fit(float mw, float mh, float *w, float *h) {
  const char *lu = logo_url();
  float asp = 1;
  GLuint t = lu[0] ? img_get(lu, (int)mw, (int)mh, &asp) : 0;
  if (!t) {
    *w = *h = 0;
    return 0;
  }
  *w = mw;
  *h = mw / asp;
  if (*h > mh) {
    *h = mh;
    *w = mh * asp;
  }
  return t;
}
static const char *trailer_name(void) {
  return P.trName[0] ? P.trName : T("Trailer");
}
/* ---- a phone's loading and failure screens: a Back chevron always, and when a stream failed (or loading takes long)
   buttons in place of the TV's key hints: try the next source, choose another one from the list, try this one again.
   draw_art lays them out and keeps the rectangles; ph_start_touch reads them ---- */
enum { PSB_NONE, PSB_NEXT, PSB_SRC, PSB_RETRY, PSB_BACK };
static struct {
  struct {
    float x, y, w, h;
    int id;
  } b[4], back;
  int n, down;
} PS;
static int ps_wanted(int *ids) {
  int n = 0, src = !P.isTrailer && strcmp(P.type, "other");
  if (P.failed) {
    if (P.autoNextAt)
      return 0; /* the app is already trying the next one */
    if (P.canNext)
      ids[n++] = PSB_NEXT;
    if (src)
      ids[n++] = PSB_SRC;
    if (P.st.url[0])
      ids[n++] = PSB_RETRY;
  } else if (src && !P.live && now_() - P.openedAt > 8)
    ids[n++] = PSB_SRC; /* a long wait: the list is one tap away */
  return n;
}
static const char *ps_label(int id) {
  return id == PSB_NEXT ? T("Try the next source") : id == PSB_SRC ? T("Choose another source") : T("Try again");
}
/* the buttons' widths, and whether they go in a column: a row that does not fit between the screen's sides (less its
   margins and insets) stacks, every button as wide as the widest, none wider than the space */
static int ps_measure(const int *ids, int n, float *ws, float *avail) {
  float d = tdp(), st, sb, sl, sr, sum = 0, mx = 0;
  form_safe(&st, &sb, &sl, &sr);
  *avail = SB_W - 2 * (16 * d + fmaxf(sl, sr));
  for (int i = 0; i < n; i++) {
    ws[i] = text_width(ps_label(ids[i]), (int)(15 * d + 0.5f), 700, 0) + 64 * d;
    sum += ws[i];
    mx = fmaxf(mx, ws[i]);
  }
  int stack = n > 1 && sum + 12 * d * (n - 1) > *avail;
  if (stack)
    for (int i = 0; i < n; i++)
      ws[i] = fminf(mx, *avail);
  else
    for (int i = 0; i < n; i++)
      ws[i] = fminf(ws[i], *avail);
  return stack;
}
/* the buttons' height (with the gap above them) for the block's centring, and the layout from y */
static float ps_height(void) {
  int ids[4], n = ps_wanted(ids);
  if (!n)
    return 0;
  float d = tdp(), ws[4], avail;
  int stack = ps_measure(ids, n, ws, &avail);
  return 24 * d + 48 * d * (stack ? n : 1) + (stack ? 12 * d * (n - 1) : 0);
}
static void ps_layout(float y) {
  int ids[4];
  PS.n = ps_wanted(ids);
  float d = tdp(), W = SB_W, ws[4], avail, gap = 12 * d;
  int stack = ps_measure(ids, PS.n, ws, &avail);
  float sum = 0;
  for (int i = 0; i < PS.n; i++)
    sum += ws[i];
  float x = (W - sum - gap * (PS.n - 1)) / 2;
  for (int i = 0; i < PS.n; i++) {
    PS.b[i].x = stack ? (W - ws[i]) / 2 : x;
    PS.b[i].y = stack ? y + i * (48 * d + gap) : y;
    PS.b[i].w = ws[i];
    PS.b[i].h = 48 * d;
    PS.b[i].id = ids[i];
    x += ws[i] + gap;
  }
}
static void ps_draw(void) {
  float d = tdp(), st = 0, sb = 0, sl = 0, sr = 0;
  form_safe(&st, &sb, &sl, &sr);
  PS.back.x = fmaxf(40 * d, sl) - 12 * d;
  PS.back.y = st + 8 * d;
  PS.back.w = PS.back.h = 48 * d;
  PS.back.id = PSB_BACK;
  gfx_circle(PS.back.x + 24 * d, PS.back.y + 24 * d, 20 * d, PS.down == PSB_BACK ? WHITE_A(70) : BLACK_A(110));
  icon_draw("ph_back", PS.back.x + 12 * d, PS.back.y + 12 * d, 24 * d, WHITE_A(255));
  for (int i = 0; i < PS.n; i++) {
    int id = PS.b[i].id, pr = PS.down == id, first = i == 0 && id == PSB_NEXT;
    gfx_rrect(PS.b[i].x, PS.b[i].y, PS.b[i].w, PS.b[i].h, PS.b[i].h / 2,
              first ? (pr ? WHITE_A(200) : WHITE_A(255)) : (pr ? WHITE_A(70) : WHITE_A(46)));
    const char *lb = ps_label(id), *ic = id == PSB_NEXT ? "p_next" : id == PSB_SRC ? "p_src" : "restart";
    uint32_t fg = first ? RGB(18, 18, 20) : WHITE_A(255);
    float room = PS.b[i].w - 64 * d + 1; /* (a label longer than its button is cut with an ellipsis) */
    float tw = fminf(text_width(lb, (int)(15 * d + 0.5f), 700, 0), room);
    float x = PS.b[i].x + PS.b[i].w / 2 - (tw + 28 * d) / 2;
    icon_draw(ic, x, PS.b[i].y + 14 * d, 20 * d, fg);
    text_draw(lb, x + 28 * d, PS.b[i].y + 24 * d - text_line_height((int)(15 * d + 0.5f)) / 2.0f, (int)(15 * d + 0.5f),
              700, fg, 0, room, ALIGN_LEFT);
  }
}
static void draw_art(void) {
  float a = P.artA.v;
  if (a <= 0.001f)
    return;
  gfx_opacity_push(a);
  bake();
  int ss = P.ssOn && !P.closing; /* the screensaver: the cover comes back brighter and drifts very slowly (26 s each
                                    way); the logo alone */
  gfx_rect(0, 0, SB_W, SB_H, PAGE);
  float asp;
  GLuint bg = P.bg[0] ? img_get(P.bg, 1280, 720, &asp) : 0;
  if (bg) {
    float u0, v0, u1, v1;
    img_cover_uv(asp, SB_W / SB_H, 1, &u0, &v0, &u1, &v1);
    if (ss) {
      float ph = fmodf((float)(now_() - P.ssAt) / 26, 2), k = bez(C_INOUT, ph < 1 ? ph : 2 - ph),
            sc = 1.02f + 0.07f * k;
      gfx_scale_push(sc, sc, SB_W / 2, SB_H / 2);
      gfx_offset_push(SB_W * (-0.01f + 0.022f * k), SB_H * (-0.008f * k));
      gfx_image(bg, 0, 0, SB_W, SB_H, 0, WHITE_A(199), u0, v0, u1, v1);
      gfx_offset_pop();
      gfx_scale_pop();
    } else
      gfx_image(bg, 0, 0, SB_W, SB_H, 0, WHITE_A(107), u0, v0, u1, v1);
  }
  gfx_alpha_tex(shTex, 0, 0, SB_W, SB_H, PAGE);
  float bk = !P.closing ? 1
             : closeArt ? 1 - (float)((now_() - closeT0) / 0.22)
                        : 0; /* closed while loading: the rest of the block fades as the logo leaves */
  if (!P.closing && sx_flying() && sx_since() < 0.5) {
    float q = (float)((sx_since() - 0.12) / 0.3);
    bk = q < 0 ? 0 : q > 1 ? 1 : q;
    bk = bk * bk * (3 - 2 * bk);
  } /* opened: it fades into place as the logo lands */
  if (!P.closing || bk > 0.001f) { /* the title block, centred as one column: art, trailer tag, loading line, status */
    float lw, lh;
    GLuint t = logo_fit(760, 260, &lw, &lh);
    int nm = name_shown(t), nl = 0;
    static TMemo nmW;
    if (nm) {
      nl = tm_wrap(&nmW, P.name, SB_W * 0.8f, 3, 78, TEXT_DISPLAY, TITLE_TRACK);
      lh = nl * 78 * 1.05f;
    }
    int terminal = P.failed && !P.autoNextAt;
    int tag = P.isTrailer || !strcmp(P.type, "other"), ln = !ss && !terminal;
    float L24 = text_line_height(24), L25 = text_line_height(25);
    PS.n = 0;
    float psH = form_touch() && !ss ? ps_height() : 0;
    float tot = lh + (tag && !ss ? 28 + L24 : 0) + (ln ? 49 : 0) + (ss ? 0 : 20 + fmaxf(34, L25)) + psH,
          y = SB_H / 2 - tot / 2;
    float o = 1;
    if (!P.live && !ss) {
      float p = fmodf((float)(now_() - P.openedAt) / 3.6f + .5f, 1); /* from full strength: it lands as it flew */
      o = p < .5f ? .9f + .1f * bez(C_INOUT, p * 2) : 1 - .1f * bez(C_INOUT, (p - .5f) * 2);
    } /* breathing */
    if (P.closing) {
    } /* (the page's copy flies back) */
    else if (t) {
      char sk[80];
      snprintf(sk, sizeof sk, "logo:%s", P.id);
      sx_image(sk, t, SB_W / 2 - lw / 2, y, lw, lh, 0, WHITE_A((int)(255 * o)), 0, 0, 1, 1);
    } else if (nm) {
      float k = kf(P.nameAt, .45f, C_LGIN, 0);
      {
        char sk[80];
        snprintf(sk, sizeof sk, "logo:%s", P.id);
        sx_text_wrapped(sk, P.name, SB_W / 2, y, SB_W * 0.8f, 3, 78, TEXT_DISPLAY, WHITE_A((int)(255 * o * k)), TITLE_TRACK,
                        ALIGN_CENTER, 78 * 1.05f);
      }
    }
    y += lh;
    if (bk < 1)
      gfx_opacity_push(bk);
    if (tag && !ss) {
      y += 28;
      static UMemo tgU;
      static TMemo tgW;
      const char *tg = um_upper(&tgU, trailer_name());
      float tw = tm_width(&tgW, tg, 24, 700, 8), totW = 84 + 22 + tw + 14 + 84, x0 = SB_W / 2 - totW / 2,
            ly = y + L24 / 2 - 1;
      gfx_rrect_h(x0, ly, 84, 2, 0, col_alpha(ACC, 0), ACC2);
      text_draw(tg, x0 + 84 + 22, y, 24, 700, WHITE_A(255), 8, 0, ALIGN_LEFT);
      gfx_rrect_h(x0 + 84 + 22 + tw + 14, ly, 84, 2, 0, ACC2, col_alpha(ACC, 0));
      y += L24;
    }
    if (ln) {
      y += 46;
      if (P.lnA.v > 0.001f) {
        float x0 = SB_W / 2 - 130, p = bez(C_INOUT, clock_ph(1.5)),
              sx = x0 - 117 + 380.25f * p; /* 45 % of the line, from -100 % to 225 % of itself */
        gfx_opacity_push(P.lnA.v);
        gfx_clip_push(x0, y, 260, 3);
        gfx_rrect_h(sx, y, 58.5f, 3, 2, col_alpha(ACC, 0), ACC2);
        gfx_rrect_h(sx + 58.5f, y, 58.5f, 3, 2, ACC2, col_alpha(ACC, 0));
        gfx_clip_pop();
        gfx_opacity_pop();
      }
      y += 3;
    }
    if (!ss) {
      y += 20;
      xline_draw(&stX[0], loading_line(status), SB_W / 2, y, 25, terminal ? RGB(0xff, 0xb9, 0xb9) : WHITE_A(168),
                 SB_W - 200, ALIGN_CENTER);
      if (psH)
        ps_layout(y + fmaxf(34, L25) + 24 * tdp());
    }
    if (bk < 1)
      gfx_opacity_pop();
  }
  if (form_touch() && !P.live && !P.closing && !P.ssOn)
    ps_draw();
  gfx_opacity_pop();
}
/* the subtitle style, read once while the settings stay as they are */
typedef struct {
  unsigned ser;
  int px, weight;
  uint32_t col, ol;
  float bo, op;
  int edge; /* SUBEDGE_ flags: what is drawn around the letters */
} SubStyle;
static const SubStyle *sub_style(void) {
  static SubStyle st;
  float opacity = SUB_OPS[op_idx()] / 100.0f;
  if (st.ser == store_serial() && st.ser && st.op == opacity)
    return &st;
  st.ser = store_serial();
  st.weight = !strcmp(store_get("subsFont", "onest"), "atkinson") ? TEXT_ATKINSON_SEMIBOLD : 600;
  st.px = (int)(38 * SUB_SIZES[size_idx()] / 100.0f + 0.5f);
  st.col = hexcol(store_get("subsColor", "#ffffff"));
  st.ol = hexcol(store_get("subsOutlineColor", "#000000"));
  st.bo = subbg_alpha(bg_idx());
  st.edge = subedge_flags(store_get("subsEdge", "outline"));
  st.op = opacity;
  return &st;
}
/* subtitles below full opacity: the lines (outline, letters, box) go into one picture, made again only when what is
   shown changes, and that picture is shown see-through. At 100 % (the default) they are drawn straight, as before */
static unsigned sub_mix(unsigned h, unsigned v) {
  return (h ^ v) * 16777619u;
}
static int sub_layer_begin(const SubStyle *st, unsigned sig) {
  if (st->op >= 0.999f) {
    if (subLayer.t.fbo)
      gfx_layer_free(&subLayer);
    return -2; /* drawn straight */
  }
  sig = sub_mix(sub_mix(sig, st->ser), (unsigned)(P.subB.v * 4)); /* the style, and where the foot of the page is */
  int r = gfx_layer_begin(&subLayer, sig ? sig : 1);
  if (r < 0)
    gfx_opacity_push(st->op); /* (no offscreen drawing: a plain fade, the outline showing through the letters) */
  return r;
}
static void sub_layer_end(const SubStyle *st, int r) {
  if (r == -2)
    return;
  if (r < 0)
    gfx_opacity_pop();
  gfx_layer_end(&subLayer, st->op, 0, 0);
}
/* the cue list's index, made once per list: whether it runs in start order, and the latest end so far at each cue */
typedef struct {
  const Cue *c;
  int n;
  const char *t0, *t1;
  int sorted;
  unsigned gen, tg;
  double *maxE;
  int cap;
} CueIx;
static const CueIx *cue_ix(int second) {
  static CueIx indexes[2];
  CueIx *ix = &indexes[second];
  int n = second ? secondSub.n : P.ncues;
  const Cue *cues = second ? secondSub.cues : P.cues;
  unsigned generation = second ? secondSub.token : cueTimesGen;
  if (ix->c == cues && ix->n == n && n && ix->t0 == cues[0].t && ix->t1 == cues[n - 1].t && ix->tg == generation)
    return ix;
  ix->c = cues;
  ix->n = n;
  ix->t0 = n ? cues[0].t : NULL;
  ix->t1 = n ? cues[n - 1].t : NULL;
  ix->gen++;
  ix->tg = generation;
  ix->sorted = 0;
  if (n > ix->cap) {
    double *m = realloc(ix->maxE, (size_t)n * sizeof *m);
    if (!m)
      return ix;
    ix->maxE = m;
    ix->cap = n;
  }
  ix->sorted = 1;
  for (int i = 0; i < n; i++) {
    if (i && cues[i].s < cues[i - 1].s)
      ix->sorted = 0;
    ix->maxE[i] = i && ix->maxE[i - 1] > cues[i].e ? ix->maxE[i - 1] : cues[i].e;
  }
  return ix;
}
/* one line of letters with the chosen edge (Settings > Subtitles > Text edge): the outline eight times around it, as it
   always was, and/or a drop shadow under it, both in the Outline colour */
static void sub_text(const char *s, float x, float y, int px, int weight, uint32_t col, uint32_t ol, int edge, int align) {
  if (edge & SUBEDGE_SHADOW) {
    float off[3][2], al[3];
    subedge_shadow(px, off, al);
    for (int i = 2; i >= 0; i--)
      text_draw(s, x + off[i][0], y + off[i][1], px, weight, col_alpha(ol, al[i]), 0, 0, align);
  }
  if (edge & SUBEDGE_OUTLINE)
    for (int d = 0; d < 8; d++) {
      static const float ox[8] = { -2, 2, 0, 0, -1, 1, -1, 1 }, oy[8] = { 0, 0, -2, 2, -1, 1, 1, -1 };
      text_draw(s, x + ox[d], y + oy[d], px, weight, ol, 0, 0, align);
    }
  text_draw(s, x, y, px, weight, col, 0, 0, align);
}
static float text_block_width(const char *t, int px, int weight) { /* its widest line */
  char ln[1024];
  float w = 0;
  for (const char *c = t; *c; c += strcspn(c, "\n"), c += *c == '\n') {
    snprintf(ln, sizeof ln, "%.*s", (int)strcspn(c, "\n"), c);
    w = fmaxf(w, text_width(ln, px, weight, 0));
  }
  return w;
}
static void draw_mkv_line(const MkvLine *l, float bx, float by, int px, int weight, uint32_t col, uint32_t ol, float bo, int edge,
                          int align) {
  float lh = px * 1.35f;
  char buf[1024];
  snprintf(buf, sizeof buf, "%s", l->t);
  char *lp[12];
  int n = 0;
  char *tokenState = NULL;
  for (char *c = strtok_r(buf, "\n", &tokenState); c && n < 12; c = strtok_r(NULL, "\n", &tokenState))
    lp[n++] = c;
  int an = l->an ? l->an : 2;
  float y = an >= 7   ? by
            : an >= 4 ? by - n * lh / 2
                      : by - n * lh; /* numpad: 7-9 hang from the point, 1-3 stand on it */
  if (l->color)
    col = 0xff000000u | (l->color & 0xffffff); /* a sign keeps its own colour */
  for (int i = 0; i < n; i++) {
    float tw = text_width(lp[i], px, weight, 0), x0 = align == ALIGN_CENTER  ? bx - tw / 2
                                                   : align == ALIGN_RIGHT ? bx - tw
                                                                          : bx;
    if (bo > 0)
      gfx_rrect(x0 - 16, y - 2, tw + 32, lh + 4, 8, BLACK_A((int)(bo * 255)));
    sub_text(lp[i], bx, y + (lh - text_line_height(px)) / 2, px, weight, col, ol, edge, align);
    y += lh;
  }
}
static int visible_cues(const CueIx *ix, double t, const Cue **show) {
  int ns = 0;
  const Cue *cues = ix->c;
  if (!ix->sorted) {
    for (int i = 0; i < ix->n; i++)
      if (t >= cues[i].s && t < cues[i].e) {
        if (ns < 2)
          show[ns++] = &cues[i];
        else {
          show[0] = show[1];
          show[1] = &cues[i];
        }
      }
  } else { /* the last two cues showing at t: those starting by t (a binary search), back from there while an earlier
              one can still last until t */
    int lo = 0, hi = ix->n;
    while (lo < hi) {
      int mid = (lo + hi) / 2;
      if (cues[mid].s <= t)
        lo = mid + 1;
      else
        hi = mid;
    }
    const Cue *f[2];
    int nf = 0;
    for (int i = lo - 1; i >= 0 && nf < 2; i--) {
      if (ix->maxE[i] < t)
        break;
      if (t >= cues[i].s && t < cues[i].e)
        f[nf++] = &cues[i];
    }
    if (nf == 2) {
      show[0] = f[1];
      show[1] = f[0];
      ns = 2;
    } else if (nf == 1) {
      show[0] = f[0];
      ns = 1;
    }
  }
  return ns;
}
static void draw_second(void) {
  if (!secondSub.n && secondSub.embedded < 0)
    return;
  double t = video_time() - P.subDelay;
  MkvLine lines[2] = { 0 };
  char buf[4096];
  int n;
  if (secondSub.embedded >= 0)
    n = mkv_lines_at(mkv, secondSub.embedded, t, lines, 2, buf, sizeof buf);
  else {
    const Cue *show[2];
    n = visible_cues(cue_ix(1), t, show);
    for (int i = 0; i < n; i++)
      lines[i].t = show[i]->t;
  }
  if (!n)
    return;
  const SubStyle *st = sub_style();
  int px = (int)(st->px * .9f);
  float y = SB_H * .07f;
  gfx_opacity_push(st->op);
  for (int i = 0; i < n; i++) {
    lines[i].an = 8;
    lines[i].color = 0;
    draw_mkv_line(&lines[i], SB_W / 2, y, px, st->weight, st->col, st->ol, st->bo, st->edge, ALIGN_CENTER);
    y += 1.35f * px;
    for (const char *c = lines[i].t; *c; c++)
      if (*c == '\n')
        y += 1.35f * px;
  }
  gfx_opacity_pop();
}
/* where lines this wide, from y to y + h, are centred: the middle, or as far left of it as keeps them clear of the next
   episode's card or a skip button (they glide with it as it comes and goes) */
static float sub_centre(float w, float y, float h) {
  float mid = SB_W / 2;
  int n = PG.card ? 1 : PG.npr;
  if (P.prA.v < .001f || !n || P.shown.k == PR_DV_ATMOS)
    return mid;
  float left = SB_W, top = SB_H, foot = 0;
  for (int i = 0; i < n; i++) {
    left = fminf(left, PG.prX[i]);
    top = fminf(top, PG.prY[i]);
    foot = fmaxf(foot, PG.prY[i] + PG.prH[i]);
  }
  if (y + h <= top || y >= foot)
    return mid;
  float over = mid + w / 2 + 36 - left, room = mid - w / 2 - 36;
  return mid - fmaxf(0, fminf(over, room)) * P.prA.v;
}
static void draw_subs(void) {
  draw_second();
#if SB_WEBOS
  if (SL.pgs) {
    if (!SL.mkv || SL.tv || !mkv || strncmp(P.curSub, "emb:", 4) || P.seekT >= 0 || video_settling()) {
      pgssubs_clear();
      return;
    }
    float x, y, w, h;
    pic_rect(&x, &y, &w, &h);
    if (pgssubs_draw(mkv, atoi(P.curSub + 4), video_time() - P.subDelay, x, y, w, h, SUB_OPS[op_idx()] / 100.f) &&
        !SL.shown) {
      SL.shown = 1;
      fprintf(stderr, "[subs] first PGS image on screen %.1f s after the choice\n", now_() - SL.at);
    }
    return;
  }
#endif
  float bottom = P.subB.v; /* the page's bottom: 8 %, above the controls (420), the seek bar (200) or an open tray (62
                              %), gliding 0.3 s */
  if (asssubs_on()) {
    const char *hdr = hdr_sub_opacity();
    if (hdr)
      gfx_opacity_push(SUB_OPS[op_idx()] / 100.0f);
    asssubs_draw();
    if (hdr)
      gfx_opacity_pop();
    return;
  } /* styled (libass) */
  if (!strncmp(P.curSub, "emb:", 4) && SL.mkv && !SL.tv &&
      mkv) { /* the file's own lines (the TV draws them while it holds the track) */
    MkvLine ls[8];
    static char tb[4096];
    int n = mkv_lines_at(mkv, atoi(P.curSub + 4), video_time() - P.subDelay, ls, 8, tb, sizeof tb);
    if (!n)
      return;
    if (!SL.shown) {
      SL.shown = 1;
      fprintf(stderr, "[subs] first line on screen %.1f s after the choice\n", now_() - SL.at);
    }
    const SubStyle *sst = sub_style();
    int px = sst->px;
    uint32_t col = sst->col, ol = sst->ol;
    float bo = sst->bo;
    float lh = px * 1.35f, stackY = SB_H - bottom;
    unsigned sig = 2166136261u;
    for (int i = 0; i < n; i++) {
      for (const char *c = ls[i].t; *c; c++)
        sig = sub_mix(sig, (unsigned char)*c);
      sig =
          sub_mix(sig, (unsigned)(int)(ls[i].x * 64) ^ (unsigned)(int)(ls[i].y * 64) << 12 ^ (unsigned)ls[i].an << 24);
      sig = sub_mix(sig, ls[i].color);
    }
    sig = sub_mix(sig, (unsigned)(P.prA.v * 255));
    int lr = sub_layer_begin(sst, sig);
    for (int i = n - 1; i >= 0 && lr; i--) {
      const MkvLine *l = &ls[i];
      int an = l->an ? l->an : 2, al = an % 3 == 1 ? ALIGN_LEFT : an % 3 == 0 ? ALIGN_RIGHT : ALIGN_CENTER;
      if (l->x >= 0 && l->y >= 0)
        draw_mkv_line(l, l->x / 100 * SB_W, l->y / 100 * SB_H, px, sst->weight, col, ol, bo, sst->edge, al); /* placed by the file */
      else if (an >= 7)
        draw_mkv_line(l,
                      al == ALIGN_LEFT    ? 80
                      : al == ALIGN_RIGHT ? SB_W - 80
                                          : SB_W / 2,
                      70, px, sst->weight, col, ol, bo, sst->edge, al);
      else if (an >= 4)
        draw_mkv_line(l,
                      al == ALIGN_LEFT    ? 80
                      : al == ALIGN_RIGHT ? SB_W - 80
                                          : SB_W / 2,
                      SB_H / 2, px, sst->weight, col, ol, bo, sst->edge, al);
      else {
        int nl = 1;
        for (const char *c = l->t; *c; c++)
          if (*c == '\n')
            nl++;
        float mid = SB_W / 2;
        if (al == ALIGN_CENTER && P.prA.v > .001f)
          mid = sub_centre(text_block_width(l->t, px, sst->weight), stackY - nl * lh, nl * lh);
        draw_mkv_line(l,
                      al == ALIGN_LEFT    ? 80
                      : al == ALIGN_RIGHT ? SB_W - 80
                                          : mid,
                      stackY, px, sst->weight, col, ol, bo, sst->edge, al);
        stackY -= nl * lh;
      }
    } /* the dialogue stacks up from the bottom */
    sub_layer_end(sst, lr);
    return;
  }
  if (!P.ncues || !strncmp(P.curSub, "emb", 3))
    return;
  double t = video_time() - P.subDelay;
  const Cue *show[2];
  const CueIx *ix = cue_ix(0);
  int ns = visible_cues(ix, t, show);
  if (!ns)
    return;
  if (!SL.shown) {
    SL.shown = 1;
    fprintf(stderr, "[subs] first line on screen %.1f s after the choice\n", now_() - SL.at);
  }
  const SubStyle *st = sub_style();
  int px = st->px;
  uint32_t col = st->col, ol = st->ol;
  float bo = st->bo;
  float lh = px * 1.35f;
  /* the shown cues' lines, split and measured once while they stay up */
  static struct {
    const Cue *a, *b;
    unsigned gen;
    int px, weight, lines;
    char buf[4096];
    char *lp[12];
    float mw;
  } SC;
  const Cue *ca = show[0], *cb = ns > 1 ? show[1] : NULL;
  if (SC.a != ca || SC.b != cb || SC.gen != ix->gen || SC.px != px || SC.weight != st->weight) {
    SC.a = ca;
    SC.b = cb;
    SC.gen = ix->gen;
    SC.px = px;
    SC.weight = st->weight;
    char all[4096] = "";
    for (int i = 0; i < ns; i++) {
      size_t l = strlen(all);
      snprintf(all + l, sizeof all - l, "%s%s", i ? "\n" : "", show[i]->t);
    }
    SC.lines = 0;
    snprintf(SC.buf, sizeof SC.buf, "%s", all);
    char *tokenState = NULL;
    for (char *c = strtok_r(SC.buf, "\n", &tokenState); c && SC.lines < 12; c = strtok_r(NULL, "\n", &tokenState))
      SC.lp[SC.lines++] = c;
    SC.mw = 0;
    for (int i = 0; i < SC.lines; i++)
      SC.mw = fmaxf(SC.mw, text_width(SC.lp[i], px, st->weight, 0));
  }
  int lines = SC.lines;
  char **lp = SC.lp;
  float y = SB_H - bottom - lines * lh, mid = sub_centre(SC.mw, y, lines * lh);
  int lr = sub_layer_begin(st, sub_mix(sub_mix(sub_mix(sub_mix((unsigned)(uintptr_t)SC.a, (unsigned)(uintptr_t)SC.b),
                                                       SC.gen), (unsigned)px), (unsigned)(mid * 4)));
  if (!lr)
    lines = 0; /* (the picture already holds these lines) */
  if (bo > 0 && lines) {
    float mw = SC.mw;
    gfx_rrect(mid - mw / 2 - 16, y - 2, mw + 32, lines * lh + 4, 8, BLACK_A((int)(bo * 255)));
  } /* one box around the lines, as the page's span */
  for (int i = 0; i < lines; i++) {
    sub_text(lp[i], mid, y + (lh - text_line_height(px)) / 2, px, st->weight, col, ol, st->edge, ALIGN_CENTER);
    y += lh;
  }
  sub_layer_end(st, lr);
}
/* the CC button of a trailer: the subtitles icon, and when they are off a slash drawn from its top-left (0.26 s) with a
 * gap cut around it */
static void cc_icon(float x, float y, float sz, uint32_t col, uint32_t gap) {
  float k = P.ccS.v, u = sz / 24;
  icon_draw("p_subs", x, y, sz, col_alpha(col, k > 0.5f && col == WHITE_A(255) ? 0.8f : 1));
  if (k <= 0.001f)
    return;
  float g = (2.6f + 17.68f * k) * u;
  gfx_clip_push(x, y, g, g);
  icon_draw("p_ccgap", x, y, sz, gap);
  gfx_clip_pop();
  float c = (3.4f + 17.68f * k + 1) * u;
  gfx_clip_push(x, y, c, c);
  icon_draw("p_ccslash", x, y, sz, col);
  gfx_clip_pop();
}
/* the Mac's title: small, top left: the name, then "S1:E2 · episode" or the year, the genre and the addon, then the
   stream's facts (resolution, HDR, audio) in one line */
static void mac_title(float a) {
  const float x = 48, y0 = 44;
  char line2[288] = "", line3[240] = "";
  if (P.isTrailer)
    snprintf(line2, sizeof line2, "%s", trailer_name());
  else if (P.episode > 0) {
    if (P.season >= 0)
      snprintf(line2, sizeof line2, "S%d:E%d%s%s", P.season, P.episode, P.epTitle[0] ? " · " : "", P.epTitle);
    else
      snprintf(line2, sizeof line2, "E%d%s%s", P.episode, P.epTitle[0] ? " · " : "", P.epTitle);
  } else {
    const char *y = P.year, *g = P.genre[0] ? T(P.genre) : "";
    snprintf(line2, sizeof line2, "%s%s%s", y, y[0] && g[0] ? " · " : "", g);
  }
  for (int i = 0; i < P.nchip; i++) {
    if (P.chip[i].sep || !P.chip[i].t[0])
      continue;
    size_t n = strlen(line3);
    snprintf(line3 + n, sizeof line3 - n, "%s%s", n ? "  ·  " : "", P.chip[i].t);
  }
  gfx_opacity_push(a);
  float y = y0;
  txt_sh(P.name, x, y, 34, 800, WHITE_A(255), 0, 900, ALIGN_LEFT, 153);
  y += text_line_height(34);
  if (line2[0]) {
    txt_sh(line2, x, y + 2, 24, 600, WHITE_A(210), 0, 900, ALIGN_LEFT, 128);
    y += text_line_height(24) + 2;
  }
  if (line3[0])
    txt_sh(line3, x, y + 4, 20, 500, WHITE_A(160), 0, 900, ALIGN_LEFT, 128);
  gfx_opacity_pop();
}
/* The controls lie on whatever the film shows: snow as well as night. Chips are dark enough by themselves for white
   words on a white picture; words without a chip get a soft shade of their own, unseen on a dark picture. */
#define CHIP_GLASS RGBA(10, 12, 22, 200)
static void word_shade(float x, float y, float w, float h, float a) {
  gfx_shadow(x - 14, y - 4, w + 28, h + 8, h / 2 + 4, 26, BLACK_A((int)(150 * a)));
}
static void draw_health(const char *line, float right, float y) {
  static TMemo healthWidth;
  float width = fminf(700, tm_width(&healthWidth, line, 22, 600, 0) + 38);
  float x = right - width;
  lglass_shell(x, y, width, 42, 21, CHIP_GLASS, 1);
  text_draw(line, x + 19, y + (42 - text_line_height(22)) / 2, 22, 600, WHITE_A(230), 0, width - 38, ALIGN_LEFT);
}
static void draw_osd(void) {
  {
    float t = (float)now_();
    lglass_light(0.018f * sinf(t * 0.157f) + 0.012f * sinf(t * 0.263f + 1.3f) + 0.008f * sinf(t * 0.411f + 4.1f));
  } /* the glass's light wandering, slowly and a little */
  const OsdGeom og = osd_geom();
  float W = SB_W, H = SB_H, bx = og.bx, rowTop = og.rowTop, L25 = og.barL, barTop = og.barTop, trkC = barTop + L25 / 2,
        ttlBot = barTop - 32;
  (void)rowTop;
  bake();
  /* the shades: the bottom for the controls, the top for the clock, the vignette when paused */
  if (form_touch())
    ph_shades();
  if (!form_touch() && P.dim.v > 0.001f) {
    gfx_opacity_push(P.dim.v);
    if (MAC_UI) /* (the panel carries the controls: a light shade under it, not the TV's deep one) */
      gfx_rrect_v(0, H * 0.62f, W, H * 0.38f, 0, BLACK_A(0), BLACK_A(150));
    else {
      gfx_rrect_v(0, H * 0.44f, W, H * 0.56f * 0.54f, 0, BLACK_A(0), BLACK_A(158));
      gfx_rrect_v(0, H * 0.44f + H * 0.56f * 0.54f, W, H * 0.56f * 0.46f, 0, BLACK_A(158), BLACK_A(228));
    }
    gfx_opacity_pop();
  }
  if (!form_touch() && !MAC_UI && P.ttlA.v > 0.001f) /* and more of it behind the title, at the start of the line */
    gfx_alpha_tex(gfx_radial_tex(), -W * 0.42f, H * 0.36f, W * 1.1f, H * 0.86f, BLACK_A((int)(190 * P.ttlA.v)));
  if (!form_touch() && P.dimT.v > 0.001f) {
    gfx_opacity_push(P.dimT.v);
    gfx_rrect_v(0, 0, W, MAC_UI ? 200 : 240, 0, BLACK_A(MAC_UI ? 170 : 140), BLACK_A(0));
    gfx_opacity_pop();
  }
  if (P.vig.v > 0.001f)
    gfx_alpha_tex(vigTex, 0, 0, W, H, BLACK_A((int)(255 * P.vig.v)));
  draw_subs();
  /* buffering: a quarter of the ring turning */
  if (P.bufA.v > 0.001f) {
    gfx_opacity_push(P.bufA.v);
    float cx = W / 2, cy = form_touch() ? H / 2 - 6 * tdp() : H / 2 - 62 + 40; /* (a phone: where play / pause is) */
    static TMemo bufW;
    float bw = *status ? tm_width(&bufW, status, 24, 600, 0) : 0;
    gfx_shadow(cx - 54, cy - 54, 108, 108, 54, 40, BLACK_A(150));
    if (bw > 0)
      word_shade(cx - bw / 2, cy + 40 + 22, bw, text_line_height(24), 1);
    gfx_ring(cx - 40, cy - 40, 80, 80, 40, 5, WHITE_A(60));
    float ph = clock_ph(0.9) * 6.2832f;
    for (int i = 0; i <= 20; i++) {
      float an = ph - 2.356f + 1.5708f * i / 20;
      gfx_circle(cx + cosf(an) * 37.5f, cy + sinf(an) * 37.5f, 2.5f, ACC2);
    }
    xline_draw(&stX[1], status, cx, cy + 40 + 22, 24, WHITE_A(240), 0, ALIGN_CENTER);
    gfx_opacity_pop();
  }
  /* top left, as the film starts, for 6 s (under the peers chip while the controls show it): one glass pill like the
     peers chip, the age in a small accent badge, then what for, each with three small dots for how much; the reasons
     come in one after the other */
  if (P.pgA.v > 0.001f) {
    float x = (MAC_UI ? 48 : 72) + P.pgY.v, y = (MAC_UI ? MAC_TITLE_BOT : 52) + (46 + 14) * P.p2pA.v, h = 52,
          t = (float)(now_() - P.pg.at);
    if (form_touch()) { /* a phone: under the title line, the sides' width in from the edge */
      x = 40 * tdp() + P.pgY.v;
      y = (12 + 52 * P.phA.v) * tdp() + (46 + 14) * P.p2pA.v;
    }
    char ag[40];
    if (P.pg.age > 0)
      snprintf(ag, sizeof ag, "%d+", P.pg.age);
    else
      snprintf(ag, sizeof ag, "%s", T("All ages"));
    static float nw[PG_CATS];
    static unsigned lg;
    if (lg != i18n_gen() || !nw[0]) {
      lg = i18n_gen();
      for (int c = 0; c < PG_CATS; c++)
        nw[c] = text_width(parental_cat_name(c), 22, 600, 0);
    }
    float bw = text_width(ag, 25, 800, 0) + 22, /* (the age a step above the rest) */ w = 9 + bw + 16;
    for (int i = 0; i < P.pg.g.n; i++)
      w += nw[P.pg.g.cat[i]] + 9 + 2 * 10 + 7 + (i + 1 < P.pg.g.n ? 20 : 18);
    if (!P.pg.g.n)
      w = 9 + bw + 9; /* (the age alone) */
    gfx_opacity_push(P.pgA.v);
    lglass_shell(x, y, w, h, h / 2, CHIP_GLASS, 1);
    float bx = x + 7, by = y + 7;
    gfx_rrect(bx, by, bw, h - 14, (h - 14) / 2, acc_a(0.35f));
    text_draw(ag, bx + bw / 2, by + (h - 14 - text_line_height(25)) / 2, 25, 800, WHITE_A(255), 0, 0, ALIGN_CENTER);
    float rx = bx + bw + 16, ry = y + (h - text_line_height(22)) / 2, cy = y + h / 2;
    for (int i = 0; i < P.pg.g.n; i++) {
      float k = (t - 0.25f - i * 0.12f) / 0.35f;
      k = k < 0 ? 0 : k > 1 ? 1 : k;
      k = 1 - (1 - k) * (1 - k);
      int c = P.pg.g.cat[i], lv = P.pg.g.lvl[i];
      if (k > 0.004f) {
        gfx_opacity_push(k);
        text_draw(parental_cat_name(c), rx, ry, 22, 600, WHITE_A(225), 0, 0, ALIGN_LEFT);
        for (int d = 0; d < 3; d++)
          gfx_circle(rx + nw[c] + 9 + 3.5f + d * 10, cy, 3.5f,
                     d < lv ? (lv == PG_SEVERE ? RGB(0xf0, 0xb9, 0x4a) : WHITE_A(220)) : WHITE_A(55));
        gfx_opacity_pop();
      }
      rx += nw[c] + 9 + 2 * 10 + 7 + 20;
    }
    gfx_opacity_pop();
  }
  /* top left, with the controls: a P2P stream's peers and speed */
  if (P.p2pA.v > 0.001f) {
    gfx_opacity_push(P.p2pA.v);
    static TMemo p2W;
    float tw = tm_width(&p2W, P.p2pLine, 24, 600, 0), w = 16 + 10 + 12 + tw + 20 + 4;
    float cx0 = form_touch() ? 40 * tdp() : 72, cy0 = form_touch() ? (12 + 52 * P.phA.v) * tdp() : 52;
    if (MAC_UI) { /* the Mac's title is at the top left: the chip goes under it */
      cx0 = 48;
      cy0 = MAC_TITLE_BOT;
    }
    lglass_shell(cx0, cy0, w, 46, 23, CHIP_GLASS, 1);
    gfx_circle(cx0 + 2 + 16 + 5, cy0 + 23, 5, RGB(0x4a, 0xde, 0x80));
    xline_draw(&stX[2], P.p2pLine, cx0 + 2 + 16 + 10 + 12, cy0 + (46 - text_line_height(24)) / 2, 24, WHITE_A(255), 0,
               ALIGN_LEFT);
    gfx_opacity_pop();
  }
  /* Show the current formats briefly at startup, including late Atmos detection. */
#if SB_WEBOS
  if (P.liveT0 && !P.isTrailer && P.topR.v <= .001f && !P.healthStats && !nerds_on() &&
      P.tray.openA.v <= .001f && !P.prompt.k && P.healthFormat[0]) {
    double elapsed = now_() - P.liveT0;
    if (elapsed > 3 && elapsed < 8) {
      gfx_opacity_push((float)fmin(1, fmin(elapsed - 3, 8 - elapsed) * 4));
      draw_health(P.healthFormat, W - 64, 52);
      gfx_opacity_pop();
    }
  }
#endif
  /* top right: the clock, the pages' own (a new minute: only its changed digits crossfade), and when it ends */
  if (!form_touch() && P.topR.v > 0.001f) {
    gfx_opacity_push(P.topR.v);
    gfx_offset_push(0, P.topY.v);
    float fsR =
        app_fs_button(W - 38, 46 + text_line_height(38) /
                                       2); /* (Windows: the fullscreen button in the corner, the clock left of it) */
    app_clock_draw(W - 64 - fsR, 46, 1);
    double remaining = dur() - video_time();
    if (remaining > 0 && remaining < 7 * 86400) {
      time_t t = time(NULL) + (time_t)remaining;
      int minutes = remaining < 60 ? 0 : (int)(remaining / 60 + 0.5);
      static char s[160];
      static long sMin = -1;
      static int sLeft = -1;
      static unsigned sLg;
      if ((long)(t / 60) != sMin || sLeft != minutes || sLg != i18n_gen()) {
        sMin = (long)(t / 60);
        sLeft = minutes;
        sLg = i18n_gen();
        struct tm tm;
        localtime_r(&t, &tm);
        char e[16], length[48];
        sb_fmt_clock(&tm, !strcmp(i18n_lang(), "en"), e, sizeof e);
        sb_fmt_runtime(minutes, length, sizeof length);
        const char *left = minutes ? T1("{t} left", "t", length) : T("Less than a minute left");
        snprintf(s, sizeof s, "%s · %s", left, T1("Ends at {t}", "t", e));
        text_upper(s, sizeof s);
      }
      static TMemo endW;
      float ew = fminf(760, tm_width(&endW, s, 22, 600, .8f)), ey = 46 + text_line_height(38) / 2 + 38 + 11;
      word_shade(W - 64 - fsR - ew, ey, ew, text_line_height(22), 1);
      txt_sh(s, W - 64 - fsR, ey, 22, 600, WHITE_A(236), .8f, 760, ALIGN_RIGHT, 128);
    } /* a quiet line just under the clock's glass, in line with the time */
    if (P.live && !P.isTrailer && !P.healthStats && !nerds_on() && P.tray.openA.v <= .001f) {
      draw_health(P.health, W - 64 - fsR, 166);
    }
    gfx_offset_pop();
    gfx_opacity_pop();
  }
  /* bottom left: the title's art, S:E and its name, the info chips, year · genre · via addon (laid out from the bar up)
   */
  if (MAC_UI && P.ttlA.v > 0.001f) /* the Mac: the title small, at the top left */
    mac_title(P.ttlA.v);
  if (!form_touch() && !MAC_UI && P.ttlA.v > 0.001f) {
    gfx_opacity_push(P.ttlA.v);
    gfx_offset_push(P.ttlX.v, P.ttlY.v);
    static char viaSrc[96], mt2[96];
    static unsigned viaLg; /* "via addon": made when the addon or the language changes */
    if (viaLg != i18n_gen() || strcmp(viaSrc, P.saddon)) {
      viaLg = i18n_gen();
      snprintf(viaSrc, sizeof viaSrc, "%s", P.saddon);
      char via[120];
      snprintf(via, sizeof via, "%s", P.saddon);
      char *v = via;
      while (*v && !isalnum((unsigned char)*v))
        v++;
      snprintf(mt2, sizeof mt2, "%s", *v ? T1("via {a}", "a", v) : "");
    }
    const char *mt[3] = { P.isTrailer ? "" : P.year, P.isTrailer || !P.genre[0] ? "" : T(P.genre),
                          P.isTrailer || !mt2[0] ? "" : mt2 };
    int hasMt = mt[0][0] || mt[1][0] || mt[2][0],
        hasSe = P.isTrailer || P.episode > 0; /* (an anime episode: "E5", no season) */
    float L30 = text_line_height(30);
    float y = ttlBot, mtTop = 0, infTop = 0, seTop = 0;
    if (hasMt) {
      mtTop = y - L25;
      y = mtTop - 14;
    }
    if (P.nchip) {
      infTop = y - 46;
      y = infTop - 18;
    }
    if (hasSe) {
      seTop = y - 36;
      y = seTop - 18;
    }
    float lw, lh;
    GLuint t = logo_fit(560, 170, &lw, &lh);
    int nm = name_shown(t), nl = 0;
    static TMemo nmW;
    if (nm) {
      nl = tm_wrap(&nmW, P.name, 1100, 3, 60, TEXT_DISPLAY, -1.8f);
      lh = nl * 60 * 1.05f;
    }
    float lgTop = y - lh;
    if (P.pzA.v > 0.001f) {
      static UMemo pzU;
      const char *pz = um_upper(&pzU, T("Paused"));
      text_draw(pz, bx, lgTop - 40, 24, 700, WHITE_A((int)(199 * P.pzA.v)), 6, 0, ALIGN_LEFT);
    }

    if (t) {
      char sk[80];
      snprintf(sk, sizeof sk, "logo:%s", P.id);
      sx_image(sk, t, bx, lgTop, lw, lh, 0, WHITE_A(255), 0, 0, 1, 1);
    } else if (nm)
      text_draw_wrapped(P.name, bx, lgTop, 1100, 3, 60, TEXT_DISPLAY, WHITE_A((int)(255 * kf(P.nameAt, .45f, C_LGIN, 0))), -1.8f,
                        ALIGN_LEFT, 60 * 1.05f);
    if (hasSe) {
      float ty = seTop + (36 - L30) / 2;
      if (P.isTrailer) {
        static UMemo tgU;
        const char *tg = um_upper(&tgU, trailer_name());
        text_draw(tg, bx, seTop + (36 - text_line_height(22)) / 2, 22, 700, ACC2, 6, 0, ALIGN_LEFT);
      } else {
        char se[26];
        if (P.season >= 0)
          snprintf(se, sizeof se, "S%d:E%d", P.season, P.episode);
        else
          snprintf(se, sizeof se, "E%d", P.episode);
        float w = txt_sh(se, bx, ty, 30, 800, WHITE_A(255), 0.5f, 0, ALIGN_LEFT, 153);
        if (P.epTitle[0]) {
          gfx_circle(bx + w + 16 + 3.5f, seTop + 18, 3.5f, ACC2);
          txt_sh(P.epTitle, bx + w + 16 + 7 + 16, ty, 30, 700, WHITE_A(255), 0, 1000, ALIGN_LEFT, 153);
        }
      }
    }
    if (P.nchip) {
      float cx = bx, L24 = text_line_height(24);
      for (int i = 0; i < P.nchip; i++) {
        float k = kf(P.chip[i].at, .42f, C_OUT, P.chip[i].delay);
        if (P.chip[i].at && now_() - P.chip[i].at < P.chip[i].delay)
          k = 0; /* the entrance keeps its first frame through the delay */
        if (P.chip[i].sep) {
          cx += 4;
          gfx_rect(cx, infTop + 6 + 8 * (1 - k), 2, 34, WHITE_A((int)(115 * k)));
          cx += 2 + 16;
          continue;
        }
        static TMemo chW[8];
        int b = P.chip[i].bold;
        float tw = tm_width(&chW[i], P.chip[i].t, 24, b ? 800 : 600, b ? 0.5f : 0), cy = infTop + 8 * (1 - k);
        float xk = P.chip[i].xAt ? clampf((float)((now_() - P.chip[i].xAt) / 0.26), 0, 1) : 1;
        xk = 1 - (1 - xk) * (1 - xk) * (1 - xk);
        if (xk >= 1)
          P.chip[i].xAt = 0; /* its words changing */
        if (xk < 1)
          tw = P.chip[i].oldW + (tw - P.chip[i].oldW) * xk;
        float w = 40 + tw + (P.chip[i].icon ? 36 : 0);
        if (k > 0.001f) {
          gfx_opacity_push(k);
          gfx_rrect_v(cx, cy, w, 46, 13, RGBA(40, 48, 65, 206), RGBA(19, 25, 37, 216));
          gfx_ring(cx, cy, w, 46, 13, 1.5f, b ? col_alpha(ACC2, .74f) : WHITE_A(49));
          float tx = cx + 20, ty = cy + (46 - L24) / 2;
          if (P.chip[i].icon) {
            icon_draw(P.chip[i].icon, tx, cy + 10, 26, WHITE_A(230));
            tx += 36;
          }
          if (xk < 1) {
            gfx_clip_push(cx, cy, w, 46);
            text_draw(P.chip[i].old, tx, ty - 6 * xk, 24, b ? 800 : 600, WHITE_A((int)(255 * (1 - xk))), b ? 0.5f : 0,
                      0, ALIGN_LEFT);
            text_draw(P.chip[i].t, tx, ty + 6 * (1 - xk), 24, b ? 800 : 600, WHITE_A((int)(255 * xk)), b ? 0.5f : 0, 0,
                      ALIGN_LEFT);
            gfx_clip_pop();
          } else
            text_draw(P.chip[i].t, tx, ty, 24, b ? 800 : 600, WHITE_A(255), b ? 0.5f : 0, 0, ALIGN_LEFT);
          gfx_opacity_pop();
        }
        cx += w + 12;
      }
    }
    if (hasMt) {
      float x = bx;
      int any = 0;
      static TMemo dotW;
      float bw = tm_width(&dotW, "•", 25, 400, 0);
      for (int i = 0; i < 3; i++) {
        if (!mt[i][0])
          continue;
        if (any) {
          txt_sh("•", x + 14, mtTop, 25, 400, WHITE_A(128), 0, 0, ALIGN_LEFT, 128);
          x += 14 + bw + 14;
        }
        x += txt_sh(mt[i], x, mtTop, 25, 500, WHITE_A(191), 0, 0, ALIGN_LEFT, 128);
        any = 1;
      }
    }
    gfx_offset_pop();
    gfx_opacity_pop();
  }
  if (MAC_UI && fmaxf(P.barA.v, P.btnA.v) > 0.001f) { /* the Mac's panel, which the bar and the buttons sit in */
    gfx_opacity_push(fmaxf(P.barA.v, P.btnA.v));
    gfx_offset_push(0, P.btnY.v);
    lglass_shell(og.px, og.py, og.pw, og.ph, 30, RGBA(16, 16, 24, 150), 1);
    gfx_offset_pop();
    gfx_opacity_pop();
  }
  /* the bar: time, buffered, the intro / recap / credits marks, the progress, the knob, the pointer's time and the seek
   * pill */
  if (!form_touch() && P.barA.v > 0.001f) {
    gfx_opacity_push(P.barA.v);
    gfx_offset_push(0, P.barY.v);
    double d = dur();
    double t = P.seekT >= 0 ? P.seekT : video_time();
    float p = d > 0 ? (float)(t / d) : 0;
    if (p < 0)
      p = 0;
    if (p > 1)
      p = 1;
    char c1[16], c2[18];
    fmt_time(t, c1, sizeof c1);
    char r[16];
    fmt_time(d - t, r, sizeof r);
    snprintf(c2, sizeof c2, "-%s", r);
    int f = P.mode == 1 && P.row == 1, sk = P.skOn;
    int hov = MAC_UI && P.hvOn; /* the pointer on the bar: the track thickens, as a Mac's slider does */
    float th = MAC_UI ? (f || sk || hov ? 8 : 5) : 7 + 4 * P.knA.v;
    float tx = og.tx, tw = og.tw, ty = trkC - th / 2;
    text_draw(c1, og.timeL, barTop, og.tsz, 600, WHITE_A(255), 0, 0, ALIGN_LEFT);
    text_draw(c2, og.timeR, barTop, og.tsz, 600, WHITE_A(184), 0, 0, ALIGN_RIGHT);
    gfx_rrect(tx, ty, tw, th, 3, WHITE_A(51));
    float be = d > 0 ? (float)(video_buffered_end() / d) : 0;
    if (be > p)
      gfx_rrect(tx, ty, tw * (be > 1 ? 1 : be), th, 3, WHITE_A(66));
    if (P.skipsOk && d > 0) {
      struct {
        int has;
        double s, e;
      } segs[3] = { { P.intro.has, P.intro.s, P.intro.e },
                    { P.recap.has, P.recap.s, P.recap.e },
                    { P.outro.has, P.outro.s, P.outro.e } };
      for (int i = 0; i < 3; i++)
        if (segs[i].has) {
          float a = (float)(segs[i].s / d), w = (float)((segs[i].e - segs[i].s) / d);
          if (w < 0.004f)
            w = 0.004f;
          gfx_rrect(tx + tw * a, ty, tw * w, th, 3, WHITE_A(128));
        }
    }
    gfx_rrect_h(tx, ty, tw * p, th, 3, ACC, ACC2);
    if (d > 0)
      for (int j = 0; j < P.scenes.n; j++)
        if (P.scenes.at[j] < d) {
          float x = tx + tw * (float)(P.scenes.at[j] / d);
          gfx_rrect(x - 4, ty - 5, 8, th + 10, 4, RGBA(0, 0, 0, 175));
          gfx_rrect(x - 2, ty - 3, 4, th + 6, 2, WHITE_A(245));
        }
    float kx = tx + roundf(tw * p);
    if (P.knA.v > 0.001f) {
      gfx_opacity_push(P.knA.v);
      if (MAC_UI)
        gfx_circle(kx, trkC, f || sk || hov ? 10 : 7, WHITE_A(255));
      else if (f || sk) {
        gfx_circle(kx, trkC, 25, acc_a(0.42f));
        gfx_circle(kx, trkC, 15, WHITE_A(255));
      } else
        gfx_circle(kx, trkC, 9, WHITE_A(255));
      gfx_opacity_pop();
    }
#if SB_SEEK_PREVIEW
    if (d > 0 && (P.seekT >= 0 || P.hvOn))
      preview_draw(P.seekT >= 0 ? kx : tx + tw * P.hvP, ty - 92);
#endif
    if (P.hvA.v > 0.001f && d > 0) {
      char ht[16];
      fmt_time(P.hvP * d, ht, sizeof ht);
      float bw = text_width(ht, 24, 700, 0) + 28, bh = 14 + text_line_height(24),
            bx2 = tx + roundf(tw * P.hvP) - bw / 2, by2 = ty + th - 26 - bh;
      gfx_opacity_push(P.hvA.v);
      gfx_rrect(bx2, by2, bw, bh, 12, RGBA(14, 12, 22, 219));
      gfx_ring(bx2, by2, bw, bh, 12, 1, WHITE_A(36));
      text_draw(ht, bx2 + 14, by2 + 7, 24, 700, WHITE_A(255), 0, 0, ALIGN_LEFT);
      gfx_opacity_pop();
    }
    if (P.skA.v > 0.001f &&
        P.seekTxt[0]) { /* the pill rises and grows from the knob; the number rolls the way it moved */
      float pw = roll_layout(P.seekTxt, P.seekDir) + 32, ph = 12 + L25, pb = ty + th - 34, s = .88f + .12f * P.skS.v;
      gfx_opacity_push(P.skA.v);
      gfx_scale_push(s, s, kx, pb);
      gfx_offset_push(0, 10 * (1 - P.skS.v));
      gfx_rrect(kx - pw / 2, pb - ph, pw, ph, 20, RGBA(18, 15, 26, 199));
      gfx_ring(kx - pw / 2, pb - ph, pw, ph, 20, 1, WHITE_A(31));
      gfx_clip_push(kx - pw / 2, pb - ph, pw, ph);
      roll_draw(kx, pb - ph + 6, L25, WHITE_A(240));
      gfx_clip_pop();
      gfx_offset_pop();
      gfx_scale_pop();
      gfx_opacity_pop();
    }
    gfx_offset_pop();
    gfx_opacity_pop();
  }
  /* the buttons: one accent pill slides under the focused one and its name fades in */
  if (!form_touch() && P.btnA.v > 0.001f) {
    gfx_opacity_push(P.btnA.v);
    gfx_offset_push(nudge_x(&P.nudge) * (P.mode == 1 && P.row == 0), P.btnY.v);
    int fi = P.mode == 1 && P.row == 0 ? P.bIdx : -1;
    if (P.mode == 2 && P.tray.kind) {
      int ak = P.tray.kind < 0 ? -P.tray.kind : P.tray.kind;
      fi = btn_index(ak == 1 || ak == 5 ? "eps" : ak == 2 ? "src" : ak == 3 ? "aud" : ak == 6 ? "party" : ak >= 7 ? "tools" : "subs");
    }
    float fa = P.focA.v * fminf(1, kf(P.focFadeAt, .24f, C_EASE, 0));
    {
      static float sv, lx;
      lglass_stretch(&sv, &lx, P.focX.v,
                     app_dt()); /* the lit button: accent glass that stretches as it glides and settles round */
      if (fa > 0.001f && MAC_UI) /* the Mac: a soft round highlight behind the button under the pointer or the keys */
        gfx_rrect(P.focX.v, P.focY.v, P.focW.v, P.focH.v, P.focH.v / 2, WHITE_A((int)(46 * fa)));
      else if (fa > 0.001f) {
        float w0 = P.focW.v, h0 = P.focH.v, sw = w0 * (1 + 0.16f * sv), sh = h0 * (1 - 0.08f * sv),
              px = P.focX.v + w0 / 2 - sw / 2, py = P.focY.v + h0 / 2 - sh / 2;
        lglass_accent(px, py, sw, sh, sh / 2, fa);
      }
    }
    if (MAC_UI && P.tipA.v > 0.001f && P.tip[0]) { /* the button's name in a tooltip over it */
      float tw2 = text_width(P.tip, 20, 600, 0) + 28, th2 = 12 + text_line_height(20), tcx = P.focX.v + P.focW.v / 2,
            tx2 = clampf(tcx - tw2 / 2, 12, W - 12 - tw2), ty2 = P.focY.v - 12 - th2;
      gfx_opacity_push(P.tipA.v);
      gfx_rrect(tx2, ty2, tw2, th2, 10, RGBA(14, 12, 22, 226));
      gfx_ring(tx2, ty2, tw2, th2, 10, 1, WHITE_A(36));
      text_draw(P.tip, tx2 + 14, ty2 + 6, 20, 600, WHITE_A(240), 0, 0, ALIGN_LEFT);
      gfx_opacity_pop();
    } else if (P.tipA.v > 0.001f && P.tip[0]) {
      float ta = P.tipA.v * (P.tipAt && now_() - P.tipAt < .08 ? 0 : fminf(1, kf(P.tipAt, .3f, C_EASE, .08f)));
      int cyc = fi >= 0 && !strcmp(P.btns[fi].id, "asp") &&
                !strcmp(P.tip, P.btns[fi].lb); /* a button that cycles: one dot per choice under its name, the lit one
                                                  gliding on each press */
      if (cyc) { /* the name and its dots centred together in the pill's open part, whatever the name's length */
        float cx = P.focX.v + 70 + (P.focW.v - 70 - 24) / 2;
        int ai = !strcmp(P.aspect, "fill") ? 1 : !strcmp(P.aspect, "zoom") ? 2 : 0;
        text_draw(P.tip, cx, P.focY.v + 38 - text_line_height(24) / 2.0f - 8, 24, 700, col_alpha(ACC_FG, ta), 0, 0,
                  ALIGN_CENTER);
        cycle_dots(0, 3, ai, cx, P.focY.v + 38 + text_line_height(24) / 2.0f + 2, 11, 2.5f, col_alpha(ACC_FG, .3f * ta),
                   col_alpha(ACC_FG, ta), 0);
      } else
        text_draw(P.tip, P.focX.v + 70, P.focY.v + 38 - text_line_height(24) / 2.0f, 24, 700, col_alpha(ACC_FG, ta), 0,
                  0, ALIGN_LEFT);
    }
    for (int i = 0; i < P.nbtn; i++) {
      float sz = P.btns[i].w, x = P.btns[i].x, y = P.btns[i].y;
      int f = i == fi;
      if (!f && !MAC_UI)
        lglass_shell(x, y, sz, sz, sz / 2, RGBA(16, 16, 24, 90), 0.85f); /* glass at rest */
      float isz = P.btns[i].big ? 48 : 34;
      if (MAC_UI)
        isz = P.btns[i].big ? 38 : 28;
      float ix = x + sz / 2 - isz / 2, iy = y + sz / 2 - isz / 2;
      uint32_t ic = f && !MAC_UI ? ACC_FG : WHITE_A(255);
      if (!strcmp(P.btns[i].id, "cc")) {
        cc_icon(ix, iy, isz, ic, f && !MAC_UI ? ACC : RGBA(30, 30, 34, 235));
        continue;
      }
      icon_draw(!strcmp(P.btns[i].id, "pp") ? (paused() ? "p_play" : "p_pause") : P.btns[i].icon, ix, iy, isz, ic);
    }
    gfx_offset_pop();
    gfx_opacity_pop();
  }
  /* the prompts: the skip pill, the credits buttons, the next-up card */
  PG.prompt = 0;
  const PPrompt *pr = P.prompt.k ? &P.prompt : &P.shown;
  if (P.prA.v > 0.001f && pr->k) {
    float a = P.prA.v;
    gfx_opacity_push(a);
    gfx_offset_push(nudge_x(&P.nudge) * (P.mode == 3), P.prY.v);
    float pb = P.prB.v, rm = 72 + 40 * fminf(1, fmaxf(0, (440 - pb) / 336)); /* off the edges: further in alone, in line
                                                                                with the buttons when they show */
    PG.prompt = a > 0.5f && P.prompt.k;
    PG.card = 0;
    PG.npr = 0;
    if (pr->k == PR_DV_ATMOS) {
      const char *title = T("This playback route didn’t report Atmos");
      const char *detail = T("Keep Dolby Vision or try the original HDR10 picture for Atmos.");
      float w = fmaxf(720, text_width(detail, 24, 400, 0) + 64), y = H / 2 + 8;
      lglass_shell((W - w) / 2, y - 106, w, 202, 32, RGBA(18, 16, 28, 245), 1);
      text_draw(title, W / 2, y - 83, 30, 700, WHITE_A(255), 0, w - 64, ALIGN_CENTER);
      text_draw(detail, W / 2, y - 42, 24, 400, WHITE_A(225), 0, w - 64, ALIGN_CENTER);
      float bw = (w - 80) / 2, x = (W - w) / 2 + 32;
      for (int i = 0; i < 2; i++) {
        int focus = i == pr->idx;
        if (focus)
          lglass_accent(x, y, bw, 64, 32, 1);
        else
          lglass_shell(x, y, bw, 64, 32, RGBA(28, 26, 38, 220), 1);
        text_draw(pr->b[i].lb, x + bw / 2, y + (64 - text_line_height(24)) / 2, 24, 700, focus ? ACC_FG : WHITE_A(255),
                  0, bw - 20, ALIGN_CENTER);
        PG.prX[i] = x;
        PG.prY[i] = y + P.prY.v;
        PG.prW[i] = bw;
        PG.prH[i] = 64;
        x += bw + 16;
      }
      PG.npr = 2;
    } else if (pr->k == 3 && P.next.has) {
      /* Use the widest countdown throughout so the image and hit box stay
         still as the timer ticks. Allow room for both localized key hints. */
      static UMemo upU;
      const char *up = um_upper(&upU, next_episode_label());
      float heading = text_width(up, 24, 800, 1.6f);
      if (pr->autoN)
        heading += 28 + text_width(T1("Starts in {n} s", "n", "10"), 24, 600, 0);
      float hints = 2 * (38 + 10) + 28 + text_width(next_episode_label(), 22, 600, 0) +
                    text_width(T("Watch credits"), 22, 600, 0);
      float cw = fminf(W - 2 * rm, fmaxf(540, 48 + ceilf(fmaxf(hints, heading)))), cx = W - rm - cw;
      float artH = 286, lh2 = text_line_height(24);
      static TMemo ovW;
      float ovn = P.next.ov[0] ? tm_wrap(&ovW, P.next.ov, cw - 44, 2, 24, 400, 0) : 0;
      float ch = 16 + artH + 18 + lh2 + 6 + text_line_height(30) + (ovn ? 6 + ovn * 33 : 0) + 18 + 36 + 18;
      float cy = H - pb - ch;
      PG.card = 1;
      PG.prX[0] = cx;
      PG.prY[0] = cy;
      PG.prW[0] = cw;
      PG.prH[0] = ch;
      lglass_shell(cx, cy, cw, ch, 28, RGBA(14, 12, 22, 238), 1);
      if (P.mode == 3 || P.mode == 0) /* OK plays it: lit as the other prompts are */
        gfx_ring_out(cx, cy, cw, ch, 28, 4, acc_a(0.9f));
      float ax = cx + 16, ay = cy + 16;
      const char *th = P.next.thumb[0] ? P.next.thumb : mix.queue.count ? "" : P.bg;
      GLuint t = th[0] ? img_get_shaped(th, (int)(cw - 32), (int)artH, 18, 1) : 0;
      ph_picture(t, ax, ay, cw - 32, artH, 18, WHITE_A(255));
      if (pr->autoN) {
        float k = fill_ease((now_() - pr->t0) / 10);
        gfx_clip_push(ax, ay + artH - 6, (cw - 32) * k, 6);
        gfx_rrect(ax, ay + artH - 24, cw - 32, 24, 18, ACC2);
        gfx_clip_pop();
      }
      float y = ay + artH + 18;
      float w = text_draw(up, ax + 6, y, 24, 800, ACC2, 1.6f, 0, ALIGN_LEFT);
      if (pr->autoN) {
        int left = (int)(10 - (now_() - pr->t0) + 0.999);
        if (left < 0)
          left = 0;
        char n[16];
        snprintf(n, sizeof n, "%d", left);
        /* (the dot by itself: inside the line, a right-to-left language would put it at the far end) */
        gfx_circle(ax + 6 + w + 13, y + lh2 / 2, 2.2f, WHITE_A(200));
        text_draw(T1("Starts in {n} s", "n", n), ax + 6 + w + 28, y, 24, 600, WHITE_A(236), 0, 0, ALIGN_LEFT);
      }
      y += lh2 + 6;
      {
        float sw = text_draw(P.next.se, ax + 6, y, 30, 800, WHITE_A(255), -0.3f, 0, ALIGN_LEFT);
        if (P.next.title[0] && !P.next.se[0]) {
          text_draw(P.next.title, ax + 6, y, 30, 800, WHITE_A(255), -0.3f, cw - 44, ALIGN_LEFT);
        } else if (P.next.title[0]) {
          static TMemo mdW;
          float dw = tm_width(&mdW, "·", 30, 800, 0);
          text_draw("·", ax + 6 + sw + 12, y, 30, 800, WHITE_A(102), 0, 0, ALIGN_LEFT);
          text_draw(P.next.title, ax + 6 + sw + 12 + dw + 12, y, 30, 800, WHITE_A(255), -0.3f, cw - 44 - sw - 24 - dw,
                    ALIGN_LEFT);
        }
        y += text_line_height(30);
      }
      if (ovn) {
        text_draw_wrapped(P.next.ov, ax + 6, y + 6 + (33 - text_line_height(24)) / 2, cw - 44, 2, 24, 400, WHITE_A(216),
                          0, ALIGN_LEFT, 33);
        y += 6 + ovn * 33;
      }
      y += 18;
      {
        float hx = ax + 6, cy2 = y + 18;
        hx += key_hint(hx, cy2, K_OK, next_episode_label(), WHITE_A(255), 0) + 28;
        key_hint(hx, cy2, K_BACK, T("Watch credits"), WHITE_A(255), 0);
      }
    } /* the remote's keys, as everywhere */

    else {
      float x = W - rm;
      int focus = P.mode == 3 || P.mode == 0; /* (OK presses it either way) */
      for (int i = pr->nbtn - 1; i >= 0; i--) {
        const char *ic = !strcmp(pr->b[i].id, "next") ? "p_next" : !strcmp(pr->b[i].id, "skip") ? "p_skip" : NULL;
        static TMemo prW[2];
        float tw2 = tm_width(&prW[i & 1], pr->b[i].lb, 26, 700, 0), w = 2 + 64 + tw2 + (ic ? 42 : 0), h = 74;
        x -= w;
        float y = H - pb - h;
        int f = focus && i == pr->idx;
        int cnt = (pr->k == 1 || pr->k == 2) && pr->autoN; /* skip intro / recap counting down: the accent fills it from
                                                              the left behind the words, then it skips */
        if (f && !cnt)
          lglass_accent(x, y, w, h, 37, 1);
        else
          lglass_shell(x, y, w, h, 37, RGBA(18, 16, 28, 222), 1); /* glass: lit in the accent when focused */
        float fw = 0; /* how much of it is lit */
        if (cnt) {
          float k = fill_ease((now_() - pr->t0) / pr->adur);
          if (k > 0) {
            fw = h + (w - h) * k;
            gfx_opacity_push(fminf(1, k * 6));
            gfx_clip_push(x, y, fw, h);
            lglass_accent(x, y, w, h, 37, 1);
            gfx_clip_pop();
            gfx_opacity_pop();
          }
        } /* a pill growing out of its left end, eased */
        if (f)
          gfx_ring_out(x, y, w, h, 37, 4, acc_a(0.38f));
        if (pr->autoN && !strcmp(pr->b[i].id, "next")) {
          float k = fill_ease((now_() - pr->t0) / 10);
          if (k > 0) {
            gfx_opacity_push(fminf(1, k * 6));
            gfx_rrect(x, y, h + (w - h) * k, h, 37, WHITE_A(71));
            gfx_opacity_pop();
          }
        }
        if (i < 2) {
          PG.prX[i] = x;
          PG.prY[i] = y;
          PG.prW[i] = w;
          PG.prH[i] = h;
          if (PG.npr < i + 1)
            PG.npr = i + 1;
        }
        /* the words are dark on the lit part and white on the glass, changing over at its edge as it grows */
        for (int lit = 0; lit < 2; lit++) {
          float x0 = lit ? x : x + fw, w1 = lit ? (cnt ? fw : w) : w - fw, tx2 = x + 33;
          if (w1 <= 0 || (lit ? !f : f && !cnt))
            continue;
          gfx_clip_push(x0, y, w1, h);
          if (ic) {
            icon_draw(ic, tx2, y + 22, 30, lit ? ACC_FG : WHITE_A(255));
            tx2 += 42;
          }
          text_draw(pr->b[i].lb, tx2, y + (h - text_line_height(26)) / 2, 26, 700, lit ? ACC_FG : WHITE_A(255), 0, 0,
                    ALIGN_LEFT);
          gfx_clip_pop();
        }
        x -= 16;
      }
    }
    gfx_offset_pop();
    gfx_opacity_pop();
  }
  dly_draw();
  lglass_light(0);
}
/* a countdown's fill: eases in and out (sine), so it starts and lands softly */
static float fill_ease(double t) {
  if (t <= 0)
    return 0;
  if (t >= 1)
    return 1;
  return (float)(0.5 - 0.5 * cos(t * 3.14159265358979));
}
/* ---- the tray: sized by what it shows (never more than 60 % of the width), glass, over the buttons' side ---- */
static float item_w(TItem *it, int ak) {
  if (it->ww > 0)
    return it->ww; /* measured on the first frame it shows */
  if (it->k == 0)
    return it->ww = 20 + text_width(it->lb, 24, 400, 0) + (it->spin ? 34 : 0);
  if (it->k == 2)
    return 336;
  if (it->k == 3)
    return 400;
  float tw = text_width(it->lb, 27, 700, 0),
        sw = it->sub[0] ? text_width(it->sub, 23, 600, 0) : 0; /* (a chip's two lines: the wider one) */
  /* the chip drawing gives text x + 20 + tick to x + w - 26 - 4 (less value and swatch): match it, plus 8 of air */
  float w = 20 + (it->tool ? 0 : 36) + (tw > sw ? tw : sw) + (it->vl[0] ? 16 + text_width(it->vl, 22, 700, 0) : 0) +
            (it->sw ? 14 + 22 : 0) + 26 + 4 + 8;
  (void)ak;
  return it->ww = w < 240 ? 240 : w;
}
/* the "Playing" tag, upper-cased and measured once per language */
static const char *playing_tag(float *nw) {
  static char now[32];
  static float w;
  static unsigned lg;
  if (lg != i18n_gen()) {
    lg = i18n_gen();
    snprintf(now, sizeof now, "%s", T("Playing"));
    text_upper(now, sizeof now);
    w = 26 + text_width(now, 20, 800, 1);
  }
  *nw = w;
  return now;
}
static float item_h(TItem *it) {
  if (it->k == 0)
    return 36 + text_line_height(24);
  if (it->k == 3)
    return 196;
  if (it->k == 2) {
    if (!it->hh) {
      int n = it->ov[0] ? text_wrap_count(it->ov, 300, 2, 22, 400, 0) : 0;
      it->hh = 189 + 14 + 30 + (it->sub[0] ? 4 + text_line_height(22) : 0) + (n ? 8 + n * 30 : 0) + 16;
    }
    return it->hh;
  }
  return 22 + text_line_height(27) + 2 + text_line_height(23) +
         20; /* a chip: every one as tall as one with two lines */
}
static void draw_card(TItem *it, float x, float y, float w, float h, int f) {
  int on = it->on;
  uint32_t base = f ? ((it->k == 2 || (it->k == 3 && on) || it->k == 4) ? WHITE_A(18) : 0)
                    : WHITE_A(11); /* rows: .045; focused: the plate shows through (.07 on some kinds) */
  if (it->k == 0) {
    float tx = x + 10;
    if (it->spin) {
      float cx = x + 10 + 11, cy = y + 18 + 13;
      gfx_ring(cx - 11, cy - 11, 22, 22, 11, 3, WHITE_A(51));
      float ph = clock_ph(0.9) * 6.2832f;
      for (int i = 0; i <= 8; i++) {
        float an = ph - 2.356f + 1.5708f * i / 8;
        gfx_circle(cx + cosf(an) * 9.5f, cy + sinf(an) * 9.5f, 1.5f, ACC2);
      }
      tx += 34;
    }
    text_draw(it->lb, tx, y + 18, 24, 400, WHITE_A(184), 0, 0, ALIGN_LEFT);
    return;
  }
  if (base)
    gfx_rrect(x, y, w, h, 20, base);
  if (it->k == 3 && on && !f)
    gfx_ring(x, y, w, h, 20, 2, acc_a(0.7f));
  if (it->k == 2) {
    float th = 189;
    GLuint t = it->th[0] ? img_get_shaped(it->th, (int)w, (int)th + 20, 20, 1) : 0;
    if (!t && (!it->th[0] || img_shaped_failed(it->th, (int)w, (int)th + 20, 20, 1)) && P.bg[0])
      t = img_get_shaped(P.bg, (int)w, (int)th + 20, 20, 1);
    gfx_clip_push(x, y, w, th);
    ph_picture(t, x, y, w, th + 20, 20, WHITE_A(255));
    gfx_clip_pop(); /* rounded at the top only: the lower corners are cut square */
    if (on) {
      float nw;
      const char *now = playing_tag(&nw);
      gfx_rrect(x + 12, y + 12, nw, 8 + text_line_height(20), 11, ACC);
      text_draw(now, x + 12 + 13, y + 12 + 4, 20, 800, ACC_FG, 1, 0, ALIGN_LEFT);
    }
    float ty = y + th + 14;
    text_draw(it->lb, x + 18, ty + (30 - text_line_height(24)) / 2, 24, 700, WHITE_A(255), 0, w - 36, ALIGN_LEFT);
    ty += 30;
    if (it->sub[0]) {
      text_draw(it->sub, x + 18, ty + 4, 22, 600, WHITE_A(184), 0, w - 36, ALIGN_LEFT);
      ty += 4 + text_line_height(22);
    }
    if (it->ov[0])
      text_draw_wrapped(it->ov, x + 18, ty + 8 + (30 - text_line_height(22)) / 2, w - 36, 2, 22, 400, WHITE_A(191), 0,
                        ALIGN_LEFT, 30);
    return;
  }
  if (it->k == 3) {
    gfx_clip_push(x, y, w, h);
    int n = text_draw_wrapped(it->lb, x + 22, y + 20, w - 44, 2, 24, 700, WHITE_A(255), 0, ALIGN_LEFT, 24 * 1.25f);
    if (it->ov[0])
      text_draw_wrapped(it->ov, x + 22, y + 20 + n * 24 * 1.25f + 8, w - 44, 3, 22, 400, WHITE_A(191), 0, ALIGN_LEFT,
                        30);
    if (on) {
      float nw;
      const char *now = playing_tag(&nw);
      gfx_rrect(x + w - 16 - nw, y + h - 14 - 8 - text_line_height(20), nw, 8 + text_line_height(20), 11, ACC);
      text_draw(now, x + w - 16 - nw + 13, y + h - 14 - 4 - text_line_height(20), 20, 800, ACC_FG, 1, 0, ALIGN_LEFT);
    }
    gfx_clip_pop();
    return;
  }
  /* a chip (audio): tick, name, its language, value */
  float tx = x + 20;
  if (!it->tool) {
    if (on)
      icon_draw("check", tx + 1, y + h / 2 - 11, 22, col_alpha(ACC2, TM.rowChk.v));
    tx += 24 + 12;
  }
  float right = x + w - 26;
  if (it->vl[0]) {
    if (it->vw <= 0)
      it->vw = text_width(it->vl, 22, 700, 0);
    float vw = it->vw;
    text_draw(it->vl, right, y + h / 2 - text_line_height(22) / 2.0f, 22, 700, ACC3, 0, 0, ALIGN_RIGHT);
    right -= vw + 16;
  }
  if (it->sw) {
    gfx_circle(right - 11, y + h / 2, 11, it->sw);
    gfx_ring(right - 22, y + h / 2 - 11, 22, 22, 11, 2, BLACK_A(77));
    right -= 22 + 14;
  }
  float L1 = text_line_height(27), L2 = text_line_height(23);
  if (it->sub[0]) {
    float ty = y + (h - L1 - 2 - L2) / 2;
    text_draw(it->lb, tx, ty, 27, 700, WHITE_A(255), 0, right - tx - 4, ALIGN_LEFT);
    text_draw(it->sub, tx, ty + L1 + 2, 23, 600, WHITE_A(173), 0, right - tx - 4, ALIGN_LEFT);
  } else
    text_draw(it->lb, tx, y + h / 2 - L1 / 2, 27, 700, WHITE_A(255), 0, right - tx - 4, ALIGN_LEFT);
}
/* the sources: an addon's header (its name, how many, or the spinner while it is asked; plus / minus folds it), its
   rows with a release, format line and source, the lit plate gliding under
   the focus; an addon whose header comes into view is asked then */
static void src_spin(float cx, float cy) {
  gfx_ring(cx - 11, cy - 11, 22, 22, 11, 3, WHITE_A(51));
  float ph = clock_ph(0.9) * 6.2832f;
  for (int i = 0; i <= 8; i++) {
    float an = ph - 2.356f + 1.5708f * i / 8;
    gfx_circle(cx + cosf(an) * 9.5f, cy + sinf(an) * 9.5f, 1.5f, ACC2);
  }
}
static void draw_srcs(float ix, float top, float W) {
  (void)W;
  float RW = SRC_RW, vx = ix + 30, vy = top + 8, vh = SRC_VH;
  int fi = !P.tray.onBtn && P.tray.kind > 0 && src_focusable(SR.idx) ? SR.idx : -1;
  float want = 0;
  if (src_focusable(SR.idx)) {
    want = SR.r[SR.idx].y - 120;
    float mx = SR.tot - 10 - vh;
    if (want > mx)
      want = mx;
    if (want < 0)
      want = 0;
  }
  mo_to(&SR.y, want, .28f, C_OUT, 0);
  PG.src = 1;
  PG.srcX = vx;
  PG.srcTop = vy;
  if (fi >= 0) {
    SRow *r = &SR.r[fi];
    if (SR.plA.v <= 0.001f && !SR.plA.on) {
      mo_set(&SR.plY, r->y);
      mo_set(&SR.plH, r->h);
    } else {
      mo_to(&SR.plY, r->y, .26f, C_OUT, 0);
      mo_to(&SR.plH, r->h, .26f, C_OUT, 0);
    }
    mo_to(&SR.plA, 1, .18f, C_EASE, 0);
  } else
    mo_to(&SR.plA, 0, .18f, C_EASE, 0);
  gfx_clip_push(ix, vy, RW + 60, vh);
  gfx_offset_push(vx, vy - SR.y.v);
  if (SR.plA.v > 0.001f) {
    float py = SR.plY.v, ph = SR.plH.v;
    gfx_opacity_push(SR.plA.v);
    gfx_rrect(0, py, RW, ph, 20, WHITE_A(38));
    gfx_clip_push(0, py, 4, ph);
    gfx_rrect(0, py, RW, ph, 20, ACC2);
    gfx_clip_pop();
    gfx_opacity_pop();
  }
  int ask[16], na = 0;
  float LN = text_line_height(SN_PX), LD = text_line_height(SD_PX);
  /* laid out as the lists open and fold now: a list takes the height it has reached, its rows slide and fade with it */
  float ly = 0, bTop = 0, bT0 = 0, al = 1, sl = 0;
  int clip = 0;
  for (int i = 0; i < SR.n; i++) {
    SRow *r = &SR.r[i];
    float y, h = r->h;
    int f = i == fi;
    if (r->k == 5 || r->g < 0) {
      if (r->k == 5 && i)
        ly += 14;
      y = ly;
      ly += h + 10;
      if (r->k == 5) {
        __typeof__(P.srcs.g[0]) *g = &P.srcs.g[r->g];
        bTop = ly;
        bT0 = r->y + h + 10;
        ly += g->bh.v;
        al = g->fa.v * g->ia.v;
        sl = -18 * (1 - g->fa.v);
        clip = g->bh.on || g->fa.on || g->leaving;
      }
    } else
      y = bTop + (r->y - bT0) + sl;
    if (y - SR.y.v > vh || y + h - SR.y.v < 0)
      continue;
    int body = r->k != 5 && r->g >= 0;
    if (body && al <= 0.004f)
      continue;
    if (body) {
      gfx_opacity_push(al);
      if (clip)
        gfx_clip_push(0, bTop, RW, P.srcs.g[r->g].bh.v);
    }
#define SRC_NEXT         \
  {                      \
    if (body) {          \
      if (clip)          \
        gfx_clip_pop();  \
      gfx_opacity_pop(); \
    }                    \
    continue;            \
  }
    if (r->k == 5) {
      __typeof__(P.srcs.g[0]) *g = &P.srcs.g[r->g];
      if (g->open && !g->st && na < 16)
        ask[na++] = r->g;
      char up[120];
      snprintf(up, sizeof up, "%s", g->addon.name);
      text_upper(up, sizeof up);
      float ty = y + (h - text_line_height(22)) / 2;
      text_draw(up, 22, ty, 22, 800, f ? WHITE_A(255) : WHITE_A(199), 1.4f, RW - 200, ALIGN_LEFT);
      icon_draw(g->open ? "minus" : "plus", RW - 22 - 24, y + (h - 24) / 2, 24, f ? WHITE_A(255) : WHITE_A(176));
      if (g->st == 1)
        src_spin(RW - 22 - 24 - 20 - 11, y + h / 2);
      else if (g->st == 2) {
        char n[12];
        snprintf(n, sizeof n, "%d", g->n);
        text_draw(n, RW - 22 - 24 - 16, ty, 22, 700, WHITE_A(176), 0, 0, ALIGN_RIGHT);
      }
      continue;
    }
    if (r->k == 1) {
      gfx_rrect(0, y, RW, h, 20, WHITE_A(9));
      ph_text(22, y + 18, (RW - 44) * (r->i ? 0.34f : 0.46f), 1, SN_PX, SN_LH, ALIGN_LEFT);
      ph_text(22, y + 18 + SN_LH + 8, (RW - 44) * (r->i ? 0.62f : 0.78f), 1, SD_PX, SD_LH, ALIGN_LEFT);
      SRC_NEXT
    }
    if (r->k == 0) {
      text_draw(T("No streams found."), 22, y + (h - text_line_height(25)) / 2, 25, 400, WHITE_A(191), 0, RW - 44,
                ALIGN_LEFT);
      SRC_NEXT
    }
    const Stream *st = &P.srcs.g[r->g].items[r->i];
    int on = r->g == SR.playingGroup && r->i == SR.playingItem;
    if (!f)
      gfx_rrect(0, y, RW, h, 20, WHITE_A(11));
    if (on && !f)
      gfx_ring(0, y, RW, h, 20, 2, acc_a(0.7f));
    const char *cache = stream_cache_icon(st);
    float cacheW = cache ? SRC_CACHE_ICO + 10 : 0;
    if (cache)
      icon_draw(cache, 22, y + 18 + (SN_LH - SRC_CACHE_ICO) / 2, SRC_CACHE_ICO, WHITE_A(255));
    const SourceLabel *row = &P.srcs.g[r->g].rows[r->i].label;
    int nl = text_draw_wrapped(row->name, 22 + cacheW, y + 18 + (SN_LH - LN) / 2,
                               RW - 44 - 150 - cacheW, 2, SN_PX, 700, WHITE_A(255), 0, ALIGN_LEFT, SN_LH);
    float ty = y + 18 + (nl ? nl : 1) * SN_LH + 8 + (SD_LH - LD) / 2;
    if (row->badges[0]) {
      text_draw(row->badges, 22, ty, SD_PX, 600, ACC3, 0, RW - 44, ALIGN_LEFT);
      ty += SD_LH;
    }
    if (row->caption[0])
      text_draw(row->caption, 22, ty, SD_PX, TEXT_READING, WHITE_A(202), 0, RW - 44, ALIGN_LEFT);
    if (on) {
      float nw;
      const char *now = playing_tag(&nw);
      gfx_rrect(RW - 18 - nw, y + 18, nw, 8 + text_line_height(20), 11, ACC);
      text_draw(now, RW - 18 - nw + 13, y + 18 + 4, 20, 800, ACC_FG, 1, 0, ALIGN_LEFT);
    }
    SRC_NEXT
  }
#undef SRC_NEXT
  gfx_offset_pop();
  gfx_clip_pop();
  /* more above or below: the list's edges fade */
  if (SR.y.v > 2)
    gfx_rrect_v(ix, vy, RW + 60, 36, 0, col_alpha(NOIR_OBS_BASE, 0.80f), col_alpha(NOIR_OBS_BASE, 0));
  if (ly - 10 - SR.y.v > vh + 2)
    gfx_rrect_v(ix, vy + vh - 36, RW + 60, 36, 0, col_alpha(NOIR_OBS_BASE, 0), col_alpha(NOIR_OBS_BASE, 0.80f));
  for (int j = 0; j < na; j++)
    src_ask(ask[j]); /* (after the drawing: an answer can come at once and lay the list out again) */
}
static float col_item_h(TItem *it) {
  if (it->tool && it->sub[0]) {
    if (it->hh <= 0)
      it->hh = 24 + 23 * 1.25f + 2 + 26 * text_wrap_count(it->sub, 6 + 232 - 18 - 24, 2, 21, 600, 0);
    return it->hh;
  }
  return it->k == 0   ? 24 + text_line_height(23)
         : it->k == 1 ? 58
         : it->tool   ? 30 + 23 * 1.25f
         : it->sub[0] ? 24 + 24 * 1.25f + 2 + text_line_height(21)
                      : 30 + 24 * 1.25f;
}
static void draw_tray(void) {
  int ak = P.tray.kind < 0 ? -P.tray.kind : P.tray.kind;
  PG.tray = 0;
  PG.ntab = 0;
  PG.nrow = 0;
  PG.src = 0;
  if (dialogue_active()) {
    PG.tray = 1;
    PG.x = PG.y = 0;
    PG.w = SB_W;
    PG.h = SB_H;
    dialogue_draw();
    return;
  }
  if (!ak || P.tray.openA.v <= 0.001f)
    return;
  float L24 = text_line_height(24), L30 = text_line_height(30),
        L18 = text_line_height(21); /* (the columns' headings) */
  /* the header: tabs (an episode's sources: its name above them), a title, or nothing */
  float hdH = 0, hdW = 0, tabW[40], tabsW = 0;
  static TMemo tabM[40], ttlM;
  if (P.tray.ntabs) {
    for (int i = 0; i < P.tray.ntabs; i++) {
      tabW[i] = 48 + tm_width(&tabM[i], P.tray.tabs[i], 24, 700, 0);
      tabsW += tabW[i] + 10;
    }
    hdW = tabsW;
    hdH = 20 + L24 + 18;
    if (ak == 5) {
      hdH += L24 + 14;
      hdW = fmaxf(hdW, tm_width(&ttlM, P.tray.title, 24, 800, 0));
    }
  } else if (P.tray.title[0]) {
    hdH = L30 + 18;
    hdW = tm_width(&ttlM, P.tray.title, 30, 800, 0);
  }
  float xs[MAXROW], ws[MAXROW], hs[MAXROW], rowH = 0, rowW = 0;
  if (ak != 4 && ak != 2 && ak != 5)
    for (int i = 0; i < P.tray.n; i++) {
      ws[i] = item_w(&P.tray.row[i], ak);
      hs[i] = item_h(&P.tray.row[i]);
      xs[i] = rowW;
      rowW += ws[i] + (P.tray.row[i].k == 0 ? 0 : 18); /* notes have no margin */
      if (hs[i] > rowH)
        rowH = hs[i];
    }
  int srcs = ak == 2 || ak == 5;
  float colH = 6 + (6 + L18 + 14) + 294 + 4, listH = ak == 4 ? colH : srcs ? SRC_VH : rowH;
  float W = ak == 4 ? 56 + (P.tray.ncols ? P.tray.ncols : 4) * 282 -
                          10 /* the last column as far from the edge as the first */
            : srcs ? SRC_W
                   : fminf(SB_W * 0.6f, 2 + 60 + fmaxf(rowW, hdW)),
        H = 2 + 22 + hdH + 8 + listH + 8 + 20, x = SB_W - 72 - W, y;
  /* every tray takes the size of what is in it, and glides there when that changes (a group folded, a tab switched) */
  {
    static Mo tH, tW;
    static int tk;
    if (tk != ak || P.tray.openA.v < 0.02f) {
      mo_set(&tH, H);
      mo_set(&tW, W);
      tk = ak;
    } else {
      if (fabsf(tH.to - H) > 0.5f)
        mo_to(&tH, H, .26f, C_OUT, 0);
      if (fabsf(tW.to - W) > 0.5f)
        mo_to(&tW, W, .26f, C_OUT, 0);
    }
    static double lt;
    double nw = now_();
    float fdt = lt ? (float)(nw - lt) : 0;
    lt = nw;
    if (fdt > 0.05f)
      fdt = 0.05f;
    mo_tick(&tH, fdt);
    mo_tick(&tW, fdt);
    H = tH.v;
    W = tW.v;
  }
  x = SB_W - 72 - W;
  y = SB_H - 178 - H;
  if (MAC_UI) { /* over the panel, its right edge on the panel's */
    const OsdGeom og = osd_geom();
    x = og.px + og.pw - W;
    y = og.py - 14 - H;
  }
  PG.tray = P.tray.kind > 0 && P.tray.openA.v > 0.5f;
  PG.x = x;
  PG.y = y;
  PG.w = W;
  PG.h = H;
  float sc = P.tray.open.v;
  gfx_opacity_push(P.tray.openA.v);
  gfx_scale_push(sc, sc, P.tray.ox, P.tray.oy);
  gfx_shadow(x, y + 16, W, H, 28, 56, BLACK_A(155));
  gfx_rrect_v(x, y, W, H, 28, col_alpha(NOIR_OBS_TOP, 242 / 255.0f), col_alpha(NOIR_OBS_BASE, 248 / 255.0f));
  gfx_rrect_v(x, y, W, H * 0.36f, 28, WHITE_A(14), WHITE_A(0));
  lglass_rim(x, y, W, H, 28, 0, 0.32f, 1);
  gfx_ring(x, y, W, H, 28, 1.5f, WHITE_A(48));
  gfx_offset_push(nudge_x(&P.nudge) * (P.mode == 2), nudge_y(&P.nudge) * (P.mode == 2));
  float ix = x + 1, cy = y + 1 + 22;
  if (P.tray.ntabs) {
    if (ak == 5) {
      text_draw(P.tray.title, ix + 30, cy, 24, 800, WHITE_A(209), 0, W - 62, ALIGN_LEFT);
      cy += L24 + 14;
    }
    float vw = W - 2 - 60, xt[40], tx = 0;
    for (int i = 0; i < P.tray.ntabs; i++) {
      xt[i] = tx;
      tx += tabW[i] + 10;
    }
    float want = 0;
    if (P.tray.tab < P.tray.ntabs) {
      want = xt[P.tray.tab] + tabW[P.tray.tab] / 2 - vw / 2;
      if (want > tabsW - vw)
        want = tabsW - vw;
      if (want < 0)
        want = 0;
    }
    mo_to(&P.tray.tabsX, want, .25f, C_EASE, 0); /* the chosen tab stays in view */
    float bh = 20 + L24;
    gfx_clip_push(ix + 30, cy, vw, bh);
    /* one pill under the chosen tab, gliding from tab to tab; lit with the accent while the tabs have the focus */
    if (P.tray.tab < P.tray.ntabs) {
      int tf = P.tray.zone == 1 && !P.tray.onBtn && P.tray.kind > 0;
      if (!TM.tabSeen) {
        mo_set(&TM.tabX, xt[P.tray.tab]);
        mo_set(&TM.tabW, tabW[P.tray.tab]);
        mo_set(&TM.tabF, tf);
        TM.tabSeen = 1;
      } else {
        mo_to(&TM.tabX, xt[P.tray.tab], GLIDE_DUR, C_GLIDE, 0);
        mo_to(&TM.tabW, tabW[P.tray.tab], GLIDE_DUR, C_GLIDE, 0);
        mo_to(&TM.tabF, tf, .2f, C_EASE, 0);
      }
      float px = ix + 30 + TM.tabX.v - P.tray.tabsX.v, pw = TM.tabW.v, k = TM.tabF.v;
      if (k < 0.999f)
        gfx_rrect(px, cy, pw, bh, 24, WHITE_A((int)(26 * (1 - k))));
      if (k > 0.001f) {
        gfx_opacity_push(k);
        gfx_rrect(px, cy, pw, bh, 24, ACC);
        gfx_rrect_h(px, cy, pw, bh, 24, WHITE_A(0), WHITE_A(56));
        gfx_ring_out(px, cy, pw, bh, 24, 4, acc_a(0.38f));
        gfx_opacity_pop();
      }
    }
    float pc = ix + 30 + TM.tabX.v - P.tray.tabsX.v + TM.tabW.v / 2;
    for (int i = 0; i < P.tray.ntabs; i++) {
      float bx = ix + 30 + xt[i] - P.tray.tabsX.v;
      PG.tabX[i] = bx;
      PG.tabW[i] = tabW[i];
      PG.tabY = cy;
      PG.tabH = bh;
      PG.ntab = i + 1;
      float u = 1 - fabsf(pc - (bx + tabW[i] / 2)) / tabW[i];
      if (u < 0)
        u = 0; /* the words under the pill take its colours as it passes */
      text_draw(P.tray.tabs[i], bx + tabW[i] / 2, cy + 10, 24, 700,
                col_mix(WHITE_A(191), col_mix(WHITE_A(255), ACC_FG, TM.tabF.v), u), 0, 0, ALIGN_CENTER);
    }
    gfx_clip_pop();
    cy += bh + 18;
  } else if (P.tray.title[0]) {
    text_draw(P.tray.title, ix + 30, cy, 30, 800, WHITE_A(255), 0, W - 62, ALIGN_LEFT);
    cy += L30 + 18;
  }
  float lstTop = cy;
  /* changing tabs: what was shown slides out the other way and fades, the new one comes in from the side of the move */
  float swa = TM.swA.v, swx = TM.swPend ? -TM.swDir * 28 * (1 - swa) : TM.swDir * 28 * (1 - swa);
  int sw = swa < 0.999f;
  if (sw) {
    gfx_opacity_push(swa);
    gfx_offset_push(swx, 0);
  }
  if (ak == 4) { /* subtitles: columns side by side (the page's last one runs a little past the tray's edge) */
    gfx_clip_push(ix, lstTop, W - 2, listH + 16);
    /* the focused column's backdrop glides from column to column */
    {
      int on = P.tray.zone == 2 && P.tray.c < P.tray.ncols;
      float tx = ix + 22 + 5 + P.tray.c * 282;
      if (on && (!TM.colBSeen || TM.colBA.v <= 0.001f)) {
        mo_set(&TM.colBX, tx);
        TM.colBSeen = 1;
      } else if (on)
        mo_to(&TM.colBX, tx, GLIDE_DUR, C_GLIDE, 0);
      mo_to(&TM.colBA, on, .2f, C_EASE, 0);
      if (TM.colBA.v > 0.001f)
        gfx_rrect(TM.colBX.v, lstTop + 8, 272, colH, 22, WHITE_A((int)(10 * TM.colBA.v + .5f)));
    }
    for (int c = 0; c < P.tray.ncols; c++) {
      TCol *col = &P.tray.cols[c];
      int cur = c == P.tray.c && P.tray.zone == 2;
      float colX = ix + 22 + 5 + c * 282, colTop = lstTop + 8;
      float near = 1 - fabsf(TM.colBX.v - colX) / 282;
      if (near < 0)
        near = 0;
      near *= TM.colBA.v;
      static UMemo colU[4][2];
      const char *h2 = um_upper(&colU[c][0], col->title);
      text_draw(h2, colX + 18, colTop + 12, 21, 800, col_mix(WHITE_A(184), ACC2, near), 1.8f, 236, ALIGN_LEFT);
      if (col->vl[0]) {
        const char *v2 = um_upper(&colU[c][1], col->vl);
        float va = TM.vkC == c && !strcmp(TM.vkU, "dly") ? TM.vkA.v : 1;
        text_draw(v2, colX + 254, colTop + 12 + 6 * (1 - va), 21, 800, WHITE_A((int)(255 * va)), 0.5f, 0, ALIGN_RIGHT);
      }
      float clTop = colTop + 6 + 6 + L18 + 14, cinX = colX + 10 + 4, cinY = clTop + 2;
      int cn = col->n < 300 ? col->n : 300;
      float iy = 0, ys[300], hh[300];
      for (int i = 0; i < cn; i++) {
        ys[i] = iy;
        hh[i] = col_item_h(&col->items[i]);
        iy += hh[i] + (col->items[i].k == 0 ? 0 : 10);
      }
      int fi = P.tray.r[c];
      if (fi >= cn)
        fi = -1;
      float want = 0;
      if (fi >= 0 && iy > 290) {
        want = ys[fi] - 145 + hh[fi] / 2;
        if (want > iy - 290)
          want = iy - 290;
        if (want < 0)
          want = 0;
      }
      mo_to(&P.tray.colY[c], -want, .25f, C_EASE, 0);
      PG.colX[c] = cinX + 6;
      PG.colW = 232;
      PG.colTop = clTop;
      PG.colBot = clTop + 294;
      PG.nit[c] = cn;
      for (int i = 0; i < cn; i++) {
        PG.itY[c][i] = cinY + P.tray.colY[c].v + ys[i];
        PG.itH[c][i] = hh[i];
      }
      gfx_clip_push(colX + 10, clTop, 252, 294);
      gfx_offset_push(cinX, cinY + P.tray.colY[c].v);
      int lfa = TM.colA[c].v < 0.999f;
      if (lfa) {
        gfx_opacity_push(TM.colA[c].v);
        gfx_offset_push(0, 10 * (1 - TM.colA[c].v));
      } /* what it lists changed: it fades in */
      /* the column's plate glides to its focused item; moving across columns it fades out here and in there */
      int pon = cur && fi >= 0 && !P.tray.onBtn && col->items[fi].k != 0;
      if (pon) {
        if (P.tray.plA[c].v <= 0.001f && !P.tray.plA[c].on)
          mo_set(&P.tray.plY[c], ys[fi]);
        else
          mo_to(&P.tray.plY[c], ys[fi], .24f, C_OUT, 0);
        mo_to(&P.tray.plA[c], 1, .2f, C_EASE, 0);
      } else
        mo_to(&P.tray.plA[c], 0, .2f, C_EASE, 0);
      if (P.tray.plA[c].v > 0.001f && fi >= 0) {
        float ph = hh[fi];
        gfx_opacity_push(P.tray.plA[c].v);
        gfx_rrect(6, P.tray.plY[c].v, 232, ph, 20, WHITE_A(41));
        gfx_clip_push(6, P.tray.plY[c].v, 4, ph);
        gfx_rrect(6, P.tray.plY[c].v, 232, ph, 20, ACC2);
        gfx_clip_pop();
        gfx_opacity_pop();
      }
      for (int i = 0; i < cn; i++) {
        if (ys[i] + P.tray.colY[c].v > 294 || ys[i] + hh[i] + P.tray.colY[c].v < 0)
          continue; /* only what shows */
        TItem *it = &col->items[i];
        int f = cur && i == fi && !P.tray.onBtn;
        float h = hh[i], yy = ys[i];
        if (it->k == 0) {
          text_draw(it->lb, 14, yy + 12, 23, 400, WHITE_A(184), 0, 224, ALIGN_LEFT);
          continue;
        }
        if (it->k == 1) {
          ph_box(6, yy, 232, 58, 20);
          continue;
        } /* still being found: the waiting look */
        if (!f)
          gfx_rrect(6, yy, 232, h, 20, WHITE_A(18));
        float tx = 6 + (it->tool ? 18 : 14);
        if (!it->tool) {
          if (it->spin) {
            float cx = tx + 12, cy = yy + h / 2;
            gfx_ring(cx - 11, cy - 11, 22, 22, 11, 3, WHITE_A(51));
            float ph = clock_ph(0.9) * 6.2832f;
            for (int q = 0; q <= 8; q++) {
              float an = ph - 2.356f + 1.5708f * q / 8;
              gfx_circle(cx + cosf(an) * 9.5f, cy + sinf(an) * 9.5f, 1.5f, ACC2);
            }
          } /* chosen, its lines still loading: the notes' spinner in place of the tick */
          else if (item_on(it))
            icon_draw("check", tx + 1, yy + h / 2 - 11, 22, col_alpha(ACC2, i == TM.onIdx[c] ? TM.chkA[c].v : 1));
          tx += 24 + 12;
        }
        /* a value that cycles: its dots under it, the lit one gliding along; a value just changed fades up */
        int dk = !it->tool                 ? 0
                 : !strcmp(it->u, "size")  ? 1
                 : !strcmp(it->u, "color") ? 2
                 : !strcmp(it->u, "bg")    ? 3
                                           : 0;
        /* (the value is raised over a swatch; the size, without dots now, sits centred) */
        float va = TM.vkC == c && it->tool && !strcmp(TM.vkU, it->u) ? TM.vkA.v : 1, vy0 = dk >= 2 ? -5 : 0;
        float right = 6 + 232 - 18;
        if (dk >= 2) {
          swatch_draw(dk - 2, dk == 2 ? (color_idx() < 0 ? 0 : color_idx()) : bg_idx(), right - 13, yy + h / 2, 13);
          right -= 26 + 10;
        }
        if (it->vl[0]) {
          if (it->vw <= 0)
            it->vw = text_width(it->vl, 22, 700, 0);
          float vw = it->vw;
          text_draw(it->vl, right, yy + h / 2 - text_line_height(22) / 2.0f + vy0 + 6 * (1 - va), 22, 700,
                    col_alpha(ACC3, va), 0, 0, ALIGN_RIGHT);
          /* (the size has 14 steps: its percentage says it, no dots) */
          right -= vw + 10;
        }
        if (it->sw) {
          gfx_circle(right - 9, yy + h / 2, 9, it->sw);
          gfx_ring(right - 18, yy + h / 2 - 9, 18, 18, 9, 2, BLACK_A(77));
          right -= 18 + 10;
        }
        int px = it->tool ? 23 : 24;
        if (it->sub[0] && it->tool) {
          float ly = yy + 12;
          text_draw(it->lb, tx, ly, px, 700, WHITE_A(255), 0, right - tx - 4, ALIGN_LEFT);
          text_draw_wrapped(it->sub, tx, ly + px * 1.25f + 2, 6 + 232 - 18 - tx, 2, 21, 600, WHITE_A(184), 0,
                            ALIGN_LEFT, 26);
        } /* Auto-sync: what it did, on up to two lines */
        else if (it->sub[0]) {
          float ly = yy + 12;
          text_draw(it->lb, tx, ly, px, 700, WHITE_A(255), 0, right - tx - 4, ALIGN_LEFT);
          text_draw(it->sub, tx, ly + px * 1.25f + 2, 21, 600, WHITE_A(184), 0, 6 + 232 - 18 - tx, ALIGN_LEFT);
        }
        /* an addon's subtitle: its addon under it */
        else
          text_draw(it->lb, tx, yy + h / 2 - text_line_height(px) / 2.0f, px, 700, WHITE_A(255), 0, right - tx - 4,
                    ALIGN_LEFT);
      }
      gfx_offset_pop();
      gfx_clip_pop();
      if (lfa) {
        gfx_offset_pop();
        gfx_opacity_pop();
      }
    }
    gfx_clip_pop();
  } else if (srcs)
    draw_srcs(ix, lstTop, W);
  else { /* a row: the focused card second from the left, a lit plate (and an accent line) behind it */
    gfx_clip_push(ix, lstTop, W - 2, listH + 20);
    float want = P.tray.idx > 0 && P.tray.idx < P.tray.n ? 30 + xs[P.tray.idx - 1] - 8 : 0, mx = 60 + rowW - (W - 2);
    if (want > mx)
      want = mx;
    if (want < 0)
      want = 0;
    mo_to(&P.tray.rowX, want, .3f, C_OUT, 0);
    float ox = ix - P.tray.rowX.v, oy = lstTop + 8;
    PG.nrow = P.tray.n;
    PG.rowY = oy;
    PG.rowH = rowH;
    for (int i = 0; i < P.tray.n; i++) {
      PG.rowX[i] = ox + 30 + xs[i];
      PG.rowW[i] = ws[i];
    }
    int fi = P.tray.zone == 0 && !P.tray.onBtn ? P.tray.idx : -1;
    if (fi >= 0 && fi < P.tray.n && P.tray.row[fi].k != 0) {
      if (!P.tray.ringW) {
        mo_set(&P.tray.ringX, 0);
        mo_set(&P.tray.ringY, 0);
      }
      mo_to(&P.tray.ringX, 30 + xs[fi], .2f, C_OUT, 0);
      P.tray.ringW = ws[fi];
      P.tray.ringH = hs[fi];
      mo_to(&P.tray.ringA, 1, .15f, C_EASE, 0);
    } else
      mo_to(&P.tray.ringA, 0, .15f, C_EASE, 0);
    gfx_offset_push(ox, oy);
    if (P.tray.ringA.v > 0.001f && P.tray.ringW) {
      float rx = P.tray.ringX.v, rw = P.tray.ringW, rh = P.tray.ringH;
      gfx_opacity_push(P.tray.ringA.v);
      gfx_rrect(rx, 0, rw, rh, 20, WHITE_A(33));
      gfx_rrect(rx + rw * 0.22f, rh + 4, rw * 0.56f, 4, 2, ACC2);
      gfx_opacity_pop();
    }
    int rf = TM.rowA.v < 0.999f;
    if (rf) {
      gfx_opacity_push(TM.rowA.v);
      gfx_offset_push(0, 10 * (1 - TM.rowA.v));
    } /* what it lists changed: it fades in */
    for (int i = 0; i < P.tray.n; i++) {
      if (30 + xs[i] - P.tray.rowX.v > W || 30 + xs[i] + ws[i] - P.tray.rowX.v < 0)
        continue;
      draw_card(&P.tray.row[i], 30 + xs[i], 0, ws[i], hs[i], i == fi);
    }
    if (rf) {
      gfx_offset_pop();
      gfx_opacity_pop();
    }
    gfx_offset_pop();
    gfx_clip_pop();
  }
  if (sw) {
    gfx_offset_pop();
    gfx_opacity_pop();
  }
  gfx_offset_pop();
  gfx_scale_pop();
  gfx_opacity_pop();
}
#if SB_PREVIEW
/* development: SB_VID_STILL=<picture address> stands in for the film behind the player, since the preview has no video
   plane. Without it the background stays black. */
static void draw_still(void) {
  const char *still = getenv("SB_VID_STILL");
  GLuint t = still && *still && P.live ? img_get(still, 1920, 1080, NULL) : 0;
  if (t)
    gfx_image(t, 0, 0, SB_W, SB_H, 0, WHITE_A(255), 0, 0, 1, 1);
}
#endif
void player_draw(void) {
  if (!P.open)
    return;
#if SB_PREVIEW
  draw_still();
#endif
  float a = P.in.v;
  gfx_opacity_push(a);
  if (P.live && P.artA.v < 0.999f && !streams_over_video()) {
    draw_osd();
    ph_osd_draw();
    ph_gest_draw();
    draw_tray();
    vol_draw();
  } else if (P.artA.v < 0.999f)
    hand_draw();
  draw_art();
  gfx_opacity_pop();
}
static void chapters_hook(const char *url, int p2p) {
  (void)url;
  (void)p2p;
  P.chapWant = 1;
}
void player_init(void) {
  video_init(SB_APP_ID);
  app_play_hook = player_play;
  player_chapters_hook = chapters_hook;
  if (getenv("SB_PLAY_ALT"))
    player_fallback(getenv("SB_PLAY_ALT")); /* development: the fallback of the SB_PLAY stream */
  if (getenv("SB_PLAY_TRSUB")) {
    TrailerSub t;
    memset(&t, 0, sizeof t);
    snprintf(t.url, sizeof t.url, "%s", getenv("SB_PLAY_TRSUB"));
    snprintf(t.lang, sizeof t.lang, "eng");
    snprintf(t.name, sizeof t.name, "English");
    snprintf(t.kind, sizeof t.kind, "srt");
    player_trailer_subs(&t, 1);
  } /* development: a caption track for an SB_PLAY trailer */
}

/* ---- the pointer in the player: moving brings the controls; pointing at a button, the bar, a prompt or a tray
   card highlights it; a click acts there as OK does: on the bar it seeks to that spot on release (a bubble shows the
   time under the pointer), on the picture it plays / pauses, beside an open tray it puts the tray away (on another
   button: that one acts) ---- */
static int in_box(float x, float y, float bx, float by, float bw, float bh) {
  return x >= bx && x <= bx + bw && y >= by && y <= by + bh;
}
static void ptr_hv(int on, float x) {
  double d = dur();
  on = on && d > 0;
  if (on) {
    const OsdGeom og = osd_geom();
    float tx = og.tx, tw = og.tw, p = (x - tx) / tw;
    P.hvP = p < 0 ? 0 : p > 1 ? 1 : p;
  }
  P.hvOn = on;
}
static void ptr_tray(float x, float y, int down) {
  if (dialogue_active()) {
    const Hit *hit = hit_at(x, y);
    if (hit && !hit->shield) {
      if (hit->focus)
        hit->focus(hit->a, hit->b);
      if (down && hit->act)
        hit->act(hit->a, hit->b);
      else if (down && hit->focus)
        dialogue_key(K_OK, 1);
    }
    return;
  }
  for (int i = 0; i < PG.ntab && i < P.tray.ntabs; i++)
    if (in_box(x, y, PG.tabX[i], PG.tabY, PG.tabW[i], PG.tabH) && x >= PG.x && x <= PG.x + PG.w) {
      if (down && i != P.tray.tab) {
        tray_tab(i);
        P.tray.zone = 1;
      }
      return;
    }
  if (PG.src && src_tray()) {
    if (y < PG.srcTop || y > PG.srcTop + SRC_VH || x < PG.srcX || x > PG.srcX + SRC_RW)
      return;
    float ly = y - PG.srcTop + SR.y.v;
    for (int i = 0; i < SR.n; i++)
      if (ly >= SR.r[i].y && ly <= SR.r[i].y + SR.r[i].h) {
        if (!src_focusable(i))
          return;
        if (down || SR.idx != i || P.tray.onBtn)
          SR.focusPlaying = 0;
        if (SR.idx != i || P.tray.onBtn) {
          SR.idx = i;
          P.tray.onBtn = 0;
        }
        if (down)
          src_choose(i);
        return;
      }
    return;
  }
  if (P.tray.ncols) {
    for (int c = 0; c < P.tray.ncols; c++)
      if (x >= PG.colX[c] && x <= PG.colX[c] + PG.colW) {
        if (y < PG.colTop || y > PG.colBot)
          return;
        for (int i = 0; i < PG.nit[c] && i < P.tray.cols[c].n; i++)
          if (y >= PG.itY[c][i] && y <= PG.itY[c][i] + PG.itH[c][i]) {
            TItem *it = &P.tray.cols[c].items[i];
            if (!focusable(it))
              return;
            if (P.tray.c != c || P.tray.r[c] != i || P.tray.onBtn) {
              P.tray.c = c;
              P.tray.r[c] = i;
              P.tray.onBtn = 0;
              P.tray.zone = 2;
            }
            if (down)
              choose(it);
            return;
          }
        return;
      }
    return;
  }
  if (y < PG.rowY || y > PG.rowY + PG.rowH || x < PG.x || x > PG.x + PG.w)
    return;
  for (int i = 0; i < PG.nrow && i < P.tray.n; i++)
    if (x >= PG.rowX[i] && x <= PG.rowX[i] + PG.rowW[i]) {
      TItem *it = &P.tray.row[i];
      if (!focusable(it))
        return;
      if (P.tray.idx != i || P.tray.zone != 0 || P.tray.onBtn) {
        P.tray.idx = i;
        P.tray.zone = 0;
        P.tray.onBtn = 0;
      }
      if (down)
        choose(it);
      return;
    }
}
/* a desktop: the wheel over the film is its volume (5 a notch, kept for the next film); a pill says how loud */
#if SB_WINDOWED
static int vol_pct(void) {
  int v = atoi(store_get("playerVol", "100"));
  return v < 0 ? 0 : v > 100 ? 100 : v;
}
#endif
void player_wheel(float dy) {
#if SB_WINDOWED
  if (dialogue_active()) {
    if (!DS.keyboard.open && dy && (dy < 0 || DS.index))
      dialogue_key(dy < 0 ? K_DOWN : K_UP, 1);
    return;
  }
  if (!P.open || P.closing)
    return;
  int v = vol_pct() + (int)lroundf(dy * 5);
  if (dy > 0 && v == vol_pct())
    v++;
  if (dy < 0 && v == vol_pct())
    v--;
  v = v < 0 ? 0 : v > 100 ? 100 : v;
  char b[8];
  snprintf(b, sizeof b, "%d", v);
  store_set("playerVol", b);
  video_set_volume(v, 0);
  P.volUntil = now_() + 1.2;
#else
  (void)dy;
#endif
}
static void vol_tick(void) {
#if SB_WINDOWED
  int hm = video_has_media();
  if (hm && !P.volHm)
    video_set_volume(vol_pct(), 0);
  P.volHm = hm; /* each load starts at 100: the film's own level again */
  mo_to(&P.volA, now_() < P.volUntil ? 1 : 0, .16f, C_EASE, 0);
#endif
}
static void vol_draw(void) {
#if SB_WINDOWED
  if (P.volA.v <= 0.001f)
    return;
  int v = vol_pct();
  float w = 360, h = 64, x = SB_W / 2 - w / 2, y = 64;
  gfx_opacity_push(P.volA.v);
  gfx_rrect(x, y, w, h, h / 2, RGBA(14, 12, 22, 219));
  gfx_ring(x, y, w, h, h / 2, 1, WHITE_A(36));
  icon_draw("p_aud", x + 22, y + 14, 36, WHITE_A(v ? 230 : 110));
  float bx = x + 76, bw = w - 76 - 90, by = y + h / 2 - 4;
  gfx_rrect(bx, by, bw, 8, 4, WHITE_A(46));
  if (v > 0)
    gfx_rrect(bx, by, bw * v / 100.0f, 8, 4, WHITE_A(240));
  char t[8];
  snprintf(t, sizeof t, "%d", v);
  text_draw(t, x + w - 26, y + (h - text_line_height(26)) / 2, 26, 700, WHITE_A(255), 0, 0, ALIGN_RIGHT);
  gfx_opacity_pop();
#endif
}
/* the focused button is a pill, its name beside the icon, and all of the pill takes the pointer (#34: the icon alone
   did, so a click on the name fell through to the picture: play / pause). The pill's width is the gap opened between
   this button and the next as they slide, so it follows the slide and stops short of the next icon even when the focus
   moves mid-slide. The last button of the left group keeps its icon: nothing after it shows where its pill ends */
static float btn_ptr_w(int i) {
  float w = P.btns[i].w;
  if (i != P.bIdx || i == P.nL - 1)
    return w;
  float next_dx = i + 1 < P.nbtn ? P.btns[i + 1].dx.v : 0;
  return w + fmaxf(0, next_dx - P.btns[i].dx.v);
}
void player_ptr(int type, float x, float y) {
  P.subHold = 0;
  if (type == 1)
    P.backUntil = 0;
  if (type == 1 && P.open && !P.closing && P.failed && !form_touch()) {
    player_key(K_OK, 1); /* the failure screen's one action */
    return;
  }
  if (!P.open || P.closing || !P.live || lv_active(&P.lv))
    return; /* the art is up (resolving): nothing to point at */
  if (P.prompt.k == PR_DV_ATMOS) {
    for (int i = 0; PG.prompt && i < PG.npr; i++)
      if (in_box(x, y, PG.prX[i], PG.prY[i], PG.prW[i], PG.prH[i])) {
        P.prompt.idx = i;
        if (type == 1)
          prompt_go(i);
        break;
      }
    return;
  }
  const OsdGeom og = osd_geom();
  float L25 = og.barL,
        barTop = og.barTop; /* the bar's row, its times included (the track alone is a few pixels high) */
  int onBar = y >= barTop - (MAC_UI ? 8 : 0) && y <= barTop + L25 + (MAC_UI ? 8 : 0),
      onBtns = y >= og.rowTop && y <= og.rowTop + og.rowH;
  if (MAC_UI) { /* the panel only: the bar and the buttons are not where the TV's are, the picture is the rest */
    int inPanel = x >= og.px && x <= og.px + og.pw && y >= og.py && y <= og.py + og.ph;
    onBar = onBar && inPanel;
    onBtns = onBtns && inPanel;
  }
#if SB_WINDOWED
  /* a desktop: the knob follows a held button anywhere on the screen (the bar shows where it will go), the seek on
   * release */
  if (type == 0 && P.barDown) {
    ptr_hv(1, x);
    double d = dur();
    if (d > 0) {
      P.seekT = P.hvP * d;
      P.seekCommitAt = now_() + 1e6;
    }
    arm_hide();
    return;
  }
  if (type == 2) {
    if (P.barDown) {
      ptr_hv(1, x);
      double d = dur();
      if (d > 0) {
        P.seekT = P.hvP * d;
        commit_seek();
      }
      ptr_hv(onBar, x);
    }
    P.barDown = 0;
    return;
  }
#else
  if (type == 2) {
    if (P.barDown && onBar) {
      ptr_hv(1, x);
      double d = dur();
      if (d > 0) {
        P.seekT = P.hvP * d;
        commit_seek();
      }
    }
    P.barDown = 0;
    return;
  } /* the bar seeks on release, where the pointer is then */
#endif
  int down = type == 1;
  if (P.mode == 4) { /* the delay card: its buttons; elsewhere the picture stays as it is */
    if (DG.h > 0 && y >= DG.y && y <= DG.y + DG.h)
      for (int i = 0; i < 4; i++)
        if (x >= DG.x[i] && x <= DG.x[i] + DG.w[i]) {
          if (P.dlyF != i) {
            P.dlyF = i;
            mo_to(&P.dlyR, (float)i, .18f, C_OUT, 0);
          }
          if (down)
            dly_act(i);
          return;
        }
    return;
  }
  if (P.mode == 2) {
    if (PG.tray && in_box(x, y, PG.x, PG.y, PG.w, PG.h)) {
      ptr_tray(x, y, down);
      return;
    }
    if (down) {
      int ak = P.tray.kind < 0 ? -P.tray.kind : P.tray.kind, ob = btn_index(ak == 1 || ak == 5 ? "eps"
                                                                            : ak == 2          ? "src"
                                                                            : ak == 6          ? "party"
                                                                            : ak >= 7          ? "tools"
                                                                            : ak == 3          ? "aud"
                                                                                               : "subs");
      close_tray();
      if (onBtns)
        for (int i = 0; i < P.nbtn; i++)
          if (i != ob && x >= P.btns[i].x && x <= P.btns[i].x + P.btns[i].w) {
            P.row = 0;
            P.bIdx = i;
            act(P.btns[i].id);
            break;
          }
    }
    return;
  }
  if (P.prompt.k && PG.prompt) { /* skip intro / recap, the next-up card (all of it) */
    int pi = -1;
    if (PG.card) {
      if (in_box(x, y, PG.prX[0], PG.prY[0], PG.prW[0], PG.prH[0]))
        pi = P.prompt.nbtn - 1;
    } else
      for (int i = 0; i < PG.npr && i < P.prompt.nbtn; i++)
        if (in_box(x, y, PG.prX[i], PG.prY[i], PG.prW[i], PG.prH[i]))
          pi = i;
    if (pi >= 0) {
      if (P.mode != 3 || P.prompt.idx != pi) {
        if (P.mode == 0)
          show_osd(1);
        P.mode = 3;
        P.prompt.idx = pi;
      }
      ptr_hv(0, x);
      if (down)
        prompt_go(pi);
      return;
    }
  }
  if (P.mode == 0 || P.mode == 3) {
    if (P.mode == 3)
      P.mode = 0;
    show_osd(1);
  } else
    arm_hide(); /* moving brings the controls */
  if (onBtns)
    for (int i = 0; i < P.nbtn; i++)
      if (x >= P.btns[i].x && x <= P.btns[i].x + btn_ptr_w(i)) {
        if (P.row != 0 || P.bIdx != i) {
          P.row = 0;
          P.bIdx = i;
        }
        ptr_hv(0, x);
        if (down)
          act(P.btns[i].id);
        return;
      }
  if (onBar) {
    if (P.row != 1)
      P.row = 1;
    ptr_hv(1, x);
    if (down) {
      P.barDown = 1;
#if SB_WINDOWED
      {
        double d = dur();
        if (d > 0) {
          P.seekT = P.hvP * d;
          P.seekCommitAt = now_() + 1e6;
        }
      }
#endif
    }
    return;
  } /* the bar, its times included */
  ptr_hv(0, x);
#if SB_WINDOWED
  if (!down && P.mode == 1)
    P.hideAt = now_() + 2.5; /* over the picture, not a control: the controls go sooner than after a key */
#endif
  if (down) {
    if (P.seekT >= 0)
      commit_seek();
    else
      toggle();
    show_osd(1);
  } /* the picture: play / pause */
}

/* ---- a phone's fingers (core/form.h; the film is sideways, the canvas the TV's): a tap shows or hides the controls,
   the big buttons in the middle step back 10 s, play or pause and step on 10 s, a double tap on the left or right
   third steps back or on (each further tap adds a step), the bar is dragged to a place, Back is at the top left;
   the trays, the buttons' row and the prompts take a tap as a click (player_ptr).
   A double tap is timed as Android times one: the second finger lands within 300 ms of the first one lifting, on the
   events' own clock (a slow frame, such as the one that brings the controls in, must not stretch the gap) ---- */
#define DTAP_MS 300
static struct {
  int down, moved, onBar, barLater, lastSide, osdBefore, quick, menuDrag;
  float x0, y0, ylast, acc, menuOff0;
  unsigned lastUpMs, downMs, gapMs; /* when the last tap on the film lifted (0: no tap to follow); this finger's landing
                                       and how long after that lift */
} TP;
#define DTAP_HOLD_MS 450 /* a second finger left down this long is a press, not a tap */
static int ph_side(float x) {
  return x < SB_W / 3 ? -1 : x > SB_W * 2 / 3 ? 1 : 0;
}
static float tdp(void) {
  float s = gfx_scale();
  return s > 0 ? form_density() / s : 1;
} /* layout units per dp */
/* ---- a phone's controls (core/form.h): one table of rectangles, PHG, filled by ph_geo() from the canvas, the dp and
   the system's insets. The drawing and the finger's hit tests both read it, nothing else holds a number. Sizes are in
   dp (tdp() layout units each); the mockups in so/phone-player-mockups are the reference ---- */
typedef struct {
  float x, y, w, h;
} PhR;
#define PH_ACTS 8
#define PH_ROWS 12
static struct PhGeo {
  float d, W, H, sl, sr, gb; /* a dp, the canvas, the sides (cutouts) and the bottom gesture inset */
  PhR back, more, rw, pp, ff, band, chip, panel;
  float topY, titleX, titleW, cy, barX, barW, barCy, timesY, k;
  int nact;
  struct {
    PhR r;
    const char *id, *icon;
    char lb[48];
    int iconOnly;
  } act[PH_ACTS];
  int nrow; /* the menu's rows: its own, then what the row had no room for */
  struct {
    PhR r;
    const char *id;
    char lb[48];
    int on;
  } row[PH_ROWS];
} PHG;
static const float PH_RATES[6] = {
  1, 1.25f, 1.5f, 2, 0.5f, 0.75f
}; /* a tap on Speed steps through them in this order */
static void ph_rate_sync(void) {
  P.partyRate = 0;
  video_set_rate(PH_RATES[P.rateI]);
}
static float party_rate(void) {
  return P.partyRate > 0 ? P.partyRate : PH_RATES[P.rateI];
}
void player_party_set_rate(float rate) {
  if (P.open && !P.closing && video_rate_supported() && video_set_rate(rate))
    P.partyRate = rate;
}
void player_party_reset_rate(void) {
  if (P.partyRate > 0)
    ph_rate_sync();
}
static int ph_px(float sp) {
  return (int)(sp * tdp() + 0.5f);
}
static int ph_hit(const PhR *r, float x, float y) {
  return x >= r->x && x <= r->x + r->w && y >= r->y && y <= r->y + r->h;
}
static void ph_rate_text(char *out, size_t cap) {
  float r = PH_RATES[P.rateI];
  if (r == (int)r)
    snprintf(out, cap, "%d×", (int)r);
  else if (r * 10 == (int)(r * 10))
    snprintf(out, cap, "%.1f×", r);
  else
    snprintf(out, cap, "%.2f×", r);
}
/* a label's width, kept for each place in the row until its words or the language change */
static float ph_lw(int slot, const char *lb) {
  static struct {
    char lb[48];
    float w;
    unsigned gen;
  } c[PH_ACTS + PH_ROWS];
  if (c[slot].gen != i18n_gen() || strcmp(c[slot].lb, lb)) {
    c[slot].gen = i18n_gen();
    snprintf(c[slot].lb, sizeof c[slot].lb, "%s", lb);
    c[slot].w = text_width(lb, ph_px(13), 500, 0);
  }
  return c[slot].w;
}
static int ph_audio_n(void) { /* the tracks in the file, asked twice a second at most */
  static double at;
  static int n;
  if (now_() - at > 0.5 || now_() < at) {
    AudioTracks tracks;
    audio_read(&tracks);
    n = tracks.nFile ? tracks.nFile : tracks.nNative;
    at = now_();
  }
  return n;
}
/* the action row's candidates in the order the spec gives (then what the row can't hold, Sources first, Speed, the
   picture size) */
static const char *ph_item_label(const char *id, char *buf, size_t cap) {
  if (!strcmp(id, "spd")) {
    char r[16];
    ph_rate_text(r, sizeof r);
    snprintf(buf, cap, "%s (%s)", T("Speed"), r);
  } else if (!strcmp(id, "lock"))
    snprintf(buf, cap, "%s", T("Lock"));
  else if (!strcmp(id, "eps"))
    snprintf(buf, cap, "%s", T("Episodes"));
  else if (!strcmp(id, "subs") || !strcmp(id, "cc"))
    snprintf(buf, cap, "%s", T("Subtitles"));
  else if (!strcmp(id, "aud"))
    snprintf(buf, cap, "%s", T("Audio"));
  else if (!strcmp(id, "asp"))
    snprintf(buf, cap, "%s",
             !strcmp(P.aspect, "fill")   ? T("Fill")
             : !strcmp(P.aspect, "zoom") ? T("Zoom")
                                         : T("Original"));
  else if (!strcmp(id, "nxt"))
    snprintf(buf, cap, "%s", next_episode_label());
  else
    snprintf(buf, cap, "%s", T("Sources"));
  return buf;
}
static const char *ph_item_icon(const char *id) {
  return !strcmp(id, "spd")    ? "p_speed"
         : !strcmp(id, "lock") ? "p_lock"
         : !strcmp(id, "eps")  ? "p_eps"
         : !strcmp(id, "aud")  ? "p_aud"
         : !strcmp(id, "asp")  ? "p_asp"
         : !strcmp(id, "nxt")  ? "p_next"
         : !strcmp(id, "src")  ? "p_src"
                               : "p_subs";
}
static void ph_row_add(const char *id, const char *lb, int on) {
  if (PHG.nrow >= PH_ROWS)
    return;
  PHG.row[PHG.nrow].id = id;
  snprintf(PHG.row[PHG.nrow].lb, 48, "%s", lb);
  PHG.row[PHG.nrow].on = on;
  PHG.nrow++;
}
static int ph_item_centre(const char *id, float *x, float *y) {
  for (int i = 0; i < PHG.nact; i++)
    if (!strcmp(PHG.act[i].id, id)) {
      *x = PHG.act[i].r.x + PHG.act[i].r.w / 2;
      *y = PHG.act[i].r.y + PHG.act[i].r.h / 2;
      return 1;
    }
  if (PHG.more.w > 0) {
    *x = PHG.more.x + PHG.more.w / 2;
    *y = PHG.more.y + PHG.more.h / 2;
    return 1;
  }
  return 0;
}
static void ph_geo(void) {
  float d = tdp(), W = SB_W, H = SB_H, st = 0, sb = 0, sl = 0, sr = 0;
  form_safe(&st, &sb, &sl, &sr);
  int gl = 0, gt = 0, gr = 0, gb = 0;
  plat_gesture_insets(&gl, &gt, &gr, &gb);
  float gs = gfx_scale();
  PHG.d = d;
  PHG.W = W;
  PHG.H = H;
  PHG.sl = fmaxf(40 * d, sl);
  PHG.sr = fmaxf(40 * d, sr);
  PHG.gb = gs > 0 ? gb / gs : 0;
  float k = form_tablet() ? 1.25f : 1;
  PHG.k = k;
  /* the top: Back, the title, the menu's dots */
  PHG.topY = st;
  PHG.back = (PhR){ PHG.sl - 12 * d, st + 8 * d, 48 * d, 48 * d };
  PHG.more = (PhR){ W - fmaxf(16 * d, sr) - 48 * d, st + 8 * d, 48 * d, 48 * d };
  PHG.titleX = PHG.back.x + 56 * d;
  PHG.titleW = PHG.more.x - PHG.titleX - 8 * d;
  /* the middle */
  float gap = form_tablet() ? fminf(0.15f * W, 160 * d) : 72 * d, cx = W / 2;
  PHG.cy = H / 2 - 6 * d;
  float ps = 76 * d * k, ss = 64 * d * k, off = ps / 2 + gap + ss / 2;
  PHG.pp = (PhR){ cx - ps / 2, PHG.cy - ps / 2, ps, ps };
  PHG.rw = (PhR){ cx - off - ss / 2, PHG.cy - ss / 2, ss, ss };
  PHG.ff = (PhR){ cx + off - ss / 2, PHG.cy - ss / 2, ss, ss };
  /* the bottom, 14 dp over the screen's edge (or a cutout there): the action row, the bar, the times. The system's
     gesture strip may lie under the row: a tap there is the app's, only a swipe starting in it is the system's */
  float yb = H - sb - 14 * d, ay = yb - 48 * d;
  PHG.barX = PHG.sl;
  PHG.barW = W - PHG.sl - PHG.sr;
  PHG.barCy = ay - 6 * d - 2 * d;
  PHG.timesY = PHG.barCy - 2 * d - 8 * d - text_line_height(ph_px(12));
  PHG.band = (PhR){ PHG.barX, PHG.barCy - 24 * d, PHG.barW, fminf(48 * d, ay - (PHG.barCy - 24 * d)) };
  /* which items the row holds */
  const char *ids[PH_ACTS];
  int n = 0, trailer = P.isTrailer;
  if (video_rate_supported())
    ids[n++] = "spd";
  ids[n++] = "lock";
  if (!trailer && episodic() && P.videos && cJSON_GetArraySize(P.videos))
    ids[n++] = "eps";
  if (trailer) {
    if (trSubsN)
      ids[n++] = "cc";
  } else
    ids[n++] = "subs";
  if (!trailer && ph_audio_n() > 0)
    ids[n++] = "aud";
  ids[n++] = "asp";
  if (!trailer)
    ids[n++] = P.next.has ? "nxt" : "src";
  /* does it fit? no: Sources goes into the menu, then Speed, then the picture size; still no: icons alone */
  static const char *const moveOrder[3] = { "src", "spd", "asp" };
  const char *moved[3] = { NULL, NULL, NULL };
  int nm = 0, iconOnly = 0;
  float rowW = W - PHG.sl - PHG.sr + 20 * d, minGap = 8 * d;
  for (int pass = 0; pass < 4; pass++) {
    float sum = 0;
    for (int i = 0; i < n; i++) {
      char lb[48];
      ph_item_label(ids[i], lb, sizeof lb);
      sum += iconOnly ? 48 * d : 20 * d + 20 * d + 8 * d + ph_lw(i, lb);
    }
    if (n < 2 || sum + (n - 1) * minGap <= rowW)
      break;
    if (pass < 3) {
      int found = 0;
      for (int i = 0; i < n && !found; i++)
        if (!strcmp(ids[i], moveOrder[pass])) {
          for (int j = i; j + 1 < n; j++)
            ids[j] = ids[j + 1];
          n--;
          moved[nm++] = moveOrder[pass];
          found = 1;
        }
    } else
      iconOnly = 1;
  }
  PHG.nact = n;
  float wsum = 0, ws[PH_ACTS];
  for (int i = 0; i < n; i++) {
    char lb[48];
    ph_item_label(ids[i], lb, sizeof lb);
    ws[i] = iconOnly ? 48 * d : 20 * d + 20 * d + 8 * d + ph_lw(i, lb);
    wsum += ws[i];
    PHG.act[i].id = ids[i];
    PHG.act[i].icon = ph_item_icon(ids[i]);
    snprintf(PHG.act[i].lb, 48, "%s", lb);
    PHG.act[i].iconOnly = iconOnly;
  }
  float gp = n > 1 ? (rowW - wsum) / (n - 1) : 0, x = PHG.sl - 10 * d;
  if (n == 1)
    x = PHG.sl - 10 * d;
  for (int i = 0; i < n; i++) {
    PHG.act[i].r = (PhR){ x, ay, ws[i], 48 * d };
    x += ws[i] + gp;
  }
  /* the menu: what the player offers, then what the row moved (and, icon-only, every label) */
  PHG.nrow = 0;
  if (P.menu || P.phM.v > 0.01f) {
    if (!trailer)
      ph_row_add("beg", T("Play from the beginning"), 0);
    if (!trailer && btn_index("party") >= 0)
      ph_row_add("party", T("Watch Together"), 0);
    ph_row_add("nerd", T("Stats for nerds"), nerds_on());
    for (int i = 0; i < nm; i++) {
      char lb[48];
      ph_item_label(moved[i], lb, sizeof lb);
      ph_row_add(moved[i], lb, 0);
    }
    if (iconOnly)
      for (int i = 0; i < n; i++)
        if (strcmp(ids[i], "lock"))
          ph_row_add(ids[i], PHG.act[i].lb, 0);
    float mw = 0;
    for (int i = 0; i < PHG.nrow; i++) {
      float w = text_width(PHG.row[i].lb, ph_px(15), 500, 0);
      mw = w > mw ? w : mw;
    }
    mw = fmaxf(200 * d, mw + 32 * d + 36 * d + 8 * d);
    float px = PHG.more.x + PHG.more.w - mw, py = PHG.more.y + PHG.more.h + 4 * d;
    float full = PHG.nrow * 48 * d + 8 * d, room = H - 12 * d - py;
    if (room < fminf(full, 56 * d)) { /* (a short window: the panel moves up to stay on the screen) */
      py = H - 12 * d - fminf(full, 56 * d);
      room = H - 12 * d - py;
    }
    float ph = full > room ? room : full;
    GS.menuMax = full - ph; /* (short screens: the list scrolls inside the panel) */
    GS.menuOff = fminf(fmaxf(GS.menuOff, 0), GS.menuMax);
    PHG.panel = (PhR){ px, py, mw, ph };
    for (int i = 0; i < PHG.nrow; i++)
      PHG.row[i].r = (PhR){ px, py + 4 * d + i * 48 * d - GS.menuOff, mw, 48 * d };
  } else
    GS.menuOff = GS.menuMax = 0;
  /* the lock chip, bottom centre */
  if (P.locked) {
    const char *l1 = T("Screen locked"), *l2 = T("Tap to unlock");
    float w1 = text_width(l1, ph_px(14), 600, 0), w2 = text_width(l2, ph_px(12), 400, 0), tw = fmaxf(w1, w2);
    float cw = 16 * d + 22 * d + 12 * d + tw + 22 * d,
          ch = fmaxf(56 * d, 20 * d + text_line_height(ph_px(14)) + d + text_line_height(ph_px(12)));
    PHG.chip = (PhR){ W / 2 - cw / 2, H - fmaxf(28 * d, PHG.gb + 14 * d) - ch, cw, ch };
  }
}
/* the shades: black 66 % at the top, 30 % from 24 % to 56 % of the height, 82 % at the bottom */
static void ph_shades(void) {
  float a = P.phA.v;
  if (a <= 0.001f)
    return;
  float W = SB_W, H = SB_H;
  gfx_opacity_push(a);
  gfx_rrect_v(0, 0, W, H * 0.24f, 0, BLACK_A(168), BLACK_A(77));
  gfx_rect(0, H * 0.24f, W, H * 0.32f, BLACK_A(77));
  gfx_rrect_v(0, H * 0.56f, W, H * 0.44f, 0, BLACK_A(77), BLACK_A(209));
  gfx_opacity_pop();
}
/* the time for the bar's ends and the scrub bubble: m:ss or h:mm:ss */
static void ph_clock(double s, char *out, size_t cap) {
  if (s < 0)
    s = 0;
  fmt_time(s, out, cap);
}
static void ph_osd_draw(void) {
  if (!form_touch() || !P.live)
    return;
  float a = P.phA.v, d = tdp(), H = SB_H, W = SB_W;
  /* the controls are hidden and a seek runs (a double tap): a 3 dp line along the very bottom */
  if (a <= 0.01f && P.skm && !P.osd && P.barA.v > 0.01f && dur() > 0) {
    double t = P.seekT >= 0 ? P.seekT : video_time();
    float p = fminf(1, fmaxf(0, (float)(t / dur())));
    gfx_opacity_push(P.barA.v);
    gfx_rect(0, H - 3 * d, W, 3 * d, WHITE_A(71));
    gfx_rect(0, H - 3 * d, W * p, 3 * d, ACC);
    gfx_opacity_pop();
  }
  if (a > 0.01f || P.phM.v > 0.01f || (P.phC.v > 0.01f && P.locked))
    ph_geo(); /* (once a frame, and only while something of it shows) */
  if (a > 0.01f) {
    float s = P.phS.v; /* (a finger on the bar: everything else steps back) */
    gfx_opacity_push(a);
    /* the top: Back, the title over its second line, the menu's dots */
    if (s > 0.01f) {
      gfx_opacity_push(s);
      icon_draw("ph_back", PHG.back.x + 12 * d, PHG.back.y + 12 * d, 24 * d, WHITE_A(255));
      icon_draw("ph_more", PHG.more.x + 13 * d, PHG.more.y + 13 * d, 22 * d, WHITE_A(255));
      char l2[288] = "";
      if (P.isTrailer)
        l2[0] = 0;
      else if (P.episode > 0) {
        char se[26];
        if (P.season >= 0)
          snprintf(se, sizeof se, "S%d:E%d", P.season, P.episode);
        else
          snprintf(se, sizeof se, "E%d", P.episode);
        snprintf(l2, sizeof l2, "%s%s%s", se, P.epTitle[0] ? " · " : "", P.epTitle);
      } else {
        double du = dur();
        char rt[32] = "";
        if (du > 0) {
          char h[16], m[16];
          int mins = (int)(du / 60 + 0.5);
          snprintf(h, sizeof h, "%d", mins / 60);
          snprintf(m, sizeof m, "%d", mins % 60);
          if (mins >= 60)
            snprintf(rt, sizeof rt, "%s %s", T1("{h}h", "h", h), T1("{m}m", "m", m));
          else
            snprintf(rt, sizeof rt, "%s", T1("{m}m", "m", m));
        }
        snprintf(l2, sizeof l2, "%s%s%s", P.year, P.year[0] && rt[0] ? " · " : "", rt);
      }
      int p1 = ph_px(16), p2 = ph_px(12);
      float bh = text_line_height(p1) + d + (l2[0] ? text_line_height(p2) : 0), ty = PHG.topY + 32 * d - bh / 2;
      text_draw(P.name, PHG.titleX, ty, p1, 600, WHITE_A(255), 0, PHG.titleW, ALIGN_LEFT);
      if (l2[0])
        text_draw(l2, PHG.titleX, ty + text_line_height(p1) + d, p2, 400, WHITE_A(184), 0, PHG.titleW, ALIGN_LEFT);
      /* the middle: back and on, play / pause (the loading ring takes its place) */
      int step = atoi(store_get("seekStep", "10"));
      if (step <= 0)
        step = 10;
      char sn[16];
      snprintf(sn, sizeof sn, "%d", step);
      float isz = 50 * d * PHG.k, cx = PHG.rw.x + PHG.rw.w / 2, cy = PHG.cy;
      icon_draw("p_ring10", cx - isz / 2, cy - isz / 2, isz, WHITE_A(255));
      text_draw(sn, cx, cy + 0.04f * isz - text_line_height(ph_px(13 * PHG.k)) / 2.0f, ph_px(13 * PHG.k), 700,
                WHITE_A(255), 0, 0, ALIGN_CENTER);
      cx = PHG.ff.x + PHG.ff.w / 2;
      icon_draw("p_ring10f", cx - isz / 2, cy - isz / 2, isz, WHITE_A(255));
      text_draw(sn, cx, cy + 0.04f * isz - text_line_height(ph_px(13 * PHG.k)) / 2.0f, ph_px(13 * PHG.k), 700,
                WHITE_A(255), 0, 0, ALIGN_CENTER);
      float psz = 56 * d * PHG.k, pk = 1 - fminf(1, P.bufA.v * 1.5f);
      if (pk > 0.01f) {
        gfx_opacity_push(pk);
        icon_draw(paused() ? "p_play" : "p_pause", PHG.pp.x + PHG.pp.w / 2 - psz / 2, PHG.cy - psz / 2, psz,
                  WHITE_A(255));
        gfx_opacity_pop();
      }
      /* the action row */
      for (int i = 0; i < PHG.nact; i++) {
        const PhR *r = &PHG.act[i].r;
        float ix = PHG.act[i].iconOnly ? r->x + r->w / 2 - 10 * d : r->x + 10 * d;
        icon_draw(PHG.act[i].icon, ix, r->y + 14 * d, 20 * d, WHITE_A(242));
        if (!PHG.act[i].iconOnly)
          text_draw(PHG.act[i].lb, r->x + 38 * d, r->y + (r->h - text_line_height(ph_px(13))) / 2, ph_px(13), 500,
                    WHITE_A(235), 0, 0, ALIGN_LEFT);
      }
      gfx_opacity_pop();
    }
    /* the bar: its times, the track (buffered, played), the knob; lower while a finger scrubs, the row gone */
    double du = dur(), t = P.seekT >= 0 ? P.seekT : video_time();
    float p = du > 0 ? fminf(1, fmaxf(0, (float)(t / du))) : 0, dy = 40 * d * (1 - s);
    char c1[16], c2[18], r[16];
    ph_clock(t, c1, sizeof c1);
    ph_clock(du - t, r, sizeof r);
    snprintf(c2, sizeof c2, "-%s", r);
    int p12 = ph_px(12);
    float th = (P.barDown || P.scrub) ? 6 * d : 4 * d, cy = PHG.barCy + dy, ty = cy - th / 2;
    text_draw(c1, PHG.barX, PHG.timesY + dy, p12, 500, WHITE_A(224), 0, 0, ALIGN_LEFT);
    text_draw(c2, PHG.barX + PHG.barW, PHG.timesY + dy, p12, 500, WHITE_A(224), 0, 0, ALIGN_RIGHT);
    gfx_rrect(PHG.barX, ty, PHG.barW, th, th / 2, WHITE_A(71));
    float be = du > 0 ? (float)(video_buffered_end() / du) : 0;
    if (be > p)
      gfx_rrect(PHG.barX, ty, PHG.barW * fminf(be, 1), th, th / 2, WHITE_A(107));
    gfx_rrect(PHG.barX, ty, PHG.barW * p, th, th / 2, ACC);
    float kx = PHG.barX + roundf(PHG.barW * p);
    gfx_circle(kx, cy, 7 * d + 1.5f * d, RGBA(18, 18, 20, 153));
    gfx_circle(kx, cy, 7 * d, ACC);
    /* the bubble: the time it will land on over the change */
    if (P.scrub && du > 0) {
      char b1[16], b2[20], dl[16];
      double dd = t - video_time();
      ph_clock(t, b1, sizeof b1);
      ph_clock(dd < 0 ? -dd : dd, dl, sizeof dl);
      snprintf(b2, sizeof b2, "%s%s", dd < 0 ? "-" : "+", dl);
      int pa = ph_px(15), pb = ph_px(11);
      float w1 = text_width(b1, pa, 700, 0), w2 = text_width(b2, pb, 400, 0), bw = fmaxf(w1, w2) + 20 * d,
            bh = 12 * d + text_line_height(pa) + text_line_height(pb), bx = kx - bw / 2, by = cy - 41 * d - bh;
      bx = fminf(fmaxf(bx, 4 * d), W - bw - 4 * d);
      gfx_rrect(bx, by, bw, bh, 10 * d, RGBA(18, 18, 20, 224));
      text_draw(b1, bx + bw / 2, by + 6 * d, pa, 700, WHITE_A(255), 0, 0, ALIGN_CENTER);
      text_draw(b2, bx + bw / 2, by + 6 * d + text_line_height(pa), pb, 400, WHITE_A(184), 0, 0, ALIGN_CENTER);
    }
    gfx_opacity_pop();
  }
  /* the menu */
  if (P.phM.v > 0.01f) {
    gfx_opacity_push(P.phM.v);
    gfx_rrect(PHG.panel.x, PHG.panel.y, PHG.panel.w, PHG.panel.h, 12 * d, RGBA(24, 24, 28, 240));
    gfx_ring(PHG.panel.x, PHG.panel.y, PHG.panel.w, PHG.panel.h, 12 * d, 1, WHITE_A(30));
    gfx_clip_push(PHG.panel.x, PHG.panel.y + 2 * d, PHG.panel.w, PHG.panel.h - 4 * d);
    for (int i = 0; i < PHG.nrow; i++) {
      const PhR *r = &PHG.row[i].r;
      if (r->y + r->h < PHG.panel.y || r->y > PHG.panel.y + PHG.panel.h)
        continue;
      int pr = ph_px(15);
      text_draw(PHG.row[i].lb, r->x + 16 * d, r->y + (r->h - text_line_height(pr)) / 2, pr, 500, WHITE_A(240), 0, 0,
                ALIGN_LEFT); /* (the panel is as wide as its longest row: no ellipsis) */
      if (PHG.row[i].on)
        icon_draw("check", r->x + r->w - 16 * d - 20 * d, r->y + 14 * d, 20 * d, ACC);
    }
    gfx_clip_pop();
    gfx_opacity_pop();
  }
  /* the lock chip */
  if (P.phC.v > 0.01f && P.locked) {
    gfx_opacity_push(P.phC.v);
    const PhR *c = &PHG.chip;
    gfx_rrect(c->x, c->y, c->w, c->h, c->h / 2, RGBA(18, 18, 20, 209));
    icon_draw("p_lock", c->x + 16 * d, c->y + c->h / 2 - 11 * d, 22 * d, WHITE_A(255));
    int pa = ph_px(14), pb = ph_px(12);
    float th = text_line_height(pa) + d + text_line_height(pb), ty = c->y + (c->h - th) / 2,
          tx = c->x + 16 * d + 22 * d + 12 * d;
    text_draw(T("Screen locked"), tx, ty, pa, 600, WHITE_A(255), 0, 0, ALIGN_LEFT);
    text_draw(T("Tap to unlock"), tx, ty + text_line_height(pa) + d, pb, 400, WHITE_A(184), 0, 0, ALIGN_LEFT);
    gfx_opacity_pop();
  }
}
/* the lock's chip: where a tap on a locked screen shows it for 3 s */
static void ph_chip_show(void) {
  P.chipUntil = now_() + 3;
}
/* what a tap on an action item or a menu row does */
static void ph_do(const char *id) {
  if (!strcmp(id, "spd")) {
    P.rateI = (P.rateI + 1) % 6;
    ph_rate_sync();
    arm_hide();
  } else if (!strcmp(id, "lock")) {
    P.locked = 1;
    P.menu = 0;
    TP.lastUpMs = 0;
    GS.tapAt = 0;
    hide_osd();
  } else if (!strcmp(id, "nerd"))
    store_set("nerdStats", nerds_on() ? "false" : "true");
  else if (!strcmp(id, "beg"))
    from_start();
  else
    act(id);
}
/* where along the phone's bar a finger is (ptr_hv is the TV's bar, with the TV's margins) */
static void ph_hv(int on, float x) {
  on = on && dur() > 0;
  if (on) {
    ph_geo();
    float p = PHG.barW > 0 ? (x - PHG.barX) / PHG.barW : 0;
    P.hvP = p < 0 ? 0 : p > 1 ? 1 : p;
  }
  P.hvOn = on;
}
static void ph_bar_down(float x) { /* a finger takes the bar: the knob to it, the seek on its lift */
  P.row = 1;
  ph_hv(1, x);
  P.barDown = 1;
  show_osd(1);
  double du = dur();
  if (du > 0) {
    P.seekT = P.hvP * du;
    P.seekCommitAt = now_() + 1e6;
  }
}
/* ---- a phone's film gestures beyond the tap: a tap on a side third that waits, the double-tap ripple, the 2x hold,
   the brightness and volume swipes, the pinch. What outlives a touch event is in GS; ph_gest_tick() runs what is timed
   ---- */
#define HOLD_MS 450 /* a finger kept still this long on the film is a hold */
/* a tap on a side third that changes the controls waits out the double-tap window (a second landing makes it a step); a
   tap in the middle third acts at once */
static void ph_tap_ctl(int side, int show) {
  if (!side) {
    if (show)
      show_osd(1);
    else
      hide_osd();
    return;
  }
  GS.tapAt = TP.lastUpMs;
  GS.tapShow = show;
  if (tlog())
    fprintf(stderr, "[touch] single tap on a side: waits %d ms for a second\n", DTAP_MS);
}
/* a tap that reached the film: the controls change (after the window on a side), and it may begin a double tap */
static void ph_film_tap(int side, int show) {
  TP.lastUpMs = touch_evt_ms ? touch_evt_ms : 1;
  TP.lastSide = side;
  TP.osdBefore = P.osd;
  ph_tap_ctl(side, show);
}
static void ph_tap_fire(void) {
  if (!GS.tapAt)
    return;
  if (tlog())
    fprintf(stderr, "[touch] single tap: no second one after %u ms, the controls %s\n", SDL_GetTicks() - GS.tapAt,
            GS.tapShow ? "come up" : "go");
  GS.tapAt = 0;
  if (GS.tapShow)
    show_osd(1);
  else
    hide_osd();
}
/* is this place on a control the controls up have (they take the finger: no hold, no swipe from there)? */
static int ph_on_control(float x, float y) {
  if (!P.osd)
    return 0;
  ph_geo();
  if (ph_hit(&PHG.band, x, y) || ph_hit(&PHG.pp, x, y) || ph_hit(&PHG.rw, x, y) || ph_hit(&PHG.ff, x, y) ||
      ph_hit(&PHG.back, x, y) || ph_hit(&PHG.more, x, y))
    return 1;
  for (int i = 0; i < PHG.nact; i++)
    if (ph_hit(&PHG.act[i].r, x, y))
      return 1;
  return 0;
}
/* is this place on one of the skip / next-up prompt's own buttons (the test player_ptr() makes)? */
static int ph_on_prompt(float x, float y) {
  if (!(P.prompt.k && PG.prompt))
    return 0;
  if (PG.card)
    return in_box(x, y, PG.prX[0], PG.prY[0], PG.prW[0], PG.prH[0]);
  for (int i = 0; i < PG.npr && i < P.prompt.nbtn; i++)
    if (in_box(x, y, PG.prX[i], PG.prY[i], PG.prW[i], PG.prH[i]))
      return 1;
  return 0;
}
/* a finger that lands on the film itself (no tray, prompt, menu or control under it): it may hold or swipe */
static int ph_film_ok(float x, float y) {
  return !P.menu && P.mode != 2 && P.mode != 4 && !ph_on_prompt(x, y) && !ph_on_control(x, y);
}
/* is anything interactive under this place, the bar's band apart (it keeps its own rule)? Only a place with nothing
   under it can be the film's: a tap on it may seed or carry on a double tap */
static int ph_interactive(float x, float y) {
  if (P.menu || P.mode == 2 || P.mode == 4 || ph_on_prompt(x, y))
    return 1;
  if (!P.osd)
    return 0;
  ph_geo();
  if (ph_hit(&PHG.pp, x, y) || ph_hit(&PHG.rw, x, y) || ph_hit(&PHG.ff, x, y) || ph_hit(&PHG.back, x, y) ||
      ph_hit(&PHG.more, x, y))
    return 1;
  for (int i = 0; i < PHG.nact; i++)
    if (ph_hit(&PHG.act[i].r, x, y))
      return 1;
  return 0;
}
static void ph_hold_end(void) {
  GS.holdOn = 0;
  video_set_rate(party_rate()); /* restore the speed before the gesture */
  if (tlog())
    fprintf(stderr, "[touch] hold ended: rate back to %.2f\n", PH_RATES[P.rateI]);
}
/* the double-tap ripple: the run's total and the time it lands on */
static void ph_ripple_step(int side) {
  if (P.seekT < 0)
    return;
  snprintf(GS.rpTot, sizeof GS.rpTot, "%s", P.seekTxt);
  ph_clock(P.seekT, GS.rpTime, sizeof GS.rpTime);
  if (GS.rpA.v < 0.05f || GS.rpSide != side) {
    mo_set(&GS.rpG, 0);
    mo_to(&GS.rpG, 1, .3f, C_OUT, 0);
  }
  GS.rpSide = side;
  GS.rpUntil = now_() + 0.6;
  mo_to(&GS.rpA, 1, .1f, C_EASE, 0);
  if (tlog())
    fprintf(stderr, "[touch] ripple on the %s: %s, to %s\n", side < 0 ? "left" : "right", GS.rpTot, GS.rpTime);
}
/* is a landing outside the system's gesture edges (a swipe from an edge is the system's)? */
static int ph_outside_insets(float x, float y) {
  int gl = 0, gt = 0, gr = 0, gb = 0;
  plat_gesture_insets(&gl, &gt, &gr, &gb);
  float gs = gfx_scale();
  if (gs <= 0)
    return 1;
  return x >= gl / gs && x <= SB_W - gr / gs && y >= gt / gs && y <= SB_H - gb / gs;
}
/* the finger has moved 10 dp: mostly vertical on the left half it is brightness, on the right half volume */
static void ph_swipe_begin(float x, float y) {
  GS.swKind = -1;
  if (!GS.arm || fabsf(y - TP.y0) <= fabsf(x - TP.x0) || !ph_outside_insets(TP.x0, TP.y0))
    return;
  int left = TP.x0 < SB_W / 2, lv = left ? plat_brightness_get() : plat_sysvol_get();
  if (lv < 0)
    return; /* (not on this device: no HUD, nothing) */
  GS.swFixed = 0;
  if (!left) {
    int r = plat_sysvol_set(lv); /* (its own level back: it says whether the route can change at all) */
    if (r == -2)
      GS.swFixed = 1;
    else if (r <= 0)
      return;
  }
  GS.swKind = left ? 1 : 2;
  GS.swSide = left ? -1 : 1;
  GS.swLv0 = (float)lv;
  GS.swPct = lv;
  GS.swY0 = y; /* (from where it is: the slop does not make the level jump) */
  GS.swOn = 1;
  GS.hudUntil = 0;
  mo_to(&GS.hudA, 1, .12f, C_EASE, 0);
  if (tlog())
    fprintf(stderr, "[touch] swipe: %s from %d%%%s\n", left ? "brightness" : "volume", lv,
            GS.swFixed ? " (fixed)" : "");
}
static void ph_swipe_move(float y) {
  if (GS.swFixed)
    return;
  float lv = GS.swLv0 + (GS.swY0 - y) / SB_H * 100.0f;
  int pct = (int)(fminf(100, fmaxf(0, lv)) + 0.5f);
  if (pct != GS.swPct) {
    GS.swPct = pct;
    GS.swDirty = 1; /* (written once a frame, in the tick) */
  }
}
/* the level the finger has reached goes to its own target (brightness or volume), never with no kind */
static void ph_swipe_write(void) {
  if (!GS.swDirty)
    return;
  GS.swDirty = 0;
  if (GS.swKind != 1 && GS.swKind != 2)
    return;
  int r = GS.swKind == 1 ? plat_brightness_set(GS.swPct) : plat_sysvol_set(GS.swPct);
  if (GS.swKind == 1 && r > 0)
    GS.brSet = 1;
  if (r <= 0 && GS.swKind == 2 && r == -2)
    GS.swFixed = 1;
  else if (r <= 0) { /* it will not take: no HUD, nothing */
    GS.swOn = 0;
    GS.swKind = -1;
    GS.hudUntil = 0;
  }
}
static void ph_swipe_end(void) {
  GS.swOn = 0;
  GS.hudUntil = now_() + 0.6;
  if (tlog())
    fprintf(stderr, "[touch] swipe ended at %d%%\n", GS.swPct);
}
/* the pinch took a size: the toast names it and what the next pinch does */
static void ph_pinch_step(int i) {
  static const char *A[3] = { "fit", "fill", "zoom" };
  set_aspect(A[i]);
  snprintf(GS.toL1, sizeof GS.toL1, "%s", T(i == 0 ? "Original" : i == 1 ? "Fill" : "Zoom"));
  snprintf(GS.toL2, sizeof GS.toL2, "%s",
           T(i == 0   ? "Pinch out for Fill"
             : i == 1 ? "Pinch out for Zoom, in for Original"
                      : "Pinch in for Fill"));
  GS.toUntil = now_() + 1.2;
  mo_to(&GS.toA, 1, .12f, C_EASE, 0);
  if (tlog())
    fprintf(stderr, "[touch] pinch: picture size %s\n", A[i]);
}
static int mo_live(const Mo *m) {
  return m->on || m->v > 0.001f;
}
static void ph_gest_tick(float dt) {
  if (GS.tapAt && !P.locked && (int)(SDL_GetTicks() - GS.tapAt) >= DTAP_MS)
    ph_tap_fire();
  if (GS.arm && TP.down && !GS.holdOn && !TP.moved && !P.locked && SDL_GetTicks() - TP.downMs >= HOLD_MS) {
    GS.arm = 0;
    if (video_rate_supported()) {
      GS.holdOn = 1;
      TP.lastUpMs = 0;
      GS.tapAt = 0;
      video_set_rate(2);
      plat_haptic();
      mo_to(&GS.chipA, 1, .15f, C_EASE, 0);
      if (tlog())
        fprintf(stderr, "[touch] hold: rate 2\n");
    }
  }
  ph_swipe_write();
  if (!(mo_live(&GS.rpA) || mo_live(&GS.hudA) || mo_live(&GS.chipA) || mo_live(&GS.toA)))
    return;
  double n = now_();
  mo_to(&GS.rpA, n < GS.rpUntil ? 1 : 0, n < GS.rpUntil ? .1f : .25f, C_EASE, 0);
  mo_to(&GS.hudA, GS.swOn || n < GS.hudUntil ? 1 : 0, GS.swOn || n < GS.hudUntil ? .12f : .25f, C_EASE, 0);
  mo_to(&GS.chipA, GS.holdOn ? 1 : 0, .15f, C_EASE, 0);
  mo_to(&GS.toA, n < GS.toUntil ? 1 : 0, .2f, C_EASE, 0);
  mo_tick(&GS.rpA, dt);
  mo_tick(&GS.rpG, dt);
  mo_tick(&GS.hudA, dt);
  mo_tick(&GS.chipA, dt);
  mo_tick(&GS.toA, dt);
}
/* the player closes or another film opens: the system's own brightness again (the volume is the user's, left) */
static void ph_gest_restore(void) {
  if (GS.brSet)
    plat_brightness_set(-1);
  GS.brSet = 0;
  GS.hudUntil = 0;
  GS.swOn = 0;
  mo_set(&GS.hudA, 0);
  mo_set(&GS.rpA, 0);
  mo_set(&GS.chipA, 0);
  mo_set(&GS.toA, 0);
  GS.rpUntil = GS.toUntil = 0;
  if (tlog())
    fprintf(stderr, "[touch] restored: system brightness, rate %.2f\n", PH_RATES[P.rateI]);
}
/* a dark pill: the chip, the toast */
static void ph_pill(float x, float y, float w, float h) {
  gfx_rrect(x, y, w, h, fminf(28 * tdp(), h / 2), RGBA(18, 18, 20, 209));
}
static void ph_gest_draw(void) {
  if (!form_touch() || !P.live)
    return;
  float d = tdp(), W = SB_W, H = SB_H;
  /* the ripple: half of an ellipse taller than the screen, grown from the tapped edge, black 34 % */
  if (GS.rpA.v > 0.01f) {
    int left = GS.rpSide < 0;
    float w = W * 0.42f, gw = w * (0.4f + 0.6f * GS.rpG.v), b = H * 0.9f, ex = left ? 0 : W;
    uint32_t c = BLACK_A(87), cc[4] = { c, c, c, c };
    gfx_opacity_push(GS.rpA.v);
    enum { N = 40 };
    for (int i = 0; i < N; i++) {
      float y0 = H * i / N, y1 = H * (i + 1) / N, u0 = (y0 - H / 2) / b, u1 = (y1 - H / 2) / b;
      float e0 = gw * sqrtf(1 - u0 * u0), e1 = gw * sqrtf(1 - u1 * u1);
      float px[4] = { ex, left ? ex + e0 : ex - e0, left ? ex + e1 : ex - e1, ex }, py[4] = { y0, y0, y1, y1 };
      gfx_quad_pts(px, py, cc);
    }
    float cx = left ? w * 0.41f : W - w * 0.41f, isz = 28 * d;
    int pt = ph_px(15), ps = ph_px(12);
    float th = isz + 6 * d + text_line_height(pt) + 2 * d + text_line_height(ps), ty = (H - th) / 2;
    icon_draw(left ? "p_rwx" : "p_ffx", cx - isz / 2, ty, isz, WHITE_A(255));
    text_draw(GS.rpTot, cx, ty + isz + 6 * d, pt, 700, WHITE_A(255), 0, 0, ALIGN_CENTER);
    text_draw(GS.rpTime, cx, ty + isz + 8 * d + text_line_height(pt), ps, 400, WHITE_A(204), 0, 0, ALIGN_CENTER);
    gfx_opacity_pop();
  }
  /* brightness or volume: a slim pill 56 dp from the edge, an icon over a 120 dp track over the percent */
  if (GS.hudA.v > 0.01f) {
    float st = 0, sb = 0, sl = 0, sr = 0;
    form_safe(&st, &sb, &sl, &sr);
    int pl = ph_px(11);
    float w = 44 * d, h = 12 * d + 20 * d + 10 * d + 120 * d + 10 * d + text_line_height(pl) + 10 * d,
          x = GS.swSide < 0 ? fmaxf(56 * d, sl + 12 * d) : W - fmaxf(56 * d, sr + 12 * d) - w, y = (H - h) / 2;
    gfx_opacity_push(GS.hudA.v);
    gfx_rrect(x, y, w, h, 22 * d, RGBA(18, 18, 20, 184));
    icon_draw(GS.swSide < 0 ? "p_bright" : "p_spk", x + w / 2 - 10 * d, y + 12 * d, 20 * d, WHITE_A(255));
    float ty = y + 12 * d + 20 * d + 10 * d, th = 120 * d, fh = th * GS.swPct / 100.0f;
    gfx_rrect(x + w / 2 - 2 * d, ty, 4 * d, th, 2 * d, WHITE_A(64));
    if (fh > 0.5f)
      gfx_rrect(x + w / 2 - 2 * d, ty + th - fh, 4 * d, fh, 2 * d, WHITE_A(255));
    char pc[16];
    snprintf(pc, sizeof pc, "%d%%", GS.swPct);
    text_draw(GS.swFixed ? T("Fixed") : pc, x + w / 2, ty + th + 10 * d, pl, 600, WHITE_A(255), 0, 0, ALIGN_CENTER);
    gfx_opacity_pop();
  }
  /* the hold's chip, top centre under the safe inset */
  if (GS.chipA.v > 0.01f) {
    float st = 0, sb = 0, sl = 0, sr = 0;
    form_safe(&st, &sb, &sl, &sr);
    int p = ph_px(15);
    float tw = text_width("2×", p, 700, 0), h = 18 * d + fmaxf(0, text_line_height(p) - 18 * d) + 18 * d,
          w = 14 * d + 18 * d + 8 * d + tw + 18 * d, x = (W - w) / 2, y = st + 20 * d;
    gfx_opacity_push(GS.chipA.v);
    ph_pill(x, y, w, h);
    icon_draw("p_ffx", x + 14 * d, y + (h - 18 * d) / 2, 18 * d, WHITE_A(255));
    text_draw("2×", x + 14 * d + 18 * d + 8 * d, y + (h - text_line_height(p)) / 2, p, 700, WHITE_A(255), 0, 0,
              ALIGN_LEFT);
    gfx_opacity_pop();
  }
  /* the pinch's toast, in the middle */
  if (GS.toA.v > 0.01f) {
    int p1 = ph_px(14), p2 = ph_px(12);
    float tw = fmaxf(text_width(GS.toL1, p1, 600, 0), text_width(GS.toL2, p2, 400, 0)),
          th = text_line_height(p1) + d + text_line_height(p2), h = fmaxf(24 * d, th) + 24 * d,
          w = 18 * d + 24 * d + 12 * d + tw + 22 * d, x = (W - w) / 2, y = (H - h) / 2;
    gfx_opacity_push(GS.toA.v);
    ph_pill(x, y, w, h);
    icon_draw("p_asp", x + 18 * d, y + (h - 24 * d) / 2, 24 * d, WHITE_A(255));
    float tx = x + 18 * d + 24 * d + 12 * d, ty = y + (h - th) / 2;
    text_draw(GS.toL1, tx, ty, p1, 600, WHITE_A(255), 0, 0, ALIGN_LEFT);
    text_draw(GS.toL2, tx, ty + text_line_height(p1) + d, p2, 400, WHITE_A(184), 0, 0, ALIGN_LEFT);
    gfx_opacity_pop();
  }
}
/* what the loading and failure screens' buttons do (ps_layout keeps the rectangles) */
static void ps_act(int id) {
  if (id == PSB_BACK) {
    close_player(0, 0);
  } else if (id == PSB_NEXT) {
    try_next();
  } else if (id == PSB_RETRY) { /* this stream again, from where it was */
    Stream again = P.st;
    char vid[80];
    snprintf(vid, sizeof vid, "%s", P.vid);
    double at = P.loadAt > 0 ? P.loadAt : P.lastPos; /* the place asked and not reached, else the last one reached (a seek
                                                         moved it past the library's saved place); 0: the library's */
    play_stream(&again, vid, resume_sane(at) ? at : 0);
  } else if (id == PSB_SRC) { /* the title's list of sources, over the page the player was opened from */
    char type[16], pid[64], vid[80], name[256];
    snprintf(type, sizeof type, "%s", P.type);
    snprintf(pid, sizeof pid, "%s", P.id);
    snprintf(vid, sizeof vid, "%s", P.vid);
    snprintf(name, sizeof name, "%s", P.name);
    const cJSON *videos = P.videos ? cJSON_Duplicate(P.videos, 1) : NULL;
    close_player(0, 0);
    phone_streams_open_for(type, pid, vid, name, videos);
    cJSON_Delete((cJSON *)videos);
  }
}
static int ps_at(float x, float y) {
  if (x >= PS.back.x && x <= PS.back.x + PS.back.w && y >= PS.back.y && y <= PS.back.y + PS.back.h)
    return PSB_BACK;
  for (int i = 0; i < PS.n; i++)
    if (x >= PS.b[i].x && x <= PS.b[i].x + PS.b[i].w && y >= PS.b[i].y && y <= PS.b[i].y + PS.b[i].h)
      return PS.b[i].id;
  return PSB_NONE;
}
/* a finger on the loading or failure screen: a tap on a button, pressed on it and lifted on it */
static void ph_start_touch(int type, float x, float y) {
  if (type == 0)
    PS.down = ps_at(x, y);
  else if (type == 1) {
    if (PS.down && ps_at(x, y) != PS.down)
      PS.down = PSB_NONE; /* it slid off: no tap */
  } else {
    int id = PS.down && ps_at(x, y) == PS.down ? PS.down : PSB_NONE;
    PS.down = PSB_NONE;
    if (id)
      ps_act(id);
  }
}
void player_touch(int type, float x, float y) {
  if (!P.open || P.closing)
    return;
  if (!P.live) {
    if (form_touch())
      ph_start_touch(type, x, y);
    return;
  }
  float d = tdp();
  if (tlog() && type != 1)
    fprintf(stderr, "[touch] %s t=%u ms (frame %.3f) at %.0f,%.0f osd %d mode %d dur %.1f\n", type ? "up" : "down",
            touch_evt_ms, now_(), x, y, P.osd, P.mode, dur());
  if (P.locked) { /* every finger gesture is ignored but a tap: it shows the chip, a tap on the chip unlocks */
    if (type == 0) {
      TP.down = 1;
      TP.moved = 0;
      TP.x0 = x;
      TP.y0 = y;
    } else if (type == 1) {
      if (TP.down && hypotf(x - TP.x0, y - TP.y0) > 10 * d)
        TP.moved = 1;
    } else if (TP.down) {
      TP.down = 0;
      TP.lastUpMs = 0;
      if (!TP.moved) {
        ph_geo();
        if (P.phC.v > 0.5f && P.chipUntil > now_() && ph_hit(&PHG.chip, x, y)) {
          P.locked = 0;
          P.chipUntil = 0;
          show_osd(1);
          if (tlog())
            fprintf(stderr, "[touch] locked: the chip's tap, unlocked\n");
        } else {
          ph_chip_show();
          if (tlog())
            fprintf(stderr, "[touch] locked: a tap, the chip shows\n");
        }
      }
    }
    return;
  }
  if (type == 0) {
    TP.down = 1;
    TP.moved = 0;
    TP.x0 = x;
    TP.y0 = y;
    TP.ylast = y;
    TP.acc = 0;
    /* a second tap on the same side, landing in time: it belongs to a double tap, whatever the first tap brought up
       (the controls it showed must not catch it: the bar's band runs the screen's width) */
    TP.downMs = touch_evt_ms;
    TP.gapMs = TP.lastUpMs ? touch_evt_ms - TP.lastUpMs : 0;
    TP.quick = TP.lastUpMs && ph_side(x) && ph_side(x) == TP.lastSide && TP.gapMs <= DTAP_MS && !ph_interactive(x, y);
    if (TP.quick)
      GS.tapAt = 0; /* (the first tap of a double tap: it never changes the controls) */
    else if (GS.tapAt && !GS.tapShow && ph_interactive(x, y))
      GS.tapAt = 0; /* (a waiting tap would hide the controls this finger is on: the control wins, they stay) */
    else
      ph_tap_fire(); /* (a tap that waited and found no second one: it acts now, before this finger does) */
    if (tlog() && TP.lastUpMs)
      fprintf(stderr, "[touch] landed %u ms after the last lift%s\n", TP.gapMs,
              TP.quick ? ": may be a double tap" : "");
    if (P.mode == 2)
      player_ptr(0, x, y); /* (a tray: the row under the finger is pointed at, not picked: a drag moves through its
                              column, a lift picks it) */
    int band = 0;
    if (P.osd && P.mode != 2 && P.mode != 4 && !P.menu && !ph_on_prompt(x, y)) {
      ph_geo();
      band = ph_hit(&PHG.band, x, y);
    }
    TP.menuDrag = 0;
    if (P.menu) {
      ph_geo();
      TP.menuDrag = GS.menuMax > 0 && ph_hit(&PHG.panel, x, y); /* (a drag from inside the panel scrolls its list) */
      TP.menuOff0 = GS.menuOff;
    }
    /* on the bar's band, a finger that may be a double tap's second tap only takes the bar if it moves */
    TP.onBar = band && !TP.quick;
    TP.barLater = band && TP.quick;
    if (TP.onBar && tlog())
      fprintf(stderr, "[touch] -> the bar takes it (band %.0f-%.0f)\n", PHG.band.y, PHG.band.y + PHG.band.h);
    if (TP.onBar)
      ph_bar_down(x);
    GS.swKind = 0;
    GS.arm = !TP.onBar && !TP.barLater && ph_film_ok(x, y);
    return;
  }
  if (type == 1) {
    if (!TP.down)
      return;
    if (!TP.moved && hypotf(x - TP.x0, y - TP.y0) > 10 * d) {
      TP.moved = 1;
      if (TP.onBar)
        P.scrub = 1; /* a drag along the bar: the rest of the controls step back */
      if (TP.barLater) { /* it moved: a drag along the bar after all, not a tap */
        TP.barLater = 0;
        TP.onBar = 1;
        P.scrub = 1;
        if (tlog())
          fprintf(stderr, "[touch] -> the bar takes it after all (it moved)\n");
        ph_bar_down(TP.x0);
      }
      if (!TP.onBar && !GS.holdOn)
        ph_swipe_begin(x, y);
    }
    if (GS.swOn && !GS.holdOn)
      ph_swipe_move(y);
    if (TP.menuDrag) {
      if (TP.moved)
        GS.menuOff = fminf(fmaxf(TP.menuOff0 + (TP.y0 - y), 0), GS.menuMax);
      return;
    }
    if (TP.onBar) {
      ph_hv(1, x);
      double du = dur();
      if (du > 0) {
        P.seekT = P.hvP * du;
        P.seekCommitAt = now_() + 1e6;
      }
      arm_hide();
      return;
    }
    if (P.mode == 2 && TP.moved) {
      TP.acc += y - TP.ylast;
      TP.ylast = y;
      float step = 30 * d; /* a tray: a drag steps through the column's rows, one per 30 dp */
      while (TP.acc <= -step) {
        TP.acc += step;
        player_key(K_DOWN, 1);
        player_key(K_DOWN, 0);
      }
      while (TP.acc >= step) {
        TP.acc -= step;
        player_key(K_UP, 1);
        player_key(K_UP, 0);
      }
    }
    return;
  }
  if (!TP.down)
    return;
  TP.down = 0;
  TP.menuDrag = 0;
  GS.arm = 0;
  ph_swipe_write(); /* (a motion and the lift before the tick: the last level is written now, to its own target) */
  if (GS.swOn)
    ph_swipe_end();
  GS.swKind = 0;
  if (GS.holdOn) { /* a hold is never also a tap */
    ph_hold_end();
    TP.lastUpMs = 0;
    return;
  }
  if (TP.onBar) {
    P.scrub = 0;
    TP.lastUpMs = 0;
    ph_hv(1, x);
    double du = dur();
    if (du > 0) {
      P.seekT = P.hvP * du;
      commit_seek();
    }
    P.barDown = 0;
    ph_hv(0, x);
    arm_hide();
    return;
  }
  if (TP.moved) {
    TP.lastUpMs = 0;
    if (tlog())
      fprintf(stderr, "[touch] -> moved: no tap\n");
    return;
  }
  int side = ph_side(TP.x0);
  if (TP.quick && touch_evt_ms - TP.downMs > DTAP_HOLD_MS)
    TP.quick = 0; /* held down: a press, not the double tap's second tap */
  if (tlog())
    fprintf(stderr, "[touch] film tap side %d, last side %d, held %u ms%s\n", side, TP.lastSide,
            touch_evt_ms - TP.downMs, TP.quick ? ": DOUBLE" : "");
  if (TP.quick) { /* a double tap on a side (or one more tap of it): a step back or on, each tap the same step */
    TP.lastUpMs = touch_evt_ms;
    P.rep = 0;
    seek_by(side);
    if (P.seekT >= 0) {
      P.seekCommitAt = now_() + 0.6; /* a finger's run of taps lands sooner than a remote's presses */
      ph_ripple_step(side);
    }
    if (TP.osdBefore)
      show_osd(1);
    else if (P.osd) {
      hide_osd();
      P.skm = 1;
    }
    return;
  }
  TP.lastUpMs = 0; /* (only a tap that reaches the film seeds a double tap: set where it does) */
  if (P.mode == 2) {
    player_ptr(1, x, y);
    player_ptr(2, x, y);
    return;
  } /* a tray: the row picked, or beside it, the tray closed */
  if (P.mode == 4 || ph_on_prompt(x, y)) {
    player_ptr(1, x, y);
    player_ptr(2, x, y);
    return;
  }
  if (P.osd) {
    ph_geo();
    if (P.menu) { /* the menu takes the tap: a row does its thing, anywhere outside the panel closes it */
      for (int i = 0; i < PHG.nrow; i++)
        if (ph_hit(&PHG.row[i].r, x, y) && ph_hit(&PHG.panel, x, y)) {
          const char *id = PHG.row[i].id;
          P.menu = 0;
          ph_do(id);
          return;
        }
      if (!ph_hit(&PHG.panel, x, y))
        P.menu = 0;
      return;
    }
    if (ph_hit(&PHG.pp, x, y)) {
      if (P.seekT >= 0)
        commit_seek();
      toggle();
      show_osd(1);
      return;
    }
    if (ph_hit(&PHG.rw, x, y) || ph_hit(&PHG.ff, x, y)) {
      seek_by(ph_hit(&PHG.rw, x, y) ? -1 : 1);
      show_osd(1);
      return;
    }
    if (ph_hit(&PHG.back, x, y)) {
      close_player(0, 0);
      return;
    }
    if (ph_hit(&PHG.more, x, y)) {
      P.menu = 1;
      arm_hide();
      return;
    }
    for (int i = 0; i < PHG.nact; i++)
      if (ph_hit(&PHG.act[i].r, x, y)) {
        ph_do(PHG.act[i].id);
        return;
      }
    ph_film_tap(side, 0);
    return;
  }
  ph_film_tap(side, 1);
}
void player_touch_cancel(void) {
  if (tlog())
    fprintf(stderr, "[touch] cancelled: down %d, on the bar %d, hold %d, swipe %d, tap waiting %d\n", TP.down, TP.onBar,
            GS.holdOn, GS.swOn, GS.tapAt != 0);
  TP.down = 0;
  TP.menuDrag = 0;
  TP.lastUpMs = 0;
  P.scrub = 0;
  if (TP.onBar) {
    P.barDown = 0;
    cancel_seek();
    TP.onBar = 0;
  }
  /* what the finger started: a tap waiting out the window, a hold (the speed goes back), a swipe (the level stays where
     it was set). A run of double-tap steps already asked for lands on its own */
  GS.tapAt = 0;
  GS.arm = 0;
  GS.swDirty = 0; /* (a cancelled swipe: its pending level is dropped) */
  GS.swKind = 0;
  GS.pinch = 0;
  if (GS.holdOn)
    ph_hold_end();
  if (GS.swOn)
    ph_swipe_end();
}
void player_touch2(int type, float x0, float y0, float x1, float y1) {
  if (tlog())
    fprintf(stderr, "[touch] touch2 %s at %.0f,%.0f and %.0f,%.0f\n",
            type == 0   ? "land"
            : type == 1 ? "move"
                        : "lift",
            x0, y0, x1, y1);
  float span = hypotf(x1 - x0, y1 - y0);
  if (type == 0) {
    GS.pinch = P.live && !P.locked && P.mode != 2 && P.mode != 4 && !(P.prompt.k && PG.prompt) && span > 1;
    GS.pinchDone = 0;
    GS.pinchSpan0 = span;
    return;
  }
  if (type == 1 && GS.pinch && !GS.pinchDone) {
    float k = span / GS.pinchSpan0;
    int step = k > 1.15f ? 1 : k < 0.87f ? -1 : 0, i = aspect_index() + step;
    if (step) {
      GS.pinchDone = 1; /* one step a pinch: the next waits for the fingers to lift */
      if (i >= 0 && i < 3)
        ph_pinch_step(i);
    }
  }
  if (type == 2) {
    GS.pinch = 0;
    GS.pinchDone = 0;
  }
}

#if SB_WEBOS || SB_PREVIEW
void player_diag(cJSON *status) {
  cJSON *sound = cJSON_AddObjectToObject(status, "soundPath");
  cJSON *lessons = cJSON_AddObjectToObject(status, "dolbyVisionLessons");
  const char *output = "", *immersive = "", *declaration = "", *evidence = "";
#if SB_WEBOS
  const SoundPath *path = best_sound_path();
  output = path->out == SOUND_OUT_UNKNOWN ? "" : sound_output_label(path);
  diag_string(sound, "path", dv_sound_path());
  diag_string(sound, "reportedOutput", sound_reported_output(path));
  diag_string(sound, "digitalSoundOutput", path->digital ? sound_digital_label(path) : "");
  cJSON_AddNumberToObject(sound, "revision", path->revision);
  cJSON_AddBoolToObject(sound, "receiverFormatsKnown", path->formatsKnown);
  if (path->formatsKnown)
    cJSON_AddNumberToObject(sound, "advertisedMask", path->formats);
  else
    cJSON_AddNullToObject(sound, "advertisedMask");
  if (P.open && P.started && !P.closing && !P.isTrailer) {
    cJSON_AddNumberToObject(sound, "restarts", P.audioRestarts);
    diag_string(sound, "audioRoute", P.dts.conv == 1 ? "preparing" : !P.dts.conv ? "direct" :
                P.dts.copyA ? "copy" : "converted to AC3 (no Atmos)");
  }
  if (path->earc)
    cJSON_AddBoolToObject(sound, "eArcSupport", path->earc > 0);
  else
    cJSON_AddNullToObject(sound, "eArcSupport");
#else
  diag_string(sound, "path", "");
  diag_string(sound, "digitalSoundOutput", "");
  diag_string(sound, "eArcSupport", "");
#endif
  diag_string(sound, "soundOutput", output);
  cJSON_AddNumberToObject(sound, "passthroughMask", best_audio_passthrough());
  static const char *const keys[] = { "dv81Fmp4", "dv5Fmp4", "dv81Hls", "dv5Hls", "hlsHevcOk",
                                      "dv81Fmp4Atmos", "dv5Fmp4Atmos", "dv81TsAtmos", "dv5TsAtmos" };
  for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
    int value = best_learned(keys[i]);
    if (value < 0)
      cJSON_AddNullToObject(lessons, keys[i]);
    else
      cJSON_AddBoolToObject(lessons, keys[i], value);
  }
  cJSON_AddBoolToObject(lessons, "nativeMkv", best_native_dv_mkv(plat_device_name()));
  if (!P.open || P.closing || (!P.started && !P.failed) || P.isTrailer) {
    cJSON_AddNullToObject(status, "nowPlaying");
    return;
  }
  cJSON *p = cJSON_AddObjectToObject(status, "nowPlaying");
  int converted = P.dts.conv == 2;
  VidState state = video_state();
  const char *st = P.failed || state == VID_ERROR ? "error"
                   : state == VID_BUFFERING      ? "buffering"
                   : P.ended                    ? "ended"
                   : paused()                   ? "paused"
                   : P.live                     ? "playing"
                                                 : "starting";
  char codec[32] = "", hdr[32] = "", profile[20] = "", lang[16] = "";
#if SB_WEBOS
  VidDolbyReport v;
  video_dolby_report(&v);
  declaration = v.declared;
  evidence = v.evidence;
  video_codec(codec, sizeof codec);
#endif
  if (!codec[0] && converted)
    snprintf(codec, sizeof codec, "%s", P.diagVideoCodec);
  if (!codec[0])
    mkv_video_codec(mkv, codec, sizeof codec);
  video_hdr(hdr, sizeof hdr);
  int dv = mkv_dovi(mkv, NULL);
  if (dv <= 0 && converted)
    dv = P.dts.dv;
  if (dv > 0 || strcasestr(hdr, "dolby"))
    dv_profile(profile, dv);

  VidTrack a = audio_playing_report();
  SoundImmersive actual = sound_immersive(a.immersive);
  immersive = actual == SOUND_IMMERSIVE_ATMOS ? "Atmos" : actual == SOUND_IMMERSIVE_NONE ? "None" : "";
  AudioTracks tracks;
  audio_read(&tracks);
  int index = converted ? P.dts.convOrd : audio_native_current();
  int ord = audio_file_current(&tracks);
  for (int i = 0; !converted && i < tracks.nNative; i++)
    if (tracks.native[i].idx == index) {
      snprintf(lang, sizeof lang, "%s", tracks.native[i].lang);
      break;
    }
  if (!subs_lang_name(lang) && ord >= 0 && ord < tracks.nFile && subs_lang_name(tracks.file[ord].lang))
    snprintf(lang, sizeof lang, "%s", tracks.file[ord].lang);
  if (!*lang && converted && index >= 0 && index < P.dts.nOriginal)
    snprintf(lang, sizeof lang, "%s", P.dts.original[index].lang);
  const char *audio = converted ? (P.dts.copyA ? P.dts.copiedCodec : "AC3") : a.codec;
  int channels = converted && P.dts.outCh > 0 ? P.dts.outCh : a.channels;
  HlsConvStats proxy = dv_proxy_stats();
  const char *route = playback_route();
#if SB_WEBOS && SB_STARFISH
  if (video_starfish_active()) {
    int ready = -1, dropped = -1;
    video_starfish_frames(&ready, &dropped);
    if (ready >= 0)
      cJSON_AddNumberToObject(p, "videoFramesReady", ready);
    if (dropped >= 0)
      cJSON_AddNumberToObject(p, "videoFramesDropped", dropped);
  }
#endif
  static const char *const codecs[] = { "AVC", "H264", "H.264", "HEVC", "H265", "H.265", "AV1", "VP8", "VP9",
                                        "MPEG2", "MPEG4", "VC1", "AC3", "AC-3", "EAC3", "E-AC-3", "DTS",
                                        "DTS-HD", "TRUEHD", "MLP", "AAC", "OPUS", "FLAC", "PCM", "MP3",
                                        "V_MPEGH/ISO/HEVC", "V_MPEG4/ISO/AVC", "A_AC3", "A_EAC3", "A_TRUEHD", NULL };
  static const char *const hdrTypes[] = { "DolbyVision", "Dolby Vision", "HDR", "HDR10", "HDR10+", "HLG", "SDR",
                                         "Technicolor", "none", NULL };
  DiagError error = state == VID_ERROR ? DIAG_ERROR_NATIVE : P.diagError;
  if (!error && proxy.packError[0])
    error = DIAG_ERROR_PACKAGING;
  int errorCode = state == VID_ERROR ? diag_native_code() : P.diagVideoError;

  diag_string(p, "playbackState", st);
  diag_string(p, "route", route);
  diag_string(p, "dolbyVisionProfile", profile);
  diag_string(p, "videoCodec", diag_choice(codec, codecs));
  diag_string(p, "hdrType", diag_choice(hdr, hdrTypes));
  cJSON_AddNumberToObject(p, "fps", video_fps());
  cJSON_AddNumberToObject(p, "width", video_width());
  cJSON_AddNumberToObject(p, "height", video_height());
  cJSON_AddNumberToObject(p, "sourceSequence", loadGen);
  if (P.measuredPicture)
    cJSON_AddNumberToObject(p, "timeToFirstPictureMs", round(P.firstPictureMs));
  cJSON_AddNumberToObject(p, "seekCount", P.metrics.seeks);
  cJSON_AddNumberToObject(p, "seekTimeouts", P.metrics.timedOut);
  if (P.metrics.confirmed)
    cJSON_AddNumberToObject(p, "lastSeekConfirmMs", round(P.metrics.lastSeekMs));
  cJSON_AddNumberToObject(p, "rebufferCount", P.metrics.stalls);
  cJSON_AddNumberToObject(p, "rebufferSeconds", round(P.metrics.stalledSec * 100) / 100);
  double pos = video_time(), end = video_buffered_end();
  if (end > 0 && pos >= 0 && end >= pos)
    cJSON_AddNumberToObject(p, "playerBufferAheadSeconds", round((end - pos) * 10) / 10);
  diag_string(p, "audioCodec", diag_choice(audio, codecs));
  cJSON_AddNumberToObject(p, "audioChannels", channels);
  cJSON_AddNumberToObject(p, "audioTrackIndex", index);
  diag_string(p, "audioLanguage", subs_lang_name(lang));
  diag_string(p, "atmosDeclaration", declaration);
  diag_string(p, "atmosEvidence", evidence);
  diag_string(p, "immersive", immersive);
  diag_string(p, "soundOutput", output);
  cJSON_AddNumberToObject(p, "positionSeconds", pos);
  cJSON_AddNumberToObject(p, "durationSeconds", dur());
  cJSON_AddBoolToObject(p, "buffering", state == VID_LOADING || state == VID_BUFFERING || P.dts.conv == 1);
  cJSON_AddNumberToObject(p, "proxyRequests", (double)proxy.playlists + proxy.inits + proxy.video + proxy.audio);
  cJSON_AddNumberToObject(p, "proxyCuts", proxy.cuts);
  const HlsConvStats *input = P.failed && !P.dts.conv ? &P.dts.priorProxy : &proxy;
  if (input->inputError) {
    cJSON_AddNumberToObject(p, "proxyInputError", input->inputError);
    cJSON_AddNumberToObject(p, "proxyInputHttp", input->inputHttp);
  }
  if (converted && proxy.ringMiB > 0) {
    cJSON_AddNumberToObject(p, "proxyDolbyVisionProfile", P.dts.dvOut);
    cJSON_AddNumberToObject(p, "proxyRingMiB", proxy.ringMiB);
    cJSON_AddNumberToObject(p, "proxyConnections", proxy.parallel);
    cJSON_AddNumberToObject(p, "proxyReadWaits", proxy.readStalls);
    if (proxy.netMbps > 0)
      cJSON_AddNumberToObject(p, "proxyNetworkMbps", proxy.netMbps);
    if (proxy.needMbps > 0) {
      cJSON_AddNumberToObject(p, "proxyDemandMbps", proxy.needMbps);
      cJSON_AddNumberToObject(p, "proxyInputAheadSeconds", proxy.aheadSec);
      cJSON_AddNumberToObject(p, "proxyTargetSeconds", proxy.targetSec);
    }
  }
  diag_string(p, "fallback", P.r81.on ? "Continuous proxy for resume" : P.diagFallback);
  diag_error(p, error, errorCode);
}
#endif

/* Stats for nerds: what plays and how, a few short lines (n of them filled) */
int player_nerd_lines(char (*out)[120], int max) {
  if (!P.open || max < 1)
    return 0;
  int n = 0;
  double t = video_time(), d = dur(), buf = video_buffered_end() - t;
  const char *st = P.closing                      ? "closing"
                   : !P.started                   ? "starting"
                   : paused()                     ? "paused"
                   : video_state() == VID_PLAYING ? "playing"
                                                  : "waiting";
  snprintf(out[n++], 120, "player  %s  %d:%02d / %d:%02d", st, (int)t / 60, (int)t % 60, (int)d / 60, (int)d % 60);
  if (n < max) {
    char hdr[32] = "", fp[24] = "";
    video_hdr(hdr, sizeof hdr);
    double fps = video_fps();
    if (fps > 0)
      snprintf(fp, sizeof fp, " @ %.5g fps", fps);
    const char *range = fmtfacts_tv_range(hdr);
    snprintf(out[n++], 120, "video  %dx%d%s · %s", video_width(), video_height(), fp,
             *range ? range : "range unreported");
  }
  if (n < max) {
    VidTrack a = audio_playing_report();
    char ch[24] = "";
    if (a.channels > 0)
      snprintf(ch, sizeof ch, " · %d ch", a.channels);
    snprintf(out[n++], 120, "audio  %s%s%s", audio_codec_label(a.codec), ch,
             P.dts.conv == 2 ? (P.dts.copyA ? " · copied" : " · converted to AC3 (no Atmos)") : "");
  }
  if (n < max && P.dts.dvInfo[0])
    snprintf(out[n++], 120, "dolby  %.112s", P.dts.dvInfo);
#if SB_WEBOS
  if (P.started && !P.isTrailer) {
    VidDolbyReport v;
    video_dolby_report(&v);
    HlsConvStats proxy = dv_proxy_stats();
    const SoundPath *sound = best_sound_path();
    const char *dev = plat_device_name();
    char rc[24] = "", joc[16] = "unreported", picture[120], audio[120], stamp[24];
    if (v.hasResult)
      snprintf(rc, sizeof rc, " · rc %d", v.result);
    if (P.dts.jocComplexity)
      snprintf(joc, sizeof joc, "%d", P.dts.jocComplexity);
    if (n < max)
      snprintf(out[n++], 120, "declared  %s · %s%s", v.declared, v.evidence, rc);
    if (n < max)
      snprintf(out[n++], 120, "sourceInfo  %s · %s", audio_immersive_label(v.sourceImmersive), dv_observed_at(v.sourceAt, stamp));
    if (n < max)
      snprintf(out[n++], 120, "audioInfo  %s · %s", audio_immersive_label(v.audioImmersive), dv_observed_at(v.audioAt, stamp));
    if (n < max)
      snprintf(out[n++], 120, "Atmos  JOC %s · named %s", joc, dv_named_audio());
    if (n < max)
      snprintf(out[n++], 120, "sound output  %s · %s · #%u", sound_output_label(sound), dv_sound_path(), sound->revision);
    if (n < max)
      snprintf(out[n++], 120, "digital output  %s · eARC %s · formats %s", sound_digital_label(sound),
               sound_earc_label(sound), sound->formatsKnown ? "listed" : "unknown");
    if (n < max)
      snprintf(out[n++], 120, "release  %s · DV from MKV %s", dv_release(dev), best_native_dv_mkv(dev) ? "yes" : "no");
    if (n < max)
      snprintf(out[n++], 120, "HDR type  %s · first DV %s", dv_range_label(v.hdr), dv_observed_at(v.firstDolbyAt, stamp));
    if (n < max && (P.dts.conv || proxy.playlists || proxy.video || proxy.audio))
      snprintf(out[n++], 120, "HLS proxy  playlists %u · inits %u · video %u · audio %u · cuts %u",
               proxy.playlists, proxy.inits, proxy.video, proxy.audio, proxy.cuts);
    if (n < max && proxy.packError[0])
      snprintf(out[n++], 120, "packaging failed");
    if (n < max && P.dts.conv == 2) {
      converter_readout(&proxy, out[n]);
      if (out[n][0])
        n++;
    }
    dv_lesson_lines(picture, audio);
    if (n < max)
      snprintf(out[n++], 120, "DV lessons  %.107s", picture);
    if (n < max)
      snprintf(out[n++], 120, "Atmos lessons  %.104s", audio);
  }
#endif
  if (n < max)
    snprintf(out[n++], 120, "buffer  %.0f s ahead  ·  %s", buf > 0 ? buf : 0,
             P.dts.conv ? "local stream"
             : P.isP2p   ? "P2P"
             : P.isHls ? "HLS"
                       : "direct");
  if (n < max && P.isP2p) {
    char pl[96];
    if (p2p_peer_line(pl, sizeof pl))
      snprintf(out[n++], 120, "p2p  %s", pl);
  }
  if (n < max) {
    double am = asssubs_render_ms();
    if (asssubs_on())
      snprintf(out[n++], 120, "subtitles  styled, %.0f ms a render", am);
    else if (P.curSub[0])
      snprintf(out[n++], 120, "subtitles  plain");
  }
  return n;
}

static void dly_draw(void) {
  float a = P.dlyA.v;
  if (a <= 0.004f) {
    DG.h = 0;
    return;
  }
  /* [ - ]  +0.25 s  [ + ]  |  [ play ]  [ Done ]: one row, the value large between its two keys */
  const float B = 76, G = 18, VW = 230, h = 120;
  static TMemo dW;
  const char *dn = T("Done");
  float dw = tm_width(&dW, dn, 26, 700, 0) + 64;
  float w = 28 + B + G + VW + G + B + 28 + 2 + 28 + B + G + dw + 28, x = SB_W / 2 - w / 2, y = 44 - 24 * (1 - a);
  gfx_opacity_push(a);
  gfx_offset_push(nudge_x(&P.nudge), 0);
  gfx_shadow(x, y + 16, w, h, 30, 52, BLACK_A(150));
  gfx_rrect_v(x, y, w, h, 30, col_alpha(NOIR_OBS_TOP, 238 / 255.0f), col_alpha(NOIR_OBS_BASE, 246 / 255.0f));
  gfx_rrect_v(x, y, w, h * 0.42f, 30, WHITE_A(16), WHITE_A(0));
  lglass_rim(x, y, w, h, 30, 0, 0.30f, 1);
  gfx_ring(x, y, w, h, 30, 1.5f, WHITE_A(46));
  float cy = y + h / 2, bx[4], bw[4];
  bx[0] = x + 28;
  bw[0] = B;
  float vx = bx[0] + B + G;
  bx[1] = vx + VW + G;
  bw[1] = B;
  float sep = bx[1] + B + 28;
  bx[2] = sep + 2 + 28;
  bw[2] = B;
  bx[3] = bx[2] + B + G;
  bw[3] = dw;
  gfx_rect(sep, cy - 30, 1.5f, 60, WHITE_A(40)); /* the timing apart from the playing */
  for (int i = 0; i < 4; i++) {
    DG.x[i] = bx[i];
    DG.w[i] = bw[i];
  }
  DG.y = cy - B / 2;
  DG.h = B;
  /* the focus: one accent shape gliding between the buttons (a circle, stretching into the Done pill) */
  {
    float k = P.dlyR.v;
    int i0 = (int)floorf(k);
    if (i0 < 0)
      i0 = 0;
    if (i0 > 2)
      i0 = 2;
    float f = k - i0;
    if (f < 0)
      f = 0;
    if (f > 1)
      f = 1;
    float fx = bx[i0] + (bx[i0 + 1] - bx[i0]) * f, fw = bw[i0] + (bw[i0 + 1] - bw[i0]) * f;
    if (k >= 3) {
      fx = bx[3];
      fw = bw[3];
    }
    gfx_rrect(fx, cy - B / 2, fw, B, B / 2, ACC);
    gfx_ring_out(fx, cy - B / 2, fw, B, B / 2, 4, acc_a(0.35f));
  }
  for (int i = 0; i < 4; i++) {
    int f = (int)floorf(P.dlyR.v + 0.5f) == i;
    uint32_t c = f ? ACC_FG : WHITE_A(240);
    if (!f)
      gfx_rrect(bx[i], cy - B / 2, bw[i], B, B / 2, WHITE_A(22));
    if (i < 2) {
      float s = 26, t = 4;
      gfx_rrect(bx[i] + B / 2 - s / 2, cy - t / 2, s, t, 2, c);
      if (i == 1)
        gfx_rrect(bx[i] + B / 2 - t / 2, cy - s / 2, t, s, 2, c);
    } /* - and + drawn: even strokes, centred */
    else if (i == 2)
      icon_draw(paused() ? "p_play" : "p_pause", bx[i] + B / 2 - 17, cy - 17, 34, c);
    else
      text_draw(dn, bx[i] + bw[i] / 2, cy - text_line_height(26) / 2.0f, 26, 700, c, 0, 0, ALIGN_CENTER);
  }
  /* the delay: large, a small lift when it changes; under it what it means */
  {
    char v[32];
    if (P.subDelay == 0)
      snprintf(v, sizeof v, "0.00 s");
    else
      snprintf(v, sizeof v, "%s%.2f s", P.subDelay > 0 ? "+" : "\xe2\x88\x92", fabs(P.subDelay));
    float e = (float)((now_() - P.dlyAt) / 0.22);
    e = e < 0 ? 0 : e > 1 ? 1 : e;
    float lift = 6 * (1 - ease_apply(EASE_OUT, e));
    text_draw(v, vx + VW / 2, cy - 30 - lift, 40, 800, WHITE_A(255), -0.4f, 0, ALIGN_CENTER);
    const char *m = P.subDelay > 0   ? T("Subtitles later")
                    : P.subDelay < 0 ? T("Subtitles earlier")
                                     : T("Subtitle delay");
    text_draw(m, vx + VW / 2, cy + 18, 22, 600, WHITE_A(204), 0, VW, ALIGN_CENTER);
  }
  gfx_offset_pop();
  gfx_opacity_pop();
}
