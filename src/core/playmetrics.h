#ifndef NOIR_PLAYMETRICS_H
#define NOIR_PLAYMETRICS_H

#include "core/video.h"

/* Per source. Times are monotonic seconds. No decoder or renderer is queried
   here: a seek confirmation is the player's clock, not a displayed frame. */
typedef struct {
  unsigned seeks, confirmed, timedOut, stalls;
  double seekAt, target, lastSeekMs, stalledSec, lastTick;
  double nextGapLog;
  int pending, running, buffering;
} PlayMetrics;

static inline void pm_seek(PlayMetrics *m, double now, double target) {
  m->seeks++;
  m->pending = 1;
  m->seekAt = now;
  m->target = target;
  m->running = m->buffering = 0;
}

/* Sample before pm_tick advances lastTick. Both ends must be playing. A long
   interval between app ticks says nothing about the TV's decoder or speakers.
   Keep a slow app from filling the shared playback log with repeated gaps. */
static inline double pm_tick_gap(PlayMetrics *m, double now, VidState state, int ready, int settling) {
  double dt = now - m->lastTick;
  if (!m->running || m->buffering || m->pending || !ready || settling || state != VID_PLAYING ||
      dt < 0.25 || now < m->nextGapLog)
    return 0;
  m->nextGapLog = now + 45;
  return dt;
}

/* Return 1 for confirmation, -1 on timeout. Ignore startup, intentional pauses,
   seeking, pipeline changes and gaps while the app was in the background. */
static inline int pm_tick(PlayMetrics *m, double now, VidState state, int ready, int settling, double reported) {
  double previous = m->lastTick;
  double dt = now - previous;
  m->lastTick = now;
  int outcome = 0;
  if (dt < 0 || dt > 1) {
    m->running = m->buffering = 0;
    if (m->pending && m->seekAt < previous)
      m->pending = 0;
  }
  if (m->pending) {
    double age = now - m->seekAt;
    if (age < 0)
      m->pending = 0;
    else if (age >= 10) {
      m->pending = 0;
      m->timedOut++;
      outcome = -1;
    } else if (!settling && reported >= 0 && reported >= m->target - 2 && reported <= m->target + 2 + age) {
      m->pending = 0;
      m->confirmed++;
      m->lastSeekMs = age * 1000;
      outcome = 1;
    }
  }
  if (!ready || settling || m->pending || (state != VID_PLAYING && state != VID_BUFFERING)) {
    m->running = m->buffering = 0;
    return outcome;
  }
  if (m->buffering)
    m->stalledSec += dt;
  if (state == VID_PLAYING) {
    m->running = 1;
    m->buffering = 0;
  } else if (m->running && !m->buffering) {
    m->stalls++;
    m->buffering = 1;
  }
  return outcome;
}

#endif
