/* Source columns and the reasons a pick fits, with playback observations supplied by the caller. */
#ifndef SB_FMTFACTS_H
#define SB_FMTFACTS_H
#include "core/best.h"

typedef enum { FMT_UNKNOWN, FMT_EXACT, FMT_FALLBACK } FmtChipState;
typedef enum { FMT_ROUTE_AUTO, FMT_ROUTE_DIRECT, FMT_ROUTE_LOCAL } FmtRoute;
typedef struct {
  FmtChipState state;
  char text[64];
} FmtChip;
typedef struct {
  const TvCaps *caps; /* NULL before the probe */
  unsigned pass; /* best_audio_passthrough(), or sound_path_caps() */
  int dtsMode, dtsUnavailable; /* DTS override and whether the device has ruled out native DTS */
  int nativeDvMkv; /* best_native_dv_mkv(), when the firmware release is known */
  int keepDv7, forceDvRestream, noConverter; /* Dolby Vision route and converter availability */
  int baseOnly81; /* 8.1 with converted sound is restricted to the base picture */
  int (*learned)(const char *what); /* best_learned() or supplied answers, -1 unknown */
  double durMin, mbps; /* 0 means unknown */
  const char *title; /* optional title to trim from the release label */
  const char *audioLang; /* NULL defaults to English; "" leaves the file's language choice alone */
  const char *audioFallback; /* optional second choice when forcing the original language */
  FmtRoute route;
  int noAtmos; /* the selected sound path cannot be expected to carry Atmos */
  int outputUnknown; /* keep file candidates, suppress claims about this setup */
  int immersive; /* set by fmtfacts_set_playback(), -1 unknown */
  const char *playedRange, *convertedAudio;
  int observed; /* set by fmtfacts_set_playback() */
} FmtFactsInput;
/* Highlight a listed format unless the selected route rules it out.
   A highlight is a candidate, not confirmation from the decoder. */
typedef struct {
  int dv, atmos, losesAtmos, unplayable;
  int fileAtmos; /* soundtrack metadata, independent of LG's selected output */
} FmtSource;
typedef struct {
  FmtChip res, range, audio, video; /* video is for codec warnings and Info, empty when unlabelled */
  char size[24], bitrate[24], service[24], release[256], addon[96], why[128];
  char source[12], codec[8], languages[40];
  char labelRange[48], labelAudio[32]; /* formats named by the addon */
  int out, needsDownload, instant, mayBuffer;
  int dvHere, atmosHere, observed;
  FmtSource highlight;
} FmtFacts;

/* Keep the observations with the stream/selected track. Reset with AUTO, -1, NULL, NULL.
   range is the TV's HDR name, audio the converter output (e.g. "AC3 5.1"); strings live through fmtfacts(). */
void fmtfacts_set_playback(FmtFactsInput *in, FmtRoute route, int immersive, const char *range, const char *audio);
void fmtfacts(const Stream *s, const FmtFactsInput *in, FmtFacts *out);
FmtSource fmtfacts_source_formats(const Stream *s, const StreamFormat *fmt, const FmtFactsInput *in);
/* Also returns the setup's audio prediction in fmt for scoring. */
FmtSource fmtfacts_resolve_source(const Stream *s, StreamFormat *fmt, const FmtFactsInput *in);
void fmtfacts_badges(const FmtFacts *f, char *out, size_t cap);
/* Source rows also show named formats while a playback route is unknown. */
void fmtfacts_source_badges(const FmtFacts *f, char *out, size_t cap);
const Stream *best_pick_for_setup(const Stream *const *list, int n, const FmtFactsInput *in, const BestLangs *langs);

const Stream *best_pick_for_setup_order(const Stream *const *list, int n, const FmtFactsInput *in,
                                        const BestLangs *langs, const BestOrder *order);

#ifndef SB_BEST_PURE
FmtFactsInput fmtfacts_setup(int durMin, const char *audioLang);
void sb_streams_warm_badges(const char *type, const char *vid, int durMin, const BestLangs *langs, char *out, size_t cap);
#endif

/* The player's strip and Info sheet (SPEC 5.5): what the TV reported and what the app decided, the stream's label only
   as unknown. The route, the TV's immersive flag and range and the converter's output come from
   fmtfacts_set_playback(); the rest from FmtNow. */
typedef enum { FMT_INK_PLAIN, FMT_INK_DV, FMT_INK_HDR, FMT_INK_ATMOS, FMT_INK_AUDIO } FmtInk;
typedef struct {
  FmtChip chip;
  FmtInk ink;
} FmtNowChip;
typedef struct {
  const char *codec;
  int channels; /* the playing track as the TV lists it ("EAC3", "ec-3", "A_TRUEHD"), "" unknown */
  int atmosNamed; /* that track is named Atmos / JOC in the file (the TV's flag decides) */
  const char *convertedFrom; /* the file's track the app converts ("TrueHD Atmos"), NULL: the label's */
  int toReceiver; /* best_audio_output(): 1 passed on untouched, 0 the TV decodes, -1 unknown */
  int width, height;
  double fps; /* the picture as the TV reports it, 0 unknown */
  double bytes, seconds; /* the file's size and length, 0 unknown */
  int dvFile, dvSent; /* Dolby Vision as the app read the file (5, 7, 8; 81 for 8.1) and sends it (0 none) */
} FmtNow;
typedef struct {
  FmtNowChip picture, sound, frame;
  char rate[24], dvNote[64];
} FmtNowFacts;
/* Normalize the TV's current hdrType. An empty result means no report yet. */
const char *fmtfacts_tv_range(const char *hdr);
void fmtfacts_now(const Stream *s, const FmtFactsInput *in, const FmtNow *now, FmtNowFacts *out);
/* one audio track as the TV lists it, in the chips' words: Atmos exact only on the TV's own flag (the audio tray) */
FmtInk fmtfacts_track(const char *codec, int channels, int immersive, int atmosNamed, FmtChip *out);
#endif
