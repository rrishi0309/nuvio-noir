#include "../../src/ui/layout.h"
#include "core/pace.h"
#include "core/anim.h"
#include <assert.h>
#include <math.h>

static void check(int w, int h, float expectedW, float expectedH) {
  SbLayout l = layout_for_surface(w, h);
  assert(fabsf(l.w - expectedW) < 0.01f);
  assert(fabsf(l.h - expectedH) < 0.01f);
  assert(fabsf(l.w * l.scale - w) < 0.01f);
  assert(fabsf(l.h * l.scale - h) < 0.01f);
}

unsigned anim_moves;

static void motion(void) {
  Tween t = { 0 };
  tween_to(&t, 900, GLIDE_DUR, GLIDE_EASE);
  for (int i = 0; i < 6; i++)
    tween_tick(&t, 1.0f / 60);
  assert(fabsf(t.v - 900 * spring_progress(.1f / t.dur)) < .001f);
  float velocity = t.velocity;
  tween_to(&t, 1800, GLIDE_DUR, GLIDE_EASE);
  assert(velocity > 0 && t.velocity == velocity);
  tween_tick(&t, .095f);
  assert(t.v > 900 && t.v < 1800);
  tween_to(&t, t.v + 1, GLIDE_DUR, GLIDE_EASE);
  tween_tick(&t, .03f);
  assert(t.v <= t.to);
  tween_to(&t, 0, GLIDE_DUR, GLIDE_EASE);
  assert(t.velocity == 0);
  for (int i = 0; i < 30; i++) {
    float before = t.v;
    tween_tick(&t, 1.0f / 120);
    assert(t.v >= 0 && t.v <= before);
  }
  assert(!t.on && !t.velocity && !t.v);
  tween_to(&t, 88, GLIDE_DUR, GLIDE_EASE);
  tween_tick(&t, 1);
  assert(!t.on && t.v == 88);
  tween_to(&t, -5, 0, GLIDE_EASE);
  assert(!t.on && t.v == -5 && !t.velocity);
  assert(!spring_progress(-1) && spring_progress(1) == 1);
}

int main(void) {
  motion();
  assert(pace_refresh(8.33f) == 60 && pace_refresh(16.7f) == 60);
  assert(pace_refresh(20.0f) == 50 && pace_refresh(20.83f) == 48);
  assert(!pace_refresh(0) && !pace_refresh(95.4f));
  assert(pace_for_video(60, 25) == 50 && pace_for_video(60, 50) == 50);
  assert(pace_for_video(60, 24) == 60 && pace_for_video(60, 0) == 60);
  assert(pace_for_video(48, 24) == 48 && pace_for_video(50, 0) == 50);
  check(1920, 1080, 1920, 1080);
  check(1920, 1200, 1920, 1200);
  check(2000, 1333, 1920, 1279.68f);
  check(3440, 1440, 2580, 1080);
  check(1080, 1920, 1920, 3413.333f);
  check(960, 600, 1920, 1200);
  SbLayout zero = layout_for_surface(0, 0);
  assert(zero.w == 1920 && zero.h == 1080 && zero.scale == 1);
  return 0;
}
