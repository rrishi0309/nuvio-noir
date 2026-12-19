/* Exercise the app's pacing logic through the same limits callback older engines expose. */
#include "core/p2p.c"

#include <assert.h>

static uint64_t download, upload;
static int updates;

static void limits(uint64_t down, uint64_t up) {
  download = down;
  upload = up;
  updates++;
}

int main(void) {
  static const sbe_api engine = { .limits = limits };
  E = &engine;
  ENG_SET(ENG_ON);
  snprintf(A.ih, sizeof A.ih, "test");
  A.size = 1200 * MB;
  const double duration = 1200;

  for (int i = 0; i < 14; i++)
    p2p_pace(1, 0, duration, 40);
  assert(updates == 0);
  p2p_pace(1, 0, duration, -1);
  p2p_pace(1, 0, duration, 29.9);
  assert(updates == 0);
  p2p_pace(1, 0, duration, 30);
  assert(updates == 1 && download == 2 * MB && upload == 256 * 1024);

  p2p_pace(1, 0, duration, 20);
  assert(updates == 1);
  p2p_pace(1, 0, duration, 19.9);
  assert(updates == 2 && download == 0);
  p2p_pace(1, 0, duration, 25);
  assert(updates == 2);
  p2p_pace(1, 0, duration, 30);
  assert(updates == 3 && download == 2 * MB);
  p2p_pace(1, 0, duration, NAN);
  assert(updates == 4 && download == 0);

  p2p_pace(1, 0, duration, 30);
  p2p_pace(1, 1, duration, 30);
  assert(updates == 6 && download == 0);
  for (int i = 0; i < 14; i++)
    p2p_pace(1, 0, duration, 30);
  assert(updates == 6);
  p2p_pace(1, 0, duration, 30);
  assert(updates == 7 && download == 2 * MB);
  p2p_pace(1, 0, 0, 30);
  assert(updates == 8 && download == 0);

  A.size = 200 * MB;
  p2p_pace(1, 0, duration, 30);
  assert(updates == 9 && download == MB);
  puts("p2p pace: ok");
}
