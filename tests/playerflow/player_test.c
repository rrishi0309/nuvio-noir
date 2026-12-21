#include "harness.h"
#include "live.h"
#include "subs.h"
#include "hunt.h"
#include "audio.h"

int main(void) {
  live_test();
  subs_test();
  hunt_test();
  audio_test();
  return 0;
}
