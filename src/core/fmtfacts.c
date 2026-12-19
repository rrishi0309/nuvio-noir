/* Source predictions and playback observations for the format strip. */
#include "core/fmtfacts.h"
#include "core/soundpath.h"
#include "core/subs.h"
#include "core/i18n.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifndef SB_BEST_PURE
#include "core/hproxy.h"
#include "core/store.h"
#include "platform/plat.h"

FmtFactsInput fmtfacts_setup(int durMin, const char *audioLang) {
  FmtFactsInput in = { .caps = best_caps(), .pass = best_audio_passthrough(), .dtsMode = best_dts_mode(),
                       .dtsUnavailable = best_learned("dts") == 0, .learned = best_learned,
                       .nativeDvMkv = best_native_dv_mkv(plat_device_name()), .durMin = durMin,
                       .mbps = best_net_mbps(), .audioLang = audioLang, .immersive = -1 };
#if SB_WEBOS
  static int noConverter = -1;
  if (noConverter < 0)
    noConverter = !hls_conv_available();
  in.noConverter = noConverter;
  const char *route = store_get("dvRoute", "auto");
  in.baseOnly81 =
      !strcmp(route, "direct") ||
      (!strcmp(route, "auto") && (best_dv_prefer() || best_learned("hlsHevcOk") == 0 || best_learned("dv81Hls") == 0));
  in.keepDv7 = in.noConverter || !strcmp(route, "direct") || (!strcmp(route, "auto") &&
               (best_dv_prefer() || !strcmp(store_get("dv7Convert", "true"), "false")));
  in.forceDvRestream = !in.noConverter && strcmp(route, "auto") && strcmp(route, "direct");
  int atmos = sound_path_atmos(best_sound_path());
  in.noAtmos = atmos == 0;
  in.outputUnknown = atmos < 0 && !strcmp(store_get("soundSystem", "auto"), "auto");
#endif
  return in;
}
#endif

static void chip(FmtChip *c, FmtChipState state, const char *word, const char *plays) {
  c->state = state;
  if (state == FMT_FALLBACK)
    snprintf(c->text, sizeof c->text, "%.30s > %.30s", word, plays);
  else if (state == FMT_UNKNOWN && *word)
    snprintf(c->text, sizeof c->text, "%s ?", word);
  else
    snprintf(c->text, sizeof c->text, "%s", *word ? word : "?");
}
static int lesson(const FmtFactsInput *in, const char *key) {
  return in->learned ? in->learned(key) : -1;
}
static int token_char(char c) {
  return isalnum((unsigned char)c);
}
static const char *word_at(const char *s, const char *w) {
  size_t n = strlen(w);
  for (const char *p = s; (p = strcasestr(p, w)); p++)
    if ((p == s || !token_char(p[-1])) && !token_char(p[n]))
      return p;
  return NULL;
}
static const char *dv_profile_name(int profile) {
  switch (profile) {
  case 5:
    return "5";
  case 7:
    return "7";
  case 8:
    return "8";
  case 81:
    return "8.1";
  case 84:
    return "8.4";
  default:
    return "";
  }
}
static int extension(const char *s, const char *ext, int url) {
  size_t n = url ? strcspn(s, "?#") : strlen(s), e = strlen(ext);
  return n >= e && !strncasecmp(s + n - e, ext, e);
}
static FmtRoute route_of(const Stream *s, const FmtFactsInput *in, const char *label, int dv, const char *profile,
                         int converting, int compat) {
  if (!s->url[0])
    return FMT_ROUTE_AUTO;
  if (extension(s->url, ".m3u8", 1))
    return FMT_ROUTE_DIRECT;
  if (converting || (!strcmp(profile, "7") && !in->keepDv7) ||
      (!strcmp(profile, "5") && in->forceDvRestream))
    return FMT_ROUTE_LOCAL;
  if (!strcmp(profile, "7"))
    return FMT_ROUTE_DIRECT;
  int mkv = extension(s->filename, ".mkv", 0) || extension(s->url, ".mkv", 1) || word_at(label, "mkv");
  if (dv && mkv) {
    if (in->forceDvRestream && (!strcmp(profile, "8.1") || (!strcmp(profile, "8") && compat == 1)))
      return FMT_ROUTE_LOCAL;
    if (in->nativeDvMkv && (*profile == '5' || *profile == '8'))
      return FMT_ROUTE_DIRECT;
    return *profile == '5' && !in->noConverter ? FMT_ROUTE_LOCAL : FMT_ROUTE_AUTO;
  }
  if (dv && !extension(s->filename, ".mp4", 0) && !extension(s->url, ".mp4", 1) && !word_at(label, "mp4"))
    return FMT_ROUTE_AUTO;
  return FMT_ROUTE_DIRECT;
}
static int picture_lesson(const FmtFactsInput *in, int profile5) {
  int mp4 = lesson(in, profile5 ? "dv5Fmp4" : "dv81Fmp4");
  int ts = lesson(in, profile5 ? "dv5Hls" : "dv81Hls");
  if (mp4 == 1 || ts == 1)
    return 1;
  return mp4 == 0 && ts == 0 ? 0 : -1;
}
static int atmos_lesson(const FmtFactsInput *in, const char *profile) {
  if (!*profile || *profile == '8')
    return -1;
  int profile5 = *profile == '5';
  int fmp4 = lesson(in, profile5 ? "dv5Fmp4" : "dv81Fmp4");
  if (fmp4 == 1)
    return lesson(in, profile5 ? "dv5Fmp4Atmos" : "dv81Fmp4Atmos");
  if (fmp4 == 0 && lesson(in, profile5 ? "dv5Hls" : "dv81Hls") == 1)
    return lesson(in, profile5 ? "dv5TsAtmos" : "dv81TsAtmos");
  return -1;
}
const char *fmtfacts_tv_range(const char *hdr) {
  if (!hdr || !*hdr || !strcasecmp(hdr, "unknown"))
    return "";
  if (!strcasecmp(hdr, "none") || !strcasecmp(hdr, "SDR"))
    return "SDR";
  if (!strcasecmp(hdr, "DV") || !strcasecmp(hdr, "DolbyVision") || !strcasecmp(hdr, "Dolby Vision") ||
      !strcasecmp(hdr, "Dolby_Vision"))
    return "Dolby Vision";
  if (!strncasecmp(hdr, "HDR10", 5) && !strchr(hdr, '+'))
    return "HDR10";
  return hdr;
}
static int picture(FmtChip *c, const FmtFactsInput *in, const char *hdr, const char *prof, FmtRoute route,
                   int converting, int compat) {
  int dv = !strncmp(hdr, "DV", 2), p7 = !strcmp(prof, "7");
  const char *base = strstr(hdr, "HDR10");
  char name[16];
  snprintf(name, sizeof name, "DV%s%s", *prof ? " " : "", prof);
  const char *played = fmtfacts_tv_range(in->playedRange);
  int reportedDv = !strcmp(played, "Dolby Vision");
  if (*played) {
    if (reportedDv && p7 && route == FMT_ROUTE_LOCAL)
      chip(c, FMT_FALLBACK, "DV 7", "8.1");
    else if (reportedDv)
      chip(c, FMT_EXACT, "DV", NULL);
    else if (dv)
      chip(c, FMT_FALLBACK, p7 ? "DV 7" : "DV", played);
    else if (base && !strcmp(base, "HDR10+") && !strcasecmp(played, "HDR10"))
      chip(c, FMT_FALLBACK, base, played);
    else
      chip(c, FMT_EXACT, played, NULL);
    return reportedDv;
  }
  if (dv) {
    if (in->caps && !in->caps->dv) {
      if (in->caps->hdr && (base || p7))
        chip(c, FMT_FALLBACK, p7 ? "DV 7" : "DV", "HDR10");
      else
        chip(c, FMT_UNKNOWN, name, NULL);
    } else if (route == FMT_ROUTE_LOCAL) {
      /* AC-3 conversion always uses TS. A successful fMP4 with copied
         sound doesn't establish that the same picture works here. */
      int p81 = !strcmp(prof, "8.1") || (!strcmp(prof, "8") && compat == 1);
      int seen = picture_lesson(in, !strcmp(prof, "5"));
      if (converting) {
        seen = !strcmp(prof, "5") ? lesson(in, "dv5Hls") : p7 || p81 ? lesson(in, "dv81Hls") : -1;
        if ((p81 && in->baseOnly81) || (p7 && in->keepDv7))
          seen = 0;
      }
      if (seen == 0 && (p7 || base || p81))
        chip(c, FMT_FALLBACK, p7 ? "DV 7" : "DV", "HDR10");
      else if (seen == 1 && p7) {
        chip(c, FMT_FALLBACK, "DV 7", "8.1");
        return 1;
      } else
        chip(c, seen == 1 ? FMT_EXACT : FMT_UNKNOWN, seen == 1 || p7 ? name : "DV", NULL);
    } else if (p7 && in->caps && in->caps->hdr && route == FMT_ROUTE_DIRECT)
      chip(c, FMT_FALLBACK, "DV 7", "HDR10");
    else if (in->caps && in->caps->dv && route == FMT_ROUTE_DIRECT && *prof && !p7)
      chip(c, FMT_EXACT, name, NULL);
    else
      chip(c, FMT_UNKNOWN, p7 ? "DV 7" : "DV", NULL);
  } else if (!strcmp(hdr, "HDR10+") && in->caps && in->caps->hdr)
    chip(c, FMT_FALLBACK, hdr, "HDR10");
  else
    chip(c, *hdr && (!strcmp(hdr, "SDR") || (in->caps && in->caps->hdr)) ? FMT_EXACT : FMT_UNKNOWN, hdr, NULL);
  return dv && c->state == FMT_EXACT;
}
static void dolby_word(const char *audio, char *out, size_t cap, int dd) {
  int codec = sound_codec(audio);
  if (codec == SOUND_EAC3 || codec == SOUND_AC3) {
    const char *tail = strchr(audio, ' '); /* best_audio_of() and the converter both put channels after the codec */
    snprintf(out, cap, "%s%s", codec == SOUND_EAC3 ? "DD+" : dd ? "DD" : "AC-3", tail ? tail : "");
  } else
    snprintf(out, cap, "%s", audio);
}
static int sound(FmtChip *c, const FmtFactsInput *in, const char *audio, const char *companion, int convert,
                 FmtRoute route) {
  int codec = sound_codec(audio), atmos = strstr(audio, "Atmos") != NULL, immersive = in->observed ? in->immersive : -1;
  if (in->noAtmos)
    immersive = 0;
  char name[32];
  dolby_word(audio, name, sizeof name, 0);
  if (codec == SOUND_TRUEHD)
    snprintf(name, sizeof name, "%s", atmos ? "TrueHD Atmos" : "TrueHD");
  if (codec == SOUND_DTS || codec == SOUND_DTSHD) {
    char *ch = strrchr(name, ' ');
    if (ch && isdigit((unsigned char)ch[1]))
      *ch = 0;
  }
  if (in->convertedAudio && *in->convertedAudio) {
    char played[32];
    dolby_word(in->convertedAudio, played, sizeof played, 1);
    chip(c, *name ? FMT_FALLBACK : FMT_EXACT, *name ? name : played, played);
    return 0;
  }
  if (convert) {
    char plays[32];
    int other = companion[0] != 0;
    if (!other && in->noConverter) {
      chip(c, FMT_UNKNOWN, name, NULL);
      return 0;
    }
    dolby_word(other ? companion : best_converted_audio(audio), plays, sizeof plays, 1);
    char *at = strstr(plays, " Atmos");
    if (other && at && (immersive == 0 || (in->caps && in->caps->noeac3)))
      memmove(at, at + 6, strlen(at + 6) + 1);
    else if (other && at && immersive < 0 && (route != FMT_ROUTE_DIRECT || in->observed || in->outputUnknown)) {
      chip(c, FMT_UNKNOWN, name, NULL);
      return 0;
    }
    chip(c, FMT_FALLBACK, name, plays);
    return other && strstr(plays, " Atmos") != NULL;
  }
  if ((codec == SOUND_AC3 && in->caps && in->caps->noac3) || (codec == SOUND_EAC3 && in->caps && in->caps->noeac3)) {
    chip(c, FMT_UNKNOWN, name, NULL);
    return 0;
  }
  if (codec == SOUND_EAC3 && (atmos || immersive == 1)) {
    const char *ch = strrchr(audio, ' ');
    if (!ch || !isdigit((unsigned char)ch[1]))
      ch = "";
    if (immersive == 0) {
      char played[24];
      snprintf(played, sizeof played, "DD+%s", ch);
      chip(c, FMT_FALLBACK, "DD+ Atmos", played);
    } else if (immersive < 0 && (route != FMT_ROUTE_DIRECT || in->observed || in->outputUnknown))
      chip(c, FMT_UNKNOWN, "DD+ Atmos", NULL);
    else {
      snprintf(name, sizeof name, "DD+ Atmos%s", ch);
      chip(c, FMT_EXACT, name, NULL);
    }
    return c->state == FMT_EXACT;
  }
  if (codec == SOUND_TRUEHD && atmos && (immersive == 0 || !(in->pass & SOUND_PASS_TRUEHD))) {
    chip(c, FMT_FALLBACK, name, "TrueHD");
    return 0;
  }
  if (codec == SOUND_TRUEHD && atmos && immersive < 0 && (route == FMT_ROUTE_LOCAL || in->observed)) {
    chip(c, FMT_UNKNOWN, name, NULL);
    return 0;
  }
  int verify = !strncmp(name, "FLAC", 4)     ? lesson(in, "flac")
               : !strncmp(name, "Opus", 4)   ? lesson(in, "opus")
               : !strncmp(name, "LPCM", 4)   ? lesson(in, "lpcm")
               : !strncmp(name, "Vorbis", 6) ? lesson(in, "vorbis")
                                             : 1;
  chip(c, *name && strncmp(name, "Atmos", 5) && verify == 1 ? FMT_EXACT : FMT_UNKNOWN, name, NULL);
  return codec == SOUND_TRUEHD && atmos && c->state == FMT_EXACT;
}
static void why_line(char *out, size_t cap, int dv, int atmos, int direct, int instant, int fits, int lang) {
  const char *words[] = { dv ? "Dolby Vision here" : NULL,        atmos ? "Atmos here" : NULL,
                          direct ? "Plays direct" : NULL,         instant ? "Instant" : NULL,
                          fits ? "Fits the measured line" : NULL, lang ? "Preferred audio language" : NULL };
  int n = 0;
  size_t k = 0;
  for (size_t i = 0; i < sizeof words / sizeof *words && n < 3; i++)
    if (words[i]) {
      k += snprintf(out + k, cap - k, "%s%s", n ? " · " : "", words[i]);
      n++;
    }
}
static int native_dts(const FmtFactsInput *in, int learned) {
  return !(in->pass & SOUND_PASS_TRUEHD) && (learned == 1 || (learned < 0 && in->caps && in->caps->dts));
}
static int audio_needs_conversion(int codec, const FmtFactsInput *in, int dtsLearned) {
  if (codec == SOUND_TRUEHD)
    return !(in->pass & SOUND_PASS_TRUEHD) && !(in->caps && in->caps->truehd);
  int dtsUnavailable = !native_dts(in, dtsLearned) &&
                       ((in->pass & SOUND_PASS_TRUEHD) || in->dtsUnavailable || dtsLearned == 0);
  return sound_codec_bad(codec, in->pass, in->dtsMode, dtsUnavailable, 0);
}
static int audio_quality(const StreamAudioTrack *track, int codec, const char *audio, unsigned pass) {
  int atmos = strstr(audio, "Atmos") != NULL;
  return track->channels >= 6 || (!track->channels && codec == SOUND_EAC3 && atmos)
           ? sound_atmos_priority(codec, atmos, pass, 0) : 0;
}
static int audio_priority(const char *lang, const char *const want[], int n) {
  if (*lang)
    for (int i = 0; i < n; i++)
      if (!strcmp(lang, want[i]))
        return 4 - i;
  return 0;
}
/* Follow the player's language/default order before looking for a playable
   upgrade in that language. Hints cannot stand in for the player's probe. */
static void source_audio(const Stream *s, const FmtFactsInput *in, StreamFormat *fmt) {
  const StreamAudioHints *hints = &s->audioHints;
  if (!hints->count && !hints->incomplete)
    return;
  fmt->audio[0] = fmt->companion[0] = 0;
  fmt->otherAudio = 0;
  if (hints->incomplete)
    return;

  char pri[32], fb[32];
  subs_lang_canon(in->audioLang ? in->audioLang : "eng", pri, sizeof pri);
  subs_lang_canon(in->audioFallback, fb, sizeof fb);
  const char *want[4];
  int nw = 0;
  const char *prefs[] = { pri, fb };
  for (int i = 0; *pri && i < 2; i++)
    if (*prefs[i]) {
      want[nw++] = prefs[i];
      const char *partner = subs_lang_fallback(prefs[i]);
      if (partner)
        want[nw++] = partner;
    }

  const StreamAudioTrack *tracks = hints->tracks;
  int haveMain = 0, pick = 0, best = -1;
  for (int i = 0; i < hints->count; i++)
    haveMain |= !(tracks[i].flags & STREAM_AUDIO_EXTRA);
  for (int i = 0; i < hints->count; i++) {
    const StreamAudioTrack *track = &tracks[i];
    if (haveMain && (track->flags & STREAM_AUDIO_EXTRA))
      continue;
    int rank = 4 * audio_priority(track->lang, want, nw) +
               (track->flags & (STREAM_AUDIO_SELECTED | STREAM_AUDIO_DEFAULT));
    if (rank > best) {
      best = rank;
      pick = i;
    }
  }
  const StreamAudioTrack *primary = &tracks[pick];
  best_audio_of(primary->label, fmt->audio, sizeof fmt->audio);
  if (!fmt->audio[0])
    return;
  /* A partially labelled list can omit a better language match. Any track
     with that missing language must agree before claiming a playback format. */
  if (nw && audio_priority(primary->lang, want, nw) < 4)
    for (int i = 0; i < hints->count; i++) {
      const StreamAudioTrack *track = &tracks[i];
      if (i == pick || track->lang[0] || (haveMain && (track->flags & STREAM_AUDIO_EXTRA)))
        continue;
      char audio[sizeof fmt->audio];
      best_audio_of(track->label, audio, sizeof audio);
      if (strcmp(audio, fmt->audio)) {
        fmt->audio[0] = 0;
        return;
      }
    }
  if (!primary->lang[0] || hints->count == 1)
    return;

  int primaryCodec = sound_codec(fmt->audio), dtsLearned = lesson(in, "dts");
  int convert = audio_needs_conversion(primaryCodec, in, dtsLearned);
  int minChannels = convert && primary->channels < 6 ? primary->channels : 6;
  /* The player's conversion fallback breaks quality ties by channel count and codec. */
  int preferredQuality = convert ? -1 : audio_quality(primary, primaryCodec, fmt->audio, in->pass);
  int preferredFallback = 0;
  for (int i = 0; i < hints->count; i++) {
    const StreamAudioTrack *track = &tracks[i];
    if (i == pick || strcmp(primary->lang, track->lang) || (haveMain && (track->flags & STREAM_AUDIO_EXTRA)))
      continue;
    char audio[sizeof fmt->audio];
    best_audio_of(track->label, audio, sizeof audio);
    if (!audio[0] || !strncmp(audio, "Atmos", 5))
      continue;
    int codec = sound_codec(audio);
    if (audio_needs_conversion(codec, in, dtsLearned) || (in->caps && ((codec == SOUND_EAC3 && in->caps->noeac3) ||
                                                                      (codec == SOUND_AC3 && in->caps->noac3))))
      continue;
    int quality = audio_quality(track, codec, audio, in->pass);
    if (track->channels < minChannels && !quality)
      continue;
    int fallback = convert ? 3 * track->channels + (codec == SOUND_EAC3 ? 2 : codec == SOUND_AC3) : 0;
    if (quality > preferredQuality || (quality == preferredQuality && fallback > preferredFallback)) {
      preferredQuality = quality;
      preferredFallback = fallback;
      snprintf(fmt->companion, sizeof fmt->companion, "%s", audio);
    }
  }
  if (fmt->companion[0]) {
    if (convert)
      fmt->otherAudio = 1;
    else {
      snprintf(fmt->audio, sizeof fmt->audio, "%s", fmt->companion);
      fmt->companion[0] = 0;
    }
  }
}
void fmtfacts_set_playback(FmtFactsInput *in, FmtRoute route, int immersive, const char *range, const char *audio) {
  in->route = route;
  in->immersive = immersive;
  in->playedRange = range;
  in->convertedAudio = audio;
  in->observed = route != FMT_ROUTE_AUTO || immersive >= 0 || range || audio;
}
/* A row, its filters and its score all describe the same playback route. */
static FmtRoute source_route(const Stream *s, const StreamFormat *fmt, const FmtFactsInput *in, FmtFacts *out) {
  const char *hdr = fmt->hdr, *audio = fmt->audio, *prof = dv_profile_name(fmt->dvProfile);
  int codec = sound_codec(audio), receiver = !!(in->pass & SOUND_PASS_TRUEHD);
  int dts = codec == SOUND_DTS || codec == SOUND_DTSHD, dl = dts ? lesson(in, "dts") : -1;
  int nativeDts = native_dts(in, dl);
  int convert = audio_needs_conversion(codec, in, dl);
  int namedCompanion = convert && fmt->companion[0];
  char label[2048] = "";
  int dv = !strncmp(hdr, "DV", 2);
  if (!*prof && fmt->dv7Hint && codec == SOUND_TRUEHD && receiver)
    prof = "7";
  if (dv && in->route == FMT_ROUTE_AUTO)
    best_stream_info(s, label, sizeof label);
  int localAudio = convert && !namedCompanion && !fmt->otherAudio && !in->noConverter &&
                   *s->url && !extension(s->url, ".m3u8", 1);
  FmtRoute route = in->route == FMT_ROUTE_AUTO
                       ? route_of(s, in, label, dv, prof, localAudio, fmt->dvCompat)
                       : in->route;
  if (!in->observed && (!strcmp(prof, "7") || *prof == '8') && codec == SOUND_TRUEHD && receiver)
    route = FMT_ROUTE_DIRECT;
  out->dvHere = picture(&out->range, in, hdr, prof, route, localAudio, fmt->dvCompat);
  FmtFactsInput prediction = *in;
  if (!prediction.observed && route == FMT_ROUTE_LOCAL) {
    prediction.immersive = atmos_lesson(in, prof);
    prediction.observed = prediction.immersive >= 0;
  }
  int noTrack = convert && !namedCompanion && !localAudio;
  if (noTrack && !in->observed)
    chip(&out->audio, FMT_UNKNOWN, audio, NULL);
  else
    out->atmosHere = sound(&out->audio, &prediction, audio, fmt->companion, convert, route);
  if (dts && !convert && !nativeDts && !sound_codec_passes(codec, in->pass) && !in->convertedAudio)
    chip(&out->audio, FMT_UNKNOWN, audio, NULL);
  const char *track = convert ? fmt->companion : audio;
  int outputAtmos = !in->noAtmos && !(in->convertedAudio && *in->convertedAudio) &&
                    !(prediction.observed && prediction.immersive == 0);
  /* The current TV report can identify Atmos after a track switch or when
     the addon omitted the codec. Do not infer the playing codec from that. */
  if (outputAtmos && in->observed && in->immersive == 1 && !out->atmosHere) {
    chip(&out->audio, FMT_EXACT, "Dolby Atmos", NULL);
    out->atmosHere = 1;
  }
  int trackCodec = sound_codec(track);
  int usable = trackCodec == SOUND_TRUEHD ? receiver : trackCodec == SOUND_EAC3 && !(in->caps && in->caps->noeac3);
  int videoOut = fmt->hi10 || (in->caps && ((!strcmp(fmt->codec, "AV1") && !in->caps->av1) ||
                                            (fmt->dvProfile == 5 && !in->caps->dv)));
  out->highlight.unplayable = videoOut || (noTrack && !fmt->otherAudio) ||
      (in->caps && !fmt->otherAudio && ((codec == SOUND_EAC3 && in->caps->noeac3) ||
                                       (codec == SOUND_AC3 && in->caps->noac3)));
  out->highlight.dv = out->dvHere || (dv && out->range.state == FMT_UNKNOWN && (!in->caps || in->caps->dv));
  out->highlight.fileAtmos = fmt->fileAtmos || out->atmosHere;
  out->highlight.atmos = outputAtmos && (out->atmosHere || (usable && strstr(track, "Atmos")));
  int ac3 = in->convertedAudio && sound_codec(in->convertedAudio) == SOUND_AC3;
  out->highlight.losesAtmos = in->observed ? ac3 && (strstr(audio, "Atmos") || strstr(fmt->companion, "Atmos"))
                                          : localAudio && codec == SOUND_TRUEHD && strstr(audio, "Atmos");
  return route;
}
FmtSource fmtfacts_source_formats(const Stream *s, const StreamFormat *fmt, const FmtFactsInput *in) {
  StreamFormat effective = *fmt;
  return fmtfacts_resolve_source(s, &effective, in);
}
FmtSource fmtfacts_resolve_source(const Stream *s, StreamFormat *fmt, const FmtFactsInput *in) {
  FmtFacts f = { 0 };
  source_audio(s, in, fmt);
  source_route(s, fmt, in, &f);
  return f.highlight;
}
void fmtfacts(const Stream *s, const FmtFactsInput *in, FmtFacts *out) {
  *out = (FmtFacts){ .observed = in->observed };
  StreamFormat fmt;
  best_stream_format(s, &fmt);
  source_audio(s, in, &fmt);
  const char *hdr = fmt.hdr, *audio = fmt.audio;
  BestLangs langs = { 0 };
  if (in->audioLang)
    snprintf(langs.pri, sizeof langs.pri, "%s", in->audioLang);
  if (in->audioFallback)
    snprintf(langs.fb, sizeof langs.fb, "%s", in->audioFallback);
  StreamTags tags;
  best_stream_tags(s, &langs, in->title, &tags);
  const char *prof = dv_profile_name(fmt.dvProfile);
  if (*prof && !strncmp(hdr, "DV", 2))
    snprintf(out->labelRange, sizeof out->labelRange, "DV %s%.16s", prof, hdr + 2);
  else
    snprintf(out->labelRange, sizeof out->labelRange, "%s", hdr);
  if (fmt.dvLevel)
    snprintf(out->labelRange + strlen(out->labelRange), sizeof out->labelRange - strlen(out->labelRange),
             " L%d", fmt.dvLevel);
  if (fmt.dvCompat >= 0)
    snprintf(out->labelRange + strlen(out->labelRange), sizeof out->labelRange - strlen(out->labelRange),
             " CID%d", fmt.dvCompat);
  dolby_word(audio, out->labelAudio, sizeof out->labelAudio, 0);
  const char *res = fmt.res;
  chip(&out->res, *res ? FMT_EXACT : FMT_UNKNOWN, res, NULL);
  if (*res && in->caps && in->caps->maxRes) {
    int pixels = !strcmp(res, "4K") ? 2160 : !strcmp(res, "SD") ? 480 : atoi(res);
    if (pixels > in->caps->maxRes)
      out->out = 1;
  }
  FmtRoute route = source_route(s, &fmt, in, out);
  int av1 = !strcmp(tags.codec, "AV1");
  int hi10 = fmt.hi10;
  if (av1 || hi10)
    chip(&out->video, av1 && in->caps && in->caps->av1 ? FMT_EXACT : FMT_UNKNOWN, hi10 ? "H.264 10-bit" : "AV1", NULL);
  StreamCache cache = best_stream_cache(s, out->service, sizeof out->service);
  out->needsDownload = !s->p2p && cache == STREAM_CACHE_PENDING;
  out->instant = cache == STREAM_CACHE_READY;
  const TvCaps anyPanel = { .maxRes = 2160, .hdr = 1, .dv = 1, .av1 = 1, .dts = 1, .truehd = 1 };
  BestRate rate;
  int eligible = best_rate(s, in->caps ? in->caps : &anyPanel, in->mbps, in->durMin, &rate);
  int legacyMute = !s->audioHints.count && !s->audioHints.incomplete && eligible && rate.mute;
  out->out |= out->highlight.unplayable || (!out->needsDownload && !eligible) ||
              (legacyMute && out->audio.state == FMT_UNKNOWN);
  snprintf(out->release, sizeof out->release, "%s", tags.release);
  snprintf(out->source, sizeof out->source, "%s", tags.source);
  snprintf(out->codec, sizeof out->codec, "%s", tags.codec);
  snprintf(out->languages, sizeof out->languages, "%s", tags.langs);
  snprintf(out->addon, sizeof out->addon, "%s", s->addon);
  if (tags.sizeMB >= 1000)
    snprintf(out->size, sizeof out->size, "%.1f GB", tags.sizeMB / 1000);
  else if (tags.sizeMB > 0)
    snprintf(out->size, sizeof out->size, "%.0f MB", tags.sizeMB);
  double need = tags.sizeMB > 0 && in->durMin > 0 ? tags.sizeMB * 8 / (in->durMin * 60) : 0;
  out->mayBuffer = eligible && !out->out && in->mbps > 0 && need > 0 && !s->p2p &&
                   (!strncasecmp(s->url, "https://", 8) || !strncasecmp(s->url, "http://", 7)) &&
                   !best_rate_fits(&rate);
  if (need > 0)
    snprintf(out->bitrate, sizeof out->bitrate, "%.0f Mb/s", need);
  if (s->p2p && tags.seeds >= 0)
    snprintf(out->service, sizeof out->service, "%d", tags.seeds);
  if (!out->out && !out->needsDownload && s->url[0])
    why_line(out->why, sizeof out->why, out->dvHere, out->atmosHere, route == FMT_ROUTE_DIRECT, out->instant,
             eligible && in->mbps > 0 && need > 0 && best_rate_fits(&rate),
             langs.pri[0] && best_lang_tier(s, &langs) == 0);
}

static void badges(const FmtFacts *f, char *out, size_t cap, int source) {
  if (!cap)
    return;
  out[0] = 0;
  if (f->out && !source)
    return;
  const FmtChip *chips[] = { &f->range, &f->audio, &f->res };
  const char *labels[] = { f->labelRange, f->labelAudio, f->res.state == FMT_EXACT ? f->res.text : "" };
  /* Attribute unverified claims to the file once. Observations always
     take precedence and a known fallback still gets its arrow. */
  int claims[] = { f->range.state == FMT_UNKNOWN &&
                   ((f->highlight.dv && !strncmp(labels[0], "DV", 2)) || !strncmp(labels[0], "HDR10", 5)),
                   f->audio.state == FMT_UNKNOWN && !strncmp(labels[1], "DD+", 3), 0 };
  size_t used = 0;
  int listing = !source && !f->observed && (claims[0] || claims[1]);
  if (listing) {
    const char *file = T("File");
    if (strlen(file) + 1 >= cap)
      return;
    strcpy(out, file);
    used = strlen(file);
  }
  for (size_t i = 0; i < sizeof chips / sizeof *chips; i++) {
    const FmtChip *c = chips[i];
    int claim = listing && claims[i];
    int details = i == 0 && !f->observed && (strstr(labels[0], " L") || strstr(labels[0], " CID"));
    int named = claim || (source && c->state == FMT_UNKNOWN) || (details && c->state == FMT_EXACT);
    if (i == 0 && c->state == FMT_UNKNOWN && !f->highlight.dv && !strncmp(labels[i], "DV", 2))
      continue;
    const char *word = named ? labels[i] : c->text;
    if (!*word || (c->state == FMT_UNKNOWN && !named) || (!source && !strcmp(word, "HDR")))
      continue;
    const char *sep = used ? " · " : "";
    const char *arrow = strstr(word, " > ");
    /* Keep the effective track on a fallback. The original addon text
       is still available in Details. */
    char plain[64];
    if (i == 1 && !f->highlight.atmos) {
      if (arrow && (!strncmp(word, "DD+", 3) || !strcmp(arrow + 3, "TrueHD"))) {
        word = arrow + 3;
        arrow = NULL;
      }
      if (!arrow) {
        if (!strncmp(word, "Atmos", 5))
          continue;
        const char *at = strstr(word, " Atmos");
        if (at) {
          snprintf(plain, sizeof plain, "%.*s%s", (int)(at - word), word, at + 6);
          word = plain;
        }
      }
    }
    int n;
    if (!named && i == 0 && f->dvHere)
      n = snprintf(out + used, cap - used, "%sDolby Vision%s", sep, arrow ? " (8.1)" : "");
    else if (arrow) {
      const char *from = strstr(word, " Atmos");
      n = snprintf(out + used, cap - used, "%s%.*s → %s", sep,
                   (int)((from && from < arrow ? from : arrow) - word),
                   word, arrow + 3);
    } else
      n = snprintf(out + used, cap - used, "%s%s", sep, claim && !strcmp(word, "DV") ? "Dolby Vision" : word);
    if (n < 0 || (size_t)n >= cap - used) {
      out[used] = 0;
      break;
    }
    used += (size_t)n;
  }
}
void fmtfacts_badges(const FmtFacts *f, char *out, size_t cap) {
  badges(f, out, cap, 0);
}
void fmtfacts_source_badges(const FmtFacts *f, char *out, size_t cap) {
  badges(f, out, cap, 1);
}

/* ---- the player (SPEC 5.5): the TV's reports first, then the app's decisions; the label alone is unknown ---- */
static void track_words(const char *codec, int ch, char *out, size_t cap) {
  const char *c = codec;
  if (!strncmp(c, "A_", 2))
    c += 2;
  int k = sound_codec(c);
  const char *nm = k == SOUND_EAC3                                           ? "DD+"
                   : k == SOUND_AC3                                          ? "DD"
                   : k == SOUND_TRUEHD                                       ? "TrueHD"
                   : k == SOUND_DTSHD                                        ? "DTS-HD"
                   : k == SOUND_DTS                                          ? "DTS"
                   : !strncasecmp(c, "aac", 3) || !strncasecmp(c, "mp4a", 4) ? "AAC"
                   : !strncasecmp(c, "flac", 4)                              ? "FLAC"
                   : !strncasecmp(c, "opus", 4)                              ? "Opus"
                   : !strncasecmp(c, "vorbis", 6)                            ? "Vorbis"
                   : !strncasecmp(c, "pcm", 3) || !strncasecmp(c, "lpcm", 4) ? "LPCM"
                   : !strncasecmp(c, "mp3", 3) || !strncasecmp(c, "mpeg", 4) ? "MP3"
                                                                             : c;
  if (!*nm) {
    out[0] = 0;
    return;
  } /* (no codec reported: no words, not channels alone) */
  char chs[12] = "";
  if (k != SOUND_TRUEHD) {
    if (ch == 6 || ch == 8)
      snprintf(chs, sizeof chs, " %d.1", ch - 1);
    else if (ch == 1 || ch == 2)
      snprintf(chs, sizeof chs, " %d.0", ch);
  }
  snprintf(out, cap, "%s%s", nm, chs);
}
FmtInk fmtfacts_track(const char *codec, int channels, int immersive, int atmosNamed, FmtChip *out) {
  char w[32];
  track_words(codec ? codec : "", channels, w, sizeof w);
  int k = sound_codec(codec ? codec : "");
  if (!w[0]) {
    if (immersive == 1) {
      chip(out, FMT_EXACT, "Dolby Atmos", NULL);
      return FMT_INK_ATMOS;
    }
    chip(out, FMT_UNKNOWN, "", NULL);
    out->text[0] = 0;
    return FMT_INK_AUDIO;
  }
  if (k != SOUND_EAC3 && k != SOUND_TRUEHD) {
    chip(out, FMT_EXACT, w, NULL);
    return FMT_INK_AUDIO;
  }
  char at[40];
  const char *ch = k == SOUND_EAC3 ? strchr(w, ' ') : NULL;
  snprintf(at, sizeof at, "%s Atmos%s", k == SOUND_EAC3 ? "DD+" : "TrueHD", ch ? ch : "");
  if (immersive == 1) {
    chip(out, FMT_EXACT, at, NULL);
    return FMT_INK_ATMOS;
  }
  if (!atmosNamed) {
    chip(out, FMT_EXACT, w, NULL);
    return FMT_INK_AUDIO;
  }
  if (immersive == 0) {
    chip(out, FMT_FALLBACK, k == SOUND_EAC3 ? "DD+ Atmos" : "TrueHD Atmos", w);
    return FMT_INK_ATMOS;
  } /* the TV said: not Atmos */
  chip(out, FMT_UNKNOWN, k == SOUND_EAC3 ? "DD+ Atmos" : "TrueHD Atmos", NULL);
  return FMT_INK_ATMOS; /* named, not reported */
}
static FmtInk range_ink(const char *r) {
  return !strncmp(r, "DV", 2) || !strcmp(r, "Dolby Vision") ? FMT_INK_DV
         : !*r || !strcmp(r, "SDR")                         ? FMT_INK_PLAIN
                                                            : FMT_INK_HDR;
}
static void profile_word(int p, char *out, size_t cap) {
  if (p == 81)
    snprintf(out, cap, "8.1");
  else if (p == 84)
    snprintf(out, cap, "8.4");
  else
    snprintf(out, cap, "%d", p);
}
void fmtfacts_now(const Stream *s, const FmtFactsInput *in, const FmtNow *now, FmtNowFacts *out) {
  memset(out, 0, sizeof *out);
  StreamFormat fmt;
  best_stream_format(s, &fmt);
  const char *hdr = fmt.hdr, *audio = fmt.audio;
  /* picture: "Dolby Vision" only when the TV says it; a DV file it shows otherwise is a fallback; the label alone a "?"
   */
  const char *pl = fmtfacts_tv_range(in->observed ? in->playedRange : NULL);
  FmtNowChip *p = &out->picture;
  if (*pl) {
    if (!strcmp(pl, "Dolby Vision"))
      chip(&p->chip, FMT_EXACT, "Dolby Vision", NULL), p->ink = FMT_INK_DV;
    else if (!strncmp(hdr, "DV", 2))
      chip(&p->chip, FMT_FALLBACK, "DV", pl), p->ink = FMT_INK_DV;
    else if (strstr(hdr, "HDR10+") && !strcmp(pl, "HDR10"))
      chip(&p->chip, FMT_FALLBACK, "HDR10+", pl), p->ink = FMT_INK_HDR;
    else
      chip(&p->chip, FMT_EXACT, pl, NULL), p->ink = range_ink(pl);
  } else if (*hdr) {
    const char *w = !strncmp(hdr, "DV", 2) ? "DV" : hdr;
    chip(&p->chip, FMT_UNKNOWN, w, NULL);
    p->ink = range_ink(w);
  }
  /* sound: the converter's output when it converts, else the playing track as the TV lists it, else the label's "?" */
  FmtNowChip *a = &out->sound;
  int imm = in->observed ? in->immersive : -1;
  if (in->observed && in->convertedAudio && *in->convertedAudio) {
    char to[32], from[32];
    dolby_word(in->convertedAudio, to, sizeof to, 1);
    if (now->convertedFrom && *now->convertedFrom)
      snprintf(from, sizeof from, "%s", now->convertedFrom);
    else
      dolby_word(audio, from, sizeof from, 0);
    chip(&a->chip, *from ? FMT_FALLBACK : FMT_EXACT, *from ? from : to, to);
    a->ink = FMT_INK_AUDIO;
  } else if (now->codec && *now->codec)
    a->ink = fmtfacts_track(now->codec, now->channels, imm, now->atmosNamed, &a->chip);
  else if (*audio) {
    char w[32];
    dolby_word(audio, w, sizeof w, 0);
    chip(&a->chip, FMT_UNKNOWN, w, NULL);
    a->ink = strstr(w, "Atmos") ? FMT_INK_ATMOS : FMT_INK_AUDIO;
  }
  /* the path: "Passthrough" only on the eARC route (sent untouched; what the receiver got is never known here) */
  if (a->chip.text[0]) {
    const char *path = now->toReceiver == 0                                     ? "TV decodes"
                       : now->toReceiver == 1 && (in->pass & SOUND_PASS_TRUEHD) ? "Passthrough"
                                                                                : NULL;
    if (path) {
      size_t l = strlen(a->chip.text);
      snprintf(a->chip.text + l, sizeof a->chip.text - l, " · %s", path);
    }
  }
  /* the frame: the TV's picture size and rate */
  if (now->width > 0 && now->height > 0) {
    int w = now->width, h = now->height;
    const char *res = w >= 3200 || h >= 1800   ? "4K"
                      : w >= 2400 || h >= 1300 ? "1440p"
                      : w >= 1700 || h >= 950  ? "1080p"
                      : w >= 1150 || h >= 650  ? "720p"
                                               : "SD";
    char fps[16] = "";
    if (now->fps > 1) {
      snprintf(fps, sizeof fps, "%.3f", now->fps);
      char *e = fps + strlen(fps) - 1;
      while (e > fps && *e == '0')
        *e-- = 0;
      if (*e == '.')
        *e = 0;
    }
    char t[40];
    snprintf(t, sizeof t, "%s%s%s", res, *fps ? " · " : "", fps);
    chip(&out->frame.chip, FMT_EXACT, t, NULL);
    out->frame.ink = FMT_INK_PLAIN;
  }
  if (now->bytes > 0 && now->seconds > 60) {
    double mb = now->bytes * 8 / now->seconds / 1e6;
    snprintf(out->rate, sizeof out->rate, mb >= 10 ? "%.0f Mb/s" : "%.1f Mb/s", mb);
  }
  /* the profile is the app's own reading and decision: the Info sheet's, never the strip's */
  if (now->dvFile > 0) {
    char f[8], t[8];
    profile_word(now->dvFile, f, sizeof f);
    profile_word(now->dvSent, t, sizeof t);
    if (now->dvSent > 0 && now->dvSent != now->dvFile)
      snprintf(out->dvNote, sizeof out->dvNote, "Profile %s, converted from %s", t, f);
    else
      snprintf(out->dvNote, sizeof out->dvNote, "Profile %s", f);
  }
}
