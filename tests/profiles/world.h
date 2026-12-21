/* What the profile screens stand on, small enough to hold in a test. Included after the screen's own source. */
#include <assert.h>
/* what the screens call and these checks do not look at: every one answers 0 */
long stub_zero(void) {
  return 0;
}
#define STR(x) #x
#define SYM(p, n) SYM_(p, n)
#define SYM_(p, n) STR(p##n)
#define STUB(n)                                                                                                       \
  __asm__(".globl " SYM(__USER_LABEL_PREFIX__, n) "\n.set " SYM(__USER_LABEL_PREFIX__, n) ", " SYM(__USER_LABEL_PREFIX__, \
                                                                                                  stub_zero));
Scr SCR = SCR_HOME;
Screen *app_overlay;
TopNav topNav;
unsigned anim_moves;
uint32_t ACC, ACC2, ACC3, ACC_FG;
int app_splash_done = 1;
static int rtl, profiles = 3;
static double now = 100;
double app_now(void) { return now; }
int app_rtl(void) { return rtl; }
int i18n_rtl(void) { return rtl; }
int app_mirror_key(int k) { return !rtl ? k : k == K_LEFT ? K_RIGHT : k == K_RIGHT ? K_LEFT : k; }
const char *T(const char *en) { return en; }
const char *store_get(const char *k, const char *def) { (void)k; return def; }
int prof_count(void) { return profiles; }
int prof_current(void) { return 1; }
int prof_local(void) { return 1; }
int prof_can_add(void) { return 1; }
int prof_get(int i, NvProfile *p) {
  memset(p, 0, sizeof *p);
  if (i < 0 || i >= profiles)
    return 0;
  p->index = i + 1;
  snprintf(p->name, sizeof p->name, "P%d", i + 1);
  return 1;
}
/* a key on the remote, as the app hands it over (core/app.c mirrors Left and Right in a right-to-left language) */
static void press(int k) {
  int m = app_mirror_key(k);
#ifdef SCREEN_KEY
  SCREEN_KEY(m);
#else
  assert(app_overlay && app_overlay->key(m));
#endif
}
