/* The app in the back on a TV: no frame runs there, so the app's own clock stands still. The pictures must still be let
   go after ten seconds, or webOS closes the app to get the memory back. Drives core/sync.c with stubs, no display. */
#include "core/app.h"
#include "core/i18n.h"
#include "core/nuvio.h"
#include "core/sync.h"
#include "platform/plat.h"
#include "screens/board.h"
#include "screens/player.h"
#include "screens/profiles.h"
#include "ui/img.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>

static Uint32 ticks;
static double frameNow;
static int away, released, pulls, addons;
static int playing, paused;
static float idle;
static Uint32 lastPull;
static SDL_EventFilter watch;
Scr SCR = SCR_HOME;
Screen *app_overlay;
static int nuvioAccount, sessionLost, signIns;

Uint32 SDL_GetTicks(void) { return ticks; }
void SDL_AddEventWatch(SDL_EventFilter f, void *ud) { (void)ud; watch = f; }
double app_now(void) { return frameNow; }
int app_away(void) { return away; }
void app_away_set(int on) { away = on; }
int plat_lifecycle(const SDL_Event *e) { return e->user.code; }
void img_background(void) { released++; }
float app_idle(void) { return idle; }
int player_open(void) { return playing; }
int player_paused(void) { return paused; }
int sb_signed_in(void) { return 1; }
unsigned sb_lib_sync_age(void) { return ticks - lastPull; }
void sb_pull_library(void (*cb)(int, void *), void *ud) { (void)cb; (void)ud; lastPull = ticks; pulls++; }
void sb_sync_addons(void (*cb)(int, void *), void *ud) { (void)cb; (void)ud; addons++; }
int acct_is_nuvio(void) { return nuvioAccount; }
int acct_restore_kept(void) { return 0; }
void nv_tick(void) {}
int nv_session_lost(void) { return sessionLost; }
void nv_logout(void) {}
int nv_addons_pending(void) { return 0; }
int nv_profile_can_open(int i) { (void)i; return 0; }
int nv_profile_current(void) { return 0; }
void nv_pull_profiles(NvDoneCb cb, void *ud) { (void)cb; (void)ud; }
int profiles_gate_start(void) { return 0; }
void app_go(Scr s, const void *p, int n) {
  (void)p;
  (void)n;
  SCR = s;
  signIns += s == SCR_LOGIN;
}
void toast(const char *m, int ms, const char *k) { (void)m; (void)ms; (void)k; }
const char *T(const char *s) { return s; }
void board_invalidate(void) {}
void board_invalidate_all(void) {}
void board_kinds_stale(void) {}
void board_rebuild(void) {}

/* one turn of main.c's loop: in the back it runs no frame */
static void loop(Uint32 ms) {
  ticks += ms;
  sync_away_tick();
  if (away)
    return;
  frameNow = ticks / 1000.0;
  sync_tick();
}
static void lifecycle(int l) {
  SDL_Event e = { 0 };
  e.user.code = l;
  watch(NULL, &e);
}

static void playback_pulls(void) {
  int before = pulls;
  idle = 30;
  loop(240000);
  loop(240000);
  assert(pulls == before); /* no local progress edit needed to hit the idle timer */
  idle = 0; /* pressing Pause also resets the remote's idle clock */
  paused = 1;
  loop(16);
  loop(16);
  assert(pulls == before + 1);
  paused = 0;
  sb_sync_soon(0); /* the recent pull still covers navigation */
  loop(60000);
  paused = 1;
  loop(16);
  assert(pulls == before + 1);
  paused = 0;
  sb_sync_soon(0); /* Home/Library navigation */
  assert(pulls == before + 1);
  playing = 0;
  loop(16);
  assert(pulls == before + 2);
  playing = 1;
  idle = 30;
  loop(240000);
  assert(pulls == before + 2);
  paused = 1; /* the lifecycle refresh covers the deferred pull */
  lifecycle(1);
  loop(16);
  assert(pulls == before + 3);
  paused = 0;
  loop(240000);
  lifecycle(1); /* even an unpaused player doesn't block a forced refresh */
  loop(16);
  assert(pulls == before + 4);
  sync_after_switch();
  assert(pulls == before + 5 && addons == 2);
  nuvioAccount = 0;
  loop(240000);
  assert(pulls == before + 6); /* Stremio keeps its original idle pull */
  playing = 0;
  idle = 0;
}

/* the server ends the session while a menu or the list of sources is open: the sign-in page waits until it is closed,
   it never comes up underneath it */
static void session_ends(void) {
  static Screen menu;
  nuvioAccount = sessionLost = 1;
  app_overlay = &menu;
  for (int i = 0; i < 100; i++)
    loop(16);
  assert(!signIns && SCR == SCR_HOME);
  app_overlay = NULL;
  for (int i = 0; i < 100; i++)
    loop(16);
  assert(signIns == 1 && SCR == SCR_LOGIN);
}

int main(void) {
  nuvioAccount = playing = 1;
  sync_init();
  for (int i = 0; i < 100; i++)
    loop(16);
  assert(pulls == 1 && addons == 1); /* startup is independent of playback */
  playback_pulls();
  int before = pulls;

  lifecycle(-1); /* a system panel over the app: back within ten seconds, nothing is let go */
  for (int i = 0; i < 60; i++)
    loop(75);
  assert(!released);
  lifecycle(1);
  loop(16);
  assert(!released && pulls == before + 1);

  lifecycle(-1); /* Home pressed: in the back for good */
  for (int i = 0; i < 120; i++)
    loop(75);
  assert(!released);
  for (int i = 0; i < 40; i++)
    loop(75);
  assert(released == 1);
  for (int i = 0; i < 400; i++)
    loop(75);
  assert(released == 1); /* once */
  lifecycle(1);
  loop(16);
  assert(released == 1 && pulls == before + 2);
  session_ends();
  puts("away: pictures let go after ten seconds in the back, sign-in waits for an open menu");
}
