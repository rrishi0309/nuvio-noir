#include "core/trackorder.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void tracks(void) {
  const TrackOrder audio[] = {
    { .role = 2, .language = 4 }, { .language = 1 }, { .language = 4 },
    { .role = 1, .language = 4 }, { .language = 4, .atmos = 1 }, { .language = 1 }
  };
  const int want[] = { 4, 2, 1, 5, 3, 0 };
  int order[6];
  track_order(audio, order, 6);
  assert(!memcmp(order, want, sizeof want));
  const TrackOrder text[] = { { .label = "Spanish" }, { .language = 1, .label = "French" }, { .label = "English" } };
  track_order(text, order, 3);
  assert(order[0] == 1 && order[1] == 2 && order[2] == 0);
  assert(track_subtitle_flags("English (SDH) [forced]") == (TRACK_SDH | TRACK_FORCED));
  assert(!track_subtitle_flags("unforced nonSDH"));
}

int main(void) {
  tracks();
  puts("Track ordering passed");
}
