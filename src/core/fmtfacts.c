#include "core/fmtfacts.h"
#include "core/soundpath.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void chip(FmtChip *c, FmtChipState state, const char *word, const char *plays) {
  c->state = state;
  if (state == FMT_FALLBACK) snprintf(c->text, sizeof c->text, "%s > %s", word, plays);
  else if (state == FMT_UNKNOWN && *word) snprintf(c->text, sizeof c->text, "%s ?", word);
  else snprintf(c->text, sizeof c->text, "%s", *word ? word : "?");
}
static int lesson(const FmtFactsInput *in, const char *key) { return in->learned ? in->learned(key) : -1; }
static int token_char(char c) { return isalnum((unsigned char)c) || c == '_'; }
static const char *word_at(const char *s, const char *w) {
  size_t n = strlen(w);
  for (const char *p = s; (p = strcasestr(p, w)); p++) if ((p == s || !token_char(p[-1])) && !token_char(p[n])) return p;
  return NULL;
}
/* Read a named profile next to the DV tag. Mask it for the audio parser so 8.1 isn't a channel count. */
static const char *dv_profile(char *label) {
  static const char *const tags[] = { "dolby vision", "dolby.vision", "dolbyvision", "dovi", "dv" };
  static const char *const profiles[] = { "8.1", "8.4", "7", "5", "8" };
  for (size_t i = 0; i < sizeof tags / sizeof *tags; i++) {
    const char *p = word_at(label, tags[i]); if (!p) continue;
    p += strlen(tags[i]); p += strspn(p, " ._-:(");
    if (!strncasecmp(p, "profile", 7)) p += 7;
    if (*p == 'p' || *p == 'P') p++;
    p += strspn(p, " ._-:(");
    for (size_t j = 0; j < sizeof profiles / sizeof *profiles; j++) {
      size_t n = strlen(profiles[j]); if (strncmp(p, profiles[j], n) || token_char(p[n])) continue;
      memset(label + (p - label), ' ', n); return profiles[j];
    }
  }
  return "";
}
static int extension(const char *s, const char *ext, int url) {
  size_t n = url ? strcspn(s, "?#") : strlen(s), e = strlen(ext);
  return n >= e && !strncasecmp(s + n - e, ext, e);
}
static FmtRoute route_of(const Stream *s, const char *label, int dv, int p7, int converting) {
  if (!s->url[0]) return FMT_ROUTE_AUTO;
  if (extension(s->url, ".m3u8", 1)) return FMT_ROUTE_DIRECT;
  if (p7 || converting || (dv && (extension(s->filename, ".mkv", 0) || extension(s->url, ".mkv", 1) || word_at(label, "mkv"))))
    return FMT_ROUTE_LOCAL;
  if (dv && !extension(s->filename, ".mp4", 0) && !extension(s->url, ".mp4", 1) && !word_at(label, "mp4")) return FMT_ROUTE_AUTO;
  return FMT_ROUTE_DIRECT;
}
static int picture(FmtChip *c, const FmtFactsInput *in, const char *hdr, const char *prof, FmtRoute route) {
  int dv = !strncmp(hdr, "DV", 2), p7 = !strcmp(prof, "7");
  const char *base = strstr(hdr, "HDR10");
  char name[16]; snprintf(name, sizeof name, "DV%s%s", *prof ? " " : "", prof);
  const char *played = in->playedRange;
  if (played && !strcasecmp(played, "none")) played = "SDR";
  int reportedDv = played && (strcasestr(played, "dolby") || !strcasecmp(played, "DV"));
  if (played && *played) {
    if (reportedDv && p7 && route == FMT_ROUTE_LOCAL) chip(c, FMT_FALLBACK, "DV 7", "8.1");
    else if (reportedDv) chip(c, FMT_EXACT, "DV", NULL);
    else if (dv) chip(c, FMT_FALLBACK, p7 ? "DV 7" : "DV", played);
    else if (base && !strcmp(base, "HDR10+") && !strcasecmp(played, "HDR10")) chip(c, FMT_FALLBACK, base, played);
    else chip(c, FMT_EXACT, played, NULL);
    return reportedDv && c->state == FMT_EXACT;
  }
  if (dv) {
    if (route == FMT_ROUTE_LOCAL) {
      int seen = lesson(in, !strcmp(prof, "5") ? "dv5Hls" : "dv81Hls");
      if (!*prof) { int p5 = lesson(in, "dv5Hls"); if (p5 != seen) seen = -1; }
      if (seen == 0) chip(c, FMT_FALLBACK, p7 ? "DV 7" : "DV", "HDR10");
      else if (seen == 1 && p7) chip(c, FMT_FALLBACK, "DV 7", "8.1");
      else chip(c, seen == 1 ? FMT_EXACT : FMT_UNKNOWN, seen == 1 || p7 ? name : "DV", NULL);
    } else if (in->caps && in->caps->dv && route == FMT_ROUTE_DIRECT && !p7) chip(c, FMT_EXACT, name, NULL);
    else if (base && in->caps && !in->caps->dv && in->caps->hdr) chip(c, FMT_FALLBACK, "DV", "HDR10");
    else chip(c, FMT_UNKNOWN, p7 ? "DV 7" : "DV", NULL);
  } else if (!strcmp(hdr, "HDR10+") && in->caps && in->caps->hdr) chip(c, FMT_FALLBACK, hdr, "HDR10");
  else chip(c, *hdr && (!strcmp(hdr, "SDR") || (in->caps && in->caps->hdr)) ? FMT_EXACT : FMT_UNKNOWN, hdr, NULL);
  return dv && c->state == FMT_EXACT;
}
static void dolby_word(const char *audio, char *out, size_t cap, int dd) {
  int codec = sound_codec(audio);
  if (codec == SOUND_EAC3 || codec == SOUND_AC3) {
    const char *tail = strchr(audio, ' '); /* best_audio_of() and the converter both put channels after the codec */
    snprintf(out, cap, "%s%s", codec == SOUND_EAC3 ? "DD+" : dd ? "DD" : "AC-3", tail ? tail : "");
  } else snprintf(out, cap, "%s", audio);
}
static int sound(FmtChip *c, const FmtFactsInput *in, const char *audio, const char *label, int convert, FmtRoute route) {
  int codec = sound_codec(audio), atmos = strstr(audio, "Atmos") != NULL, immersive = in->observed ? in->immersive : -1;
  char name[32]; dolby_word(audio, name, sizeof name, 0);
  if (codec == SOUND_TRUEHD) snprintf(name, sizeof name, "%s", atmos ? "TrueHD Atmos" : "TrueHD");
  if (codec == SOUND_DTS || codec == SOUND_DTSHD) { char *ch = strrchr(name, ' '); if (ch && isdigit((unsigned char)ch[1])) *ch = 0; }
  if (in->convertedAudio && *in->convertedAudio) {
    char played[32]; dolby_word(in->convertedAudio, played, sizeof played, 1);
    chip(c, *name ? FMT_FALLBACK : FMT_EXACT, *name ? name : played, played); return 0;
  }
  if (convert) {
    char companion[32], plays[32]; int other = best_dolby_companion(label, companion, sizeof companion);
    dolby_word(other ? companion : best_converted_audio(audio), plays, sizeof plays, 1);
    if (other && route == FMT_ROUTE_LOCAL && strstr(plays, "Atmos") && immersive <= 0) {
      char *at = strstr(plays, " Atmos");
      if (immersive == 0) memmove(at, at + 6, strlen(at + 6) + 1);
      else { chip(c, FMT_UNKNOWN, name, NULL); return 0; }
    }
    chip(c, FMT_FALLBACK, name, plays); return 0;
  }
  if (codec == SOUND_EAC3 && (atmos || immersive == 1)) {
    const char *ch = strrchr(audio, ' '); if (!ch || !isdigit((unsigned char)ch[1])) ch = "";
    if (immersive == 0) { char played[24]; snprintf(played, sizeof played, "DD+%s", ch); chip(c, FMT_FALLBACK, "DD+ Atmos", played); }
    else if (immersive < 0 && route != FMT_ROUTE_DIRECT) chip(c, FMT_UNKNOWN, "DD+ Atmos", NULL);
    else { snprintf(name, sizeof name, "DD+ Atmos%s", ch); chip(c, FMT_EXACT, name, NULL); }
    return c->state == FMT_EXACT;
  }
  if (codec == SOUND_TRUEHD && atmos && immersive == 0) { chip(c, FMT_FALLBACK, name, "TrueHD"); return 0; }
  if (codec == SOUND_TRUEHD && atmos && immersive < 0 && route == FMT_ROUTE_LOCAL) { chip(c, FMT_UNKNOWN, name, NULL); return 0; }
  int verify = !strncmp(name, "FLAC", 4) ? lesson(in, "flac") : !strncmp(name, "Opus", 4) ? lesson(in, "opus") :
    !strncmp(name, "LPCM", 4) ? lesson(in, "lpcm") : !strncmp(name, "Vorbis", 6) ? lesson(in, "vorbis") : 1;
  chip(c, *name && strncmp(name, "Atmos", 5) && verify == 1 ? FMT_EXACT : FMT_UNKNOWN, name, NULL);
  return codec == SOUND_TRUEHD && atmos && c->state == FMT_EXACT;
}
static int instant_service(const Stream *s, char *out, size_t cap) {
  static const char *const codes[] = { "RD", "AD", "PM", "TB", "DL", "ED", "OC" };
  for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) {
    const char *p = word_at(s->name, codes[i]); if (!p) p = word_at(s->title, codes[i]); if (!p) continue;
    p += strlen(codes[i]); p += strspn(p, " ");
    if (*p == '+' || !strncmp(p, "⚡", strlen("⚡"))) { snprintf(out, cap, "%s+", codes[i]); return 1; }
  }
  if (word_at(s->name, "instant") || word_at(s->title, "instant") || word_at(s->name, "cached") || word_at(s->title, "cached")) {
    snprintf(out, cap, "Instant"); return 1;
  }
  return 0;
}
static void why_line(char *out, size_t cap, int dv, int atmos, int direct, int instant, int fits, int lang) {
  const char *words[] = { dv ? "Dolby Vision here" : NULL, atmos ? "Atmos here" : NULL, direct ? "Plays direct" : NULL,
    instant ? "Instant" : NULL, fits ? "Fits the measured line" : NULL, lang ? "Preferred audio language" : NULL };
  int n = 0; size_t k = 0;
  for (size_t i = 0; i < sizeof words / sizeof *words && n < 3; i++) if (words[i]) {
    k += snprintf(out + k, cap - k, "%s%s", n ? " · " : "", words[i]); n++;
  }
}
void fmtfacts_set_playback(FmtFactsInput *in, FmtRoute route, int immersive, const char *range, const char *audio) {
  in->route = route; in->immersive = immersive; in->observed = 1; in->playedRange = range; in->convertedAudio = audio;
}
void fmtfacts(const Stream *s, const FmtFactsInput *in, FmtFacts *out) {
  *out = (FmtFacts){0};
  char label[2048], hdr[32], audio[32]; best_stream_info(s, label, sizeof label); best_hdr_of(label, hdr, sizeof hdr);
  BestSource b; best_source(s, label, in->audioLang, &b);
  const char *prof = !strncmp(hdr, "DV", 2) ? dv_profile(label) : "";
  best_audio_of(label, audio, sizeof audio);
  if (!audio[0] && word_at(label, "LPCM")) snprintf(audio, sizeof audio, "LPCM");
  if (!audio[0] && word_at(label, "Vorbis")) snprintf(audio, sizeof audio, "Vorbis");
  int codec = sound_codec(audio), receiver = !!(in->pass & SOUND_PASS_TRUEHD);
  int dts = codec == SOUND_DTS || codec == SOUND_DTSHD, dl = dts ? lesson(in, "dts") : -1;
  int nativeDts = !receiver && dl == 1;
  int convert = (codec == SOUND_TRUEHD && !(in->pass & SOUND_PASS_TRUEHD) && !(in->caps && in->caps->truehd)) ||
    (dts && sound_codec_bad(codec, in->pass, in->dtsMode, !nativeDts && (receiver || in->dtsUnavailable || dl == 0), 0));
  char companion[32]; int namedCompanion = convert && best_dolby_companion(label, companion, sizeof companion);
  FmtRoute route = in->route == FMT_ROUTE_AUTO ? route_of(s, label, !strncmp(hdr, "DV", 2), !strcmp(prof, "7"), convert && !namedCompanion) : in->route;
  const char *res = best_res_of(label);
  chip(&out->res, *res ? FMT_EXACT : FMT_UNKNOWN, res, NULL);
  if (*res && in->caps && in->caps->maxRes) {
    int pixels = !strcmp(res, "4K") ? 2160 : !strcmp(res, "SD") ? 480 : atoi(res);
    if (pixels > in->caps->maxRes) out->out = 1;
  }
  int dvHere = picture(&out->range, in, !*hdr && word_at(label, "SDR") ? "SDR" : hdr, prof, route);
  int atmosHere = sound(&out->audio, in, audio, label, convert, route);
  if (dts && !convert && !nativeDts && !sound_codec_passes(codec, in->pass) && !in->convertedAudio)
    chip(&out->audio, FMT_UNKNOWN, audio, NULL);
  int av1 = best_fmt_of(label) & FMT_AV1;
  if (av1 || b.hi10) chip(&out->video, av1 && in->caps && in->caps->av1 && !b.hi10 ? FMT_EXACT : FMT_UNKNOWN, b.hi10 ? "H.264 10-bit" : "AV1", NULL);
  out->out |= b.cam || b.hi10 || (av1 && in->caps && !in->caps->av1);
  out->needsDownload = b.needsDownload;
  snprintf(out->release, sizeof out->release, "%s", b.release); snprintf(out->addon, sizeof out->addon, "%s", s->addon);
  if (b.mb >= 1024) snprintf(out->size, sizeof out->size, "%.1f GB", b.mb / 1024);
  else if (b.mb > 0) snprintf(out->size, sizeof out->size, "%.0f MB", b.mb);
  double need = b.mb > 0 && in->durMin > 0 ? b.mb * 8 / (in->durMin * 60) : 0;
  if (need > 0) snprintf(out->bitrate, sizeof out->bitrate, "%.0f Mb/s", need);
  if (s->p2p && b.seeds >= 0) snprintf(out->service, sizeof out->service, "%d", b.seeds);
  else if (s->url[0] && !s->p2p && !b.needsDownload) out->instant = instant_service(s, out->service, sizeof out->service);
  double cap = s->p2p ? fmin(in->mbps, b.seeds > 0 ? 2 + b.seeds * 0.8 : 4) : in->mbps;
  if (!out->out && !out->needsDownload && s->url[0]) why_line(out->why, sizeof out->why, dvHere, atmosHere, route == FMT_ROUTE_DIRECT,
    out->instant, need > 0 && need * (s->p2p ? 1.6 : 1.15) <= cap, b.preferredAudio);
}
