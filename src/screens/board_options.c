/* Device-only Home and Live TV choices. The account's Home settings are read by the catalogue builder and never
   modified here. Keep only copies of the labels and opaque keys while the panel is open. */
#include "screens/board.h"
#include "core/colstore.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/keys.h"
#include "core/livekept.h"
#include "core/nuvio_home.h"
#include "core/saved_collections.h"
#include "core/store.h"
#include "ui/glass.h"
#include "ui/icon.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <stdio.h>
#include <string.h>

#define OPTIONS_MAX (ADDONS_MAX + 258)
#define VISIBLE 8
#define WIDTH 1160
#define HEIGHT 858
#define ROW_H 82
static struct {
  BoardChoice rows[OPTIONS_MAX];
  int live, split, shortcuts, clear, n, index, first; /* clear: the row that forgets recent channels, or -1 */
  unsigned scope;
} O;

static void collection_choice(char kind, const char *id, const char *title) {
  BoardChoice *r = &O.rows[O.n++];
  nv_row_key(r->key, kind, id, "", "");
  snprintf(r->title, sizeof r->title, "%s", title);
  r->selected = js_bool(store_node("homeRows"), r->key, 0);
}
static void load(void) {
  O.n = 0;
  O.clear = -1;
  if (O.live) {
    O.n = sb_live_choices(O.rows, OPTIONS_MAX, &O.split);
    O.shortcuts = O.n;
    if (O.n)
      O.n += board_live_shortcuts(O.rows + O.n, OPTIONS_MAX - O.n);
    Item last;
    if (O.n && O.n < OPTIONS_MAX && recent_channels(&last, 1)) {
      O.clear = O.n++;
      O.rows[O.clear] = (BoardChoice){0};
      snprintf(O.rows[O.clear].title, sizeof O.rows[0].title, "%s", T("Clear recent channels"));
    }
  } else {
    const cJSON *saved;
    cJSON_ArrayForEach(saved, saved_collections()) {
      const char *name = saved_collection_name(saved);
      if (*name && O.n < 64 && cJSON_GetArraySize(js_arr(saved, "items")))
        collection_choice('s', name, name);
    }
    const ColSet *set = colstore();
    for (int pass = 1; pass >= 0; pass--)
      for (int i = 0; i < set->n && O.n < 128; i++) {
        const Collection *c = &set->c[i];
        if (c->nfolders && !!c->pinTop == pass)
          collection_choice('c', c->id, c->title);
      }
    O.split = O.n;
    O.n += sb_home_choices(O.rows + O.n, 64);
    snprintf(O.rows[O.n++].title, sizeof O.rows[0].title, "%s", T("Reset Home rows"));
  }
  if (O.index >= O.n)
    O.index = O.n ? O.n - 1 : 0;
}
static int catalogue(int i) {
  return !O.live && i >= O.split && i < O.n - 1;
}
static int save_home(int move) {
  if (O.index == O.n - 1) {
    store_remove("homeRows");
    return 1;
  }
  const cJSON *old = store_node("homeRows");
  cJSON *prefs = cJSON_IsObject(old) ? cJSON_Duplicate(old, 1) : cJSON_CreateObject();
  if (!prefs)
    return 0;
  if (move) {
    /* Only override the part moved so far. New catalogues and the untouched tail follow the account's order. */
    int end = O.index + (move > 0) - O.split + 1;
    int previous = cJSON_GetArraySize(js_arr(prefs, "order"));
    if (end < previous)
      end = previous;
    cJSON_DeleteItemFromObjectCaseSensitive(prefs, "order");
    cJSON *order = cJSON_AddArrayToObject(prefs, "order");
    if (!order)
      goto fail;
    for (int i = O.split; i < O.n - 1 && i < O.split + end; i++) {
      int j = i == O.index ? i + move : i == O.index + move ? O.index : i;
      cJSON *key = cJSON_CreateString(O.rows[j].key);
      if (!key || !cJSON_AddItemToArray(order, key)) {
        cJSON_Delete(key);
        goto fail;
      }
    }
  } else {
    const char *key = O.rows[O.index].key;
    if (js_bool(prefs, key, 0))
      cJSON_DeleteItemFromObjectCaseSensitive(prefs, key);
    else if (!cJSON_AddTrueToObject(prefs, key))
      goto fail;
  }
  return store_set_node("homeRows", prefs);
fail:
  cJSON_Delete(prefs);
  return 0;
}
static int save_live(void) {
  /* A provider change clears its old category. A genre can apply to all providers at once. */
  const char *addon = "", *genre = "";
  if (O.index < O.split)
    addon = O.rows[O.index].key;
  else {
    for (int i = 0; i < O.split; i++)
      if (O.rows[i].selected)
        addon = O.rows[i].key;
    genre = O.rows[O.index].key;
  }
  cJSON *prefs = cJSON_CreateObject();
  if (!prefs || !cJSON_AddStringToObject(prefs, "addon", addon) || !cJSON_AddStringToObject(prefs, "genre", genre)) {
    cJSON_Delete(prefs);
    return 0;
  }
  return store_set_node("liveRows", prefs);
}
static void focus(int i, int unused) {
  (void)unused;
  if (i >= 0 && i < O.n)
    O.index = i;
}
static void page(int dir, int unused) {
  (void)unused;
  int i = O.index + dir * VISIBLE;
  focus(i < 0 ? 0 : i >= O.n ? O.n - 1 : i, 0);
}
static int key(int k) {
  if (k == K_BACK || O.scope != store_scope_serial() || !O.n) {
    app_overlay = NULL;
    return 1;
  }
  if (k == K_UP || k == K_DOWN)
    focus((O.index + (k == K_UP ? O.n - 1 : 1)) % O.n, 0); /* Up from the first row reaches Reset */
  else if (k == K_CH_UP || k == K_CH_DOWN)
    page(k == K_CH_UP ? -1 : 1, 0);
  else if (k == K_OK || k == K_LEFT || k == K_RIGHT) {
    int move = k == K_LEFT ? -1 : k == K_RIGHT;
    if (move && !(catalogue(O.index) && catalogue(O.index + move)))
      return 1;
    if (O.index == O.clear) {
      recent_channels_clear();
      board_live_changed();
      toast(T("Recent channels cleared"), 2500, NULL);
      load();
      return 1;
    }
    if (O.live && O.index >= O.shortcuts) {
      app_overlay = NULL;
      board_live_open(O.rows[O.index].key);
      return 1;
    }
    if (O.live && O.rows[O.index].selected) {
      const char *field = O.index < O.split ? "addon" : "genre";
      if (!strcmp(js_str(store_node("liveRows"), field, ""), O.rows[O.index].key))
        return 1; /* choosing All after a provider disappeared clears the stale preference */
    }
    if (!(O.live ? save_live() : save_home(move))) {
      toast(T("Could not save changes"), 3000, NULL);
      return 1;
    }
    O.index += move;
    if (O.live)
      board_live_changed();
    else {
      board_invalidate();
      board_kinds_stale();
    }
    load();
  }
  return 1;
}
#ifndef SB_BOARD_OPTIONS_TEST
static SGlass glass;
static Screen panel;
static void click(int i, int k) {
  if (app_overlay != &panel)
    return;
  if (i >= 0)
    focus(i, 0);
  key(k);
}
static void tick(float dt) {
  if (O.scope != store_scope_serial() || !O.n)
    app_overlay = NULL;
  sglass_tick(&glass, dt);
}
static float hint(float x, float y, int k, const char *label, int rtl) {
  float w = key_hint(x, y, app_mirror_key(k), label, WHITE_A(230), rtl);
  hit_act(rtl ? x - w : x, y - 32, w, 64, click, -1, k);
  return (rtl ? -1 : 1) * (w + 42);
}
static void draw(void) {
  if (!O.n)
    return;
  int rtl = app_rtl(), align = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float x = (SB_W - WIDTH) / 2, y = (SB_H - HEIGHT) / 2;
  float left = x + 56, right = x + WIDTH - 56, start = rtl ? right : left, end = rtl ? left : right;
  hit_act(0, 0, SB_W, SB_H, click, -1, K_BACK);
  hit_shield(x, y, WIDTH, HEIGHT);
  noir_scrim(0.72f);
  noir_card_frame(&glass, x, y, WIDTH, HEIGHT, 32);
  text_draw(O.live ? T("Live TV") : T("Home rows"), start, y + 30, 40, TEXT_DISPLAY, WHITE_A(255), -0.6f, 720, align);
  noir_divider(x + 36, y + 96, WIDTH - 72, 0.9f);
  if (O.index < O.first)
    O.first = O.index;
  if (O.index >= O.first + VISIBLE)
    O.first = O.index - VISIBLE + 1;
  if (O.first + VISIBLE > O.n)
    O.first = O.n > VISIBLE ? O.n - VISIBLE : 0;
  char count[32];
  snprintf(count, sizeof count, "%d / %d", O.index + 1, O.n);
  float cx = end + (rtl ? 118 : -118);
  text_draw(count, cx, y + 58 - text_line_height(24) / 2, 24, 600, WHITE_A(205), 0, 144, ALIGN_CENTER);
  if (O.n > VISIBLE)
    for (int d = -1; d <= 1; d += 2) {
      float px = cx + 94 * d;
      icon_draw(d < 0 ? "k_up" : "k_down", px - 14, y + 44, 28, WHITE_A(230));
      hit_act(px - 32, y + 24, 64, 64, page, d, 0);
    }
  for (int i = O.first; i < O.n && i < O.first + VISIBLE; i++) {
    BoardChoice *r = &O.rows[i];
    float cy = y + 105 + ROW_H * (i - O.first + .5f);
    int on = i == O.index, reset = O.live ? i == O.clear : i == O.n - 1;
    uint32_t fg = on ? NOIR_INK : WHITE_A(248), dim = on ? NOIR_INK_SUB : WHITE_A(178);
    noir_pill(x + 30, cy - 39, WIDTH - 60, 78, 18, on, r->selected && !reset);
    hit_add(x + 30, cy - 39, WIDTH - 60, 78, focus, click, i, K_OK);
    const char *group = O.live ? (i < O.split ? T("Live TV addon") : i < O.shortcuts ? T("Category") : T("Channels"))
                               : (i < O.split ? T("Collections") : r->addon);
    text_draw(r->title, start, cy - text_line_height(29) / 2 - (reset ? 0 : 13), 29, on ? 650 : 600, fg, 0, 790, align);
    if (!reset)
      text_draw(group, start, cy + 5, 21, 500, dim, 0, 790, align);
    if (O.live && r->selected)
      icon_draw("check", rtl ? end : end - 32, cy - 16, 32, on ? NOIR_INK : ACC2);
    else if (!O.live && !reset) {
      const char *status = i < O.split ? (r->selected ? T("Pinned") : T("Pin"))
                                       : (r->selected ? T("Shown") : T("Hidden"));
      float sw = fminf(text_width(status, 22, 600, 0) + 32, 238), sh = 38;
      float bx = rtl ? end : end - sw, by = cy - sh / 2;
      uint32_t bbg = on ? col_alpha(NOIR_INK, r->selected ? 0.14f : 0.08f)
                        : (r->selected ? col_alpha(ACC2 | 0xff000000u, 0.22f) : WHITE_A(14));
      uint32_t brg = on ? col_alpha(NOIR_INK, 0.26f)
                        : (r->selected ? col_alpha(ACC2 | 0xff000000u, 0.56f) : WHITE_A(34));
      uint32_t bfg = on ? NOIR_INK : (r->selected ? WHITE_A(252) : WHITE_A(182));
      gfx_rrect(bx, by, sw, sh, sh / 2, bbg);
      gfx_ring(bx, by, sw, sh, sh / 2, 1.0f, brg);
      text_draw(status, bx + sw / 2, cy - text_line_height(22) / 2, 22, 600, bfg, 0, sw - 20, ALIGN_CENTER);
    }
  }
  noir_divider(x + 36, y + HEIGHT - 88, WIDTH - 72, 0.85f);
  float hy = y + HEIGHT - 50;
  int selected = O.rows[O.index].selected;
  const char *action = O.index == O.clear ? T("Clear") : O.live ? (O.index >= O.shortcuts ? T("Open") : T("Select")) : O.index == O.n - 1 ? T("Reset")
                       : O.index < O.split ? (selected ? T("Unpin") : T("Pin"))
                                            : (selected ? T("Hide") : T("Show"));
  start += hint(start, hy, K_OK, action, rtl);
  if (catalogue(O.index)) {
    if (catalogue(O.index - 1))
      start += hint(start, hy, K_LEFT, T("Move up"), rtl);
    if (catalogue(O.index + 1))
      hint(start, hy, K_RIGHT, T("Move down"), rtl);
  }
  hint(end, hy, K_BACK, T("Back"), !rtl);
}
static Screen panel = { .key = key, .tick = tick, .draw = draw, .instantClose = 1 };
static void open_options(int live) {
  O.live = live;
  O.index = O.first = 0;
  O.scope = store_scope_serial();
  load();
  if (!O.n)
    return;
  sglass_bake(&glass, (SB_W - WIDTH) / 2, (SB_H - HEIGHT) / 2, WIDTH, HEIGHT);
  app_overlay = &panel;
}
void board_home_options(void) {
  open_options(0);
}
void board_live_options(void) {
  open_options(1);
}
#endif
