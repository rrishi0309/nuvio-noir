#include "../../src/screens/player.c"
#include <assert.h>

/* These preference fixtures never load subtitle text. */
void pgssubs_clear(void) {}
void subs_free(Cue *c, int n) { assert(!c && !n); }
static VidTrack native[3];
static int selected, nNative;
static unsigned passthrough;
Uint32 SDL_GetTicks(void) {
  return 10;
}
void plat_thread_background(int nice) {
  (void)nice;
}
double app_now(void) {
  return 1;
}
unsigned best_audio_passthrough(void) {
  return passthrough;
}
int best_learned(const char *what) {
  return 0;
}
int audiolang_pending(const char *type, const char *id) { return 0; }
unsigned audiolang_version(void) { return 1; }
void audiolang_for(const char *type, const char *id, char pri[4], char fb[4]) {
  strcpy(pri, "eng");
  fb[0] = 0;
}
int mkv_state(MkvSession *s) {
  return MKV_FALLBACK;
}
int mkv_listed(MkvSession *s) {
  return 0;
}
void mkv_select_pair(MkvSession *s, int n, int second) {}
int mkv_audio_tracks(MkvSession *s, MkvAudio *out, int max) {
  return 0;
}
int video_audio_unsupported(void) {
  return 0;
}
int video_audio_tracks(VidTrack *out, int max) {
  assert(max >= nNative);
  memcpy(out, native, nNative * sizeof *out);
  return nNative;
}
void video_audio_atmos_hint(int idx, int eac3, int evidence) {}
void video_play(void) {}
int video_select_audio(int i) {
  selected = i;
  return 1;
}

static void episode(const char *id, const char *vid) {
  memset(&P, 0, sizeof P);
  sub_reset();
  selected = -1;
  P.embKnown = 1;
  seriesprefs_load(&P.seriesPrefs, "series", id, vid);
}
static void seed(void) {
  episode("tt123", "tt123:1:1");
  native[0] = (VidTrack){ .idx = 72, .lang = "eng" };
  native[1] = (VidTrack){ .idx = 36, .lang = "ja-JP" };
  nNative = 2;
  auto_audio();
  assert(selected == 72 && !store_node("seriesTrackPrefs"));
  remember_audio(NULL, &native[1]);
  SubEntry s = { .lang = "fr-CA",
                 .addon = "Preferred",
                 .from = SUB_ADDON,
                 .label = "French SDH",
                 .url = "https://old.example/file?secret=redacted" };
  seriesprefs_sub(&P.seriesPrefs, ext_pref_kind(2, &s), s.lang, ext_pref_flags(&s), s.addon);
  const cJSON *list = store_node("seriesTrackPrefs");
  assert(cJSON_GetArraySize(list) == 1);
  char *json = cJSON_PrintUnformatted(list);
  assert(json && !strstr(json, "http") && !strstr(json, "secret") && !strstr(json, "Preferred") &&
         !strstr(json, "tt123:1:1") && !strstr(json, "idx"));
  free(json);
  assert(store_flush());
}
static void audio(void) {
  episode("tt123", "tt123:1:2");
  assert(!strcmp(P.seriesPrefs.audio, "jpn") && lang_match(P.seriesPrefs.sub, "fr"));
  unsigned serial = store_serial();
  native[0] = (VidTrack){ .idx = 36, .lang = "eng" }; /* old index, different language */
  native[1] = (VidTrack){ .idx = 72, .lang = "jpn", .name = "Commentary" };
  native[2] = (VidTrack){ .idx = 95, .lang = "ja", .codec = "AAC" };
  nNative = 3;
  auto_audio();
  assert(selected == 95);
  P.autoAudDone = 0;
  nNative = 2;
  auto_audio();
  assert(selected == 36); /* unavailable main track falls back to the usual default */
  AudioTracks a = { .nFile = 4,
                    .nNative = 3,
                    .map = { 0, 1, -1, 2 },
                    .file = { { .lang = "eng", .codec = "A_AAC", .def = 1 },
                              { .lang = "jpn", .codec = "A_EAC3", .name = "Japanese (AD)" },
                              { .lang = "jpn", .codec = "A_DTS", .channels = 8, .def = 1 },
                              { .lang = "jpn", .codec = "A_AAC", .channels = 2 } } };
  assert(audio_file_default(&a) == 3); /* use the playable companion */
  P.isTrailer = 1;
  assert(series_audio_pick(&a) == -1);
  P.isTrailer = 0;
  strcpy(a.native[2].name, "Director commentary");
  assert(audio_file_default(&a) == 2); /* DTS still goes through the normal converter route */
  passthrough = SOUND_PASS_DTS;
  assert(series_audio_pick(&a) == -1); /* passthrough can't select a track the TV omitted */
  passthrough = 0;
  P.dts.fellBack = 1;
  assert(audio_file_default(&a) == 0);
  P.dts.fellBack = 0;
  strcpy(a.file[2].lang, "spa");
  assert(audio_file_default(&a) == 0);
  assert(store_serial() == serial);
  remember_audio(&a.file[3], &a.native[2]);
  episode("tt123", "tt123:1:3");
  assert(audio_file_default(&a) == 3 && P.seriesPrefs.role == SERIES_COMMENTARY);
  a.native[2].name[0] = 0;
  assert(audio_file_default(&a) == 0);
  remember_audio(&a.file[3], &a.native[2]);
}
static void subtitles(void) {
  episode("tt123", "tt123:2:1");
  int i = -1;
  P.nEmb = 1;
  P.emb[0] = (VidTrack){ .idx = 53, .lang = "fra", .name = "SDH" };
  SubEntry rows[] = { { .lang = "fra", .addon = "Other", .from = SUB_ADDON, .rel = "S02E01.SDH", .url = "a" },
                      { .lang = "fra", .addon = "Preferred", .from = SUB_ADDON, .label = "Forced SDH", .url = "b" },
                      { .lang = "fr", .addon = "Preferred", .from = SUB_ADDON, .label = "SDH", .url = "new-file" } };
  P.adx = rows;
  P.adxLoading = 1;
  P.nAdx = 2;
  unsigned serial = store_serial();
  assert(series_sub_pick(&i) == SUB_WAIT && P.embWaitAt == 9);
  P.nAdx++;
  assert(series_sub_pick(&i) == SUB_ADDONS && i == 2);
  P.adxLoading = 0;
  FailedSub *bad = malloc(sizeof *bad + sizeof "new-file");
  strcpy(bad->url, "new-file");
  bad->next = NULL;
  failedSubs = bad;
  assert(series_sub_pick(&i) == SUB_ADDONS && i == 0); /* failed automatic load */
  P.nAdx = 0;
  assert(series_sub_pick(&i) == SUB_EMBEDDED && i == 0);
  P.embKnown = 0;
  assert(series_sub_pick(&i) == SUB_WAIT);
  P.embWaitOver = 1;
  assert(series_sub_pick(&i) == SUB_EMBEDDED);
  strcpy(P.emb[0].name, "SDH Commentary");
  assert(series_sub_pick(&i) == SUB_DEFAULT);
  strcpy(P.emb[0].name, "SDH");
  P.emb[0].forced = 1;
  assert(series_sub_pick(&i) == SUB_DEFAULT && !auto_candidate(&rows[1], "fra"));
  assert(store_serial() == serial);
  seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_EMBEDDED, P.emb[0].lang, emb_pref_flags(0), NULL);
  episode("tt123", "tt123:2:2");
  P.nEmb = 2;
  P.emb[0] = (VidTrack){ .idx = 53, .lang = "fre" };
  P.emb[1] = (VidTrack){ .idx = 100, .lang = "fr", .name = "Forced SDH" };
  assert(series_sub_pick(&i) == SUB_EMBEDDED && i == 1);
  P.nEmb = 1;
  assert(series_sub_pick(&i) == SUB_DEFAULT);
  seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_BUILTIN, "pt-BR", 0, NULL);
  episode("tt123", "tt123:2:3");
  SubEntry builtin[] = { { .lang = "por" }, { .lang = "pob" } };
  P.ext = builtin;
  P.nExt = 2;
  assert(series_sub_pick(&i) == SUB_BUILTIN && i == 1);
  P.nExt = 1;
  assert(series_sub_pick(&i) == SUB_BUILTIN && i == 0);
  seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_OFF, NULL, 0, NULL);
  episode("tt123", "tt123:2:4");
  P.adxLoading = 1;
  assert(series_sub_pick(&i) == SUB_OFF && !strcmp(P.seriesPrefs.audio, "jpn"));
}
static void switches(void) {
  SeriesPrefs p;
  const char *types[] = { "movie", "other", "tv" };
  unsigned serial = store_serial();
  for (size_t i = 0; i < sizeof types / sizeof *types; i++) {
    seriesprefs_load(&p, types[i], "tt123", "tt123:2:3");
    assert(!p.key[0] && !p.audio[0] && !p.kind);
    seriesprefs_audio(&p, "de", SERIES_MAIN);
  }
  seriesprefs_load(&p, "series", "https://example/show", "x");
  assert(!p.key[0]);
  seriesprefs_load(&p, "anime", "tt123", "tt123:2");
  assert(p.key[0] && !p.audio[0] && !p.kind);
  assert(store_serial() == serial);
  episode("tt456", "tt456:1:1");
  assert(!P.seriesPrefs.audio[0] && !P.seriesPrefs.kind);
  store_set("rememberSeriesTracks", "false");
  episode("tt123", "tt123:2:4");
  assert(!P.seriesPrefs.audio[0] && !P.seriesPrefs.kind);
  seriesprefs_audio(&P.seriesPrefs, "es", SERIES_MAIN);
  store_set("rememberSeriesTracks", "true");
  episode("tt123", "tt123:2:5");
  assert(!strcmp(P.seriesPrefs.audio, "jpn") && P.seriesPrefs.kind == SERIES_SUB_OFF);
  const char *keys[] = { "seriesTrackPrefs" };
  store_scope_swap("sampleA", "sampleB", keys, 1);
  seriesprefs_audio(&P.seriesPrefs, "de", SERIES_MAIN); /* late choice from the previous playback */
  assert(!store_node(keys[0]));
  episode("tt123", "tt123:2:6");
  assert(!P.seriesPrefs.audio[0] && !P.seriesPrefs.kind);
  seriesprefs_audio(&P.seriesPrefs, "es", SERIES_MAIN);
  store_scope_swap("sampleB", "sampleA", keys, 1);
  episode("tt123", "tt123:2:7");
  assert(!strcmp(P.seriesPrefs.audio, "jpn") && P.seriesPrefs.kind == SERIES_SUB_OFF);
  store_remove(keys[0]);
  episode("tt123", "tt123:2:7");
  assert(!P.seriesPrefs.audio[0] && !P.seriesPrefs.kind);
  seriesprefs_audio(&P.seriesPrefs, "und", SERIES_MAIN);
  seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_ADDON, "unknown", 0, "http://private");
  assert(!store_node(keys[0]));
  seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_ADDON, "eng", 0, "http://private");
  char *json = cJSON_PrintUnformatted(store_node(keys[0]));
  assert(json && !strstr(json, "private"));
  free(json);
  seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_EMBEDDED, "und", 0, NULL);
  assert(!cJSON_GetArraySize(store_node(keys[0])));
  store_set_node(keys[0], cJSON_Parse("[{\"key\":\"series:tt123\",\"audio\":\"en\",\"role\":99,\"kind\":-1}]"));
  episode("tt123", "tt123:2:8");
  assert(!P.seriesPrefs.audio[0] && !P.seriesPrefs.kind);
  store_remove(keys[0]);
}
static void bound(void) {
  for (int i = 0; i < 101; i++) {
    char id[16];
    snprintf(id, sizeof id, "show-%d", i);
    episode(id, "episode-1");
    seriesprefs_audio(&P.seriesPrefs, "es", SERIES_MAIN);
  }
  assert(cJSON_GetArraySize(store_node("seriesTrackPrefs")) == 100);
  episode("show-0", "episode-2");
  assert(!P.seriesPrefs.audio[0]);
  episode("show-1", "episode-2");
  assert(!strcmp(P.seriesPrefs.audio, "spa"));
  seriesprefs_sub(&P.seriesPrefs, SERIES_SUB_OFF, NULL, 0, NULL);
  episode("show-101", "episode-2");
  seriesprefs_audio(&P.seriesPrefs, "es", SERIES_MAIN);
  episode("show-1", "episode-3");
  assert(P.seriesPrefs.kind == SERIES_SUB_OFF);
  episode("show-2", "episode-2");
  assert(!P.seriesPrefs.audio[0]);
}
int main(int argc, char **argv) {
  assert(argc == 3);
  unsetenv("SB_DTS_CONVERT");
  store_init(argv[1]);
  if (!strcmp(argv[2], "seed")) {
    seed();
    return 0;
  }
  audio();
  subtitles();
  switches();
  bound();
  puts("Series preferences: restart, track matching, fallback, switches and eviction passed");
}
