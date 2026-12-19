#include "core/addons.h"
#include "core/stremio.h"
#include "core/json.h"
#include "core/soundpath.h"
#include "core/subs.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* Structured media evidence is optional. Accept a named track or a bounded
   track list. A default/selected track takes priority over array order. */
static int track_preference(const cJSON *track) {
  return js_bool(track, "selected", 0) ? 2 : js_bool(track, "default", 0);
}
static const cJSON *media_track(const cJSON *direct, const cJSON *tracks) {
  if (cJSON_IsObject(direct) && js_str(direct, "codec", "")[0])
    return direct;
  const cJSON *track, *best = NULL;
  int n = 0;
  cJSON_ArrayForEach(track, tracks) {
    if (++n > STREAM_AUDIO_MAX)
      break;
    if (cJSON_IsObject(track) && js_str(track, "codec", "")[0] &&
        (!best || track_preference(track) > track_preference(best)))
      best = track;
  }
  return best ? best : direct;
}
static int audio_track(const cJSON *track, char *out, size_t cap) {
  const char *codec = js_str(track, "codec", "");
  out[0] = 0;
  const char *profile = js_str(track, "profile", "");
  const cJSON *atmos = cJSON_GetObjectItemCaseSensitive(track, "atmos");
  int type = sound_codec(codec);
  int dolby = type == SOUND_EAC3 || type == SOUND_TRUEHD;
  int immersive = (dolby || !*codec) && cJSON_IsTrue(atmos);
  if ((dolby || !*codec) && !cJSON_IsBool(atmos)) {
    const char *fields[] = { profile, js_str(track, "title", ""), js_str(track, "name", ""), codec };
    for (unsigned i = 0; i < sizeof fields / sizeof *fields && !immersive; i++)
      immersive = sound_atmos_label(fields[i], type != SOUND_TRUEHD);
    if (!strncasecmp(codec, "ddpa", 4))
      immersive = 1;
  }
  if (!*codec)
    return immersive;
  double count = js_num(track, "channels", 0);
  const char *channels = count == 8 ? "7.1" : count == 6 ? "5.1" : count == 2 ? "2.0" :
                         js_str(track, "channels", "");
  if (channels[strspn(channels, "0123456789.")])
    channels = "";
  /* Normalize Dolby aliases so an explicit atmos:false also wins over a codec suffix. */
  if (dolby)
    snprintf(out, cap, "%s%s %.8s", type == SOUND_EAC3 ? "EAC3" : "TrueHD", immersive ? " Atmos" : "", channels);
  else
    snprintf(out, cap, "%.24s %.16s %.8s", codec, profile, channels);
  return immersive;
}
static int mentions(const char *text, const char *word) {
  size_t n = strlen(word);
  for (; *text; text++)
    if (!strncasecmp(text, word, n))
      return 1;
  return 0;
}
static int mentions_word(const char *text, const char *word) {
  size_t n = strlen(word);
  for (const char *p = text; *p; p++)
    if ((p == text || !isalnum((unsigned char)p[-1])) && !strncasecmp(p, word, n) &&
        !isalnum((unsigned char)p[n]))
      return 1;
  return 0;
}
static int extra_track_name(const char *name) {
  return mentions(name, "comment") || mentions(name, "descrip") || mentions(name, "described") ||
         mentions_word(name, "director") || mentions_word(name, "visually impaired") || mentions_word(name, "ad");
}
static const char *track_language(const cJSON *track) {
  return js_str(track, "language", js_str(track, "lang", ""));
}
static int track_extra(const cJSON *track) {
  return js_bool(track, "commentary", 0) || js_bool(track, "audioDescription", 0) ||
         extra_track_name(js_str(track, "title", "")) || extra_track_name(js_str(track, "name", ""));
}
static void keep_audio_track(StreamAudioHints *hints, const cJSON *track, const char *label, int direct) {
  if (!cJSON_IsObject(track) || hints->count >= STREAM_AUDIO_MAX) {
    hints->incomplete = 1;
    return;
  }
  StreamAudioTrack *out = &hints->tracks[hints->count++];
  snprintf(out->label, sizeof out->label, "%s", label);
  char lang[32];
  subs_lang_canon(track_language(track), lang, sizeof lang);
  if (strlen(lang) <= 3 && subs_lang_name(lang) && strcmp(lang, "und") && strcmp(lang, "mul"))
    memcpy(out->lang, lang, strlen(lang) + 1);
  out->flags = direct || js_bool(track, "selected", 0) ? STREAM_AUDIO_SELECTED :
               js_bool(track, "default", 0) ? STREAM_AUDIO_DEFAULT : 0;
  if (track_extra(track))
    out->flags |= STREAM_AUDIO_EXTRA;
  double channels = js_num(track, "channels", -1);
  if (channels < 0) {
    const char *value = js_str(track, "channels", "");
    char *end;
    channels = strtol(value, &end, 10);
    /* Accept layout names such as 5.1 and 7.1 beside numeric channel counts. */
    if (end != value && *end == '.' && isdigit((unsigned char)end[1]) && !end[2])
      channels += end[1] - '0';
    else if (*end)
      channels = 0;
  }
  if (channels >= 1 && channels <= 32 && channels == (int)channels)
    out->channels = (unsigned char)channels;
}
/* The player looks for an original, playable soundtrack in the selected
   language. An AC-3 core can precede a better DD+ track in the same MKV. */
static int companion_rank(const cJSON *track, const cJSON *primary, const char *label) {
  const char *lang = track_language(track), *want = track_language(primary);
  if ((*lang && *want && !subs_lang_match(lang, want)) || js_bool(track, "commentary", 0) ||
      mentions(js_str(track, "title", ""), "commentary") || mentions(js_str(track, "name", ""), "commentary"))
    return 0;
  int codec = sound_codec(js_str(track, "codec", ""));
  if (codec == SOUND_EAC3)
    return strstr(label, " Atmos") ? (strstr(label, " 2.0") ? 3 : 4) : 2;
  return codec == SOUND_AC3;
}
/* A label such as "5.1 channels" is not a numeric Dolby Vision field. */
static double dv_field(const cJSON *data, const char *key, double missing) {
  const char *s = js_str(data, key, NULL);
  if (!s)
    return js_num(data, key, missing);
  char *end;
  double value = strtod(s, &end);
  return end != s && !*end ? value : missing;
}
static void media_fields(const cJSON *e, const cJSON *hints, Stream *out) {
  const cJSON *data = js_obj(e, "streamData");
  const cJSON *media = js_obj(hints, "mediaInfo");
  if (!media && (js_obj(hints, "audio") || js_arr(hints, "audioTracks") || js_obj(hints, "video") ||
                 js_arr(hints, "videoTracks")))
    media = hints;
  if (!media)
    media = js_obj(data, "mediaInfo");
  if (!media)
    media = data;
  const cJSON *video = media_track(js_obj(media, "video"), js_arr(media, "videoTracks"));
  const cJSON *directAudio = js_obj(media, "audio");
  const cJSON *audioTracks = js_arr(media, "audioTracks");
  const cJSON *audio = media_track(directAudio, audioTracks);
  const char *range = js_str(video, "dynamicRange", js_str(video, "hdr", ""));
  const cJSON *dvData = video ? video : js_obj(data, "parsedFile");
  double profile = dv_field(dvData, "dvProfile", 0);
  double level = dv_field(dvData, "dvLevel", 0);
  double compat = dv_field(dvData, "dvCompatibilityId",
                           dv_field(dvData, "dvCompatId", dv_field(dvData, "dvBlSignalCompatibilityId", -1)));
  const char *dv = profile == 5 ? "DV 5" : profile == 7 ? "DV 7" : profile == 8 ? "DV 8" :
                   profile == 8.1 ? "DV 8.1" : profile == 8.4 ? "DV 8.4" : "";
  double height = js_num(video, "height", 0);
  const char *res = height >= 2000 && height <= 4320 ? "2160p" : height >= 1400 && height < 2000 ? "1440p" :
                    height >= 1000 && height < 1400 ? "1080p" : height >= 700 && height < 1000 ? "720p" :
                    js_str(video, "resolution", "");
  if (video || *dv) {
    char lv[16] = "", id[16] = "";
    if (level >= 1 && level <= 15 && (int)level == level)
      snprintf(lv, sizeof lv, " L%d", (int)level);
    if (compat >= 0 && compat <= 15 && (int)compat == compat)
      snprintf(id, sizeof id, " CID%d", (int)compat);
    snprintf(out->videoTrack, sizeof out->videoTrack, "%.24s %.24s %s%s%s %.12s",
             js_str(video, "codec", ""), range, dv, lv, id, res);
  }
  out->hasAtmosTrack = audio_track(audio, out->audioTrack, sizeof out->audioTrack);
  /* AIOStreams can send file-wide tags separately from its formatted text.
     The array order doesn't tie Atmos to a codec, language or channel count. */
  if (!out->audioTrack[0]) {
    const cJSON *tag;
    int count = 0;
    cJSON_ArrayForEach(tag, js_arr(js_obj(data, "parsedFile"), "audioTags")) {
      if (++count > 16)
        break;
      if (sound_immersive(cJSON_GetStringValue(tag)) == SOUND_IMMERSIVE_ATMOS) {
        out->hasAtmosTrack = 1;
        break;
      }
    }
  }
  const cJSON *track;
  int n = 0, best = 0;
  out->companionTrack[0] = 0;
  out->audioHints = (StreamAudioHints){0};
  if (directAudio) {
    char label[sizeof out->audioTrack];
    out->hasAtmosTrack |= audio_track(directAudio, label, sizeof label);
    if (label[0] || (audioTracks && track_preference(directAudio)))
      keep_audio_track(&out->audioHints, directAudio, label, label[0] != 0);
  }
  cJSON_ArrayForEach(track, audioTracks) {
    char label[sizeof out->companionTrack];
    if (++n > STREAM_AUDIO_MAX) {
      out->audioHints.incomplete = 1;
      if (!out->hasAtmosTrack)
        out->hasAtmosTrack = audio_track(track, label, sizeof label);
      if (out->hasAtmosTrack)
        break;
      continue;
    }
    out->hasAtmosTrack |= audio_track(track, label, sizeof label);
    keep_audio_track(&out->audioHints, track, label, 0);
    if (track == audio)
      continue;
    int rank = companion_rank(track, audio, label);
    if (rank > best) {
      snprintf(out->companionTrack, sizeof out->companionTrack, "%s", label);
      best = rank;
    }
  }
}
/* Movie years and release dates do not tell us when this particular file appeared. */
static int upload_day(const cJSON *entry, const cJSON *hints) {
  const cJSON *places[] = { entry, hints, js_obj(entry, "streamData") };
  const char *fields[] = { "uploadedAt", "uploadDate", "publishedAt" };
  static const int days[] = { 0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  for (unsigned i = 0; i < sizeof places / sizeof *places; i++)
    for (unsigned j = 0; j < sizeof fields / sizeof *fields; j++) {
      const char *d = js_str(places[i], fields[j], "");
      if (strspn(d, "0123456789") != 4 || d[4] != '-' || strspn(d + 5, "0123456789") != 2 ||
          d[7] != '-' || strspn(d + 8, "0123456789") != 2 || (d[10] && d[10] != 'T' && d[10] != ' '))
        continue;
      int year, month, day;
      if (sscanf(d, "%4d-%2d-%2d", &year, &month, &day) != 3 || year < 1970 || month < 1 || month > 12)
        continue;
      int leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
      if (day >= 1 && day <= days[month] + (month == 2 && leap))
        return year * 10000 + month * 100 + day;
    }
  return 0;
}
void addon_stream_labels(const cJSON *entry, Stream *out) {
  const cJSON *hints = js_obj(entry, "behaviorHints");
  const char *title = js_str(entry, "title", ""), *description = js_str(entry, "description", "");
  const cJSON *parsed = js_obj(js_obj(entry, "streamData"), "parsedFile");
  const char *file = js_str(hints, "filename", js_str(parsed, "filename", ""));
  snprintf(out->name, sizeof out->name, "%s", js_str(entry, "name", ""));
  snprintf(out->title, sizeof out->title, "%s", *description ? description : title);
  snprintf(out->labelTitle, sizeof out->labelTitle, "%s", *description && strcmp(description, title) ? title : "");
  snprintf(out->filename, sizeof out->filename, "%s", *file ? file : js_str(entry, "filename", ""));
  const char *edition = js_str(parsed, "edition", js_str(hints, "edition", js_str(entry, "edition", "")));
  snprintf(out->editionLabel, sizeof out->editionLabel, "%s", edition);
  out->uploadDay = upload_day(entry, hints);
  media_fields(entry, hints, out);
}

/* as encodeURIComponent: what the addon SDK's router decodes */
void addon_urlenc(const char *s, char *out, size_t cap) {
  size_t o = 0;
  static const char *hex = "0123456789ABCDEF";
  if (!cap)
    return;
  for (; s && *s && o + 4 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-_.!~*'()", c))
      out[o++] = (char)c;
    else {
      out[o++] = '%';
      out[o++] = hex[c >> 4];
      out[o++] = hex[c & 15];
    }
  }
  out[o] = 0;
}
void addon_base(const cJSON *ad, char *out, size_t cap) {
  const char *u = js_str(ad, "transportUrl", ""), *q = strchr(u, '?');
  size_t n = q ? (size_t)(q - u) : strlen(u);
  if (n >= 14 && !strncmp(u + n - 14, "/manifest.json", 14))
    n -= 14;
  while (n && u[n - 1] == '/')
    n--;
  snprintf(out, cap, "%.*s%s", (int)n, u, q ? q : "");
}
void addon_join(char *out, size_t cap, const char *base, const char *tail) {
  const char *q = strchr(base, '?');
  size_t n = q ? (size_t)(q - base) : strlen(base);
  snprintf(out, cap, "%.*s%s%s", (int)n, base, tail, q ? q : "");
}
const char *addon_name(const cJSON *ad) {
  const char *n = js_str(js_obj(ad, "manifest"), "name", "");
  return *n ? n : "Addon";
}

static int has_str(const cJSON *arr, const char *s) {
  const cJSON *t;
  cJSON_ArrayForEach(t, arr)
    if (cJSON_IsString(t) && !strcmp(t->valuestring, s))
      return 1;
  return 0;
}
/* no list, or an empty one: every id */
static int prefix_ok(const cJSON *pf, const char *id) {
  if (!id || !cJSON_IsArray(pf) || !cJSON_GetArraySize(pf))
    return 1;
  const cJSON *p;
  cJSON_ArrayForEach(p, pf)
    if (cJSON_IsString(p) && !strncmp(id, p->valuestring, strlen(p->valuestring)))
      return 1;
  return 0;
}
/* the first resource of that name decides (as the official core): a plain name takes the manifest's types and
   prefixes; the object form its own (its types default to the manifest's, as the SDK documents; no prefixes there
   means every id) */
/* anyOf: a NULL-terminated list of types also taken when the declared types leave them out (NULL: none) */
static int serves(const cJSON *ad, const char *resource, const char *type, const char *id, const char *const *anyOf) {
  if (!ad || !sb_addon_on(ad))
    return 0;
  const cJSON *man = js_obj(ad, "manifest"), *res = js_arr(man, "resources"), *r;
  if (!res)
    return 0;
  int extra = 0;
  for (int k = 0; anyOf && anyOf[k] && !extra; k++)
    extra = type && !strcmp(type, anyOf[k]);
  cJSON_ArrayForEach(r, res) {
    if (cJSON_IsString(r) && r->valuestring && !strcmp(r->valuestring, resource))
      return (extra || has_str(js_arr(man, "types"), type)) &&
             prefix_ok(cJSON_GetObjectItemCaseSensitive(man, "idPrefixes"), id);
    if (cJSON_IsObject(r) && !strcmp(js_str(r, "name", ""), resource)) {
      const cJSON *ts = js_arr(r, "types");
      if (!ts)
        ts = js_arr(man, "types");
      return (extra || (ts && has_str(ts, type))) && prefix_ok(cJSON_GetObjectItemCaseSensitive(r, "idPrefixes"), id);
    }
  }
  return 0;
}
int addon_serves(const cJSON *ad, const char *resource, const char *type, const char *id) {
  return serves(ad, resource, type, id, NULL);
}
/* subtitles: an addon that declares them is asked for movies and series whatever its types say (prefixes still apply)
 */
int addon_serves_subs(const cJSON *ad, const char *type, const char *id) {
  static const char *const MS[] = { "movie", "series", NULL };
  return serves(ad, "subtitles", type, id, MS);
}
int addon_count_subs(const char *type, const char *id) {
  cJSON *a = sb_addons();
  const cJSON *ad;
  int n = 0;
  if (a)
    cJSON_ArrayForEach(ad, a)
      if (addon_serves_subs(ad, type, id))
        n++;
  return n;
}
void addon_extra_add(char *ex, size_t cap, const char *name, const char *value) {
  size_t l = strlen(ex);
  char v[600];
  addon_urlenc(value ? value : "", v, sizeof v);
  snprintf(ex + l, cap > l ? cap - l : 0, "%s%s=%s", l ? "&" : "", name, v);
}
void addon_url(char *out, size_t cap, const char *base, const char *resource, const char *type, const char *id,
               const char *extra) {
  char t[96], i[400], tail[1600];
  addon_urlenc(type, t, sizeof t);
  addon_urlenc(id, i, sizeof i);
  snprintf(tail, sizeof tail, "/%s/%s/%s%s%s.json", resource, t, i, extra && *extra ? "/" : "",
           extra && *extra ? extra : "");
  addon_join(out, cap, base, tail);
}

int addon_cat_extra(const cJSON *cat, const char *name, int *req, const cJSON **opts, int *optsLimit) {
  if (req)
    *req = 0;
  if (opts)
    *opts = NULL;
  if (optsLimit)
    *optsLimit = 1;
  const cJSON *ex = cJSON_GetObjectItemCaseSensitive(cat, "extra"), *e;
  if (cJSON_IsArray(ex)) {
    cJSON_ArrayForEach(e, ex)
      if (!strcmp(js_str(e, "name", ""), name)) {
        if (req)
          *req = js_bool(e, "isRequired", 0);
        const cJSON *o = js_arr(e, "options");
        if (opts)
          *opts = o && cJSON_GetArraySize(o) ? o : NULL;
        if (optsLimit) {
          int l = (int)js_num(e, "optionsLimit", 1);
          *optsLimit = l < 1 ? 1 : l;
        }
        return 1;
      }
    return 0;
  }
  /* the old short form */
  const cJSON *sup = js_arr(cat, "extraSupported"), *rq = js_arr(cat, "extraRequired");
  if (!sup || !has_str(sup, name))
    return 0;
  if (req && rq)
    *req = has_str(rq, name);
  return 1;
}
static int each_extra(const cJSON *cat, int i, const char **name, int *req, const cJSON **opts) {
  const cJSON *ex = cJSON_GetObjectItemCaseSensitive(cat, "extra");
  if (cJSON_IsArray(ex)) {
    const cJSON *e = cJSON_GetArrayItem(ex, i);
    if (!e)
      return 0;
    *name = js_str(e, "name", "");
    *req = js_bool(e, "isRequired", 0);
    const cJSON *o = js_arr(e, "options");
    *opts = o && cJSON_GetArraySize(o) ? o : NULL;
    return 1;
  }
  const cJSON *sup = js_arr(cat, "extraSupported"), *rq = js_arr(cat, "extraRequired"),
              *s = sup ? cJSON_GetArrayItem(sup, i) : NULL;
  if (!s)
    return 0;
  *name = cJSON_IsString(s) ? s->valuestring : "";
  *req = rq && has_str(rq, *name);
  *opts = NULL;
  return 1;
}
int addon_cat_accepts(const cJSON *cat, const char *const *names, int n) {
  for (int k = 0; k < n; k++)
    if (!addon_cat_extra(cat, names[k], NULL, NULL, NULL))
      return 0;
  const char *nm;
  int req;
  const cJSON *o;
  for (int i = 0; each_extra(cat, i, &nm, &req, &o); i++) {
    if (!req)
      continue;
    int got = 0;
    for (int k = 0; k < n; k++)
      if (!strcmp(names[k], nm))
        got = 1;
    if (!got)
      return 0;
  }
  return 1;
}
int addon_cat_default_extra(const cJSON *cat, char *out, size_t cap) {
  out[0] = 0;
  const char *nm;
  int req;
  const cJSON *o;
  for (int i = 0; each_extra(cat, i, &nm, &req, &o); i++) {
    if (!req)
      continue;
    const cJSON *f = o ? cJSON_GetArrayItem(o, 0) : NULL;
    if (!cJSON_IsString(f))
      return -1;
    addon_extra_add(out, cap, nm, f->valuestring);
  }
  return 0;
}
void addon_cache_hints(const cJSON *j, AddonCache *c) {
  c->maxAge = (long)js_num(j, "cacheMaxAge", -1);
  c->staleRevalidate = (long)js_num(j, "staleRevalidate", -1);
  c->staleError = (long)js_num(j, "staleError", -1);
}
