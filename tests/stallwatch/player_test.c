#include "../../src/screens/player.c"
#include <assert.h>

static double clockSec, position, reported, sought;
static int seeks;
static int settling, pauseIntent, live, clockSeen, mode, indexKind;
static const char *route, *preference;
static TvCaps caps;
static MkvAudio file[4];
static int count;

double app_now(void) { return clockSec; }
double video_time(void) { return position; }
double video_duration(void) { return 3600; }
double video_reported_time(void) { return reported; }
int video_start_dropped(void) { return 0; }
void video_seek(double at) {
  sought = at;
  seeks++;
}
/* (a place past the file's end loads it again: no such place here) */
int hproxy_url(const char *url, const char *reqHdrs, const char *respHdrs, char *out, size_t cap) { return 0; }
void video_buffer_ahead(int secs) { assert(0); }
void video_load(const char *url) { assert(0); }
/* GCC keeps the rejected-load branch of the player's seek recovery. A stall
   must preserve the session and must never reach this teardown path. */
VidState video_state(void) { return VID_PLAYING; }
int video_error_code(void) { return 0; }
void video_unload(void) { assert(0); }
void p2p_player_closed(void) { assert(0); }
void hls_conv_stop(void) { assert(0); }
void mkv_close(MkvSession *s) { assert(0); }
void best_skip(const char *url) { assert(0); }
void best_unskip(const char *url) { assert(0); }
void sb_streams_warm_clear(void) { assert(0); }
void sb_forget_rejected_stream(const char *id, const char *vid, const char *url) { assert(0); }
int form_touch(void) { return 0; }
const char *T(const char *text) { return text; }
int video_settling(void) { return settling; }
int video_pause_intent(void) { return pauseIntent; }
int video_live(void) { return live; }
int video_clock_seen(void) { return clockSeen; }
int video_has_media(void) { return live; }
int mkv_index_kind(MkvSession *s) { return indexKind; }
int mkv_audio_tracks(MkvSession *s, MkvAudio *out, int max) {
  assert(max >= count);
  memcpy(out, file, count * sizeof *out);
  return count;
}
int video_audio_tracks(VidTrack *out, int max) {
  assert(0 && "converted audio is not a native track list");
  return 0;
}
int best_dts_mode(void) { return mode; }
const TvCaps *best_caps(void) { return &caps; }
unsigned best_audio_passthrough(void) { return caps.pass; }
int audiolang_pending(const char *type, const char *id) { return 0; }
unsigned audiolang_version(void) { return 1; }
void audiolang_for(const char *type, const char *id, char pri[4], char fb[4]) {
  strcpy(pri, "eng");
  fb[0] = 0;
}
const char *store_get(const char *key, const char *fallback) {
  if (!strcmp(key, "dvRoute"))
    return route;
  if (!strcmp(key, "dvAtmosPreference"))
    return preference;
  return fallback;
}

static void reset(void) {
  memset(&P, 0, sizeof P);
  P.live = P.didResume = live = clockSeen = 1;
  P.seekT = -1;
  P.dts.conv = 2;
  P.dts.indexed = 1;
  P.startAt = 40;
  position = 123.75;
  settling = pauseIntent = mode = 0;
  indexKind = MKV_IDX_DIRECT;
  route = preference = "auto";
  caps = (TvCaps){ 0 };
  count = 2;
  file[0] = (MkvAudio){ .codec = "A_DTS", .lang = "eng" };
  file[1] = (MkvAudio){ .codec = "A_AC3", .lang = "eng" };
}

/* Repeated three-second waits with three seconds of playback between them. */
static int stalls(void) {
  int track = -1;
  for (int i = 0; i < 90; ++i) {
    clockSec += 1;
    int t = dts_stall_tick(i % 6 < 3 ? VID_PLAYING : VID_BUFFERING);
    if (t >= 0) {
      assert(track < 0 && P.dts.fellBack && P.lastPos == position);
      track = t;
    }
  }
  return track;
}

int main(void) {
  unsetenv("SB_DTS_CONVERT");
  reset();
  assert(stalls() == 1 && P.lastPos == 123.75);
  sw_reset(&P.dts.sw);
  assert(stalls() < 0); /* even another watch cannot restart this playback */
  audio_reload_at(P.lastPos);
  assert(resume_pending() && !P.live && P.startAt == position);
  P.started = pauseIntent = 1;
  P.dts.nativeOrd = 2;
  assert(!loading_play_key(K_OK)); /* still selecting the track */
  P.dts.nativeOrd = 0;
  assert(loading_play_key(K_PLAY) && loading_play_key(K_PLAYPAUSE) && loading_play_key(K_OK));
  assert(!loading_play_key(K_BACK));
  pauseIntent = 0;
  assert(!loading_play_key(K_OK));
  /* The native load accepted the position but its first clock report is at zero. Keep progress protected until the
     TV acknowledges the corrective seek. */
  verify_target(P.startAt);
  P.didResume = 1;
  assert(!resume_verify() && resume_pending());
  assert(!resume_verify());
  assert(seeks == 1 && sought == position && P.loadAt == position && P.lastPos == position);
  clockSec += 5;
  reported = position + 1;
  assert(!resume_verify());
  assert(seeks == 1 && !resume_pending() && P.lastPos == reported);

  /* Both corrective seeks fail. A background flush must still keep the target. */
  reported = 0;
  verify_target(20);
  P.lastPos = 20;
  position = 0;
  P.dts.conv = 0;
  assert(audio_position() == 20 && !resume_verify() && seeks == 2);
  clockSec += 5;
  settling = 1;
  assert(!resume_verify() && seeks == 2);
  settling = 0;
  assert(!resume_verify() && seeks == 3);
  clockSec += 5;
  assert(resume_verify() && resume_pending() && P.lastPos == 20 && P.loadAt == 20 && seeks == 3);
  resume_drop();
  assert(!resume_pending());

  reset();
  P.live = 0;
  assert(stalls() < 0);
  P.live = 1;
  pauseIntent = 1;
  assert(stalls() < 0);
  pauseIntent = 0;
  P.seekT = 800;
  assert(stalls() < 0);
  P.seekT = -1;
  settling = 1;
  assert(stalls() < 0);
  settling = 0;
  clockSeen = 0;
  assert(stalls() < 0);
  clockSeen = 1;
  P.loadAt = 800;
  assert(stalls() < 0 && !P.dts.sw.bufS && !P.dts.sw.playS);
  P.loadAt = 0;
  position = 820;
  assert(stalls() == 1 && P.lastPos == 820);

  reset();
  P.r81.on = 1;
  assert(stalls() < 0);
  P.r81.on = 0;
  P.dts.rescue = 1;
  assert(stalls() < 0);
  P.dts.rescue = 0;
  P.dts.dv = 5;
  assert(stalls() < 0);
  P.dts.dv = 7;
  P.dts.copyA = 1;
  P.dts.convOrd = 1;
  assert(stalls() == 1); /* keep copied audio at its file ordinal */

  reset();
  P.dts.dv = 7;
  route = "fmp4";
  assert(stalls() < 0);
  reset();
  P.dts.dv = 7;
  preference = "vision";
  assert(stalls() < 0);
  reset();
  mode = 1;
  assert(stalls() < 0);
  reset();
  setenv("SB_DTS_CONVERT", "1", 1);
  assert(stalls() < 0);
  unsetenv("SB_DTS_CONVERT");
  reset();
  P.dts.indexed = 0;
  assert(stalls() < 0);
  P.dts.indexed = 1;
  P.isP2p = 1;
  assert(stalls() < 0);
  P.isP2p = 0;
  P.dts.forced = 1;
  assert(stalls() < 0);
  reset();
  indexKind = MKV_IDX_CHAINED;
  assert(stalls() < 0);
  reset();
  position = 0;
  assert(stalls() < 0 && !P.dts.fellBack);

  reset();
  count = 0;
  assert(stalls() < 0);
  reset();
  count = 1;
  assert(stalls() < 0);
  reset();
  strcpy(file[1].codec, "A_OPUS");
  assert(stalls() < 0);
  reset();
  strcpy(file[1].name, "Commentary");
  assert(stalls() < 0);
  reset();
  caps.noac3 = 1;
  assert(stalls() < 0);
  reset();
  strcpy(file[1].codec, "A_EAC3");
  caps.noeac3 = 1;
  assert(stalls() < 0);
  reset();
  strcpy(file[1].codec, "A_TRUEHD");
  assert(stalls() < 0);
  sw_reset(&P.dts.sw);
  caps.pass = SOUND_PASS_TRUEHD;
  assert(stalls() == 1);
  reset();
  count = 4;
  strcpy(file[1].lang, "spa");
  file[2] = (MkvAudio){ .codec = "A_AAC", .lang = "eng" };
  file[3] = (MkvAudio){ .codec = "A_EAC3", .lang = "eng", .channels = 6, .name = "Atmos" };
  assert(stalls() == 3);
  puts("stallwatch: player routing and position passed");
}
