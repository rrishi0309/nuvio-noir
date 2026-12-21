/* "Who's watching?" (see profiles.h). The Nuvio chooser gates Home until the selected profile is authorized. */
#include "core/form.h"
#include "core/anim.h"
#include "core/touch.h"
#include <SDL2/SDL.h>
#include "screens/profiles.h"
#include "screens/login.h"
#include "screens/board.h"
#include "screens/player.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/nuvio.h"
#include "core/prof.h"
#include "core/sync.h"
#include "core/stremio.h"
#include "core/store.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/img.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include "ui/osk.h"
#include <strings.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "platform/plat.h"

#define MAXP 8
static struct {
  int open, was, mode, idx, pinMode, addMode, pad, busy;
  int direct, setPin, rename; /* opened straight on the add form, or on the pad that chooses the PIN (Settings) */
  char addName[24];
  Osk osk;
  double at, outAt;
  char pin[12], pinFirst[12], err[96]; /* pinFirst: the PIN being chosen, typed once and waiting to be typed again */
  void (*onPin)(int); /* the pad only proves the PIN (to remove a profile, say): this runs with the profile's index */
  NvProfile pinFor;
  Tween foc[MAXP];
  void (*back)(void); /* opened by the profile panel: Back out of the pad or the form returns there */
  double shakeAt; /* a wrong PIN: the message shakes */
  uintptr_t pinAttempt;
} P;
static Screen overlay;

int profiles_is_open(void) {
  return P.open;
}
static void close_now(void) {
  if (!P.open)
    return;
  P.open = 0;
  P.pinAttempt++;
  P.outAt = app_now();
  if (app_overlay == &overlay)
    app_overlay = NULL;
}
static void leave_for(int index) {
  if (!prof_local() && !nv_profile_can_open(index))
    return;
  int mode = P.mode;
  close_now();
  if (mode == PF_SIGNIN) {
    login_profile_go(index);
    return;
  }
  if (index == prof_current())
    return; /* the one already behind */
  if (!prof_kept(index)) {
    static char arg[32];
    snprintf(arg, sizeof arg, "load:%d", index);
    board_invalidate_all();
    app_go(SCR_LOGIN, arg, 1);
    return;
  } /* first time on this device: the loading screen while it comes down */
  prof_select(index);
  board_invalidate_all();
  topNav.idx = NAV_HOME;
  if (SCR == SCR_HOME)
    board_rebuild();
  else
    app_go(SCR_HOME, NULL, 1);
  sync_after_switch();
}
static void on_pin(int ok, const char *err, void *ud) {
  if ((uintptr_t)ud != P.pinAttempt || !P.open || !P.pinMode)
    return;
  P.busy = 0;
  if (ok) {
    void (*f)(int) = P.onPin;
    int idx = P.pinFor.index;
    if (f) {
      close_now();
      f(idx);
      return;
    }
    leave_for(idx);
    return;
  }
  P.pin[0] = 0;
  snprintf(P.err, sizeof P.err, "%s", T(err ? err : "Wrong PIN"));
  P.shakeAt = app_now();
}
static int can_add(void) {
  return prof_can_add();
}
static void back_out(void) {
  void (*b)(void) = P.back;
  P.back = NULL;
  close_now();
  if (b)
    b();
} /* Back out of the pad or the form opened by the panel: the panel again */
static int tile_count(void) {
  int n = prof_count();
  if (n > MAXP)
    n = MAXP;
  return n + can_add();
}
static void on_added(int ok, const char *err, void *ud) {
  (void)ud;
  P.busy = 0;
  if (!P.open || !P.addMode)
    return;
  if (!ok) {
    snprintf(P.err, sizeof P.err, "%s", T(err ? err : "Couldn\xe2\x80\x99t add the profile"));
    return;
  }
  P.addMode = 0;
  P.err[0] = 0;
  osk_close(&P.osk);
  NvProfile p;
  for (int i = 0; i < prof_count() && i < MAXP; i++)
    if (prof_get(i, &p) && !strcasecmp(p.name, P.addName))
      P.idx = i;
}
static void add_open(void) {
  P.addMode = 1;
  P.addName[0] = 0;
  P.err[0] = 0;
  if (form_touch()) {
    SDL_StartTextInput();
    return;
  }
  osk_open(&P.osk);
  P.osk.shift = 1;
}
static void add_submit(void) {
  size_t n = strlen(P.addName);
  while (n && P.addName[n - 1] == ' ')
    P.addName[--n] = 0;
  if (!n) {
    snprintf(P.err, sizeof P.err, "%s", T("Enter a name"));
    return;
  }
  if (P.rename) { /* the profile in use gets this name */
    if (!prof_rename(prof_current(), P.addName)) {
      snprintf(P.err, sizeof P.err, "%s", T("Another profile has that name"));
      return;
    }
    close_now();
    return;
  }
  P.busy = 1;
  prof_add(P.addName, on_added, NULL);
}
static void choose(int i) {
  if (i >= prof_count()) {
    if (can_add())
      add_open();
    return;
  }
  NvProfile p;
  if (!prof_get(i, &p))
    return;
  if (!p.pin) {
    leave_for(p.index);
    return;
  }
  P.pinFor = p;
  P.pinMode = 1;
  P.pad = 0;
  P.pin[0] = 0;
  P.err[0] = 0;
}
static void pad_press(int k) {
  if (P.busy || (!prof_local() && nv_profile_pin_wait(P.pinFor.index)))
    return;
  size_t n = strlen(P.pin);
  P.err[0] = 0;
  if (k == 9) {
    if (n)
      P.pin[n - 1] = 0;
    return;
  }
  if (k == 11) {
    if (P.setPin) { /* choosing the PIN of the profile in use: this device keeps it */
      if (n < 4) {
        snprintf(P.err, sizeof P.err, "%s", T("Use 4 to 8 digits"));
        P.shakeAt = app_now();
        return;
      }
      if (!P.pinFirst[0]) { /* the first time: the same PIN once more before it is kept (a wrong digit would lock it) */
        snprintf(P.pinFirst, sizeof P.pinFirst, "%s", P.pin);
        P.pin[0] = 0;
        return;
      }
      if (strcmp(P.pin, P.pinFirst)) {
        P.pin[0] = P.pinFirst[0] = 0;
        snprintf(P.err, sizeof P.err, "%s", T("The PINs don\xe2\x80\x99t match"));
        P.shakeAt = app_now();
        return;
      }
      if (!prof_pin_set(P.pinFor.index, P.pin)) {
        P.pin[0] = P.pinFirst[0] = 0;
        snprintf(P.err, sizeof P.err, "%s", T("Could not save changes"));
        P.shakeAt = app_now();
        return;
      }
      close_now();
      return;
    }
    if (n) {
      P.busy = 1;
      prof_verify_pin(P.pinFor.index, P.pin, on_pin, (void *)++P.pinAttempt);
    }
    return;
  }
  if (n < 8) {
    P.pin[n] = k == 10 ? '0' : (char)('1' + k);
    P.pin[n + 1] = 0;
  }
}
static int current_locked(void) {
  NvProfile p;
  for (int i = 0; i < prof_count(); i++)
    if (prof_get(i, &p) && p.index == prof_current())
      return p.pin;
  return !prof_local() && prof_current() > 0;
}
static int locks_need_retry(void) {
  return !prof_local() && !nv_profiles_loading() && !nv_profile_locks_fresh();
}
static void retry_locks(int i, int b) {
  (void)i;
  (void)b;
  if (P.mode == PF_SIGNIN)
    login_retry_profiles();
  else
    nv_pull_profiles(NULL, NULL);
}
static int key(int k) {
  if (!P.open || (P.mode == PF_START && !app_splash_done))
    return 1;
  if (P.addMode) {
    if (P.busy)
      return 1;
    if (k == K_BACK && (!P.addName[0] || form_touch())) {
      P.addMode = 0;
      P.err[0] = 0;
      osk_close(&P.osk);
      if (form_touch())
        SDL_StopTextInput();
      if (P.direct)
        close_now();
      return 1;
    }
    if (form_touch()) {
      if (k == K_OK) {
        P.err[0] = 0;
        add_submit();
      }
      return 1;
    } /* a phone's keyboard: Enter adds it */
#if SB_WINDOWED
    if (k == K_OK && plat_text_input() && !app_ptr_pressing()) {
      P.err[0] = 0;
      add_submit();
      return 1;
    } /* a keyboard's Enter: done (a click types the key under it) */
#endif
    P.err[0] = 0;
    if (osk_key(&P.osk, k, P.addName, 21) == 2)
      add_submit();
    return 1;
  }
  if (P.pinMode) {
    if (k == K_BACK) {
      P.pinMode = 0;
      P.pinAttempt++;
      P.busy = 0;
      P.err[0] = 0;
      if (P.back)
        back_out();
      else if (P.setPin || P.onPin)
        close_now();
      return 1;
    }
    int c = P.pad % 3, r = P.pad / 3;
    k = app_mirror_key(k); /* (digits run left to right in every language) */
    if (k == K_LEFT && c > 0)
      P.pad--;
    else if (k == K_RIGHT && c < 2)
      P.pad++;
    else if (k == K_UP && r > 0)
      P.pad -= 3;
    else if (k == K_DOWN && r < 3)
      P.pad += 3;
    else if (k == K_OK)
      pad_press(P.pad);
    return 1;
  }
  int n = tile_count();
  if (locks_need_retry() && (k == K_UP || (k == K_OK && !n))) {
    retry_locks(0, 0);
    return 1;
  }
  if (k == K_LEFT && P.idx > 0)
    P.idx--;
  else if (k == K_RIGHT && P.idx < n - 1)
    P.idx++;
  else if (k == K_OK && n)
    choose(P.idx < n ? P.idx : 0);
  else if (k == K_BACK) {
    if (P.mode == PF_SIGNIN) {
      close_now();
      login_back_to_form();
    } else if (P.mode == PF_START && current_locked()) {
#if !SB_MAC_UI
      app_quit();
#endif
    } else
      close_now();
  }
  return 1;
}
static void tick(float dt) {
  osk_tick(&P.osk, dt);
  for (int i = 0; i < MAXP; i++) {
    tween_to(&P.foc[i], i == P.idx && !P.pinMode ? 1 : 0, .29f, GLIDE_EASE);
    tween_tick(&P.foc[i], dt);
  }
}
static void h_foc(int i, int b) {
  (void)b;
  if (!P.pinMode)
    P.idx = i;
  else
    P.pad = i;
}
static void h_act(int i, int b) {
  (void)b;
  if (!P.open)
    return;
  if (P.pinMode)
    pad_press(i);
  else {
    P.idx = i;
    choose(i);
  }
}
/* the profile's picture in its circle (as Nuvio: the whole picture, cropped round); 0 while it loads or when there is
 * none */
int profile_avatar_draw(const char *av, float x, float y, float D) {
  return profile_avatar_draw_r(av, x, y, D, D / 2);
}
int profile_avatar_draw_r(const char *av, float x, float y, float D, float r) {
  GLuint t = av && *av ? img_get_shaped(av, (int)D, (int)D, r, 1) : 0;
  if (t)
    gfx_image(t, x, y, D, D, 0, WHITE_A(255), 0, 0, 1, 1);
  return t != 0;
} /* (rounded square: the bar and the profile panel, as Netflix's) */
static void disc(float x, float y, float D, unsigned color, const char *name, const char *av, float foc, int lock) {
  float s = 1 + 0.12f * foc, cx = x + D / 2, cy = y + D / 2, r = D * 0.18f;
  gfx_scale_push(s, s, cx, cy);
  if (foc > .001f) {
    gfx_shadow(x, y + 14, D, D, r, 46, BLACK_A((int)(160 * foc)));
    gfx_shadow(x, y + 8, D, D, r, 34, col_alpha(ACC2 | 0xff000000u, 0.28f * foc));
    gfx_ring_out(x - 6, y - 6, D + 12, D + 12, r + 6, 4.0f, col_alpha(NOIR_PEARL_TOP, foc));
  } else {
    gfx_shadow(x, y + 10, D, D, r, 24, BLACK_A(90));
  }
  gfx_opacity_push(0.76f + 0.24f * foc); /* the others a step back */
  gfx_rrect(x, y, D, D, r, RGB((color >> 16) & 255, (color >> 8) & 255, color & 255));
  if (!profile_avatar_draw_r(av, x, y, D, r)) { /* no picture (yet): its colour and the initial */
    if (!form_touch())
      gfx_rrect_v(x, y, D, D, r, WHITE_A(34), BLACK_A(51));
    char ini[8] = { 0 };
    {
      const unsigned char *u = (const unsigned char *)name;
      int len = !*u ? 0 : (*u & 0x80) ? ((*u & 0xe0) == 0xc0 ? 2 : (*u & 0xf0) == 0xe0 ? 3 : 4) : 1;
      memcpy(ini, name, (size_t)len);
    }
    if (ini[0] >= 'a' && ini[0] <= 'z')
      ini[0] -= 32;
    float px = D * 0.46f;
    text_draw(ini, cx, cy - text_line_height(px) / 2, px, 600, WHITE_A(255), 0, 0, ALIGN_CENTER);
  }
  gfx_ring(x, y, D, D, r, 1.2f, WHITE_A(foc > 0.5f ? 78 : 34));
  gfx_opacity_pop();
  gfx_scale_pop();
  int ph = form_touch();
  float ny = y + D + (ph ? 10 : 34);
  int npx = ph ? 15 : 32;
  text_draw(name, cx, ny + 8 * foc, npx, foc > 0.5f ? 600 : 500, WHITE_A(foc > 0.5f ? 255 : 168), 0, D + 40,
            ALIGN_CENTER);
  if (lock) {
    int ppx = ph ? 11 : 18;
    float pw = text_width(T("PIN"), ppx, 700, 1.0f) + (ph ? 14 : 24),
          phh = text_line_height(ppx) + (ph ? 6 : 10),
          py = ny + text_line_height(npx) + (ph ? 6 : 12);
    gfx_rrect(cx - pw / 2, py, pw, phh, phh / 2, WHITE_A(foc > 0.5f ? 32 : 18));
    gfx_ring(cx - pw / 2, py, pw, phh, phh / 2, 1.0f, WHITE_A(foc > 0.5f ? 78 : 36));
    text_draw(T("PIN"), cx, py + (phh - text_line_height(ppx)) / 2, ppx, 700,
              WHITE_A(foc > 0.5f ? 240 : 175), 1.0f, 0, ALIGN_CENTER);
  }
}
static void add_tile(float x, float y, float D, float foc) {
  float s = 1 + 0.12f * foc, cx = x + D / 2, cy = y + D / 2, r = D * 0.18f, l = D * 0.34f, t = D * 0.035f;
  gfx_scale_push(s, s, cx, cy);
  if (foc > .001f) {
    gfx_shadow(x, y + 14, D, D, r, 44, BLACK_A((int)(145 * foc)));
    gfx_shadow(x, y + 8, D, D, r, 32, col_alpha(ACC2 | 0xff000000u, 0.26f * foc));
    gfx_ring_out(x - 6, y - 6, D + 12, D + 12, r + 6, 4.0f, col_alpha(NOIR_PEARL_TOP, foc));
  }
  gfx_rrect_v(x, y, D, D, r, col_alpha(NOIR_OBS_TOP, 0.78f + 0.20f * foc), col_alpha(NOIR_OBS_BASE, 0.85f + 0.15f * foc));
  gfx_ring(x, y, D, D, r, 1.5f + 1.0f * foc, WHITE_A((int)(56 + 150 * foc)));
  gfx_rrect(cx - l / 2, cy - t / 2, l, t, t / 2, WHITE_A((int)(175 + 80 * foc)));
  gfx_rrect(cx - t / 2, cy - l / 2, t, l, t / 2, WHITE_A((int)(175 + 80 * foc))); /* a drawn plus, not a glyph */
  gfx_scale_pop();
  /* Two words in most languages, and longer than the tile in some. */
  text_draw_wrapped(T("Add profile"), cx, y + D + (form_touch() ? 10 : 34) + 8 * foc, D + 40, form_touch() ? 1 : 2,
                    form_touch() ? 15 : 32, foc > 0.5f ? 600 : 500, WHITE_A(foc > 0.5f ? 255 : 168), 0, ALIGN_CENTER, 0);
}
static void draw(void) {
  if (!P.was)
    return;
  double t = app_now();
  float op;
  if (P.open) {
    op = (float)(t - P.at) / 0.2f;
    if (op > 1)
      op = 1;
  } else {
    op = 1 - (float)(t - P.outAt) / 0.18f;
    if (op <= 0)
      return;
  }
  /* Cover the previous profile from frame one, including during the
     entrance fade. Only the controls animate into a locked screen. */
  int cover = P.mode != PF_SIGNIN && (!form_touch() || P.pinMode || P.addMode ||
                                      (P.mode == PF_START && current_locked()));
  if (cover) {
    gfx_opacity_push(P.open ? 1 : op);
    gfx_rrect_v(0, 0, SB_W, SB_H, 0, RGB(14, 18, 30), RGB(6, 8, 14));
    gfx_alpha_tex(gfx_radial_tex(), SB_W * 0.15f, -SB_H * 0.12f, SB_W * 0.70f, SB_H * 0.85f, RGBA(76, 108, 224, 34));
    gfx_opacity_pop();
  }
  gfx_opacity_push(op);
  if (P.mode == PF_SIGNIN)
    login_backdrop_draw();
  else if (!cover)
    noir_scrim(0.92f);
  if (P.open)
    hit_shield(0, 0, SB_W, SB_H);
  if (P.addMode) {
    int ph = form_touch();
    float kw = ph ? SB_W - 32 : 10 * 76 + 9 * 8, fx = SB_W / 2 - kw / 2, fy = ph ? 120 : 270, fh = ph ? 52 : 92;
    char shown[32];
    snprintf(shown, sizeof shown, "%s|", P.addName);
    text_draw(P.rename ? T("Rename profile") : T("Add profile"), SB_W / 2, ph ? 50 : 130, ph ? 26 : 60, 700,
              WHITE_A(255), -0.5f, 0, ALIGN_CENTER);
    gfx_shadow(fx, fy + 10, kw, fh, ph ? 12 : 20, 28, BLACK_A(120));
    gfx_rrect_v(fx, fy, kw, fh, ph ? 12 : 20, RGBA(22, 28, 44, 215), RGBA(12, 16, 26, 230));
    gfx_ring(fx, fy, kw, fh, ph ? 12 : 20, 2.0f, col_alpha(ACC2 | 0xff000000u, 0.85f));
    text_draw(shown, SB_W / 2, fy + fh / 2 - text_line_height(ph ? 18 : 38) / 2, ph ? 18 : 38, 600, WHITE_A(245), 0,
              kw - 40, ALIGN_CENTER);
    if (P.busy || P.err[0])
      text_draw(P.busy ? T("Adding\xe2\x80\xa6") : P.err, SB_W / 2, fy + fh + 14, ph ? 14 : 26, 500,
                P.busy ? WHITE_A(190) : RGB(0xff, 0x9a, 0x9a), 0, SB_W - 32, ALIGN_CENTER);
    if (!ph)
      osk_draw(&P.osk, fx, fy + fh + 66, kw);
  } else if (!P.pinMode && form_touch()) { /* a phone: three a row */
    int n = tile_count(), cols = n < 3 ? n : 3, rows = (n + 2) / 3;
    float D = 92, G = 28, RH = D + 54, W = cols * D + (cols - 1) * G, y0 = SB_H / 2 - rows * RH / 2;
    text_draw(T("Who\xe2\x80\x99s watching?"), SB_W / 2, y0 - 64, 26, 800, WHITE_A(255), -0.4f, SB_W - 32,
              ALIGN_CENTER);
    for (int i = 0; i < n; i++) {
      NvProfile p;
      int real = prof_get(i, &p);
      int r = i / 3, c = i % 3, inRow = r == rows - 1 ? n - r * 3 : cols;
      float rw = inRow * D + (inRow - 1) * G;
      float px = SB_W / 2 - rw / 2 + c * (D + G), py = y0 + r * RH;
      (void)W;
      if (real)
        disc(px, py, D, p.color, p.name, p.avatar, 0, p.pin);
      else
        add_tile(px, py, D, 0);
      if (P.open)
        hit_act(px, py, D, D + 30, h_act, i, 0);
    }
    if (!prof_local())
      text_draw(T("Add profiles in the Nuvio app on your phone"), SB_W / 2, y0 + rows * RH, 14, 500,
                WHITE_A(175), 0, SB_W - 32, ALIGN_CENTER);
  } else if (!P.pinMode) {
    int n = tile_count();
    float D = n <= 5 ? 190 : 140, G = n <= 5 ? 64 : 40, W = n * D + (n - 1) * G, x = SB_W / 2 - W / 2,
          y = SB_H / 2 - D / 2 - 30;
    text_draw(T("Who\xe2\x80\x99s watching?"), SB_W / 2, y - 164, 62, TEXT_DISPLAY, WHITE_A(255), -1.8f, SB_W - 180, ALIGN_CENTER);
    for (int i = 0; i < n; i++) {
      NvProfile p;
      int real = prof_get(i, &p);
      float px = app_rtl() ? x + W - D - i * (D + G) : x + i * (D + G);
      if (real)
        disc(px, y, D, p.color, p.name, p.avatar, P.foc[i].v, p.pin);
      else
        add_tile(px, y, D, P.foc[i].v);
      if (P.open)
        hit_add(px, y, D, D, h_foc, h_act, i, 0);
    }
    if (!prof_local())
      text_draw(T("Add profiles in the Nuvio app on your phone"), SB_W / 2, y + D + 94, 26, 500,
                WHITE_A(175), 0, SB_W - 64, ALIGN_CENTER);
  } else {
    static const char *const L[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "<", "0", "OK" };
    int ph = form_touch();
    float K = ph ? 0.6f : 1; /* a phone: the same pad, smaller, and no highlight (a finger presses the key itself) */
    float KW = 130 * K, KH = 92 * K, G = 14 * K, pw = 3 * KW + 2 * G, x0 = SB_W / 2 - pw / 2, y0 = SB_H / 2 - 110 * K;
    text_draw(P.setPin ? T(P.pinFirst[0] ? "Enter it again" : "Choose a PIN") : T("Enter PIN"), SB_W / 2, y0 - 240 * K, (int)(52 * K), 700, WHITE_A(255),
              -0.5f, 0, ALIGN_CENTER);
    text_draw(P.pinFor.name, SB_W / 2, y0 - 240 * K + text_line_height((int)(52 * K)) + 4, (int)(30 * K), 500,
              WHITE_A(190), 0, 800, ALIGN_CENTER);
    size_t n = strlen(P.pin);
    int wait = prof_local() ? 0 : nv_profile_pin_wait(P.pinFor.index);
    if (!wait) {
      size_t slots = n > 4 ? n : 4;
      float DS = 26 * K, DG = 22 * K, dw = slots * DS + (slots - 1) * DG;
      for (size_t i = 0; i < slots; i++) {
        float dx = SB_W / 2 - dw / 2 + i * (DS + DG), dy = y0 - 66 * K;
        if (i < n) {
          gfx_shadow(dx, dy + 4 * K, DS, DS, DS / 2, 12 * K, col_alpha(ACC2 | 0xff000000u, P.busy ? 0.14f : 0.36f));
          gfx_rrect_v(dx, dy, DS, DS, DS / 2, col_alpha(NOIR_PEARL_TOP, P.busy ? 0.48f : 1.0f),
                      col_alpha(NOIR_PEARL_BOT, P.busy ? 0.48f : 1.0f));
          gfx_ring(dx, dy, DS, DS, DS / 2, 1.2f, WHITE_A(P.busy ? 90 : 250));
        } else {
          gfx_rrect(dx, dy, DS, DS, DS / 2, WHITE_A(16));
          gfx_ring(dx, dy, DS, DS, DS / 2, 1.5f, WHITE_A(44));
        }
      }
    }
    if (wait) {
      char message[96];
      snprintf(message, sizeof message, T("Try again in %d seconds"), wait);
      text_draw(message, SB_W / 2, y0 - 66 * K, (int)(26 * K), 500, WHITE_A(220), 0, SB_W - 32, ALIGN_CENTER);
    } else if (P.err[0] || (P.busy && n)) {
      float st = (float)(app_now() - P.shakeAt), sx = st < 0.3f ? 14 * sinf(st * 63) * (1 - st / 0.3f) : 0;
      text_draw(P.err[0] ? P.err : T("Checking…"), SB_W / 2 + sx, y0 - (30 + 36) * K + (P.err[0] ? 0 : 44 * K),
                (int)(26 * K), 500, P.err[0] ? RGB(0xff, 0x9a, 0x9a) : WHITE_A(170), 0, SB_W - 32, ALIGN_CENTER);
    } /* a wrong PIN shakes once (3 swings, 0.3 s); while it is checked, the dots dim and say so */
    for (int i = 0; i < 12; i++) {
      float x = x0 + (i % 3) * (KW + G), y = y0 + (i / 3) * (KH + G);
      int foc = ph ? touch_pressed(h_foc, h_act, i, 0) : i == P.pad;
      noir_pill(x, y, KW, KH, 20 * K, foc, 0);
      text_draw(L[i], x + KW / 2, y + KH / 2 - text_line_height((int)(36 * K)) / 2, (int)(36 * K), 700,
                foc ? NOIR_INK : WHITE_A(238), 0, 0, ALIGN_CENTER);
      if (P.open)
        hit_add(x, y, KW, KH, h_foc, h_act, i, 0);
    }
  }
  if (P.open && !P.pinMode && !P.addMode && !prof_local()) {
    int ph = form_touch();
    float y = SB_H - (ph ? 54 : 88);
    if (nv_profiles_loading())
      text_draw(T("Checking profile locks…"), SB_W / 2, y, ph ? 16 : 26, 600, WHITE_A(190), 0,
                SB_W - 32, ALIGN_CENTER);
    else if (locks_need_retry()) {
      text_draw(T("Couldn’t check profile locks. Press Up to retry or select a profile to enter its PIN."),
                SB_W / 2, y, ph ? 14 : 24, 600, WHITE_A(255), 0, SB_W - 32, ALIGN_CENTER);
      hit_act(16, y - 8, SB_W - 32, ph ? 40 : 56, retry_locks, 0, 0);
    }
  }
  gfx_opacity_pop();
}
/* a keyboard types the new profile's name (Backspace comes as "\b") */
static void text_in(const char *u) {
  if (!P.open || !u)
    return;
  if (!strcmp(u, "\b") && (!P.addMode || !P.addName[0])) {
    key(K_BACK);
    return;
  } /* Backspace with nothing to delete: Back */
  if (!P.addMode || P.busy)
    return;
  size_t n = strlen(P.addName);
  if (!strcmp(u, "\b")) {
    if (n) {
      n--;
      while (n && (P.addName[n] & 0xc0) == 0x80)
        n--;
      P.addName[n] = 0;
    }
    P.err[0] = 0;
    return;
  }
  if ((unsigned char)u[0] < ' ')
    return;
  size_t m = strlen(u);
  if (n + m >= 21)
    return;
  memcpy(P.addName + n, u, m + 1);
  P.osk.shift = 0;
  P.err[0] = 0;
}
static Screen overlay = { NULL, NULL, key, tick, draw, NULL, NULL, text_in };
int profiles_gate_start(void) {
  if (prof_local() || !nv_signed_in() || !nv_profile_current() || nv_profile_can_open(nv_profile_current()))
    return 0;
  if (SCR != SCR_LOGIN || !P.open) {
    player_profile_locked();
    app_splash_done = 0;
    app_go(SCR_LOGIN, "gate", 1);
    app_splash_done = 1;
  }
  return 1;
}
void profiles_at_start(void) {
  if (!sb_signed_in() || !prof_local())
    return;
  if ((prof_count() > 1 && strcmp(store_get("askProfile", "true"), "false")) || current_locked())
    profiles_open(PF_START);
}
void profiles_open(int mode) {
  fprintf(stderr, "[profiles] open, mode %d\n", mode);
  P.open = 1;
  P.pinAttempt++;
  P.was = 1;
  P.back = NULL;
  P.direct = P.setPin = P.rename = 0;
  P.onPin = NULL;
  P.pinFirst[0] = 0;
  P.mode = mode;
  P.pinMode = 0;
  P.addMode = 0;
  P.osk.open = 0;
  P.osk.a.v = 0;
  P.busy = 0;
  P.err[0] = 0;
  P.idx = 0;
  P.at = app_now();
  NvProfile p;
  for (int i = 0; i < prof_count() && i < MAXP; i++)
    if (prof_get(i, &p) && p.index == prof_current())
      P.idx = i;
  app_overlay = &overlay;
}
/* ---- the profile panel's way in (screens/profpanel.c) ---- */
void profiles_switch(int i) {
  NvProfile p;
  if (prof_get(i, &p) && !p.pin)
    leave_for(p.index);
}
void profiles_open_pin(int i, void (*back)(void)) {
  NvProfile p;
  if (!prof_get(i, &p))
    return;
  profiles_open(PF_SWITCH);
  P.back = back;
  P.idx = i;
  P.pinFor = p;
  P.pinMode = 1;
  P.pad = 0;
  P.pin[0] = 0;
  P.err[0] = 0;
}
/* Settings, for a Stremio account: the add form straight away, or the pad that chooses the PIN of the profile in use */
void profiles_open_add(void) {
  if (!can_add())
    return;
  profiles_open(PF_SWITCH);
  P.direct = 1;
  add_open();
}
void profiles_open_set_pin(void) {
  NvProfile p;
  for (int i = 0; i < prof_count(); i++)
    if (prof_get(i, &p) && p.index == prof_current()) {
      profiles_open(PF_SWITCH);
      P.setPin = 1;
      P.pinFor = p;
      P.pinMode = 1;
      P.pad = 0;
      P.pin[0] = P.pinFirst[0] = 0;
      return;
    }
}
/* the pad for the profile at list position i, to prove its PIN only: done(index) runs when it is right, Back leaves */
void profiles_ask_pin(int i, void (*done)(int index)) {
  NvProfile p;
  if (!prof_get(i, &p))
    return;
  profiles_open_pin(i, NULL);
  P.onPin = done;
}
void profiles_open_rename(void) {
  profiles_open(PF_SWITCH);
  P.direct = P.rename = 1;
  add_open();
  snprintf(P.addName, sizeof P.addName, "%s", prof_name());
  P.osk.shift = 0;
}
