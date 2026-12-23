#define SB_STARFISH 1
/* Exercise the player's source, track and episode choices with the TV's audio capabilities. */
#include "../../src/screens/player.c"
#include <assert.h>

static double playback, seek_sent;
static int seeks;
static int previewClears, captionClears, seekNotices;
static double noticeFrom, noticeTo;
static VidState state;
static int party, busy, accepted, restarts, noPicture;
static double restartAt;
static VidTrack active;
static int haveActive;
static const AudioTracks *inventory;
static TvCaps tvCaps = { .dv = 1, .hdr = 1 };
static SoundPath output;
static VidDolbyReport screen;
static int fileProfile = 8, compat = 1, hasIndex = 1, layer;
static int probeStarts, probeStops, probeFlags, probeStatus, selectedTrack;
static HlsConvInfo probeInfo;
static const char *testRoute, *testSound;
static int mp4Lesson = -1, tsLesson = -1, atmosLesson = -1;
static int disableAudio, dubFirst;
static unsigned langVersion;
static int pendingLang, refusedAudio;
int audiolang_pending(const char *type, const char *id) { return pendingLang; }
unsigned audiolang_version(void) { return langVersion; }
static unsigned generation = 9;
static cJSON *orders;
unsigned store_scope_serial(void) { return 1; }
unsigned store_stream_scope(void) { return 1; }
cJSON *store_branch(const char *key, int array) { assert(0); return NULL; }
cJSON *store_node(const char *key) { return !strcmp(key, "episodeOrders") ? orders : NULL; }
static unsigned revision;
static cJSON *dvd;
int tmdb_episode_group_id(const char *id) { return !strcmp(id, "dvd"); }
int tmdb_episode_group(const char *id, const char *group, const cJSON **groups) {
  assert(!strcmp(id, "tt123") && !strcmp(group, "dvd"));
  *groups = dvd;
  return dvd ? TMDB_READY : revision ? TMDB_NONE : TMDB_PENDING;
}
unsigned tmdb_episode_orders_revision(void) { return revision; }
const SoundPath *best_sound_path(void) { return &output; }
const TvCaps *best_caps(void) { return &tvCaps; }
void video_dolby_report(VidDolbyReport *out) { *out = screen; }
void video_play(void) { assert(0); }
static int rejectSwitch;
int video_select_audio(int idx) {
  if (rejectSwitch)
    return 0;
  selectedTrack = idx;
  return 1;
}
void seriesprefs_audio(SeriesPrefs *p, const char *lang, int role) {
  subs_lang_canon(lang, p->audio, sizeof p->audio);
  p->role = role;
}
const char *plat_device_name(void) { return "fixture"; }
int mkv_listed(MkvSession *s) { return inventory != NULL; }
int mkv_video_codec(MkvSession *s, char *out, int cap) {
  snprintf(out, cap, "V_MPEGH/ISO/HEVC");
  return 1;
}
void video_audio_atmos_hint(int idx, int eac3, int evidence) {}
int mkv_dovi(MkvSession *s, int *el) {
  if (el)
    *el = layer;
  return fileProfile;
}
int mkv_dovi_compat(MkvSession *s) { return compat; }
int mkv_has_index(MkvSession *s) { return hasIndex; }
int hls_conv_available(void) { return 1; }
void hls_conv_start(const char *url, int ord, int flags) {
  assert(ord == 0 && !strcmp(url, P.url) && !P.dts.conv && P.live);
  probeStarts++;
  probeFlags = flags;
}
int hls_conv_poll(char *url, size_t cap, char *why, size_t whyCap, HlsConvInfo *info) {
  *info = probeInfo;
  return probeStatus;
}
void hls_conv_stop(void) { probeStops++; }
const char *T(const char *en) { return en; }
int partyapp_active(void) { return party; }
VidState video_state(void) { return state; }
int video_live(void) { return !noPicture; }
unsigned video_load_generation(void) { return generation; }
double video_buffered_end(void) { return 0; }
int video_has_media(void) { return 1; }
int video_settling(void) { return busy; }
int video_pause_intent(void) { return state == VID_PAUSED; }
int video_restart_here(double at) {
  restarts++;
  restartAt = at;
  return accepted;
}
int video_audio_report(VidTrack *out) {
  *out = haveActive ? active : (VidTrack){ 0 };
  return haveActive;
}
void mkv_select_pair(MkvSession *s, int n, int second) {}
int mkv_audio_tracks(MkvSession *s, MkvAudio *out, int max) {
  (void)s;
  if (!inventory)
    return 0;
  assert(max >= inventory->nFile);
  memcpy(out, inventory->file, inventory->nFile * sizeof *out);
  return inventory->nFile;
}
int video_audio_tracks(VidTrack *out, int max) {
  if (inventory) {
    assert(max >= inventory->nNative);
    memcpy(out, inventory->native, inventory->nNative * sizeof *out);
    return inventory->nNative;
  }
  assert(max);
  *out = (VidTrack){ .idx = 4, .codec = "EAC3", .channels = 6, .immersive = "ATMOS", .atmos = 1 };
  return 1;
}
int video_hdr(char *out, int cap) {
  snprintf(out, cap, "Dolby Vision");
  return 1;
}
void partyapp_user_seek(double from, double to) {
  noticeFrom = from;
  noticeTo = to;
  seekNotices++;
}
void subs_free(Cue *c, int n) { assert(!c && !n); }
void pgssubs_clear(void) {}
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
  if (dubFirst && !strcmp(key, "forceOrigAudio"))
    return "false";
  if (testRoute && !strcmp(key, "dvRoute"))
    return testRoute;
  if (testSound && !strcmp(key, "dvAtmosPreference"))
    return testSound;
  if (disableAudio && !strcmp(key, "enableDefaultAudioTrack"))
    return "false";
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
  /* Air order is 1, 3, 2. The final episode must not loop back to 3. */
  orders = cJSON_Parse("{\"tt123\":\"air\"}");
  P.meta = cJSON_Parse("{\"videos\":["
                       "{\"id\":\"tt123:1:1\",\"season\":1,\"episode\":1,\"released\":\"2000-01-01\"},"
                       "{\"id\":\"tt123:1:2\",\"season\":1,\"episode\":2,\"released\":\"2000-01-03\"},"
                       "{\"id\":\"tt123:1:3\",\"season\":1,\"episode\":3,\"released\":\"2000-01-02\"}]}");
  assert(orders && P.meta);
  fill_from_meta();
  assert(!strcmp(P.name, "Show") && P.next.has && !strcmp(P.next.vid, "tt123:1:3"));
  strcpy(P.vid, "tt123:1:2");
  fill_from_meta();
  assert(!P.next.has && !*P.next.vid);
  cJSON_Delete(orders);
  orders = cJSON_Parse("{\"tt123\":\"gdvd\"}");
  strcpy(P.vid, "tt123:1:1");
  fill_from_meta();
  assert(P.trackOrderUpdates && P.orderPending && !P.next.has && !*P.next.vid);
  assert(schedule_end_next(1));
  assert(!end_next_ready(1.5) && !end_next_ready(5.5) && !P.next.has);
  assert(end_next_ready(5.7) && P.next.has && !strcmp(P.next.vid, "tt123:1:2"));
  fill_from_meta();
  assert(P.orderPending && !end_next_ready(2));
  dvd = cJSON_Parse("[{\"order\":0,\"episodes\":[{\"season_number\":1,\"episode_number\":1,\"order\":0},"
                    "{\"season_number\":1,\"episode_number\":3,\"order\":1}]}]");
  revision++;
  assert(dvd && P.orderRev != tmdb_episode_orders_revision());
  fill_from_meta();
  assert(end_next_ready(2) && P.next.has && !strcmp(P.next.vid, "tt123:1:3") && P.orderRev == revision);
  strcpy(P.vid, "tt123:1:3");
  fill_from_meta();
  assert(end_next_ready(2) && !P.orderPending && !P.next.has && !*P.next.vid);
  assert(!schedule_end_next(2));
  cJSON_Delete(dvd);
  dvd = NULL;
  revision++;
  strcpy(P.vid, "tt123:1:1");
  fill_from_meta();
  assert(P.next.has && !strcmp(P.next.vid, "tt123:1:2"));
  cJSON_Delete(orders);
  orders = NULL;
  cJSON_Delete(P.meta);
  memset(&P, 0, sizeof P);
}

static unsigned passthrough;
unsigned best_audio_passthrough(void) {
  return passthrough;
}
int best_learned(const char *what) {
  if (!strcmp(what, "dv81Fmp4Atmos"))
    return atmosLesson;
  if (!strcmp(what, "dv81Hls"))
    return tsLesson;
  if (!strcmp(what, "dv81Fmp4"))
    return mp4Lesson;
  return -1;
}
void audiolang_for(const char *type, const char *id, char pri[4], char fb[4]) {
  (void)type;
  (void)id;
  strcpy(pri, langVersion ? "jpn" : "eng");
  strcpy(fb, langVersion ? "eng" : "");
}
int video_audio_current(void) { return -1; }
int video_audio_unsupported(void) {
  return refusedAudio;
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

const char *video_error(void) { return "-1"; }
int form_touch(void) { return 0; }

static void conversion_recovery(void) {
  memset(&P, 0, sizeof P);
  strcpy(P.url, "https://fixture.invalid/video");
  read_source_format();
  P.sizeTok = P.viaApp = 1;
  P.httpSt = 302;
  assert(!strcmp(fail_reason(), "The connection to the stream dropped"));
  P.httpSt = 206;
  assert(!strcmp(fail_reason(), "Playback error"));
  P.httpSt = 403;
  assert(!strcmp(fail_reason(), "The stream’s server refused it: check your debrid account"));
  memset(&P, 0, sizeof P);
  HlsConvStats outage = { .inputHttp = 302, .inputError = NR_NET };
  assert(conversion_input_exhausted(outage));
  outage.inputError = NR_TIMEOUT;
  assert(conversion_input_exhausted(outage));
  outage.inputError = NR_OK;
  assert(!conversion_input_exhausted(outage));
  outage.inputError = NR_NET;
  outage.inputHttp = 206;
  assert(!conversion_input_exhausted(outage));
  P.dts.inputRetried = 1;
  assert(conversion_input_exhausted(outage));
  P.dts.inputRetried = 0;
  assert(keep_dv81(DV_AUTO, 8, 1, 0, 1));
  assert(!keep_dv81(DV_AUTO, 8, 1, 0, 0));
  assert(!keep_dv81(DV_AUTO, 8, 4, 0, 1));
  assert(!keep_dv81(DV_AUTO, 8, 1, 1, 1));
  assert(!keep_dv81(DV_DIRECT, 8, 1, 0, 1));
  P.dts.baseOnly = 1;
  assert(!keep_dv81(DV_AUTO, 8, 1, 0, 1));
  assert(!retry_input(8191.2, NR_NET));
  P.dts.played = 1;
  state = VID_ERROR;
  assert(!retry_input(-1, NR_NET) && retry_input(8191.2, NR_NET));
  assert(!retry_input(8191.2, NR_CHANGED));
  state = VID_PAUSED;
  assert(!retry_input(8191.2, NR_TIMEOUT));
  state = VID_ERROR;
  party = 1;
  assert(!retry_input(8191.2, NR_NET));
  party = 0;
  P.dts.inputRetried = 1;
  assert(!retry_input(8191.2, NR_NET));
  memset(&P, 0, sizeof P);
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

static void current_audio(void) {
  memset(&P, 0, sizeof P);
  P.curAud = 4;
  P.liveT0 = 1;
  playback = 10;
  AudioTracks a = { .nNative = 1, .nFile = 1, .map = { 0 },
                    .file = { { .codec = "A_EAC3", .lang = "eng", .name = "Atmos", .channels = 6 } } };
  video_audio_tracks(a.native, 1);
  char label[200], detail[120];
  active = (VidTrack){ .idx = 4, .codec = "EAC3", .channels = 6, .immersive = "ATMOS", .atmos = 1 };
  haveActive = 1;
  health_update();
  assert(strstr(P.health, "TV reports Atmos") && strstr(P.healthFormat, "DD+ Atmos"));
  a.report = audio_current_report();
  audio_row(&a, 0, label, sizeof label, detail, sizeof detail);
  assert(strstr(detail, "DD+ Atmos") && !strchr(detail, '?'));
  P.dts.immersiveAt = 1;
  P.nchip = 2;
  audio_clear_status();
  haveActive = 0;
  assert(!P.nchip && !P.health[0] && !P.healthFormat[0] && !P.dts.immersiveAt);
  health_update(); /* same frame, stale sourceInfo still advertises Atmos */
  assert(strstr(P.health, "Atmos not confirmed") && !strstr(P.healthFormat, "Atmos"));
  a.report = audio_current_report();
  audio_row(&a, 0, label, sizeof label, detail, sizeof detail);
  assert(strstr(detail, "Atmos ?"));
  haveActive = 1;
  active.idx = 5;
  a.report = audio_current_report();
  assert(!audio_playing_report().immersive[0]);
  audio_row(&a, 0, label, sizeof label, detail, sizeof detail);
  assert(strstr(detail, "Atmos ?")); /* another track's current report */
  active.idx = 4;
  strcpy(active.codec, "AC3");
  assert(!audio_current_report().immersive[0]);
  strcpy(active.codec, "EAC3");
  strcpy(active.immersive, "none");
  playback++;
  health_update();
  assert(strstr(P.health, "TV reports no Atmos"));
  passthrough = 0;
  strcpy(a.file[0].codec, "A_TRUEHD");
  a.report = audio_current_report();
  audio_row(&a, 0, label, sizeof label, detail, sizeof detail);
  assert(strstr(detail, "AC-3 conversion removes Atmos"));
  P.dts.conv = 2;
  P.dts.outCh = 6;
  strcpy(active.immersive, "ATMOS"); /* a converter output cannot retain Atmos */
  playback++;
  health_update();
  assert(strstr(P.health, "converted") && strstr(P.health, "No Atmos"));
  P.live = 1;
  FmtFactsInput in = { 0 };
  player_source_playback(&in);
  assert(in.observed && in.immersive == 0 && !strcmp(in.convertedAudio, "AC3 5.1"));
  assert(in.playedRange && !strcmp(in.playedRange, "Dolby Vision"));
  P.live = 0;
  assert(strstr(P.healthFormat, "DD 5.1") && strstr(P.healthFormat, "No Atmos"));
  assert(!audio_playing_report().immersive[0]);
  a.report = audio_current_report();
  audio_row(&a, 0, label, sizeof label, detail, sizeof detail);
  assert(strstr(detail, "5.1 (converted)") && strstr(detail, "No Atmos"));
  assert(!strcmp(audio_immersive_label("ATMOS\nprivate"), "unreported"));
  assert(!strcmp(audio_codec_label("private"), "other"));
  assert(!strcmp(dv_release("LG webOS 11.2\nprivate"), "unreported"));
  haveActive = 0;
  memset(&P, 0, sizeof P);
}

static void restart_playback(void) {
  memset(&P, 0, sizeof P);
  P.open = P.started = P.live = P.didResume = 1;
  P.seekT = -1;
  P.curAud = 4;
  P.audioFilePick = 6;
  P.subMode = SUB_MANUAL;
  strcpy(P.curSub, "emb:2");
  P.subDelay = -0.75;
  playback = 123.25;
  state = VID_PAUSED;
  assert(audio_restart_available());
  party = 1;
  assert(!audio_restart_here() && !restarts);
  party = 0;
  busy = 1;
  assert(!audio_restart_here() && !restarts);
  busy = 0;
  P.loadAt = 110;
  assert(!audio_restart_here() && !restarts);
  P.loadAt = 0;
  P.dts.nativeOrd = 1;
  assert(!audio_restart_here() && !restarts);
  P.dts.nativeOrd = 0;
  assert(!audio_restart_here() && restarts == 1 && P.live && !P.loadAt && !P.audioRestarts);
  accepted = 1;
  assert(audio_restart_here() && restartAt == playback && restarts == 2 && P.audioRestarts == 1);
  assert(!P.live && P.didResume && resume_pending() && P.loadAt == playback && P.lastPos == playback);
  assert(!audio_restart_here() && restarts == 2);
  assert(P.curAud == 4 && P.audioFilePick == 6 && video_pause_intent() && loading_play_key(K_PLAY));
  assert(P.subMode == SUB_MANUAL && !strcmp(P.curSub, "emb:2") && P.subDelay == -0.75);
  noPicture = 1;
  assert(!native_restart_timed_out(VID_PAUSED));
  playback += 120;
  assert(!native_restart_timed_out(VID_PAUSED));
  state = VID_PLAYING;
  assert(!native_restart_timed_out(VID_LOADING));
  playback += LW_STALL_S;
  assert(native_restart_timed_out(VID_LOADING));
  noPicture = 0;
  assert(!native_restart_timed_out(VID_PLAYING) && !P.reopeningNative);
  P.pictured = P.live = 1;
  P.liveT0 = P.steadyAt = 1;
  P.loadAtTries = 2;
  noPicture = 1;
  native_after_starfish(95.5);
  assert(P.pictured && !P.live && !P.liveT0 && !P.steadyAt && P.didResume);
  assert(P.loadAt == 95.5 && !P.loadAtTries && resume_pending());
  assert(!native_restart_timed_out(VID_LOADING));
  playback += LW_STALL_S;
  assert(native_restart_timed_out(VID_LOADING));
  noPicture = 0;
  assert(!native_restart_timed_out(VID_PLAYING) && !P.reopeningNative);
  P.live = 1;
  P.loadAt = 0;
  P.dts.conv = 2;
  P.dts.convOrd = 5;
  strcpy(P.curSub, "ext:fixture");
  playback = 288.75;
  assert(audio_restart_here() && restartAt == playback && !video_pause_intent());
  assert(P.dts.conv == 2 && P.dts.convOrd == 5 && P.dts.convAt == playback && !strcmp(P.curSub, "ext:fixture"));
  memset(&P, 0, sizeof P);
}

static void reordered_tracks(void) {
  memset(&P, 0, sizeof P);
  AudioTracks a, tracks = {
    .nFile = 2, .nNative = 2,
    .file = { { .codec = "A_EAC3", .lang = "eng", .channels = 6, .def = 1 },
              { .codec = "A_AC3", .lang = "fra", .channels = 6 } },
    .native = { { .idx = 7, .codec = "AC-3", .lang = "fr", .channels = 6 },
                { .idx = 9, .codec = "DD+", .lang = "en", .channels = 6, .atmos = 1 } }
  };
  inventory = &tracks;
  audio_read(&a);
  int chosen = audio_file_default(&a);
  assert(chosen == 0 && a.map[chosen] == 1 && a.native[a.map[chosen]].idx == 9);
  assert(a.map[1] == 0 && !audio_order_key(&a, 1, NULL, 0).atmos);
  P.autoAudDone = 1;
  P.curAud = 7;
  assert(audio_file_current(&a) == 1);
  /* The TV can hide TrueHD as well as changing the order of the other tracks. */
  tracks.file[2] = (MkvAudio){ .codec = "A_TRUEHD", .lang = "eng", .channels = 8 };
  tracks.nFile = 3;
  audio_read(&a);
  assert(a.map[0] == 1 && a.map[1] == 0 && a.map[2] == -1);
  tracks.file[2] = tracks.file[0];
  audio_read(&a);
  assert(a.map[0] == -1 && a.map[1] == 0 && a.map[2] == -1);
  tracks.nFile = 2;
  strcpy(tracks.file[1].codec, "A_EAC3");
  strcpy(tracks.native[0].codec, "E-AC-3");
  audio_read(&a);
  assert(a.map[0] == 1 && a.map[1] == 0);
  tracks.native[0] = tracks.native[1] = (VidTrack){ 0 };
  audio_read(&a);
  assert(a.map[0] == 0 && a.map[1] == 1); /* sparse reports alone don't imply reordering */
  inventory = NULL;
  memset(&P, 0, sizeof P);
}
static void multilingual_tracks(void) {
  /* The original DD+ mix may be reported with a different channel count
     while the dub and original are listed in reverse order. */
  memset(&P, 0, sizeof P);
  AudioTracks a, tracks = {
    .nFile = 2, .nNative = 2,
    .file = { { .codec = "A_EAC3", .lang = "eng", .channels = 6, .def = 1 },
              { .codec = "A_EAC3", .lang = "jpn", .channels = 6 } },
    .native = { { .idx = 0, .codec = "E-AC-3", .lang = "ja-JP", .channels = 8, .atmos = 1 },
                { .idx = 1, .codec = "DD+", .lang = "en", .channels = 6 } }
  };
  inventory = &tracks;
  audio_read(&a);
  assert(a.map[0] == 1 && a.map[1] == 0);
  assert(audio_order_key(&a, 1, NULL, 0).atmos && !audio_order_key(&a, 0, NULL, 0).atmos);
  strcpy(a.file[1].lang, "und");
  char label[128], detail[128];
  const char *want[] = { "jpn" };
  audio_row(&a, 1, label, sizeof label, detail, sizeof detail);
  assert(!strcmp(label, "Japanese") && audio_order_key(&a, 1, want, 1).language > 0);
  strcpy(a.file[1].lang, "jpn");
  assert(audio_file_default(&a) == 0);
  a.file[1].original = 1;
  assert(audio_file_default(&a) == 1);
  dubFirst = 1;
  assert(audio_file_default(&a) == 0);
  dubFirst = a.file[1].original = 0;
  langVersion++;
  assert(audio_file_default(&a) == 1); /* Original language resolved before selection. */
  strcpy(P.seriesPrefs.audio, "eng");
  assert(audio_file_default(&a) == 0); /* A manual choice for this series takes precedence. */
  P.seriesPrefs.audio[0] = 0;
  P.curAud = 1;
  assert(audio_selected_id(&a) == FILE_AUDIO_ID); /* The target isn't the playing track yet. */
  P.openedAt = playback;
  pendingLang = 1;
  assert(audio_wait_original());
  P.openedAt -= 2;
  assert(!audio_wait_original());
  P.openedAt = playback;
  selectedTrack = -1;
  manual_audio(&a.file[1], &a.native[a.map[1]], 1);
  assert(!audio_wait_original());
  pendingLang = 0;
  assert(P.audioManual && P.autoAudDone && selectedTrack == 0 && audio_selected_id(&a) == FILE_AUDIO_ID + 1);
  assert(!strcmp(P.seriesPrefs.audio, "jpn"));
  rejectSwitch = 1;
  assert(!manual_audio(&a.file[0], &a.native[a.map[0]], 0));
  assert(!strcmp(P.seriesPrefs.audio, "jpn") && P.curAud == 0 && selectedTrack == 0);
  rejectSwitch = 0;
  manual_audio(&a.file[0], &a.native[a.map[0]], 0);
  assert(selectedTrack == 1 && audio_selected_id(&a) == FILE_AUDIO_ID && !audio_late_atmos(&a));
  assert(!strcmp(P.seriesPrefs.audio, "eng"));
  manual_audio(&a.file[1], &a.native[a.map[1]], 1);
  assert(selectedTrack == 0 && audio_selected_id(&a) == FILE_AUDIO_ID + 1);
  langVersion = 0;
  strcpy(tracks.native[0].lang, "und");
  audio_read(&a);
  assert(a.map[0] == 1 && a.map[1] == 0); /* Only one codec-compatible track left, mixed to 8 channels. */
  tracks.native[0].channels = 6;
  audio_read(&a);
  assert(a.map[0] == 1 && a.map[1] == 0);
  tracks.file[2] = (MkvAudio){ .lang = "jpn", .codec = "A_TRUEHD", .channels = 8 };
  tracks.nFile = 3;
  audio_read(&a);
  assert(a.map[0] == 1 && a.map[1] == 0 && a.map[2] == -1);
  strcpy(tracks.native[0].lang, "ko");
  audio_read(&a);
  assert(a.map[0] == 1 && a.map[1] == -1 && a.map[2] == -1);
  manual_audio(NULL, &a.native[0], -1);
  assert(selectedTrack == 0 && !strcmp(P.seriesPrefs.audio, "kor"));
  P.live = P.didResume = 1;
  P.seekT = -1;
  strcpy(P.url, "https://host/film.mkv");
  assert(audio_copy_route(&a.file[1]) == 8);
  assert(audio_copy_route(&a.file[2]) < 0);
  party = 1;
  assert(audio_copy_route(&a.file[1]) < 0);
  party = 0;
  fileProfile = 0;
  assert(audio_copy_route(&a.file[1]) == 0);
  strcpy(P.seriesPrefs.audio, "jpn");
  assert(series_audio_pick(&a) == 1);
  strcpy(P.seriesPrefs.audio, "eng");
  P.dts.ordinalCopy = P.dts.saveAudio = 1;
  P.dts.convOrd = 1;
  state = VID_PLAYING;
  refusedAudio = 1;
  audio_picture_started();
  assert(!P.dts.played && !strcmp(P.seriesPrefs.audio, "eng"));
  refusedAudio = 0;
  audio_picture_started();
  assert(P.dts.played && !strcmp(P.seriesPrefs.audio, "jpn"));
  fileProfile = 8;
  inventory = NULL;
  memset(&P, 0, sizeof P);
}
static void early_atmos(void) {
  memset(&P, 0, sizeof P);
  state = VID_PLAYING;
  playback = 104;
  P.liveT0 = 100;
  P.live = P.didResume = P.autoAudDone = 1;
  P.seekT = -1;
  P.curAud = 7;
  P.audioFilePick = 1;
  AudioTracks a = {
    .nFile = 2, .nNative = 2, .map = {1, 0},
    .file = { { .codec = "A_AC3", .lang = "eng", .channels = 6, .def = 1 },
              { .codec = "A_EAC3", .lang = "eng", .channels = 6 } },
    .native = { { .idx = 9, .codec = "EAC3", .lang = "en", .channels = 6 },
                { .idx = 7, .codec = "AC3", .lang = "en", .channels = 6 } }
  };
  inventory = &a;
  assert(!audio_late_atmos(&a));
  a.native[0].atmos = 1;
  assert(audio_file_default(&a) == 1);
  P.audioManual = 1;
  assert(!audio_late_atmos(&a));
  P.audioManual = 0;
  disableAudio = 1;
  assert(!audio_late_atmos(&a));
  disableAudio = 0;
  strcpy(a.file[1].lang, "fra");
  assert(!audio_late_atmos(&a));
  strcpy(a.file[1].lang, "eng");
  strcpy(a.file[1].name, "Director commentary");
  assert(!audio_late_atmos(&a));
  a.file[1].name[0] = 0;
  strcpy(a.file[1].codec, "A_TRUEHD");
  assert(!audio_late_atmos(&a));
  strcpy(a.file[1].codec, "A_EAC3");
  playback = 111;
  assert(!audio_late_atmos(&a));
  playback = 105;
  assert(audio_late_atmos(&a) && selectedTrack == 9 && P.curAud == 9 && P.audioFilePick == 2);
  P.curAud = 7;
  P.audioFilePick = 1;
  assert(!audio_late_atmos(&a)); /* never bounce between tracks */
  P.atmosSwitched = 0;
  P.audioFilePick = 0;
  a.nFile = 0;
  assert(audio_late_atmos(&a) && selectedTrack == 9 && !P.audioFilePick);
  inventory = NULL;
  memset(&P, 0, sizeof P);
}
static void dual_range(void) {
  memset(&P, 0, sizeof P);
  strcpy(P.url, "https://fixture.invalid/movie.mkv");
  P.live = P.didResume = P.autoAudDone = 1;
  P.liveT0 = 100;
  P.seekT = -1;
  P.curAud = 3;
  P.audioFilePick = 1;
  state = VID_PLAYING;
  playback = 104;
  screen.firstDolbyAt = -1;
  AudioTracks a = {
    .nFile = 1, .nNative = 1,
    .file = { { .codec = "A_EAC3", .lang = "eng", .channels = 6 } },
    .native = { { .idx = 3, .codec = "DD+", .lang = "en", .channels = 6 } }
  };
  inventory = &a;
  const char *exclude[] = {"", "DolbyVision", "DV", "HLG", "none", "unknown", "SDR"};
  for (unsigned i = 0; i < sizeof exclude / sizeof exclude[0]; i++) {
    strcpy(screen.hdr, exclude[i]);
    assert(!dv81_ready() && !probeStarts);
  }
  strcpy(screen.hdr, "HDR10");
  assert(dv81_route() == DV_FMP4);
  best_set_dv_prefer(1);
  assert(!dv81_route());
  best_set_dv_prefer(0);
  fileProfile = 0;
  assert(!dv81_route());
  fileProfile = 8;
  compat = 4;
  assert(!dv81_route());
  compat = 1;
  layer = 1;
  assert(!dv81_route());
  layer = 0;
  testSound = "atmos";
  assert(!dv81_ready() && !probeStarts);
  testSound = NULL;
  atmosLesson = 0;
  a.native[0].atmos = 1;
  assert(!dv81_ready() && !probeStarts);
  atmosLesson = -1;
  hasIndex = 0;
  assert(!dv81_route());
  hasIndex = 1;
  tvCaps.dv = 0;
  assert(!dv81_route());
  tvCaps.dv = 1;
  testRoute = "direct";
  assert(!dv81_route());
  testRoute = NULL;
  screen.firstDolbyAt = 0.5;
  assert(!dv81_route());
  screen.firstDolbyAt = -1;
  party = 1;
  assert(!dv81_route());
  party = 0;
  state = VID_PAUSED;
  assert(!dv81_route());
  state = VID_PLAYING;
  P.loadAt = 1;
  assert(!dv81_route());
  P.loadAt = 0;
  tsLesson = 1;
  assert(dv81_route() == DV_TS);
  mp4Lesson = tsLesson = 0;
  assert(!dv81_route());
  mp4Lesson = tsLesson = -1;
  assert(!dv81_ready() && probeStarts == 1 && P.probe81);
  assert(probeFlags == (HC_COPYAUDIO | HC_FMP4 | HC_KEEP_DV81));
  strcpy(screen.hdr, "DolbyVision");
  assert(!dv81_ready() && probeStops == 1 && !P.probe81);
  strcpy(screen.hdr, "HDR10");
  assert(!dv81_ready() && probeStarts == 1);
  P.dts.dvTried = 0;
  assert(!dv81_ready() && probeStarts == 2);
  generation++;
  assert(!dv81_ready() && probeStops == 2);
  P.dts.dvTried = 0;
  assert(!dv81_ready() && probeStarts == 3);
  P.seekT = 177;
  assert(!dv81_ready() && probeStops == 3);
  P.seekT = -1;
  P.dts.dvTried = 0;
  assert(!dv81_ready() && probeStarts == 4);
  probeInfo = (HlsConvInfo){ .indexed = 1, .dvIn = 8, .copiedAudio = 1, .dur = 600 };
  probeStatus = 1;
  assert(!dv81_ready() && probeStops == 4 && P.live && !P.dts.conv);
  P.dts.dvTried = 0;
  tsLesson = 1;
  assert(!dv81_ready() && probeStarts == 5 && probeFlags == (HC_COPYAUDIO | HC_KEEP_DV81));
  probeInfo.dvOut = 8;
  assert(dv81_ready() && P.probe81 == 1 && P.probeRoute == DV_TS && P.live);
  cancel_playback_probe();
  P.dts.dvTried = 0;
  assert(!dv81_ready() && P.probe81 == 1);
  playback += 6.1;
  assert(!dv81_ready() && !P.probe81 && probeStops == 6);
  tsLesson = -1;
  generation = 9;
  inventory = NULL;
  memset(&P, 0, sizeof P);
  char detail[120];
  converter_readout(&(HlsConvStats){0}, detail);
  assert(!detail[0]);
  converter_readout(&(HlsConvStats){ .netMbps = 31.2, .needMbps = 55, .aheadSec = 2.3 }, detail);
  assert(strstr(detail, "31.2 Mb/s") && strstr(detail, "~55.0 Mb/s") && strstr(detail, "2.3s ahead"));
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
  a.file[1].channels = 0;
  assert(audio_file_default(&a) == 1); /* a listed DD+ Atmos companion before channel count arrives */
  a.file[1].channels = 6;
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
static void remote_back(void) {
  memset(&P, 0, sizeof P);
  playback = 10;
  assert(!double_back(K_BACK, 1, 0));
  assert(!double_back(K_BACK, 0, 0));
  playback += .4;
  assert(double_back(K_BACK, 1, 0));
  assert(!double_back(K_BACK, 0, 0));
  assert(!double_back(K_BACK, 1, 0));
  assert(!double_back(K_BACK, 1, 1)); /* a hold is not another tap */
  assert(!double_back(K_BACK, 0, 0));
  assert(!double_back(K_BACK, 1, 0));
  assert(!double_back(K_BACK, 0, 0));
  playback += .8;
  assert(!double_back(K_BACK, 1, 0)); /* two slower presses step back normally */
  assert(!double_back(K_BACK, 0, 0));
  assert(!double_back(K_DOWN, 1, 0));
  assert(!double_back(K_BACK, 1, 0));
  assert(!double_back(K_BACK, 0, 0));
  P.ssOn = 1;
  assert(!double_back(K_BACK, 1, 0));
  P.ssOn = 0;
  assert(!double_back(K_BACK, 0, 0));
  assert(!double_back(K_BACK, 1, 0));
  P.locked = 1;
  assert(!double_back(K_BACK, 0, 0));
  assert(!double_back(K_BACK, 1, 0));
  memset(&P, 0, sizeof P);
  playback = 0;
}
static void paused_controls(void) {
  P.mode = P.osd = P.pausedShown = 1;
  P.hideAt = 5;
  P.seekT = -1;
  assert(controls_expired(5, 0) && !controls_expired(7.99, 1) && controls_expired(8, 1));
  P.scrub = 1;
  assert(!controls_expired(12, 1));
  P.scrub = 0;
  P.mode = 2;
  assert(!controls_expired(12, 1));
  P.mode = 1;
  P.menu = 1;
  assert(!controls_expired(12, 1));
  P.menu = 0;
  P.seekT = 3;
  assert(!controls_expired(12, 1));
  hide_osd();
  assert(!P.osd && P.pausedShown && !controls_expired(15, 1));
  memset(&P, 0, sizeof P);
}

int main(void) {
  memset(&P, 0, sizeof P);
  strcpy(P.url, "https://example.invalid/live/42");
  strcpy(P.type, "tv");
  assert(live_channel() && !file_source() && !P.isHls);
  strcpy(P.type, "movie");
  assert(file_source());
  P.isHls = 1;
  assert(!file_source());
  memset(&P, 0, sizeof P);
  paused_controls();
  remote_back();
  seek_feedback();
  next_episode_release();
  source_labels();
  skip_v4();
  atmos_source_evidence();
  conversion_recovery();
  dolby_tv_readings();
  current_audio();
  reordered_tracks();
  multilingual_tracks();
  early_atmos();
  dual_range();
  restart_playback();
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
  assert(!aud_atmos_named("DD+ 5.1 without Dolby Atmos"));
  assert(!aud_atmos_named("No Atmos"));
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
  assert(audio_file_default(&a) == 1); /* 7.1 on its own is not evidence of TrueHD Atmos */
  fallback_tracks();
  puts("player audio selection passed");
  return 0;
}
