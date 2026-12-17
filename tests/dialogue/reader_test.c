#include "../../src/core/mkvsubs.c"
#include <assert.h>

int main(void) {
  MkvSession s = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER,
                   .state = MKV_HARVESTING, .listed = 1, .nts = 3, .pos = 100 };
  Track tracks[] = { { .num = 3, .n = 0 }, { .num = 4, .n = 1 }, { .num = 5, .n = 2 } };
  Point points[] = { { .num = 5, .t = 99 }, { .num = 4, .t = 100 }, { .num = 3, .t = 101 },
                     { .num = 4, .t = 1000 } };
  unsigned char status[] = { 0, 0, 0, 0 };
  Line lines[] = { { .s = 100, .e = 101, .t = "second" }, { .s = 1000, .e = 1001, .t = "end" } };
  s.all = points;
  s.nall = 4;
  s.status = status;
  for (int i = 0; i < 3; i++)
    s.ts[i].tr = &tracks[i];
  s.ts[1].total = 2;
  s.ts[1].l = lines;
  int urgent = 0, copied, complete;
  mkv_select_pair(&s, 0, 1);
  assert(pick(&s, &urgent) == 1 && urgent);
  status[1] = 2;
  assert(pick(&s, &urgent) == 2 && urgent);
  status[2] = 2;
  assert(pick(&s, &urgent) == 3 && !urgent);
  s.p2p = 1;
  assert(pick(&s, &urgent) == -1);
  mkv_select(&s, 0);
  status[1] = 0;
  assert(pick(&s, &urgent) == -1);
  MkvLine out[2];
  char buf[128];
  s.ts[1].n = 1;
  assert(mkv_snapshot(&s, 1, 0, 2000, out, 2, buf, sizeof buf, &copied, &complete) == 1);
  assert(copied == 1 && !complete && !strcmp(out[0].t, "second"));
  s.ts[1].n = 2;
  assert(mkv_snapshot(&s, 1, 0, 2000, out, 2, buf, 5, &copied, &complete) == 2);
  assert(copied == 1 && !complete && !strcmp(out[0].t, "end"));
  mkv_snapshot(&s, 1, 0, 2000, out, 2, buf, sizeof buf, &copied, &complete);
  assert(copied == 2 && complete);
  pthread_cond_destroy(&s.cv);
  pthread_mutex_destroy(&s.mu);
  puts("Dual subtitle scheduling and partial snapshots passed");
}
