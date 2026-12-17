/* Drive the webOS overlay through Screen callbacks. Include the screen to
   check that it wipes both the QR link and draft after dismissal. */
#include "../../src/screens/guide.c"
#include "core/json.h"
#include "core/stprof.h"
#include <assert.h>
#include <stdlib.h>

#define PHONE_KEY "fixture_phone_0123456789"
#define SECOND_KEY "fixture_other_0123456789"
#define MANUAL_KEY "fixture_manual_0123456789"
#define QR_URL "http://fixture.invalid/t/test/gemini#fixture"

Screen *app_overlay;
static double now;
static int held, profile, writes;
static unsigned serial = 1;
static cJSON *profiles[2];
double httpd_pairing_time(void) { return now; }
int app_key_held(void) { return held; }
int app_mirror_key(int k) { return k; }
unsigned store_scope_serial(void) { return serial; }
static void switch_profile(void) {
  profile ^= 1;
  serial++;
}
cJSON *store_node(const char *name) {
  assert(!strcmp(name, "episodeGuide"));
  return profiles[profile];
}
void store_remove(const char *name) {
  cJSON_Delete(store_node(name));
  profiles[profile] = NULL;
}
int store_set_node(const char *name, cJSON *node) {
  if (node != store_node(name))
    store_remove(name);
  profiles[profile] = node;
  writes++;
  return 1;
}
int store_flush(void) { return 1; }
void store_forget_copies(void) {}
int acct_is_nuvio(void) { return 1; }
int nv_profile_current(void) { return profile + 1; }
void nv_scope(int id, char *name, size_t cap) { snprintf(name, cap, "fixture-%d", id); }
int store_scope_remove(const char *scope, const char *name, int owner) {
  assert(!strcmp(scope, profile ? "fixture-2" : "fixture-1"));
  assert(!strcmp(name, "episodeGuide") && !owner);
  return 1;
}
int sp_current(void) { abort(); }
void sp_scope(int id, char *name, size_t cap) { abort(); }

static int listening, cached, offline;
static const char *pending;
static double expires;
int httpd_url(const char *suffix, char *out, size_t cap) {
  assert(!strcmp(suffix, "/gemini") && !listening && !cached && !pending);
  if (offline)
    return 0;
  assert(cap >= sizeof QR_URL);
  strcpy(out, QR_URL);
  expires = now + 300;
  listening = 1;
  return 1;
}
int httpd_gemini_take(char *out, size_t cap) {
  assert(listening && cap >= GUIDE_KEY_CAP);
  if (now >= expires)
    return -1;
  if (!pending)
    return 0;
  strcpy(out, pending);
  pending = NULL;
  return 1;
}
void httpd_gemini_cancel(void) {
  listening = 0;
  pending = NULL;
}
int qr_draw(const char *s, float x, float y, float size, float radius, float pad) {
  assert(listening && !strcmp(s, QR_URL));
  cached = 1;
  return 1;
}
void qr_forget(const char *s) {
  assert(!strcmp(s, QR_URL));
  cached = 0;
}

static void press(int k) {
  assert(app_overlay == &card && app_overlay->key(k));
}
static void cleared(void) {
  assert(!listening && !pending && !cached && !guide_key_input());
  assert(!memcmp(G.phone, (char[sizeof G.phone]){0}, sizeof G.phone));
  assert(!memcmp(G.draft, (char[sizeof G.draft]){0}, sizeof G.draft));
}
static void check_key(const char *expected, int enabled) {
  assert(guide_has_key() && guide_enabled() == enabled);
  assert(!strcmp(js_str(profiles[profile], "apiKey", ""), expected));
}
static void scan(void) {
  guide_settings();
  if (guide_has_key())
    press(K_DOWN); /* skip consent toggle */
  press(K_OK);
  assert(G.page == SCAN && listening && !guide_key_input());
  app_overlay->draw();
  app_overlay->tick(0);
  assert(cached && listening && G.page == SCAN);
  pending = profile ? SECOND_KEY : PHONE_KEY;
}
static void receive(void) {
  int before = writes;
  scan();
  app_overlay->tick(0);
  assert(G.page == RECEIVED && !listening && !cached && !pending && !*G.phone);
  assert(!strcmp(G.draft, profile ? SECOND_KEY : PHONE_KEY));
  app_overlay->draw();
  press(K_DOWN); /* Save on this TV */
  held = 1;
  press(K_OK);
  held = 0;
  assert(G.page == RECEIVED && writes == before);
}
static void save_and_enable(void) {
  receive();
  assert(!guide_has_key() && !guide_enabled());
  now += 119;
  press(K_OK);
  cleared();
  assert(G.page == SETTINGS);
  check_key(PHONE_KEY, 0);
  held = 1;
  press(K_OK); /* holding Save cannot also opt in */
  held = 0;
  check_key(PHONE_KEY, 0);
  press(K_OK);
  check_key(PHONE_KEY, 1);
  press(K_BACK);
  switch_profile();
  assert(!guide_has_key() && !guide_enabled() && !profiles[profile]);
}

static void cancellations(void) {
  int before = writes;
  /* Dismiss both a queued submission and a draft awaiting TV confirmation. */
  for (int received = 0; received <= 1; received++) {
    enum { BACK, TIMEOUT, REPLACED, AWAY, SWITCH };
    for (int reason = BACK; reason <= SWITCH; reason++) {
      Screen other = {0};
      if (received)
        receive();
      else
        scan();
      switch (reason) {
      case BACK:
        press(K_BACK);
        assert(app_overlay == &card && G.page == SETTINGS);
        break;
      case TIMEOUT:
        now += received ? 120 : 300;
        app_overlay->tick(0);
        assert(app_overlay == &card && G.page == SETTINGS && G.error);
        break;
      case REPLACED:
        app_overlay = &other;
        guide_guard(0);
        assert(app_overlay == &other);
        app_overlay = NULL;
        break;
      case AWAY:
        guide_guard(1);
        assert(!app_overlay);
        break;
      case SWITCH:
        switch_profile();
        guide_guard(0);
        assert(!app_overlay);
        check_key(PHONE_KEY, 1);
        switch_profile();
        break;
      }
      cleared();
      assert(!profiles[profile] && writes == before);
    }
  }
  receive();
  press(K_UP); /* Cancel */
  press(K_OK);
  cleared();
  receive();
  now += 120;
  press(K_OK); /* deadline reached before the next tick */
  cleared();
  assert(G.page == SETTINGS && G.error);
  receive();
  switch_profile();
  press(K_OK); /* input arrives before the profile guard */
  assert(!app_overlay && writes == before);
  cleared();
  check_key(PHONE_KEY, 1);
  switch_profile();
  assert(!profiles[profile]);
}
static int sawFullMask;
static void manual_entry(void) {
  guide_settings();
  offline = 1;
  press(K_OK);
  offline = 0;
  assert(G.page == SETTINGS && G.error && !listening);
  press(K_DOWN);
  press(K_OK);
  assert(guide_key_input() && G.osk.open);
  app_overlay->text("short");
  press(K_OK);
  assert(guide_key_input() && !guide_has_key());
  char padding[GUIDE_KEY_CAP - sizeof "short" + 1];
  memset(padding, 'x', sizeof padding - 1);
  padding[sizeof padding - 1] = 0;
  app_overlay->text(padding);
  app_overlay->draw();
  assert(sawFullMask);
  press(K_BACK);
  cleared();
  press(K_DOWN);
  press(K_OK);
  app_overlay->text(MANUAL_KEY);
  app_overlay->draw();
  press(K_OK);
  cleared();
  check_key(MANUAL_KEY, 0);
  press(K_OK);
  check_key(MANUAL_KEY, 1);
  receive();
  press(K_BACK);
  cleared();
  check_key(MANUAL_KEY, 1);
  receive();
  check_key(MANUAL_KEY, 1); /* replacement has not been confirmed */
  press(K_OK);
  cleared();
  check_key(SECOND_KEY, 0);
  press(K_BACK);
  switch_profile();
  check_key(PHONE_KEY, 1);
}
int main(void) {
  save_and_enable();
  cancellations();
  manual_entry();
  cJSON_Delete(profiles[0]);
  cJSON_Delete(profiles[1]);
  puts("webOS episode guide phone setup tests passed");
  return 0;
}

/* No Gemini request or other network work is allowed during setup. */
unsigned net_account(const char *url, const char *hdr, const char *body, int timeout, NetCb cb, void *ud) { abort(); }
void net_cancel(unsigned id) { abort(); }
cJSON *net_json(const unsigned char *body) { abort(); }
void net_json_free(cJSON *j) { abort(); }
int sb_video_unreleased(const cJSON *video) { abort(); }
void info_show(const char *title, const char *body, const char *close) { abort(); }
const char *i18n_lang(void) { return "en"; }
const char *T(const char *s) { return s; }

void osk_open(Osk *o) { o->open = 1; }
void osk_close(Osk *o) { o->open = 0; }
int osk_key(Osk *o, int k, char *buf, size_t cap) {
  assert(o->open && k == K_OK);
  return 2; /* Done */
}
void osk_tick(Osk *o, float dt) {}
int tedit_insert(TEdit *e, char *buf, int max, const char *s) {
  assert(strlen(buf) + strlen(s) <= (size_t)max);
  strcat(buf, s);
  return 1;
}
int tedit_cmd(TEdit *e, char *buf, int max, int cmd, int secret) { abort(); }

/* Exercise QR presentation and masking without a renderer. */
uint32_t ACC, ACC2, ACC_FG;
int app_rtl(void) { return 0; }
void osk_draw(Osk *o, float x, float y, float w) {}
void hit_shield(float x, float y, float w, float h) {}
void hit_act(float x, float y, float w, float h, HitFn fn, int a, int b) {}
void gfx_offset_push(float x, float y) {}
void gfx_offset_pop(void) {}
void gfx_scale_push(float sx, float sy, float x, float y) {}
void gfx_scale_pop(void) {}
void gfx_rect(float x, float y, float w, float h, uint32_t c) {}
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c) {}
void gfx_ring(float x, float y, float w, float h, float r, float t, uint32_t c) {}
void icon_draw(const char *s, float x, float y, float size, uint32_t c) {}
float key_hint(float x, float y, int k, const char *s, uint32_t c, int align) { return 0; }
static void check_text(const char *s) {
  assert(!strstr(s, PHONE_KEY) && !strstr(s, SECOND_KEY) && !strstr(s, MANUAL_KEY) && !strstr(s, QR_URL));
}
float text_draw(const char *s, float x, float y, int px, int weight, uint32_t c, float tracking, float w, int align) {
  check_text(s);
  if (guide_key_input() && strlen(G.draft) == GUIDE_KEY_CAP - 1) {
    assert(!strstr(s, "short") && !strstr(s, "xxxxx"));
    if (!strcmp(s, "••••••••••••••••••••  (255)"))
      sawFullMask = 1;
  }
  return 0;
}
int text_draw_wrapped(const char *s, float x, float y, float w, int lines, int px, int weight, uint32_t c,
                      float tracking, int align, float height) {
  check_text(s);
  return 0;
}
