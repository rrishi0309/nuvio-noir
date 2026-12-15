#include "core/pace.h"
#include "core/magicpointer.h"
#include "core/pace_present.h"
#include "ui/img_policy.h"
#include <assert.h>
#include <math.h>

static void remote_motion(void) {
  MagicMotion p = {0};
  assert(magic_mode("unknown") == MAGIC_STEADY);
  assert(magic_move(&p, MAGIC_STEADY, 400, 200));
  for (int i = 1; i < 9; i++)
    assert(!magic_move(&p, MAGIC_STEADY, 400 + i, 200));
  assert(magic_move(&p, MAGIC_STEADY, 409, 200));
  assert(!magic_hover(&p, MAGIC_STEADY, 0, 1.0));
  assert(!magic_hover(&p, MAGIC_STEADY, 1, 1.06));
  assert(!magic_hover(&p, MAGIC_STEADY, 0, 1.08));
  assert(!magic_hover(&p, MAGIC_STEADY, 1, 1.11));
  assert(magic_hover(&p, MAGIC_STEADY, 1, 1.18));
  assert(magic_move(&p, magic_mode("direct"), 410, 200));
  assert(magic_hover(&p, MAGIC_DIRECT, 0, 1.20));
  assert(magic_move(&p, magic_mode("click"), 500, 200));
  assert(!magic_hover(&p, MAGIC_CLICK, 1, 2.20));
  assert(!magic_move(&p, magic_mode("off"), 900, 700));
  assert(!magic_hover(&p, MAGIC_OFF, 1, 2.40));
}

int main(void) {
  remote_motion();
  PaceHistogram h = { 0 };
  assert(pace_hist_pct(&h, 50) == 0);
  for (int i = 0; i < 100; i++)
    pace_hist_add(&h, i < 94 ? 16.67 : i < 98 ? 20 : 300);
  pace_hist_add(&h, -1);
  pace_hist_add(&h, NAN);
  assert(h.count == 100);
  assert(pace_hist_pct(&h, 50) == 16.75);
  assert(pace_hist_pct(&h, 95) == 20);
  assert(pace_hist_pct(&h, 99) == 128);
  assert(pace_missed(30, 20) == 0);
  assert(pace_missed(31, 20) == 1);
  assert(pace_missed(60, 20) == 2);
  assert(pace_missed(100, 0) == 0);
  PaceHome home = { .home = 1, .appIdle = 30, .inputIdle = 30 };
  assert(pace_home_idle(home));
  home.appIdle = 29.99;
  assert(!pace_home_idle(home));
  home.appIdle = 45;
  home.inputIdle = 0; /* pointer or key up between frames */
  assert(!pace_home_idle(home));
  home.inputIdle = 45;
  home.home = 0;
  assert(!pace_home_idle(home));
  home.home = 1;
  int *blockers[] = { &home.overlay, &home.moving, &home.video, &home.pictures, &home.probing };
  for (unsigned i = 0; i < sizeof blockers / sizeof blockers[0]; i++) {
    *blockers[i] = 1;
    assert(!pace_home_idle(home));
    *blockers[i] = 0;
    assert(pace_home_idle(home));
  }
  assert(pace_idle_wait_ms(0) == 33 && pace_idle_wait_ms(17) == 16);
  assert(!pace_idle_wait_ms(33) && !pace_idle_wait_ms(1000));
  assert(pace_for_video(60, 25) == 50);
  assert(pace_for_video(60, 50) == 50);
  assert(pace_for_video(60, 23.976f) == 60);
  assert(pace_for_video(48, 25) == 48);
  assert(pace_refresh(20) == 50);
  assert(pace_refresh(16.67f) == 60);
  assert(pace_refresh(1) == 0);
  float probe[60];
  for (int i = 0; i < 60; ++i)
    probe[i] = i < 18 ? 16.67f : 20;
  assert(pace_probe_rate(probe, 60) == 50);
  for (int i = 18; i < 29; ++i)
    probe[i] = 16.67f;
  assert(pace_probe_rate(probe, 60) == 0); /* mixed cadence */
  for (int i = 29; i < 43; ++i)
    probe[i] = 16.67f;
  assert(pace_probe_rate(probe, 60) == 60);
  for (int i = 0; i < 60; ++i)
    probe[i] = i < 55 ? 20.833f : 95.4f;
  assert(pace_probe_rate(probe, 60) == 48);

  assert(img_policy_pressure(-1, -1, 2048) == 0);
  assert(img_policy_pressure(34, -1, 2048) == 2);
  assert(img_policy_pressure(35, 100, 2048) == 1);
  assert(img_policy_pressure(60, 390, 1000) == 1);
  assert(img_policy_pressure(100, 401, 1000) == 2);
  assert(img_policy_budget(96 * IMG_MIB, 0, 0) == 96 * IMG_MIB);
  assert(img_policy_budget(96 * IMG_MIB, 1, 0) == 48 * IMG_MIB);
  assert(img_policy_budget(96 * IMG_MIB, 1, 1) == 12 * IMG_MIB);
  assert(img_policy_budget(96 * IMG_MIB, 2, 1) == 4 * IMG_MIB);
  assert(img_policy_budget(3 * IMG_MIB, 2, 0) == 3 * IMG_MIB);
  assert(img_policy_backlog(0, IMG_PENDING_HIGH));
  assert(!img_policy_backlog(0, IMG_PENDING_HIGH - 1));
  assert(img_policy_backlog(1, IMG_PENDING_LOW));
  assert(!img_policy_backlog(1, IMG_PENDING_LOW - 1));
  assert(img_policy_stale(1, 3, 0, 1, 0));
  assert(!img_policy_stale(1, 2, 0, 0, 0));
  assert(img_policy_stale(0, 1, 1, 0, 1));
  assert(!img_policy_stale(0, 1, 0, 0, 1));
  assert(!img_policy_stale(0, 91, 1, 1, 0));
  assert(img_policy_stale(0, 91, 1, 0, 0));

  /* Scene changes and suspend gaps never feed missed estimates. */
  pace_present_begin(PACE_HOME_ACTIVE, PACE_SOFTWARE, 20);
  pace_present_end(100, 3, 1, 16);
  pace_present_begin(PACE_HOME_ACTIVE, PACE_SOFTWARE, 20);
  pace_present_end(140, 4, 2, 14);
  pace_present_begin(PACE_PREVIEW, PACE_SOFTWARE, 20);
  pace_present_end(2000, 5, 3, 12);
  pace_present_gap();
  pace_present_begin(PACE_RESUME, PACE_SWAP, 20);
  pace_present_end(4000, 6, 4, 0);
  pace_present_gap();
  pace_present_begin(PACE_HOME_IDLE, PACE_CALIBRATING, 20);
  pace_present_end(5000, 1, 19, 0);
  pace_present_begin(PACE_HOME_IDLE, PACE_CALIBRATING, 20);
  pace_present_end(5200, 1, 19, 0);
  pace_present_gap();
  return 0;
}
