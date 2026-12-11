/* Exercise webOS audio declaration and report parsing without the TV's ACB service. */
#include "../../src/platform/webos/video_webos.c"
#include <assert.h>

static Uint32 clock_ms;
static int sends;
static char sent[160];
Uint32 SDL_GetTicks(void) {
  return clock_ms;
}
static int send_audio(long handle, const char *payload, long *task) {
  (void)handle;
  (void)task;
  sends++;
  snprintf(sent, sizeof sent, "%s", payload);
  return 7;
}
int main(void) {
  S.atmosHint.idx = -1;
  S.audioSelected = 1;
  strcpy(S.mediaId, "test");
  acb = 1;
  acbAudioData = send_audio;
  clock_ms = 1000;
  parse_tracks("{\"audioTrackInfo\":[{\"codec\":\"eac3\",\"immersive\":\"DOLBY_ATMOS\"}]}");
  assert(S.aud[0].atmos && audio_evidence_locked() == VID_ATMOS_UNPROVEN);
  video_audio_atmos_hint(0, 1, VID_ATMOS_LABEL);
  acb_tell_audio(session);
  assert(sends == 1 && strstr(sent, "\"immersive\":\"ATMOS\""));
  VidDolbyReport report;
  video_dolby_report(&report);
  assert(report.hasResult && report.result == 7 && !strcmp(report.evidence, "source label"));
  assert(!strcmp(report.sourceImmersive, "DOLBY_ATMOS") && report.sourceAt == 1);

  video_audio_atmos_hint(0, 1, VID_ATMOS_UNPROVEN);
  clock_ms = 2000;
  parse_audio_info("{\"audioInfo\":{\"track\":0,\"codec\":\"eac3\",\"immersive\":\"Dolby_Atmos_JOC\"}}");
  assert(S.audioReport.atmos && audio_evidence_locked() == ATMOS_TV);
  video_dolby_report(&report);
  assert(!strcmp(report.audioImmersive, "Dolby_Atmos_JOC") && report.audioAt == 2);
  S.hasAudioReport = 0; /* the report itself can disappear during a reload */
  assert(audio_evidence_locked() == ATMOS_TV);
  S.curAud = 2;
  video_audio_atmos_hint(2, 1, VID_ATMOS_UNPROVEN);
  assert(audio_evidence_locked() == VID_ATMOS_UNPROVEN);
  S.declarationMode = DECL_ALWAYS;
  assert(audio_evidence_locked() == ATMOS_FORCED);
  video_audio_atmos_hint(2, 0, VID_ATMOS_UNPROVEN);
  assert(audio_evidence_locked() == VID_ATMOS_UNPROVEN);
  S.declarationMode = DECL_NONE;
  acb_tell_audio(session);
  assert(sends == 2 && strstr(sent, "\"immersive\":\"none\""));
  S.declarationMode = DECL_OMIT;
  acb_tell_audio(session);
  assert(sends == 2);
  video_dolby_report(&report);
  assert(!report.hasResult && !strcmp(report.declared, "omitted"));
  puts("webOS audio declarations passed");
  return 0;
}
