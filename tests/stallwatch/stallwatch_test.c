#include "core/stallwatch.h"
#include <assert.h>
#include <stdio.h>

/* An artificial clock at four samples per second. */
static int run(StallWatch *w, int seconds, int buffering, int excused) {
  int trips = 0;
  for (int i = 0; i < seconds * 4; ++i)
    trips += sw_tick(w, w->last + 0.25, buffering, excused);
  return trips;
}

int main(void) {
  StallWatch w;
  sw_reset(&w);
  assert(!sw_tick(&w, 0, 0, 0));
  for (int i = 0; i < 4; ++i) {
    assert(!run(&w, 3, 0, 0));
    assert(!run(&w, 3, 1, 0));
  }
  assert(!run(&w, 3, 0, 0));
  assert(run(&w, 3, 1, 0) == 1);
  assert(w.done && w.nStalls == 5 && w.bufS == 15 && w.playS == 15);
  assert(!run(&w, 200, 1, 0));

  sw_reset(&w);
  assert(!run(&w, 40, 1, 1)); /* startup */
  assert(!run(&w, 20, 0, 0));
  assert(!run(&w, 40, 1, 0)); /* one long stall */
  assert(!run(&w, 10, 1, 1)); /* pause during the same stall */
  assert(!run(&w, 10, 1, 0));
  assert(!run(&w, 10, 0, 0));
  assert(w.nStalls == 1 && w.bufS == 40 && !w.done);

  sw_reset(&w);
  for (int i = 0; i < 2; ++i) {
    assert(!run(&w, 3, 0, 0));
    assert(!run(&w, 6, 1, 0));
  }
  assert(!run(&w, 40, 0, 0)); /* already recovered at the 30-second mark */

  sw_reset(&w);
  assert(!sw_tick(&w, 0, 0, 0));
  assert(!run(&w, 40, 0, 0));
  assert(!run(&w, 5, 1, 0));
  assert(!run(&w, 5, 0, 0));
  assert(!run(&w, 5, 1, 0)); /* 10 seconds, below 20% */
  assert(!run(&w, 1, 1, 0));
  assert(run(&w, 1, 1, 0) == 1);

  sw_reset(&w);
  for (int i = 0; i < 12; ++i) {
    assert(!run(&w, 28, 0, 0));
    assert(!run(&w, 15, 1, 1)); /* seek */
    assert(!run(&w, 2, 1, 0)); /* still waiting for play */
    assert(!run(&w, 2, 0, 0));
    assert(!run(&w, 2, 1, 0)); /* occasional rebuffer */
  }
  assert(w.done && w.bufS + w.playS == SW_WATCH_S && w.bufS < 20);
  assert(!run(&w, 200, 1, 0));

  sw_reset(&w);
  assert(!sw_tick(&w, 1, 0, 0));
  assert(!sw_tick(&w, 91, 1, 0));
  assert(w.bufS <= SW_MAX_STEP_S);
  assert(!sw_tick(&w, 5, 0, 0));
  assert(w.playS == 0);
  puts("stallwatch: ok");
}
