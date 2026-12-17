/* Profile-local Gemini setup and the title page's episode guide. Browsing the guide,
   changing settings and saving a key never make a network request. */
#include "screens/guide.h"
#include "screens/confirmcard.h"
#include "core/app.h"
#include "core/guide_ai.h"
#include "core/httpd.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/store.h"
#include "ui/gfx.h"
#include "ui/icon.h"
#include "ui/qr.h"
#include "ui/osk.h"
#include "ui/tedit.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <stdio.h>
#include <string.h>

enum { EPISODES, SETTINGS, INPUT, CLEAR, WAIT, SCAN, RECEIVED };
enum { LOCAL, RECAP, PEOPLE, SETUP, CHANGE, ENABLE, DISABLE, REMOVE, CONFIRM, CANCEL, PHONE, SAVE_PHONE };
static Screen card;
static unsigned generation;
static struct {
  unsigned scope, request;
  int page, detail, focus, kind;
  GuideContext ctx;
  char draft[GUIDE_KEY_CAP];
  char phone[192];
  double confirmUntil;
  Osk osk;
  TEdit edit;
  const char *error;
} G;

static void close_phone(void) {
  if (*G.phone) {
    httpd_gemini_cancel();
    qr_forget(G.phone);
    memset(G.phone, 0, sizeof G.phone);
  }
}
static void reset(void) {
  close_phone();
  generation++;
  if (G.request)
    net_cancel(G.request);
  memset(&G, 0, sizeof G);
  if (app_overlay == &card)
    app_overlay = NULL;
}
void guide_guard(int away) {
  if ((G.page == SCAN || G.page == RECEIVED || G.page == INPUT) &&
      (away || app_overlay != &card || G.scope != store_scope_serial()))
    reset();
}
static int active(void) {
  if (app_overlay != &card)
    return 0;
  if (G.scope == store_scope_serial())
    return 1;
  reset();
  return 0;
}
void guide_settings(void) {
  reset();
  G.scope = store_scope_serial();
  G.page = SETTINGS;
  app_overlay = &card;
}
void guide_show(const cJSON *videos, const int *watched, const cJSON *selected) {
  guide_settings();
  G.page = EPISODES;
  G.detail = 1;
  guide_context(&G.ctx, videos, watched, selected);
}
int guide_key_input(void) {
  return app_overlay == &card && G.page == INPUT;
}

static void read_local(void) {
  char body[sizeof G.ctx + 160] = "";
  for (int i = 0; i < G.ctx.count; i++) {
    GuideSource *s = &G.ctx.source[i];
    size_t n = strlen(body);
    snprintf(body + n, sizeof body - n, "%sS%d · E%d\n%s", i ? "\n\n" : "", s->season, s->episode, s->overview);
  }
  reset();
  info_show(T("Episode summaries"), body, T("Close"));
}
static void answer(int status, const unsigned char *body, size_t len, void *ud) {
  if ((unsigned)(uintptr_t)ud != generation || !active() || G.page != WAIT)
    return;
  G.request = 0;
  if (!guide_enabled()) {
    reset();
    return;
  }
  cJSON *j = status == 200 && len && len <= 65536 ? net_json(body) : NULL;
  const char *text = guide_answer(j);
  if (text) {
    const char *title = G.kind == GUIDE_RECAP ? T("AI recap") : T("AI character guide");
    reset();
    info_show(title, text, T("Close"));
  } else {
    G.page = EPISODES;
    G.focus = 0;
    G.error = status == 400 || status == 401 || status == 403 ? "Check your Gemini key and access." :
              status == 429 ? "Gemini usage limit reached." : "Gemini is unavailable. Read episode summaries instead.";
  }
  net_json_free(j);
}
static int actions(int *a) {
  int n = 0;
  if (G.page == RECEIVED) {
    a[n++] = CANCEL;
    a[n++] = SAVE_PHONE;
  } else if (G.page == CLEAR) {
    a[n++] = CANCEL;
    a[n++] = CONFIRM;
  } else if (G.page == SETTINGS) {
    if (guide_has_key())
      a[n++] = guide_enabled() ? DISABLE : ENABLE;
#if SB_WEBOS
    a[n++] = PHONE;
#endif
    a[n++] = CHANGE;
    if (guide_has_key())
      a[n++] = REMOVE;
  } else if (G.page == EPISODES) {
    if (G.ctx.count) {
      a[n++] = LOCAL;
      if (guide_enabled()) {
        a[n++] = RECAP;
        a[n++] = PEOPLE;
      }
    }
    a[n++] = SETUP;
  }
  return n;
}
static const char *label(int action) {
  switch (action) {
  case LOCAL: return T("Episode summaries");
  case RECAP: return T("Ask Gemini for a recap");
  case PEOPLE: return T("Ask Gemini about characters");
  case SETUP: return T("AI episode guide");
  case PHONE: return T("Use your phone");
  case SAVE_PHONE: return T("Save on this TV");
  case CHANGE: return guide_has_key() ? T("Replace Gemini API key") : T("Add Gemini API key");
  case ENABLE: return T("Allow Gemini requests");
  case DISABLE: return T("Turn off Gemini requests");
  case REMOVE: return T("Remove Gemini API key");
  case CONFIRM: return T("Remove");
  default: return T("Cancel");
  }
}
static void page(int p) {
  close_phone();
  G.focus = 0;
  G.error = NULL;
  G.page = p;
  memset(G.draft, 0, sizeof G.draft);
  G.edit = (TEdit){ 0 };
  if (p == INPUT)
    osk_open(&G.osk);
  else
    osk_close(&G.osk);
}
static void saved(int ok) {
  page(SETTINGS);
  if (!ok)
    G.error = "Could not save this change on the device.";
}
static void save_key(void) {
  int ok = guide_save_key(G.draft);
  saved(ok);
  if (ok)
    G.error = "Key saved. Choose Allow Gemini requests to use it.";
}
static void choose(int action, int unused) {
  (void)unused;
  if (!active())
    return;
  int a[4], n = actions(a), i = 0;
  while (i < n && a[i] != action)
    i++;
  if (i == n)
    return;
  switch (action) {
  case LOCAL: read_local(); break;
  case RECAP:
  case PEOPLE:
    G.kind = action == RECAP ? GUIDE_RECAP : GUIDE_PEOPLE;
    G.request = guide_request(&G.ctx, G.kind, answer, (void *)(uintptr_t)++generation);
    if (G.request)
      page(WAIT);
    else
      G.error = "Gemini is unavailable. Read episode summaries instead.";
    break;
  case SETUP:
  case CANCEL: page(SETTINGS); break;
  case PHONE:
    page(SCAN);
    if (!httpd_url("/gemini", G.phone, sizeof G.phone)) {
      page(SETTINGS);
      G.error = "Couldn’t open the phone page. Check your Wi-Fi or use the keyboard.";
    }
    break;
  case SAVE_PHONE:
    if (httpd_pairing_time() < G.confirmUntil)
      save_key();
    else {
      page(SETTINGS);
      G.error = "This code expired. Open a new code to try again.";
    }
    break;
  case CHANGE: page(INPUT); break;
  case ENABLE:
  case DISABLE:
    saved(guide_consent(action == ENABLE));
    break;
  case REMOVE: page(CLEAR); break;
  case CONFIRM: saved(guide_clear()); break;
  }
}
static void back(int a, int b) {
  (void)a;
  (void)b;
  if (!active())
    return;
  if (G.page == INPUT || G.page == CLEAR || G.page == SCAN || G.page == RECEIVED)
    page(SETTINGS);
  else if (G.page == SETTINGS && G.detail)
    page(EPISODES);
  else
    reset();
}
static int key(int k) {
  if (!active())
    return 1;
  if (k == K_BACK)
    back(0, 0);
  else if (G.page == INPUT) {
    if (k == K_PASTE)
      tedit_cmd(&G.edit, G.draft, sizeof G.draft - 1, TE_PASTE, 1);
    else if (osk_key(&G.osk, app_mirror_key(k), G.draft, sizeof G.draft) == 2) {
      if (guide_valid_key(G.draft))
        save_key();
      else
        G.error = "Check the key and try again.";
    }
  } else {
    int a[4], n = actions(a);
    if (k == K_UP && G.focus > 0)
      G.focus--;
    if (k == K_DOWN && G.focus + 1 < n)
      G.focus++;
    if (k == K_OK && G.focus < n && !app_key_held())
      choose(a[G.focus], 0);
  }
  return 1;
}
static int edit(int cmd) {
  if (!active() || G.page != INPUT)
    return 0;
  int c = cmd & ~TE_SEL;
  if (c == TE_LEFT || c == TE_RIGHT)
    return 0; /* move the remote keyboard */
  return tedit_cmd(&G.edit, G.draft, sizeof G.draft - 1, cmd, 1);
}
static void input(const char *s) {
  if (!active() || G.page != INPUT)
    return;
  G.error = NULL;
  if (!strcmp(s, "\b"))
    edit(TE_BACKSPACE);
  else
    tedit_insert(&G.edit, G.draft, sizeof G.draft - 1, s);
}
static void tick(float dt) {
  if (!active())
    return;
  if (G.page == INPUT)
    osk_tick(&G.osk, dt);
  if (G.page == SCAN) {
    int r = httpd_gemini_take(G.draft, sizeof G.draft);
    if (r > 0) {
      close_phone();
      G.page = RECEIVED;
      G.focus = 1;
      G.confirmUntil = httpd_pairing_time() + 120;
    } else if (r < 0) {
      page(SETTINGS);
      G.error = "This code expired. Open a new code to try again.";
    }
  } else if (G.page == RECEIVED && httpd_pairing_time() >= G.confirmUntil) {
    page(SETTINGS);
    G.error = "This code expired. Open a new code to try again.";
  }
}
static const char *description(void) {
  if (G.page == SCAN)
    return T("Scan with a phone on the same trusted Wi-Fi. Paste your Google AI Studio key, then confirm on the TV.");
  if (G.page == RECEIVED)
    return T("A key arrived from your phone. Saving it replaces any previous key in this profile. Gemini requests stay off until you allow them.");
  if (G.page == INPUT)
    return T("Enter a key from Google AI Studio. Choose Done to save it on this device.");
  if (G.page == CLEAR)
    return T("Remove the key from this profile and turn off Gemini requests?");
  if (G.page == WAIT)
    return T("Waiting for Gemini…");
  if (G.page == SETTINGS)
    return T("Your key stays in this profile’s local storage. Each time you ask, Google Gemini receives up to "
             "three watched episode summaries and your language. Charges may apply. AI can make mistakes or reveal spoilers.");
  if (!G.ctx.count)
    return T("No watched summaries are available through this episode. Specials and unaired episodes are excluded.");
  if (!guide_enabled())
    return T("Read watched episode summaries on this device. To ask Gemini, add your own key and allow requests.");
  return T("Read summaries locally or send them to Google Gemini. AI can make mistakes or reveal spoilers.");
}
static void draw(void) {
  if (!active())
    return;
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A(156));
  hit_shield(0, 0, SB_W, SB_H);
  float scale = fminf(1, fminf(SB_W / 1180, SB_H / 900));
  gfx_offset_push((SB_W - 1080 * scale) / 2, (SB_H - 780 * scale) / 2);
  gfx_scale_push(scale, scale, 0, 0);
  gfx_rrect(0, 0, 1080, 780, 32, RGB(19, 18, 28));
  gfx_ring(0, 0, 1080, 780, 32, 1.5f, WHITE_A(36));
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float x = rtl ? 1020 : 60, dir = rtl ? -1 : 1;
  icon_draw("g_spark", rtl ? x - 40 : x, 57, 40, ACC2);
  const char *title = G.page == EPISODES ? T("Episode guide") : G.page == RECEIVED ? T("Save this key?") :
                      G.page == SCAN ? T("Use your phone") : T("AI episode guide");
  text_draw(title, x + dir * 58, 50, 40, 700, WHITE_A(255), 0, 650, al);
  char status[96] = "";
  if ((G.page == EPISODES || G.page == WAIT) && G.ctx.count)
    snprintf(status, sizeof status, "S%d · E%d", G.ctx.source[0].season, G.ctx.source[0].episode);
  else if (G.page == SETTINGS)
    snprintf(status, sizeof status, "%s", guide_enabled() ? T("On") : T("Off"));
  text_draw(status, 1080 - x, 60, 28, 600, ACC2, 0, 230, rtl ? ALIGN_LEFT : ALIGN_RIGHT);
  if (G.page == SCAN) {
    float edge = rtl ? 1020 : 60;
    text_draw_wrapped(description(), edge, 178, 468, 7, 28, TEXT_READING, WHITE_A(235), 0, al, 38);
    text_draw_wrapped(T("This code expires in 5 minutes."), edge, 462, 468, 2, 25, 600, ACC2, 0, al, 32);
    text_draw_wrapped(T("Only use a network you trust. The setup page uses HTTP."), edge, 548, 468, 4, 23,
                      TEXT_READING, WHITE_A(194), 0, al, 30);
    if (!qr_draw(G.phone, rtl ? 60 : 572, 168, 448, 20, 36))
      text_draw_wrapped(T("Couldn’t open the phone page. Check your Wi-Fi or use the keyboard."),
                        rtl ? 508 : 572, 330, 448, 5, 25, TEXT_READING, WHITE_A(220), 0, al, 32);
  } else
    text_draw_wrapped(description(), x, 134, 960, 5, 27, TEXT_READING, WHITE_A(218), 0, al, 37);
  if (G.page == INPUT) {
    char mask[80] = "";
    size_t n = strnlen(G.draft, sizeof G.draft - 1);
    for (size_t i = 0; i < n && i < 20; i++)
      strcat(mask, "•");
    size_t used = strlen(mask);
    snprintf(mask + used, sizeof mask - used, "  (%zu)", n);
    gfx_rrect(60, 228, 960, 64, 14, WHITE_A(20));
    text_draw(mask, 540, 242, 28, 600, WHITE_A(250), 0, 930, ALIGN_CENTER);
    osk_draw(&G.osk, 124, 323, 832);
  } else {
    int a[4], n = actions(a);
    for (int i = 0; i < n; i++) {
      float y = 326 + 82 * i;
      int focused = i == G.focus;
      gfx_rrect(60, y, 960, 70, 17, focused ? ACC : WHITE_A(18));
      text_draw(label(a[i]), x + dir * 24, y + 16, 29, 600, focused ? ACC_FG : WHITE_A(240), 0, 912, al);
      hit_act(60, y, 960, 70, choose, a[i], 0);
    }
  }
  float w = key_hint(x, 720, K_BACK, G.page == WAIT ? T("Cancel") : T("Back"), WHITE_A(215), rtl);
  hit_act(rtl ? x - w : x, 688, w, 64, back, 0, 0);
  if (G.error)
    text_draw_wrapped(T(G.error), x + dir * (w + 32), 691, 928 - w, 2, 24, 500, WHITE_A(238), 0, al, 30);
  gfx_scale_pop();
  gfx_offset_pop();
}
static Screen card = { .key = key, .tick = tick, .draw = draw, .text = input, .edit = edit, .instantClose = 1 };
