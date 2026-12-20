#include "screens/tvmix.h"
#include "screens/player.h"
#include "core/app.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/keys.h"
#include "core/partyapp.h"
#include "core/store.h"
#include "platform/plat.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/text.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
  TvMixTitle title;
  char name[256];
} MixRow;

enum { PLAY, CLOSE, FIRST_TITLE };
enum { WAITING = 1, DONE };
enum { LOAD_PARALLEL = 3 };
static Screen editor;
static struct {
  MixRow *rows;
  int count, focus, scroll, visible;
  TvMixTitle selected[TVMIX_TITLES];
  TvMixPool pools[TVMIX_TITLES];
  int nselected, state[TVMIX_TITLES], requested, pending;
  unsigned scope;
  uintptr_t generation;
  int building;
  double deadline;
  const char *message;
} M;

static void close_editor(void) {
  app_overlay = NULL;
  free(M.rows);
  M.rows = NULL;
  M.count = 0;
  M.building = 0;
  M.generation++;
}

static int selected(const TvMixTitle *title) {
  for (int i = 0; i < M.nselected; i++)
    if (!strcmp(M.selected[i].id, title->id))
      return i;
  return -1;
}

static int compare_names(const void *a, const void *b) {
  const MixRow *first = a, *second = b;
  int cmp = strcasecmp(first->name, second->name);
  return cmp ? cmp : strcmp(first->title.id, second->title.id);
}

static void load_rows(void) {
  const cJSON *library = lib_all(), *item;
  int cap = cJSON_GetArraySize(library);
  M.rows = cap > 0 ? calloc((size_t)cap, sizeof *M.rows) : NULL;
  if (!M.rows && cap) {
    M.message = "TV Mix could not be opened.";
    return;
  }
  cJSON_ArrayForEach(item, library) {
    const char *type = js_str(item, "type", ""), *id = js_str(item, "_id", "");
    if (!tvmix_saved(item, type) || !*id || strlen(id) >= sizeof M.rows[0].title.id)
      continue;
    MixRow *row = &M.rows[M.count++];
    snprintf(row->title.type, sizeof row->title.type, "%s", type);
    snprintf(row->title.id, sizeof row->title.id, "%s", id);
    snprintf(row->name, sizeof row->name, "%s", js_str(item, "name", id));
  }
  if (M.count)
    qsort(M.rows, (size_t)M.count, sizeof *M.rows, compare_names);
  M.nselected = tvmix_read(store_node(TVMIX_KEY), M.selected);
  int keep = 0;
  for (int i = 0; i < M.nselected; i++) {
    TvMixTitle *title = &M.selected[i];
    if (tvmix_saved(lib_get(title->id), title->type))
      M.selected[keep++] = *title;
  }
  M.nselected = keep;
}

static void change_mode(int row, int delta) {
  TvMixTitle updated[TVMIX_TITLES];
  memcpy(updated, M.selected, sizeof updated);
  int idx = selected(&M.rows[row].title), n = M.nselected;
  TvMixMode mode = idx < 0 ? TVMIX_OFF : M.selected[idx].mode;
  mode = (TvMixMode)((mode + delta + 3) % 3);
  if (idx < 0 && n == TVMIX_TITLES) {
    M.message = "TV Mix supports up to {count} titles.";
    return;
  }
  if (mode == TVMIX_OFF) {
    memmove(updated + idx, updated + idx + 1, (size_t)(n - idx - 1) * sizeof *updated);
    n--;
  } else {
    if (idx < 0)
      idx = n++;
    updated[idx] = M.rows[row].title;
    updated[idx].mode = mode;
  }
  cJSON *node = tvmix_write(updated, n);
  if (!node || !store_set_node(TVMIX_KEY, node)) {
    M.message = "TV Mix could not be saved.";
    return;
  }
  memcpy(M.selected, updated, sizeof M.selected);
  M.nselected = n;
  M.message = NULL;
}

static unsigned random_value(void) {
  unsigned v = (unsigned)rand();
  plat_random(&v, sizeof v);
  return v;
}

static void on_meta(cJSON *meta, void *ud) {
  uintptr_t token = (uintptr_t)ud;
  int i = (int)(token % TVMIX_TITLES);
  if (app_overlay != &editor || M.scope != store_scope_serial() || !M.building ||
      token / TVMIX_TITLES != M.generation || M.state[i] != WAITING)
    return;
  const TvMixTitle *title = &M.selected[i];
  tvmix_collect(&M.pools[i], title, lib_get(title->id), js_arr(meta, "videos"), time(NULL), random_value);
  M.state[i] = DONE;
  M.pending--;
}

static void play_mix(void) {
  if (partyapp_active()) {
    M.message = "Leave Watch Together to play TV Mix.";
    return;
  }
  if (!M.nselected) {
    M.message = "Choose at least one series or anime.";
    return;
  }
  M.message = "Finding episodes…";
  M.building = 1;
  M.requested = M.pending = 0;
  memset(M.state, 0, sizeof M.state);
  memset(M.pools, 0, sizeof M.pools);
  M.deadline = app_now() + 20;
  M.generation++;
}

static void tick(float dt) {
  (void)dt;
  if (M.scope != store_scope_serial()) {
    close_editor();
    return;
  }
  if (!M.building)
    return;
  if (app_now() < M.deadline) {
    if (M.requested < M.nselected && M.pending < LOAD_PARALLEL) {
      int i = M.requested++;
      const TvMixTitle *title = &M.selected[i];
      M.state[i] = WAITING;
      M.pending++;
      sb_meta(title->type, title->id, on_meta, (void *)(M.generation * TVMIX_TITLES + (unsigned)i));
    }
    if (M.requested < M.nselected || M.pending)
      return;
  }
  M.building = 0;
  M.message = NULL;
  if (partyapp_active()) {
    M.message = "Leave Watch Together to play TV Mix.";
    return;
  }
  TvMixQueue queue = { 0 };
  tvmix_interleave(&queue, M.selected, M.pools, M.nselected);
  if (!queue.count) {
    M.message = "No eligible episodes. Check each title’s mode or try again.";
    return;
  }
  if (!player_tvmix(&queue)) {
    M.message = "TV Mix could not be opened.";
    return;
  }
  for (int i = 0; i < M.nselected; i++)
    if (!M.pools[i].count) {
      toast(T("Some titles had no eligible episodes."), 4500, NULL);
      break;
    }
  close_editor();
}

static void focus(int where, int unused) {
  (void)unused;
  if (app_overlay != &editor || where < PLAY || where >= FIRST_TITLE + M.count)
    return;
  M.focus = where;
  if (where >= FIRST_TITLE) {
    int row = where - FIRST_TITLE;
    if (row < M.scroll)
      M.scroll = row;
    else if (row >= M.scroll + M.visible)
      M.scroll = row - M.visible + 1;
  }
}

static void activate(int where, int unused) {
  (void)unused;
  if (app_overlay != &editor || where < PLAY || where >= FIRST_TITLE + M.count)
    return;
  if (M.scope != store_scope_serial() || where == CLOSE) {
    close_editor();
    return;
  }
  if (M.building)
    return;
  focus(where, 0);
  if (where == PLAY)
    play_mix();
  else
    change_mode(where - FIRST_TITLE, 1);
}

static int key(int k) {
  if (k == K_BACK || k == K_EXIT || M.scope != store_scope_serial()) {
    close_editor();
    return 1;
  }
  if (k == K_OK) {
    activate(M.focus, 0);
    return 1;
  }
  if (k == K_DOWN && M.count && M.focus < FIRST_TITLE + M.count - 1)
    focus(M.focus < FIRST_TITLE ? FIRST_TITLE + M.scroll : M.focus + 1, 0);
  else if (k == K_UP && M.focus >= FIRST_TITLE)
    focus(M.focus == FIRST_TITLE ? PLAY : M.focus - 1, 0);
  else if (k == K_LEFT || k == K_RIGHT) {
    if (M.focus < FIRST_TITLE)
      focus(k == K_LEFT ? PLAY : CLOSE, 0);
    else if (!M.building)
      change_mode(M.focus - FIRST_TITLE, k == K_LEFT ? -1 : 1);
  }
  return 1;
}

static void button(float x, float y, float w, float h, const char *label, int field) {
  int focused = M.focus == field;
  uint32_t ink;
  if (field == PLAY) {
    noir_cta(x, y, w, h, 15, focused, 1);
    ink = focused ? ACC_FG : WHITE_A(250);
  } else {
    noir_pill(x, y, w, h, 15, focused, 0);
    ink = focused ? NOIR_INK : WHITE_A(242);
  }
  text_draw(label, x + w / 2, y + (h - text_line_height(26)) / 2, 26, 700, ink, 0, w - 24, ALIGN_CENTER);
  hit_add(x, y, w, h, focus, activate, field, 0);
}

static void draw(void) {
  const float w = fminf(1120, SB_W - 64), h = fminf(866, SB_H - 58), x = (SB_W - w) / 2, y = (SB_H - h) / 2;
  const float pad = 36, body = w - 2 * pad, row_h = 68, gap = 8, header = y + 178;
  int rtl = app_rtl(), align = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float leading = rtl ? x + w - pad : x + pad;
  M.visible = (int)fmaxf(1, floorf((h - 265) / row_h));
  int max_scroll = M.count > M.visible ? M.count - M.visible : 0;
  if (M.scroll > max_scroll)
    M.scroll = max_scroll;
  noir_scrim(0.76f);
  hit_shield(0, 0, SB_W, SB_H);
  noir_card_frame(NULL, x, y, w, h, 30);
  text_draw(T("TV Mix"), leading, y + 25, 42, TEXT_DISPLAY, WHITE_A(255), -0.8f, body, align);
  text_draw(T(M.count ? "Choose how each saved series or anime plays." : "Save a series or anime to My List to add it here."),
            leading, y + 79, 25, 400, WHITE_A(205), 0, body, align);
  float play_w = fminf(290, body * 0.6f), close_w = (body - play_w - 12) * 0.5f;
  float play_x = rtl ? leading - play_w : leading;
  float close_x = rtl ? play_x - 12 - close_w : play_x + play_w + 12;
  button(play_x, y + 117, play_w, 48, T("Play TV Mix"), PLAY);
  button(close_x, y + 117, close_w, 48, T("Close"), CLOSE);
  noir_divider(x + pad, y + 170, body, 0.85f);
  static const char *const modes[] = { "Off", "Sequential · Unwatched", "Shuffle · Rewatch" };
  for (int i = M.scroll; i < M.count && i < M.scroll + M.visible; i++) {
    float ry = header + (i - M.scroll) * row_h, mode_w = body * 0.43f;
    float mode_x = rtl ? x + pad + 10 : x + w - pad - 10 - mode_w;
    int field = i + FIRST_TITLE, on = M.focus == field, s = selected(&M.rows[i].title);
    noir_pill(x + pad, ry, body, row_h - gap, 14, on, s >= 0 && !on);
    text_draw(M.rows[i].name, leading + (rtl ? -16 : 16), ry + 13, 28, 700, on ? NOIR_INK : WHITE_A(248),
              0, body - mode_w - 36, align);
    gfx_rrect(mode_x, ry + 8, mode_w, row_h - gap - 16, 10,
              on ? RGBA(10, 14, 23, 34) : s >= 0 ? RGBA(255, 255, 255, 26) : RGBA(255, 255, 255, 10));
    text_draw(T(modes[s < 0 ? TVMIX_OFF : M.selected[s].mode]), mode_x + mode_w / 2, ry + 15, 24, 650,
              on ? NOIR_INK : WHITE_A(s >= 0 ? 246 : 185), 0, mode_w - 14, ALIGN_CENTER);
    hit_add(x + pad, ry, body, row_h - gap, focus, activate, field, 0);
  }
  if (max_scroll) {
    float full = M.visible * row_h - gap, knob = full * M.visible / M.count;
    float bx = rtl ? x + pad - 12 : x + w - pad + 8;
    gfx_rrect(bx, header, 4, full, 2, WHITE_A(24));
    gfx_rrect(bx, header + (full - knob) * M.scroll / max_scroll, 4, knob, 2, ACC2);
  }
  if (M.message) {
    char count[16];
    snprintf(count, sizeof count, "%d", TVMIX_TITLES);
    const char *message = strstr(M.message, "{count}") ? T1(M.message, "count", count) : T(M.message);
    text_draw(message, leading, y + h - 49, 25, 500, WHITE_A(226), 0, body, align);
  }
}

static Screen editor = { .key = key, .tick = tick, .draw = draw, .instantClose = 1 };

void tvmix_show(void) {
  if (app_overlay == &editor)
    return;
  free(M.rows);
  uintptr_t generation = M.generation + 1;
  memset(&M, 0, sizeof M);
  M.generation = generation;
  M.scope = store_scope_serial();
  M.visible = 1;
  load_rows();
  app_overlay = &editor;
}
