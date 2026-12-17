/* Exercise the player's source, track and episode choices with the TV's audio capabilities. */
#include "../../src/screens/player.c"
#include <assert.h>

static double playback, seek_sent;
static int seeks;
static int previewClears, captionClears, seekNotices;
static double noticeFrom, noticeTo;
void partyapp_user_seek(double from, double to) {
  noticeFrom = from;
  noticeTo = to;
  seekNotices++;
}
void subs_free(Cue *c, int n) { assert(!c && !n); }
void video_select_text(int idx) {
  assert(idx == -1);
  captionClears++;
}
void mkv_select(MkvSession *s, int n) { assert(0); }
void subsync_drop(SubSync *j) { assert(0); }
void seek_preview_clear(void) { previewClears++; }
double video_time(void) { return playback; }
double video_duration(void) { return 600; }
void video_seek(double t) {
  seek_sent = t;
  seeks++;
}
double app_now(void) { return playback; }
const char *store_get(const char *key, const char *fallback) {
  (void)key;
  return fallback;
}
const char *T1(const char *en, const char *k, const char *v) {
  (void)en;
  (void)k;
  return v;
}

static void seek_feedback(void) {
  P.seekT = -1;
  playback = 120;
  seek_by(1);
  playback += 0.35;
  seek_by(1);
  playback += 0.35;
  seek_by(1);
  assert(!strcmp(P.seekTxt, "+30") && P.seekT == 150 && !seeks);
  seek_by(-1);
  assert(!strcmp(P.seekTxt, "+20"));
  commit_seek();
  commit_seek();
  assert(seeks == 1 && seek_sent == 140);
  assert(previewClears == 1);
  assert(seekNotices == 1 && noticeFrom == playback && noticeTo == 140 && !captionClears);
  playback = 597;
  seek_by(1);
  assert(!strcmp(P.seekTxt, "+2") && P.seekT == 599);
  cancel_seek();
  assert(previewClears == 2);
  playback = 7;
  seek_by(-1);
  assert(!strcmp(P.seekTxt, "-7") && P.seekT == 0);
  /* A replay can borrow a track, but an ordinary seek must give it back immediately. */
  P.replayUntil = 7;
  P.replayMode = SUB_SEARCH;
  P.subMode = SUB_MANUAL;
  strcpy(P.curSub, "emb:0");
  commit_seek_kind(1);
  assert(!captionClears && P.replayUntil == 7 && !strcmp(P.curSub, "emb:0"));
  P.seekT = 150;
  commit_seek();
  assert(captionClears == 1 && !P.replayUntil && P.subMode == SUB_SEARCH && !strcmp(P.curSub, "off"));
  assert(seekNotices == 3 && noticeTo == 150);
  memset(&P, 0, sizeof P);
}

time_t player_test_time(time_t *out) {
  time_t now = 1714564800; /* 2024-05-01 at noon UTC */
  if (out)
    *out = now;
  return now;
}

static void next_episode_release(void) {
  static const struct {
    const char *details;
    int available;
  } cases[] = {
    { "\"released\":\"2024-05-01T20:00:00Z\"", 0 },
    { "\"released\":\"2024-05-01T08:00:00-05:00\"", 0 },
    { "\"released\":\"2024-04-30\",\"firstAired\":\"2024-05-02\"", 0 },
    { "\"name\":\"TBA\"", 0 },
    { "\"released\":\"2024-05-01T13:00:00+01:00\"", 1 },
    { "\"released\":\"2024-04-30\"", 1 },
    { "\"name\":\"No air date supplied\"", 1 }
  };
  strcpy(P.type, "series");
  strcpy(P.id, "tt123");
  strcpy(P.vid, "tt123:1:1");
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
    char meta[400];
    snprintf(meta, sizeof meta,
             "{\"name\":\"Show\",\"videos\":[{\"id\":\"tt123:1:1\",\"season\":1,\"episode\":1},"
             "{\"id\":\"tt123:1:2\",\"season\":1,\"episode\":2,%s}]}", cases[i].details);
    P.meta = cJSON_Parse(meta);
    assert(P.meta);
    P.next.has = 0;
    fill_from_meta();
    assert(P.next.has == cases[i].available);
    if (P.next.has)
      assert(!strcmp(P.next.vid, "tt123:1:2"));
    cJSON_Delete(P.meta);
  }
  memset(&P, 0, sizeof P);
}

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

static void source_labels(void) {
  strcpy(P.st.name, "4K AVC");
  strcpy(P.st.videoTrack, "𝟏𝟎𝟖𝟎𝐩 Ｈ．２６５");
  read_source_format();
  assert(!strcmp(P.res, "1080p") && !strcmp(P.sourceFormat.codec, "HEVC"));
  P.st.videoTrack[0] = 0;
  read_source_format();
  assert(!strcmp(P.res, "4K") && !strcmp(P.sourceFormat.codec, "AVC"));
  P.st.name[0] = 0;
}

static void atmos_source_evidence(void) {
  MkvAudio tracks[] = { { .codec = "A_EAC3", .lang = "eng" }, { .codec = "A_EAC3", .lang = "spa" } };
  static const char *const names[] = { "DDP5.1 Atmos", "DD+ Atmos", "DDPA5.1", "EAC3 JOC", "DD+ ᴬᵀᴹᴼˢ" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    snprintf(P.st.filename, sizeof P.st.filename, "Release.%s.mkv", names[i]);
    read_source_format();
    assert(audio_file_atmos(tracks, 1, 0) == VID_ATMOS_LABEL);
    assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_UNPROVEN);
    assert(audio_file_atmos(tracks, 2, 1) == VID_ATMOS_UNPROVEN);
  }
  strcpy(P.st.title, "[English: DD+ Atmos] / [Spanish: DD+]");
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_LABEL);
  assert(audio_file_atmos(tracks, 2, 1) == VID_ATMOS_UNPROVEN);
  strcpy(P.st.title, "ᴇɴɢʟɪꜱʜ： ＤＤＰ ᴀᴛᴍᴏꜱ\nSpanish: DD+");
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_LABEL);
  assert(audio_file_atmos(tracks, 2, 1) == VID_ATMOS_UNPROVEN);
  strcpy(P.st.title, "English: DD+ Atmos and Ｓｐａｎｉｓｈ");
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_UNPROVEN);
  P.st.title[0] = 0;
  strcpy(P.st.labelTitle, "[English: DD+ Atmos]");
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_LABEL);
  strcpy(tracks[1].lang, "en");
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_UNPROVEN);
  tracks[1].lang[0] = 0;
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_UNPROVEN);
  P.st.labelTitle[0] = 0;
  strcpy(tracks[0].name, "English ＪＯＣ");
  assert(audio_file_atmos(tracks, 2, 0) == VID_ATMOS_NAME);
  tracks[0].name[0] = 0;
  P.st.title[0] = 0;
  strcpy(P.st.filename, "Release.TrueHD Atmos / DD+ 5.1.mkv");
  read_source_format();
  assert(audio_file_atmos(tracks, 1, 0) == VID_ATMOS_UNPROVEN);
  strcpy(P.st.filename, "Release.TrueHD Atmos / DD+ JOC 5.1.mkv");
  read_source_format();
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
  read_source_format();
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
  seek_feedback();
  next_episode_release();
  source_labels();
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
  read_source_format();
  assert(audio_file_default(&labeled) == 1);
  strcpy(labeled.file[1].name, "Commentary");
  assert(audio_file_default(&labeled) == 0);
  strcpy(labeled.file[1].name, "Ｃｏｍｍｅｎｔａｒｙ ᴀᴛᴍᴏꜱ");
  assert(audio_file_default(&labeled) == 0);
  assert(audio_commentary(labeled.file[1].name));
  assert(!aud_main_name("English (ＡＤ)"));
  labeled.file[1].name[0] = 0;
  strcpy(labeled.file[1].lang, "spa");
  assert(audio_file_default(&labeled) == 0);
  strcpy(labeled.file[1].lang, "eng");
  labeled.file[1].channels = 2;
  assert(audio_file_default(&labeled) == 0);
  labeled.file[1].channels = 6;
  P.st.filename[0] = 0;
  read_source_format();
  labeled.map[1] = 0;
  labeled.native[0].atmos = 1;
  assert(audio_file_default(&labeled) == 1);
  passthrough = SOUND_PASS_TRUEHD;
  assert(audio_file_default(&a) == 0);
  fallback_tracks();
  puts("player audio selection passed");
  return 0;
}
