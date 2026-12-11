#include "core/pace_present.h"

int main(void) {
  pace_present_init();
  for (int i = 1; i <= 5; i++) {
    pace_present_begin(PACE_HOME_IDLE, PACE_SOFTWARE, 20);
    pace_present_end(i * 20, 2, 2, 16);
  }
  pace_present_gap();
  return 0;
}
