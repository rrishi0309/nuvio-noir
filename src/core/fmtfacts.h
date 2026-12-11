/* Source columns and the reasons a pick fits, with playback observations supplied by the caller. */
#ifndef SB_FMTFACTS_H
#define SB_FMTFACTS_H
#include "core/best.h"

typedef enum { FMT_UNKNOWN, FMT_EXACT, FMT_FALLBACK } FmtChipState;
typedef enum { FMT_ROUTE_AUTO, FMT_ROUTE_DIRECT, FMT_ROUTE_LOCAL } FmtRoute;
typedef struct { FmtChipState state; char text[64]; } FmtChip;
typedef struct {
  const TvCaps *caps;                /* NULL before the probe */
  unsigned pass;                     /* best_audio_passthrough(), or sound_path_caps() */
  int dtsMode, dtsUnavailable;       /* best_dts_mode(), best_tv_lacks_dts() */
  int (*learned)(const char *what);   /* best_learned() or supplied answers, -1 unknown */
  double durMin, mbps;               /* 0 means unknown */
  const char *audioLang;             /* best_set_langs()'s audio setting, defaults to English */
  FmtRoute route;
  int immersive;                     /* set by fmtfacts_set_playback(), -1 unknown */
  const char *playedRange, *convertedAudio;
  int observed;                      /* set by fmtfacts_set_playback() */
} FmtFactsInput;
typedef struct {
  FmtChip res, range, audio, video;   /* video is for codec warnings and Info, empty when unlabelled */
  char size[24], bitrate[24], service[24], release[256], addon[96], why[128];
  int out, needsDownload, instant;
} FmtFacts;

/* Keep the observations with the stream/selected track. Reset with AUTO, -1, NULL, NULL.
   range is the TV's HDR name, audio the converter output (e.g. "AC3 5.1"); strings live through fmtfacts(). */
void fmtfacts_set_playback(FmtFactsInput *in, FmtRoute route, int immersive, const char *range, const char *audio);
void fmtfacts(const Stream *s, const FmtFactsInput *in, FmtFacts *out);
#endif
