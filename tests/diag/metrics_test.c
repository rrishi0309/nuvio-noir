#include "core/playmetrics.h"
#include <assert.h>

static void tick_gaps(void) {
  PlayMetrics m = { 0 };
  assert(!pm_tick_gap(&m, 180, VID_PLAYING, 1, 0));
  pm_tick(&m, 180, VID_PLAYING, 1, 0, -1);
  assert(!pm_tick_gap(&m, 180.125, VID_PLAYING, 1, 0));
  assert(!pm_tick_gap(&m, 181, VID_PAUSED, 1, 0));
  assert(!pm_tick_gap(&m, 181, VID_PLAYING, 0, 0));
  assert(!pm_tick_gap(&m, 181, VID_PLAYING, 1, 1));
  assert(pm_tick_gap(&m, 181.5, VID_PLAYING, 1, 0) == 1.5);
  pm_tick(&m, 181.5, VID_PLAYING, 1, 0, -1);
  assert(!m.stalls && !pm_tick_gap(&m, 182, VID_PLAYING, 1, 0));
  pm_tick(&m, 359, VID_PLAYING, 1, 0, -1);
  assert(pm_tick_gap(&m, 360, VID_PLAYING, 1, 0) == 1);
  pm_tick(&m, 420, VID_PLAYING, 1, 0, -1);
  pm_tick(&m, 420.1, VID_BUFFERING, 1, 0, -1);
  assert(!pm_tick_gap(&m, 421, VID_PLAYING, 1, 0));
  pm_seek(&m, 421, 300);
  assert(!pm_tick_gap(&m, 422, VID_PLAYING, 1, 0));
}

int main(void) {
  tick_gaps();
  PlayMetrics m = { 0 };
  pm_tick(&m, 1, VID_BUFFERING, 1, 0, -1);
  pm_tick(&m, 2, VID_PLAYING, 1, 0, -1);
  pm_tick(&m, 2.5, VID_BUFFERING, 1, 0, -1);
  pm_tick(&m, 3, VID_BUFFERING, 1, 0, -1);
  pm_tick(&m, 3.75, VID_PLAYING, 1, 0, -1);
  assert(m.stalls == 1 && m.stalledSec == 1.25);
  pm_tick(&m, 4, VID_PAUSED, 1, 0, -1);
  pm_tick(&m, 4.25, VID_BUFFERING, 1, 0, -1);
  pm_tick(&m, 4.5, VID_PLAYING, 1, 0, -1);
  pm_tick(&m, 4.75, VID_BUFFERING, 0, 0, -1);
  pm_seek(&m, 5, 70);
  assert(!pm_tick(&m, 5.25, VID_BUFFERING, 1, 1, 70));
  pm_seek(&m, 5.25, 90);
  assert(!pm_tick(&m, 5.5, VID_PLAYING, 1, 0, 70));
  assert(!pm_tick(&m, 5.6, VID_PLAYING, 1, 0, -1));
  assert(pm_tick(&m, 5.75, VID_PLAYING, 1, 0, 90.25) == 1);
  assert(m.seeks == 2 && m.confirmed == 1 && m.lastSeekMs == 500);
  pm_tick(&m, 45, VID_BUFFERING, 1, 0, -1);
  assert(m.stalls == 1 && m.stalledSec == 1.25);
  pm_seek(&m, 45, 1);
  for (int t = 46; t < 55; t++)
    assert(!pm_tick(&m, t, VID_PLAYING, 1, 0, 90));
  assert(pm_tick(&m, 55, VID_PLAYING, 1, 0, 90) == -1);
  assert(!m.pending && m.timedOut == 1);
  pm_tick(&m, 55.5, VID_BUFFERING, 1, 0, -1);
  pm_tick(&m, 150, VID_PAUSED, 1, 0, -1);
  assert(m.stalls == 2 && m.stalledSec == 1.25);
  return 0;
}
