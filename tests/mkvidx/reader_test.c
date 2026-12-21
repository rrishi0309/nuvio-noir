/* An HTTP failure during a movie must not discard the viewer's cached track. */
#include "../../src/core/mkvsubs.c"
#include <assert.h>

int main(void) {
  MkvSession s = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER,
                   .state = MKV_HARVESTING, .listed = 1, .nts = 2, .pos = 3308, .sel = 3 };
  /* Default and original are independent flags. */
  const unsigned char dual[] = {
    0xae, 0x86, 0x83, 0x81, 2, 0x88, 0x81, 1,
    0xae, 0x91, 0x83, 0x81, 2, 0x88, 0x81, 0, 0x55, 0xae, 0x81, 1, 0x22, 0xb5, 0x9c, 0x83, 'j', 'p', 'n'
  };
  parse_tracks(&s.info, dual, sizeof dual, 0, sizeof dual);
  MkvAudio audio[2];
  assert(mkv_audio_tracks(&s, audio, 2) == 2);
  assert(audio[0].def && !audio[0].original && !audio[1].def && audio[1].original && !strcmp(audio[1].lang, "jpn"));
  Track tracks[] = { { .num = 3, .n = 0, .kind = 1 }, { .num = 4, .n = 1, .kind = 1 } };
  Point points[] = { { .num = 4, .t = 3306 }, { .num = 3, .t = 3307 },
                     { .num = 3, .t = 3322 }, { .num = 3, .t = 3600 } };
  unsigned char status[] = { 0, 2, 2, 0 };
  Line lines[] = { { .s = 3307, .e = 3310, .t = "First line" },
                   { .s = 3322, .e = 3324, .t = "Second line" },
                   { .s = 3600, .e = 3602, .t = "Last line" } };
  s.all = points;
  s.nall = 4;
  s.status = status;
  s.ts[0] = (TState){ .tr = tracks, .l = lines, .n = 2, .done = 2, .total = 3, .state = 1 };
  s.ts[1] = (TState){ .tr = tracks + 1, .total = 1, .state = 1 };
  int urgent = 0;
  assert(pick(&s, &urgent) == 3 && !urgent); /* other languages cannot starve the chosen track */
  s.p2p = 1;
  assert(pick(&s, &urgent) == -1); /* no fetching the distant tail on P2P */
  s.p2p = 0;
  mkv_select(&s, 1);
  assert(pick(&s, &urgent) == 0 && urgent);
  mkv_select(&s, 0);
  s.lastHttp = 400;
  fallback(&s, "http");
  assert(mkv_state(&s) == MKV_CACHED);
  assert(mkv_track_status(&s, 0, s.pos) == 1 && mkv_track_status(&s, 1, s.pos) == -1);
  MkvLine line;
  char text[64];
  assert(mkv_lines_at(&s, 0, 3308, &line, 1, text, sizeof text) == 1 && !strcmp(line.t, "First line"));
  mkv_set_pos(&s, 3314, 30);
  assert(mkv_track_status(&s, 0, s.pos) == 1); /* silence between known lines */
  points[3].t = 3328; /* the following line failed, but the next one is cached */
  assert(mkv_track_status(&s, 0, s.pos) == 1);
  mkv_set_pos(&s, 3325, 30);
  assert(mkv_track_status(&s, 0, s.pos - 2) == 1); /* delayed dialogue still on screen */
  assert(mkv_lines_at(&s, 0, s.pos - 2, &line, 1, text, sizeof text) == 1 && !strcmp(line.t, "Second line"));
  assert(mkv_track_status(&s, 0, s.pos) == -1);
  mkv_set_pos(&s, 3322, 30);
  assert(mkv_track_status(&s, 0, s.pos + 2) == -1); /* advanced dialogue ends exactly at 3324 */
  assert(mkv_track_status(&s, 0, s.pos) == 1); /* scheduling clock did not move */
  points[3].t = 3600;
  mkv_set_pos(&s, 3600, 30);
  assert(mkv_track_status(&s, 0, s.pos) == -1); /* the missing part really needs the TV */
  mkv_set_pos(&s, 3308, 30);
  assert(mkv_track_status(&s, 0, s.pos) == 1); /* a seek back into the cache */
  status[3] = 2;
  s.ts[0].done = s.ts[0].n = 3;
  check_complete(&s);
  assert(pick(&s, &urgent) == -1);
  mkv_set_pos(&s, 3500, 30);
  assert(mkv_track_status(&s, 0, s.pos) == 1); /* fully cached, even in a long quiet scene */
  s.ts[0].scan = 1;
  s.ts[0].total = 0;
  assert(mkv_track_status(&s, 0, s.pos) == -1);
  mkv_set_pos(&s, 3308, 30);
  assert(mkv_track_status(&s, 0, s.pos) == 1); /* unindexed, with an active cached cue */
  tracks[0].kind = 2;
  assert(!mkv_can_style(&s, 0));
  mkv_style(&s, 0, 1); /* no worker remains to replace the plain text */
  assert(!s.ts[0].rawOn && s.ts[0].n == 3);
  s.ts[0].rawOn = 1;
  assert(mkv_can_style(&s, 0));
  pthread_cond_destroy(&s.cv);
  pthread_mutex_destroy(&s.mu);
  puts("Embedded subtitle scheduling and HTTP recovery passed");
}
