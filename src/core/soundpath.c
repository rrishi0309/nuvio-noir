#include "core/soundpath.h"
#include "cJSON.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

int sound_path_settings(SoundPath *p, const char *out, const char *digital, int earc) {
  int o = p->out, d = p->digital, e = p->earc;
  uint64_t id = p->outputId;
  if (out && *out) {
    /* LG may use distinct names for outputs with the same playback rules. */
    id = UINT64_C(14695981039346656037);
    for (const unsigned char *s = (const unsigned char *)out; *s; s++)
      id = (id ^ *s) * UINT64_C(1099511628211);
    snprintf(p->rawOutput, sizeof p->rawOutput, "%s", out);
    o = !strcasecmp(out, "external_earc") || !strcasecmp(out, "earc") ? SOUND_OUT_EARC
        : !strcasecmp(out, "external_arc") || !strcasecmp(out, "arc") ? SOUND_OUT_ARC
                                                                      : SOUND_OUT_LOCAL;
  }
  if (digital && *digital) {
    snprintf(p->rawDigital, sizeof p->rawDigital, "%s", digital);
    d = !strcasecmp(digital, "passThrough") ? SOUND_DIGITAL_PASS
        : !strcasecmp(digital, "auto")      ? SOUND_DIGITAL_AUTO
        : !strcasecmp(digital, "pcm")       ? SOUND_DIGITAL_PCM
                                            : SOUND_DIGITAL_UNKNOWN;
  }
  if (earc)
    e = earc;
  if (id == p->outputId && o == p->out && d == p->digital && e == p->earc)
    return 0;
  if (id != p->outputId || o != p->out || e != p->earc) {
    p->link = SOUND_LINK_UNKNOWN;
    p->formatsKnown = 0;
    p->formats = 0;
  }
  p->revision++;
  p->outputId = id;
  p->out = o;
  p->digital = d;
  p->earc = e;
  return 1;
}
int sound_path_notification(SoundPath *p, const char *payload) {
  cJSON *j = payload ? cJSON_Parse(payload) : NULL;
  if (!j)
    return -1;
  const cJSON *s = cJSON_GetObjectItemCaseSensitive(j, "settings");
  if (!cJSON_IsObject(s))
    s = j;
  const char *out = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(s, "soundOutput"));
  const char *digital = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(s, "digitalSoundOutput"));
  if (!digital)
    digital = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(s, "soundOutputDigital"));
  const cJSON *e = cJSON_GetObjectItemCaseSensitive(s, "eArcSupport");
  const char *value = cJSON_GetStringValue(e);
  int earc = cJSON_IsTrue(e) || (value && (!strcasecmp(value, "on") || !strcasecmp(value, "true")))      ? 1
             : cJSON_IsFalse(e) || (value && (!strcasecmp(value, "off") || !strcasecmp(value, "false"))) ? -1
                                                                                                         : 0;
  int result = -1;
  if (!cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j, "returnValue")) &&
      !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j, "subscribed")) && ((out && *out) || (digital && *digital) || earc)) {
    result = sound_path_settings(p, out, digital, earc);
    if (earc)
      snprintf(p->rawEarc, sizeof p->rawEarc, "%s", value ? value : cJSON_IsTrue(e) ? "true" : "false");
  }
  cJSON_Delete(j);
  return result;
}
static int bluetooth(const char *out) {
  return !strcasecmp(out, "bt_soundbar") || !strcasecmp(out, "bluetooth");
}
static int optical(const char *out) {
  return !strcasecmp(out, "optical") || !strcasecmp(out, "external_optical") ||
         !strcasecmp(out, "tv_speaker_optical");
}
static int speakers(const char *out) {
  return !strcasecmp(out, "tv_speaker") || !strcasecmp(out, "dolbyAtmosFlexConnect");
}
const char *sound_output_label(const SoundPath *p) {
  if (p->out == SOUND_OUT_LOCAL) {
    /* These are the TV's reported modes. A label alone cannot establish codec support. */
    static const struct {
      const char *mode, *label;
    } modes[] = {
      { "tv_speaker", "TV speakers" },
      { "dolbyAtmosFlexConnect", "LG FlexConnect" },
      { "tv_speaker_optical", "TV speakers + optical" },
      { "tv_external_speaker", "TV speakers + optical" },
      { "tv_speaker_headphone", "TV speakers + headphones" },
      { "tv_speaker_bluetooth", "TV speakers + Bluetooth" },
      { "headphone", "Headphones" },
      { "lineout", "Line out" },
      { "external_speaker", "External speakers" }
    };
    for (size_t i = 0; i < sizeof modes / sizeof *modes; i++)
      if (!strcasecmp(p->rawOutput, modes[i].mode))
        return modes[i].label;
    if (bluetooth(p->rawOutput))
      return "Bluetooth";
    if (optical(p->rawOutput))
      return "Optical";
  }
  if (p->out == SOUND_OUT_ARC || p->out == SOUND_OUT_EARC) {
    if (p->link == SOUND_LINK_INACTIVE)
      return "Sound output unknown";
    if (p->link == SOUND_LINK_EARC || (p->out == SOUND_OUT_EARC && p->link == SOUND_LINK_UNKNOWN))
      return "HDMI eARC";
    return "HDMI ARC";
  }
  return "Sound output unknown";
}
/* Separate explicit firmware values for troubleshooting. A TV that only
   reports tv_speaker cannot tell us whether physical speakers are paired. */
const char *sound_reported_output(const SoundPath *p) {
  if (p->out == SOUND_OUT_LOCAL) {
    if (!strcasecmp(p->rawOutput, "dolbyAtmosFlexConnect"))
      return "dolbyAtmosFlexConnect";
    if (!strcasecmp(p->rawOutput, "tv_speaker"))
      return "tv_speaker";
    if (!strcasecmp(p->rawOutput, "tv_speaker_optical"))
      return "tv_speaker_optical";
  }
  return sound_output_label(p);
}
const char *sound_digital_label(const SoundPath *p) {
  return p->digital == SOUND_DIGITAL_PCM ? "PCM" : p->digital == SOUND_DIGITAL_AUTO ? "Auto" :
         p->digital == SOUND_DIGITAL_PASS ? "Pass through" : "unreported";
}
const char *sound_earc_label(const SoundPath *p) {
  return p->earc > 0 ? "on" : p->earc < 0 ? "off" : "unreported";
}
/* Names used in getARCState's two representations of the receiver's audio descriptors. */
static unsigned receiver_format(const char *s) {
  char f[32];
  size_t n = 0;
  for (; *s && n + 1 < sizeof f; s++)
    if (isalnum((unsigned char)*s))
      f[n++] = (char)tolower((unsigned char)*s);
  f[n] = 0;
  if (!strcmp(f, "truehd") || !strcmp(f, "dolbytruehd") || !strcmp(f, "mlp") || !strcmp(f, "mat") ||
      !strcmp(f, "mat2pcm"))
    return SOUND_PASS_TRUEHD;
  if (!strncmp(f, "dtsh", 4) || !strncmp(f, "dtsx", 4))
    return SOUND_PASS_DTS | SOUND_PASS_DTSHD;
  return !strcmp(f, "dts") ? SOUND_PASS_DTS : 0;
}
void sound_path_receiver(SoundPath *p, const char *payload) {
  cJSON *j = payload ? cJSON_Parse(payload) : NULL;
  const char *a = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "arcActivation"));
  if (a && *a && !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j, "returnValue"))) {
    p->link = !strcasecmp(a, "eARC") ? SOUND_LINK_EARC : !strcasecmp(a, "ARC") ? SOUND_LINK_ARC : SOUND_LINK_INACTIVE;
    p->formatsKnown = 0;
    p->formats = 0;
    if (p->link != SOUND_LINK_INACTIVE) {
      const cJSON *v, *d = cJSON_GetObjectItemCaseSensitive(j, "advancedEarcCapability");
      cJSON_ArrayForEach(v, d) {
        const char *f = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(v, "audioCodingType"));
        if (f && *f) {
          p->formatsKnown = 1;
          p->formats |= receiver_format(f);
        }
      }
      d = cJSON_GetObjectItemCaseSensitive(j, "earcCapability");
      cJSON_ArrayForEach(v, d) {
        const char *f = cJSON_GetStringValue(v);
        if (f && *f) {
          p->formatsKnown = 1;
          p->formats |= receiver_format(f);
        }
      }
    }
  }
  cJSON_Delete(j);
}
/* An absent or unfamiliar LG setting leaves the file a candidate. */
int sound_path_atmos(const SoundPath *p) {
  if (p->out == SOUND_OUT_LOCAL) {
    if (speakers(p->rawOutput))
      return 1;
    if (bluetooth(p->rawOutput) || optical(p->rawOutput))
      return 0;
  }
  if (p->out == SOUND_OUT_ARC || p->out == SOUND_OUT_EARC)
    return p->link != SOUND_LINK_INACTIVE && p->digital != SOUND_DIGITAL_PCM;
  return -1;
}
unsigned sound_path_caps(const SoundPath *p, int mode) {
  if (mode == SOUND_SPEAKERS || p->out == SOUND_OUT_LOCAL || p->digital == SOUND_DIGITAL_PCM ||
      p->link == SOUND_LINK_INACTIVE)
    return 0;
  int receiver = mode == SOUND_RECEIVER;
  int hdmi = p->out >= SOUND_OUT_ARC, digital = p->digital >= SOUND_DIGITAL_AUTO;
  if ((!hdmi || !digital) && !receiver)
    return 0;
  int earc = p->earc >= 0 && p->link != SOUND_LINK_ARC &&
             (p->link == SOUND_LINK_EARC || p->out == SOUND_OUT_EARC || p->earc > 0 || receiver);
  unsigned caps = p->formats & (earc ? SOUND_PASS_DTS | SOUND_PASS_DTSHD : SOUND_PASS_DTS);
  /* A link alone says nothing about TrueHD. Keep the explicit receiver override. */
  if (earc && (receiver || (p->formatsKnown && (p->formats & SOUND_PASS_TRUEHD))))
    caps |= SOUND_PASS_TRUEHD;
  return caps;
}
int sound_codec(const char *codec) {
  char c[32];
  size_t i = 0;
  for (; codec[i] && i + 1 < sizeof c; i++)
    c[i] = (char)tolower((unsigned char)codec[i]);
  c[i] = 0;
  if (strstr(c, "dts"))
    return strstr(c, "hd") || strstr(c, "-x") || strstr(c, "dts:x") || strstr(c, "dtsx") || strstr(c, "/ma")
               ? SOUND_DTSHD
               : SOUND_DTS;
  if (strstr(c, "truehd") || strstr(c, "true hd") || strstr(c, "mlp"))
    return SOUND_TRUEHD;
  if (strstr(c, "eac3") || strstr(c, "e-ac3") || strstr(c, "eac-3") || strstr(c, "e-ac-3") ||
      strstr(c, "ec-3") || !strcmp(c, "ec3") ||
      strstr(c, "ac3 plus") || strstr(c, "ac-3 plus") || strstr(c, "dd+") || !strncmp(c, "ddp", 3) ||
      strstr(c, "dolby digital plus") || strstr(c, "dolbydigitalplus"))
    return SOUND_EAC3;
  return strstr(c, "ac3") || strstr(c, "ac-3") ? SOUND_AC3 : SOUND_OTHER;
}
const char *sound_codec_label(const char *codec) {
  if (!codec || !*codec)
    return NULL;
  static const char *const labels[] = {
    [SOUND_DTS] = "DTS", [SOUND_DTSHD] = "DTS-HD", [SOUND_TRUEHD] = "TrueHD",
    [SOUND_EAC3] = "EAC3", [SOUND_AC3] = "AC3"
  };
  int k = sound_codec(codec);
  if (k > SOUND_OTHER && (size_t)k < sizeof labels / sizeof *labels)
    return labels[k];
  static const char *const other[] = { "AAC", "MP3", "PCM", "LPCM", "Opus", "FLAC", "Vorbis" };
  if (!strncasecmp(codec, "A_", 2))
    codec += 2;
  for (size_t i = 0; i < sizeof other / sizeof *other; i++)
    if (!strcasecmp(codec, other[i]))
      return other[i];
  return NULL;
}
int sound_atmos_label(const char *text, int allowJoc) {
  int negated = 0;
  for (const char *p = text; *p;) {
    if (!isalnum((unsigned char)*p)) {
      p++;
      continue;
    }
    const char *start = p;
    while (isalnum((unsigned char)*p))
      p++;
    size_t n = (size_t)(p - start);
    if (!negated && ((n == 5 && !strncasecmp(start, "atmos", n)) ||
                     (allowJoc && n == 3 && !strncasecmp(start, "joc", n))))
      return 1;
    if (n == 5 && !strncasecmp(start, "dolby", n))
      continue;
    negated = (n == 2 && !strncasecmp(start, "no", n)) ||
              (n == 3 && (!strncasecmp(start, "not", n) || !strncasecmp(start, "non", n))) ||
              (n == 7 && !strncasecmp(start, "without", n));
  }
  return 0;
}
int sound_codec_passes(int codec, unsigned caps) {
  if (codec == SOUND_TRUEHD)
    return !!(caps & SOUND_PASS_TRUEHD);
  if (codec == SOUND_DTSHD)
    return !!(caps & SOUND_PASS_DTSHD);
  return codec == SOUND_DTS && (caps & SOUND_PASS_DTS);
}
int sound_codec_bad(int codec, unsigned caps, int dtsMode, int dtsUnavailable, int forceDts) {
  if (codec == SOUND_TRUEHD)
    return !sound_codec_passes(codec, caps);
  return (codec == SOUND_DTS || codec == SOUND_DTSHD) &&
         (forceDts || dtsMode == 1 || (dtsMode == 0 && !sound_codec_passes(codec, caps) && dtsUnavailable));
}
SoundImmersive sound_immersive(const char *reported) {
  if (!reported)
    return SOUND_IMMERSIVE_UNKNOWN;
  if (!strcasecmp(reported, "atmos") || !strcasecmp(reported, "dolby atmos") ||
      !strcasecmp(reported, "dolby_atmos") || !strcasecmp(reported, "dolby_atmos_joc") ||
      !strcasecmp(reported, "dolby atmos joc") || !strcasecmp(reported, "joc"))
    return SOUND_IMMERSIVE_ATMOS;
  if (!strcasecmp(reported, "none") || !strcasecmp(reported, "off") || !strcasecmp(reported, "not_atmos"))
    return SOUND_IMMERSIVE_NONE;
  return SOUND_IMMERSIVE_UNKNOWN;
}
int sound_atmos_priority(int codec, int atmos, unsigned caps, int preferDolby) {
  int receiver = !!(caps & SOUND_PASS_TRUEHD);
  if (codec == SOUND_EAC3 && atmos)
    return receiver ? 2 : 3; /* the TV renders DD+ Atmos to its speakers or FlexConnect */
  return (receiver || preferDolby) && codec == SOUND_TRUEHD ? (atmos ? (receiver ? 3 : 2) : 1) : 0;
}
int sound_track_action(const char *codec, int bad) {
  int k = sound_codec(codec);
  if (k == SOUND_EAC3)
    return SOUND_COPY; /* retain JOC in the original packets, including the video-only HLS route */
  if (k == SOUND_DTS || k == SOUND_DTSHD || k == SOUND_TRUEHD)
    return bad ? SOUND_CONVERT : SOUND_COPY;
  if (bad)
    return SOUND_DIRECT;
  return k == SOUND_AC3 || !strncmp(codec, "A_AAC", 5) || !strcmp(codec, "A_MPEG/L3") || !strcmp(codec, "A_MPEG/L2")
             ? SOUND_COPY
             : SOUND_DIRECT;
}
