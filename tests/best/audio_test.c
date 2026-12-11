/* Exercise the player's default Matroska track pick with the TV's audio capabilities. */
#include "../../src/screens/player.c"
#include <assert.h>

static unsigned passthrough;
unsigned best_audio_passthrough(void) {
  return passthrough;
}
int best_learned(const char *what) {
  (void)what;
  return -1;
}
void audiolang_for(const char *type, const char *id, char pri[4], char fb[4]) {
  (void)type;
  (void)id;
  strcpy(pri, "eng");
  fb[0] = 0;
}
int video_audio_current(void) { return -1; }
int video_audio_unsupported(void) {
  return 0;
}

static void atmos_source_evidence(void) {
  MkvAudio tracks[] = { { .codec = "A_EAC3", .lang = "eng" }, { .codec = "A_EAC3", .lang = "spa" } };
  static const char *const names[] = { "DDP5.1 Atmos", "DD+ Atmos", "DDPA5.1", "EAC3 JOC", "ᴬᵀᴹᴼˢ", "Atmos" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    snprintf(P.st.filename, sizeof P.st.filename, "Release.%s.mkv", names[i]);
    assert(audio_file_atmos(tracks, 1, 0) == VID_ATMOS_LABEL);
    assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_UNPROVEN);
    assert(audio_file_atmos(tracks, 2, 1) == VID_ATMOS_UNPROVEN);
  }
  strcpy(P.st.title, "[English: DD+ Atmos] / [Spanish: DD+]");
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_LABEL);
  assert(audio_file_atmos(tracks, 2, 1) == VID_ATMOS_UNPROVEN);
  strcpy(tracks[1].lang, "en");
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_UNPROVEN);
  tracks[1].lang[0] = 0;
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_UNPROVEN);
  strcpy(tracks[0].name, "English JOC");
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_NAME);
  tracks[0].name[0] = 0;
  P.st.title[0] = 0;
  strcpy(P.st.filename, "Release.TrueHD Atmos / DD+ 5.1.mkv");
  assert(audio_file_atmos(tracks, 1, 0) == VID_ATMOS_UNPROVEN);
  strcpy(P.st.filename, "Release.TrueHD Atmos / DD+ JOC 5.1.mkv");
  assert(audio_file_atmos(tracks, 1, 0) == VID_ATMOS_LABEL);
  strcpy(tracks[0].codec, "A_AC3");
  assert(audio_file_atmos(tracks, 1, 0) == VID_ATMOS_UNPROVEN);
}

static void dolby_tv_readings(void) {
  VidTrack track = { .immersive = "none" };
  assert(!dv_immersive_stable(&track, 1, 5));
  assert(!dv_immersive_stable(&track, 1, 7));
  assert(dv_immersive_stable(&track, 1, 8));
  assert(!dv_immersive_stable(&track, 2, 15)); /* same value from a different load */
  strcpy(track.immersive, "unknown");
  assert(!dv_immersive_stable(&track, 2, 18));
  assert(!dv_immersive_stable(&track, 2, 24)); /* a sustained unknown still teaches nothing */
  assert(sound_immersive("Dolby_Atmos_JOC") == SOUND_IMMERSIVE_ATMOS);
  assert(sound_immersive("NOT_ATMOS") == SOUND_IMMERSIVE_NONE);
  assert(sound_immersive("ATMOS_UNKNOWN") == SOUND_IMMERSIVE_UNKNOWN);
  track.immersive[0] = 0;
  assert(!dv_immersive_stable(&track, 2, 25));
  P.dts.fmp4 = DV_FMP4;
  assert(!hls_video_refused("source failed to read codec parameters", 1));
  assert(!hls_video_refused("unsupported video codec", 0));
  assert(hls_video_refused("unsupported video codec", 1));
}

static void fallback_tracks(void) {
  AudioTracks a = { .nFile = 2, .nNative = 2, .map = { 0, 1 },
                    .file = { { .codec = "A_AC3", .lang = "eng", .channels = 6, .def = 1 },
                              { .codec = "A_EAC3", .lang = "eng", .channels = 6 } } };
  passthrough = 0;
  strcpy(P.st.filename, "Release.DD+ Atmos.mkv");
  assert(audio_file_default(&a) == 1 && audio_file_playable(&a) == 1);
  strcpy(a.file[1].lang, "spa");
  assert(audio_file_default(&a) == 0 && audio_file_playable(&a) == 0);

  strcpy(a.file[0].codec, "A_EAC3");
  strcpy(a.file[0].name, "Commentary Atmos");
  strcpy(a.file[1].lang, "eng");
  strcpy(a.file[1].name, "Atmos");
  assert(audio_file_default(&a) == 1 && audio_file_playable(&a) == 1);
  P.audioFilePick = 1;
  assert(audio_file_current(&a) == 0); /* an explicit commentary selection is retained */
  P.audioFilePick = 0;

  strcpy(a.file[0].codec, "A_TRUEHD");
  strcpy(a.file[0].name, "Atmos");
  a.file[0].channels = 8;
  assert(audio_file_default(&a) == 1 && audio_file_playable(&a) == 1);
  passthrough = SOUND_PASS_TRUEHD;
  assert(audio_file_default(&a) == 0 && audio_file_playable(&a) == 0);
  strcpy(a.file[0].name, "Commentary Atmos");
  assert(audio_file_default(&a) == 1 && audio_file_playable(&a) == 1);
  a.native[0] = (VidTrack){ .codec = "TRUEHD", .lang = "eng", .name = "Commentary Atmos", .idx = 5, .channels = 8 };
  a.native[1] = (VidTrack){ .codec = "EAC3", .lang = "eng", .name = "Atmos", .idx = 6, .channels = 6 };
  assert(audio_native_playable(&a) == 6);
}

static void skip_v4(void) {
  SkipQuery q[3];
  int ep = 0, s = 0, e = 0;
  assert(skip_queries("series", "tt1234567", "tt1234567:0:7", q, &ep, &s, &e) == 2);
  assert(ep && !s && e == 7 && q[0].kind == SK_TIDB && q[1].kind == SK_IDB);
  assert(strstr(q[0].url, "/v4/media?imdb_id=tt1234567&season=0&episode=7"));
  assert(!skip_queries("series", "tt1234567", "tt1234567:2:x", q, &ep, &s, &e));
  assert(skip_queries("movie", "tt1234567", "tt1234567", q, &ep, &s, &e) == 2);
  assert(!ep && !strstr(q[0].url, "season"));
  cJSON *j = cJSON_Parse("{\"tvdb_id\":17,\"season\":0,\"episode\":7,\"duration_ms\":1425000,"
                         "\"intro\":[{\"start_ms\":null,\"end_ms\":40500}]}");
  assert(sk_v4_matches(j, 1, 0, 7, 1425) && !sk_v4_matches(j, 0, 0, 0, 0));
  assert(!sk_v4_matches(j, 1, 0, 6, 0) && !sk_v4_matches(j, 1, 0, 7, 960));
  cJSON *intro = cJSON_GetArrayItem(cJSON_GetObjectItem(j, "intro"), 0);
  assert(sk_ms(intro, "start_ms", 0) == 0 && sk_ms(intro, "end_ms", -1) == 40.5);
  cJSON_Delete(j);
  j = cJSON_Parse("{\"tvdb_id\":17}");
  assert(sk_v4_matches(j, 0, 0, 0, 0) && !sk_v4_matches(j, 1, 0, 7, 0));
  cJSON_Delete(j);
  warmSkipGen = 11;
  assert(warm_skip_slot(45) == 1 && warm_skip_slot(41) < 0);
}
int main(void) {
  skip_v4();
  atmos_source_evidence();
  dolby_tv_readings();
  AudioTracks a = { .nFile = 2,
                    .map = { -1, -1, -1 },
                    .file = { { .codec = "A_TRUEHD", .lang = "eng", .channels = 8, .def = 1 },
                              { .codec = "A_AC3", .lang = "eng", .channels = 2, .name = "Commentary" } } };
  assert(audio_file_default(&a) == 0);
  a.file[1].channels = 6;
  assert(audio_file_default(&a) == 0);
  strcpy(a.file[1].name, "English (AD)");
  assert(audio_file_default(&a) == 0);
  strcpy(a.file[1].name, "English descriptive audio");
  assert(audio_file_default(&a) == 0);
  strcpy(a.file[1].name, "Director's track");
  assert(audio_file_default(&a) == 0);
  strcpy(a.file[1].name, "English");
  a.file[1].channels = 2;
  assert(audio_file_default(&a) == 0);
  a.file[1].channels = 6;
  assert(audio_file_default(&a) == 1);
  a.nFile = 3;
  a.file[1] = (MkvAudio){ .codec = "A_EAC3", .lang = "eng", .channels = 6, .name = "Atmos" };
  a.file[2] = (MkvAudio){ .codec = "A_AC3", .lang = "eng", .channels = 8 };
  assert(audio_file_default(&a) == 1);
  a.nFile = 2;
  assert(audio_file_default(&a) == 1);
  AudioTracks labeled = { .nFile = 2, .map = { -1, -1 },
                          .file = { { .codec = "A_AC3", .lang = "eng", .channels = 6, .def = 1 },
                                    { .codec = "A_EAC3", .lang = "eng", .channels = 6 } } };
  strcpy(P.st.filename, "Release.ＤＤＰ.ᴀᴛᴍᴏꜱ.mkv");
  assert(audio_file_default(&labeled) == 1);
  strcpy(labeled.file[1].name, "Commentary");
  assert(audio_file_default(&labeled) == 0);
  labeled.file[1].name[0] = 0;
  strcpy(labeled.file[1].lang, "spa");
  assert(audio_file_default(&labeled) == 0);
  strcpy(labeled.file[1].lang, "eng");
  labeled.file[1].channels = 2;
  assert(audio_file_default(&labeled) == 0);
  labeled.file[1].channels = 6;
  P.st.filename[0] = 0;
  labeled.map[1] = 0;
  labeled.native[0].atmos = 1;
  assert(audio_file_default(&labeled) == 1);
  passthrough = SOUND_PASS_TRUEHD;
  assert(audio_file_default(&a) == 0);
  fallback_tracks();
  puts("player audio selection passed");
  return 0;
}
