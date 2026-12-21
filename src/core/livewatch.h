/* What to do when a live channel that was playing drops: its connection fails, it ends, or its picture stops moving.
   Pure arithmetic with no clock of its own: the player passes the time and what it sees every frame, and does what
   the answer says.

   A drop is answered by opening the same link again at the live edge, LV_TRIES times at most, each after a longer
   wait; then by one other link of the channel; then the channel is given up. The count starts afresh once the picture
   has run for LV_STEADY_S. A channel the viewer paused is never opened again by itself: Play does that.

   A recording (a catch-up programme) can come from the same add-ons. It has a length that never changes, and its end
   and its failures are the player's usual ones. */
#ifndef SB_LIVEWATCH_H
#define SB_LIVEWATCH_H
#include <math.h>
#include <string.h>

#define LV_TRIES 4
#define LV_OPEN_S 15.0    /* a try with no picture after this long has failed */
#define LV_OTHER_S 45.0   /* the same for the other link, which the add-ons may first be asked for */
#define LV_BUFFER_S 20.0  /* buffering for this long is a drop */
#define LV_FREEZE_S 30.0  /* "playing" with a clock that stopped: longer, some TVs report it rarely */
#define LV_RESUME_S 8.0   /* the same after the viewer's Play: an old connection is often gone */
#define LV_BACK_S 0.35    /* playing for this long is a picture back */
#define LV_STEADY_S 45.0
#define LV_RECORDING_S 600.0 /* a failure this early: only a fixed length of at least this is taken for a recording */

typedef enum { LV_IDLE, LV_WAIT, LV_OPEN, LV_HELD } LiveState;
typedef enum { LV_NONE, LV_DROPPED, LV_RELOAD, LV_OTHER, LV_CAME_BACK, LV_GIVE_UP } LiveStep;
typedef enum { LV_LOST = 1, LV_ENDED, LV_STALLED, LV_NO_PICTURE } LiveWhy;
/* what the player sees: failed and ended are the video's own states; playing says it claims to run; clock is the
   position the TV reports (negative: none), length 0 for a stream with no end */
typedef struct {
  int failed, ended, playing, paused, picture;
  double clock, length;
} LiveSeen;
typedef struct {
  LiveState state;
  LiveWhy why;
  int tries, other; /* since the picture last ran steadily */
  int wasPaused, resumed;
  double at; /* LV_WAIT: when the next try goes; LV_OPEN: when this one went */
  double runAt, stillAt; /* running without a break since; not moving since */
  double clock;
  int moves; /* times the clock was seen moving: one that never did proves nothing */
  double length;
  int endless; /* its length changed, it began near the end (the live edge) or it played past it */
} LiveWatch;

static inline double lv_delay(int try_) {
  static const double wait[LV_TRIES] = { 1, 3, 7, 15 };
  return wait[try_ < 0 ? 0 : try_ < LV_TRIES ? try_ : LV_TRIES - 1];
}
static inline int lv_active(const LiveWatch *w) {
  return w->state == LV_WAIT || w->state == LV_OPEN;
}
static inline int lv_recording(const LiveWatch *w, int ended) {
  return w->length > 0 && !w->endless && (ended || w->length >= LV_RECORDING_S);
}
static inline void lv_rest(LiveWatch *w) { /* the picture is watched from now on, not from before */
  w->runAt = w->stillAt = 0;
  w->moves = w->wasPaused = w->resumed = 0;
  w->clock = -1;
}
static inline LiveStep lv_drop(LiveWatch *w, double now, LiveWhy why) {
  w->why = why;
  lv_rest(w);
  if (w->tries < LV_TRIES) {
    w->state = LV_WAIT;
    w->at = now + lv_delay(w->tries++);
    return LV_DROPPED;
  }
  if (!w->other) {
    w->other = 1;
    w->state = LV_OPEN;
    w->at = now;
    return LV_OTHER;
  }
  w->state = LV_IDLE;
  return LV_GIVE_UP;
}
/* The viewer paused, or left the app: nothing goes on by itself. */
static inline void lv_hold(LiveWatch *w) {
  lv_rest(w);
  w->state = LV_HELD;
  w->tries = w->other = 0;
}
/* The viewer's Play on a held channel, which the player answers by opening it at the live edge. */
static inline void lv_go(LiveWatch *w, double now) {
  lv_rest(w);
  w->state = LV_OPEN;
  w->why = LV_LOST;
  w->tries = 1;
  w->other = 0;
  w->at = now;
}
/* Once a frame, from the first picture on. */
static inline LiveStep lv_tick(LiveWatch *w, double now, const LiveSeen *s) {
  if (w->state == LV_HELD)
    return LV_NONE;
  if (w->state == LV_OPEN) {
    if (s->failed || s->ended)
      return lv_drop(w, now, s->failed ? LV_LOST : LV_ENDED);
    if (s->picture && s->playing) {
      if (!w->runAt)
        w->runAt = now;
      else if (now - w->runAt >= LV_BACK_S) {
        w->state = LV_IDLE;
        w->stillAt = w->length = 0;
        w->endless = 0;
        return LV_CAME_BACK;
      }
      return LV_NONE;
    }
    w->runAt = 0;
    return now - w->at >= (w->other ? LV_OTHER_S : LV_OPEN_S) ? lv_drop(w, now, LV_NO_PICTURE) : LV_NONE;
  }
  if (s->length > 0) {
    w->endless |= w->length > 0 ? fabs(s->length - w->length) > 1 || s->clock > s->length + 5
                                : s->clock > s->length - fmin(120, s->length / 2);
    w->length = s->length;
  }
  int moved = s->clock >= 0 && fabs(s->clock - w->clock) > 0.02;
  if (moved)
    w->clock = s->clock;
  if (w->state == LV_WAIT) {
    if (w->why == LV_STALLED && s->playing && moved && !s->failed && !s->ended && ++w->moves > 2) {
      w->state = LV_IDLE; /* it went on by itself */
      return LV_CAME_BACK;
    }
    if (now < w->at)
      return LV_NONE;
    w->state = LV_OPEN;
    w->at = now;
    return LV_RELOAD;
  }
  if (s->failed || s->ended) {
    if (lv_recording(w, s->ended))
      return LV_NONE;
    if (w->wasPaused) { /* the server hung up on a paused channel */
      lv_hold(w);
      return LV_NONE;
    }
    return lv_drop(w, now, s->failed ? LV_LOST : LV_ENDED);
  }
  if (s->paused) {
    w->wasPaused = 1;
    w->runAt = w->stillAt = 0;
    return LV_NONE;
  }
  if (w->wasPaused) {
    w->wasPaused = 0;
    w->resumed = w->moves >= 3;
  }
  if (moved) {
    w->moves++;
    w->resumed = 0;
  }
  if (s->playing && (moved || w->moves < 3) && !w->resumed) {
    w->stillAt = 0;
    if (!w->runAt)
      w->runAt = now;
    else if (now - w->runAt >= LV_STEADY_S)
      w->tries = w->other = 0;
    return LV_NONE;
  }
  if (!w->stillAt)
    w->stillAt = now;
  double limit = w->resumed ? LV_RESUME_S : s->playing ? LV_FREEZE_S : LV_BUFFER_S, still = now - w->stillAt;
  if (still > 2)
    w->runAt = 0;
  if (still < limit || lv_recording(w, 0))
    return LV_NONE;
  return lv_drop(w, now, LV_STALLED);
}
#endif
