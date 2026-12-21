/* The rules for a live channel that drops (src/core/livewatch.h), with no clock and no video. */
#include "core/livewatch.h"
#include <assert.h>
#include <stdio.h>

static LiveWatch w;
static double now, clock_;
static LiveSeen seen(int playing) {
  return (LiveSeen){ .playing = playing, .picture = 1, .clock = clock_ };
}
/* plays for sec, a frame every 0.1 s, its clock moving; returns the first step that is not LV_NONE */
static LiveStep play(double sec) {
  for (double end = now + sec; now < end; now += 0.1) {
    clock_ += 0.1;
    LiveSeen s = seen(1);
    LiveStep step = lv_tick(&w, now, &s);
    if (step)
      return step;
  }
  return LV_NONE;
}
static LiveStep run(LiveSeen s, double sec) {
  for (double end = now + sec; now < end; now += 0.1) {
    LiveStep step = lv_tick(&w, now, &s);
    if (step)
      return step;
  }
  return LV_NONE;
}
static void begin(void) {
  memset(&w, 0, sizeof w);
  now = 100;
  clock_ = 0;
}

int main(void) {
  const LiveSeen lost = { .failed = 1 }, ended = { .ended = 1 }, loading = { 0 };

  /* four tries, each after a longer wait, then the other link, then it is over */
  begin();
  assert(play(60) == LV_NONE);
  double last = 0;
  for (int i = 0; i < LV_TRIES; i++) {
    assert(run(lost, 1) == LV_DROPPED && w.state == LV_WAIT && w.tries == i + 1 && lv_active(&w));
    double at = now;
    assert(run(lost, 60) == LV_RELOAD && w.state == LV_OPEN);
    assert(now - at > last);
    last = now - at;
    assert(last <= lv_delay(i) + 0.2);
  }
  assert(run(lost, 1) == LV_OTHER && w.other && w.state == LV_OPEN);
  assert(run(lost, 1) == LV_GIVE_UP && !lv_active(&w));

  /* a try that shows nothing is a failed one, and so is an other link that never answers */
  begin();
  play(5);
  assert(run(ended, 1) == LV_DROPPED && w.why == LV_ENDED && run(ended, 5) == LV_RELOAD);
  double at = now;
  assert(run(loading, 60) == LV_DROPPED && w.why == LV_NO_PICTURE && now - at <= LV_OPEN_S + 0.2);
  w.tries = LV_TRIES;
  assert(run(loading, 60) == LV_RELOAD && run(loading, 60) == LV_OTHER);
  at = now;
  assert(run(loading, 60) == LV_GIVE_UP && now - at > 40 && now - at <= LV_OTHER_S + 0.2);

  /* the picture back: the count goes on until it has run for a while, then starts afresh */
  begin();
  play(5);
  assert(run(lost, 1) == LV_DROPPED && run(lost, 5) == LV_RELOAD);
  clock_ = 0;
  assert(play(3) == LV_CAME_BACK && w.state == LV_IDLE && w.tries == 1);
  assert(play(20) == LV_NONE && w.tries == 1);
  assert(run(lost, 1) == LV_DROPPED && w.tries == 2 && run(lost, 5) == LV_RELOAD);
  assert(play(3) == LV_CAME_BACK);
  assert(play(LV_STEADY_S + 2) == LV_NONE && w.tries == 0);

  /* a short wait for data is left alone; a long one, or a clock that stops, is a drop */
  begin();
  play(5);
  LiveSeen buffering = seen(0), frozen = seen(1);
  assert(run(buffering, LV_BUFFER_S - 2) == LV_NONE && play(2) == LV_NONE);
  buffering = seen(0);
  assert(run(buffering, LV_BUFFER_S + 2) == LV_DROPPED && w.why == LV_STALLED);
  begin();
  play(5);
  frozen = seen(1);
  assert(run(frozen, LV_FREEZE_S - 2) == LV_NONE && run(frozen, 4) == LV_DROPPED);
  assert(play(3) == LV_CAME_BACK && w.state == LV_IDLE); /* it went on before the try was made */

  /* a TV that reports no clock, or one that never moves, proves nothing */
  begin();
  LiveSeen blind = { .playing = 1, .picture = 1, .clock = -1 };
  assert(run(blind, 300) == LV_NONE);
  blind.paused = 1;
  assert(run(blind, 5) == LV_NONE);
  blind.paused = 0;
  assert(run(blind, 60) == LV_NONE);

  /* paused by the viewer: nothing by itself, whatever the server does; Play then has a picture again */
  begin();
  play(5);
  LiveSeen pause = seen(0);
  pause.paused = 1;
  assert(run(pause, 600) == LV_NONE && w.state == LV_IDLE);
  assert(run(lost, 600) == LV_NONE && w.state == LV_HELD);
  lv_go(&w, now);
  assert(w.state == LV_OPEN && play(3) == LV_CAME_BACK);
  play(5);
  pause.clock = clock_;
  run(pause, 60);
  assert(play(30) == LV_NONE); /* Play went on where it was */
  pause.clock = clock_;
  run(pause, 60);
  frozen = seen(1);
  at = now;
  assert(run(frozen, 60) == LV_DROPPED && now - at <= LV_RESUME_S + 0.3); /* Play on a dead connection */
  lv_hold(&w); /* a pause, or leaving the app, while it reconnects */
  assert(!lv_active(&w) && !w.tries && run(lost, 600) == LV_NONE);

  /* a catch-up programme keeps the player's own end and failures; a live window that grows, one that opened at its
     edge, and a stream played past its length do not */
  begin();
  LiveSeen rec = { .playing = 1, .picture = 1, .clock = 1, .length = 3600 };
  assert(run(rec, 5) == LV_NONE && lv_recording(&w, 0));
  rec.failed = 1;
  assert(run(rec, 60) == LV_NONE);
  rec.failed = 0, rec.ended = 1, rec.clock = 3600;
  assert(run(rec, 60) == LV_NONE);
  begin();
  rec = (LiveSeen){ .playing = 1, .picture = 1, .clock = 1, .length = 25 }; /* a "channel offline" clip */
  run(rec, 1);
  assert(lv_recording(&w, 1) && !lv_recording(&w, 0));
  begin();
  rec.length = 3600, rec.clock = 3580;
  run(rec, 1);
  assert(!lv_recording(&w, 1));
  begin();
  rec.length = 60, rec.clock = 1;
  run(rec, 1);
  rec.length = 66;
  run(rec, 1);
  assert(!lv_recording(&w, 1));
  rec.failed = 1;
  assert(run(rec, 1) == LV_DROPPED);
  puts("livewatch: bounded tries, growing waits, stalls, pause, steady play and recordings passed");
  return 0;
}
