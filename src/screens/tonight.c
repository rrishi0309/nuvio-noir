#include "screens/tonight.h"
#include "core/app.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/keys.h"
#include "core/movieguests.h"
#include "core/prof.h"
#include "core/reltime.h"
#include "core/store.h"
#include "core/tonight.h"
#include "platform/plat.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/icon.h"
#include "ui/text.h"
#include "ui/img.h"
#include "ui/widgets.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SLOTS = 16, DEFAULT_SLOT = 3, VISIBLE_GUESTS = 6, LOOKUPS = 12 };
enum { FINISH, GENRE, GROUP, SHARE, PICK, OPEN, CLOSE, ROWS };
enum { NONE, NO_MATCH, NO_OTHER, GROUP_CHANGED, GROUP_UNAVAILABLE };
enum { GUEST_IDLE, GUEST_LIST, GUEST_PICK, GUEST_OPEN, GUEST_PLAY };
enum { DONE = -1 };

static Screen sheet;
static unsigned visit;
static uintptr_t guestRequest;
static struct {
  unsigned scope;
  int profile, next;
} lookup;
static struct {
  unsigned scope, library, metadata, visit;
  int profile, focus, slot, genre, notice;
  int start; /* where the first pick is looked for: another place in the list every visit */
  int group, guestFocus, guestTop, groupBlocked;
  int guestAction, guestsConfirmed;
  uintptr_t guestRequest;
  int n, scan, scanCount, asked, waiting, share, canShare;
  int ng, ns, guestCap, *selected;
  MovieGuest *guests;
  TonightGenres *guestMasks;
  TonightMovie *movies;
  char (*ids)[64];
  char result[64];
  time_t firstFinish;
  double opened, nextGuests;
} C;
typedef struct {
  unsigned visit;
  char id[64];
} Pending;
static Pending pending[2];

static void dismiss(void) {
  if (app_overlay == &sheet)
    app_overlay = NULL;
  free(C.movies);
  free(C.ids);
  free(C.guests);
  free(C.selected);
  free(C.guestMasks);
  memset(&C, 0, sizeof C);
}
static int active(void) {
  if (app_overlay != &sheet) {
    if (C.visit)
      dismiss();
    return 0;
  }
  if (SCR != SCR_LIB || C.scope != store_scope_serial() || C.profile != prof_current() || !sb_signed_in()) {
    dismiss();
    return 0;
  }
  return 1;
}

static int index_of(const char *id) {
  for (int i = 0; i < C.n; i++)
    if (!strcmp(C.ids[i], id))
      return i;
  return -1;
}
static void clear_result(void) {
  C.result[0] = 0;
  C.notice = NONE;
  if (C.focus == OPEN)
    C.focus = PICK;
}

static void collect(void) {
  const cJSON *library = lib_all(), *row;
  int count = cJSON_GetArraySize(library);
  TonightMovie *movies = count ? calloc((size_t)count, sizeof *movies) : NULL;
  char (*ids)[64] = count ? malloc((size_t)count * sizeof *ids) : NULL;
  if (count && (!movies || !ids)) {
    free(movies);
    free(ids);
    return;
  }
  int n = 0;
  cJSON_ArrayForEach(row, library) {
    if (!tonight_saved(row))
      continue;
    const char *id = js_str(row, "_id", "");
    strcpy(ids[n], id);
    tonight_read(movies + n, row, sb_meta_cached("movie", id));
    n++;
  }
  /* Append movies that can inform sharing but cannot be picked. */
  int scanCount = n;
  cJSON_ArrayForEach(row, library)
    if (tonight_taste_source(row) && !tonight_saved(row) && !tonight_genres(row))
      strcpy(ids[scanCount++], js_str(row, "_id", ""));
  free(C.movies);
  free(C.ids);
  C.movies = movies;
  C.ids = ids;
  C.n = n;
  C.library = lib_version();
  C.metadata = sb_meta_version();
  C.scanCount = scanCount;
  C.scan = 0;
}

static void refresh_movies(void) {
  if (C.library != lib_version())
    collect();
  if (C.library != lib_version() || C.metadata == sb_meta_version())
    return;
  /* A disk reply can complete the callback before the addon replaces it. */
  C.metadata = sb_meta_version();
  int i = 0;
  const cJSON *row;
  cJSON_ArrayForEach(row, lib_all()) {
    if (i >= C.n)
      break;
    if (!row->string || strcmp(row->string, C.ids[i]))
      continue;
    const cJSON *meta = sb_meta_cached("movie", C.ids[i]);
    if (meta)
      tonight_read(C.movies + i, row, meta);
    i++;
  }
}

static int guest_index(int id) {
  for (int i = 0; i < C.ng; i++)
    if (C.guests[i].id == id)
      return i;
  return -1;
}
static int selected_index(int id) {
  for (int i = 0; i < C.ns; i++)
    if (C.selected[i] == id)
      return i;
  return -1;
}
static void focus_guest(int id) {
  int i = guest_index(id);
  C.guestFocus = i < 0 ? DONE : id;
  if (C.guestTop > C.ng - VISIBLE_GUESTS)
    C.guestTop = C.ng > VISIBLE_GUESTS ? C.ng - VISIBLE_GUESTS : 0;
  if (i >= 0 && i < C.guestTop)
    C.guestTop = i;
  if (i >= C.guestTop + VISIBLE_GUESTS)
    C.guestTop = i - VISIBLE_GUESTS + 1;
}
static void reserve_guests(int cap) {
  if (cap <= C.guestCap)
    return;
  MovieGuest *guests = calloc((size_t)cap, sizeof *guests);
  int *selected = malloc((size_t)cap * sizeof *selected);
  TonightGenres *masks = calloc((size_t)cap, sizeof *masks);
  if (!guests || !selected || !masks) {
    free(guests);
    free(selected);
    free(masks);
    return;
  }
  if (C.ns)
    memcpy(selected, C.selected, (size_t)C.ns * sizeof *selected);
  free(C.guests);
  free(C.selected);
  free(C.guestMasks);
  C.guests = guests;
  C.selected = selected;
  C.guestMasks = masks;
  C.guestCap = cap;
}
static void refresh_guests(void) {
  C.nextGuests = app_now() + 1;
  reserve_guests(prof_count());
  C.ng = C.guestsConfirmed ? movie_guests(C.guests, C.guestCap) : 0;
  if (C.ng < 0)
    C.ng = 0;
  if (C.ng > C.guestCap)
    C.ng = C.guestCap;
  C.share = movie_sharing();
  C.canShare = movie_can_share();
  int keep = 0;
  for (int i = 0; i < C.ns; i++)
    if (guest_index(C.selected[i]) >= 0)
      C.selected[keep++] = C.selected[i];
  if (keep != C.ns) {
    C.ns = keep;
    clear_result();
    C.groupBlocked = 1;
    C.notice = GROUP_CHANGED;
    C.focus = GROUP;
  }
  focus_guest(C.guestFocus);
  if (C.focus == SHARE && !C.share && !C.canShare)
    C.focus = PICK;
}

static int guest_genres(void) {
  for (int i = 0; i < C.ns; i++) {
    int j = guest_index(C.selected[i]);
    if (j < 0)
      return 0;
    C.guestMasks[i] = 0;
    for (int g = 0; g < C.guests[j].n && g < 6; g++)
      C.guestMasks[i] |= tonight_genre(C.guests[j].genres[g]);
  }
  return 1;
}

static time_t finish(void) {
  return C.firstFinish + C.slot * 1800;
}
static TonightGenres genre(void) {
  return tonight_genre(tonight_genre_name(C.genre));
}
static int current_fits(time_t now) {
  if (!C.result[0] || C.groupBlocked)
    return 0;
  refresh_movies();
  int i = index_of(C.result);
  const cJSON *row = lib_get(C.result);
  if (i < 0 || !tonight_saved(row) || !guest_genres())
    return 0;
  return tonight_fits(C.movies + i, now, finish(), genre(), C.guestMasks, C.ns);
}

static void received(cJSON *meta, void *ud) {
  Pending *p = ud;
  unsigned owner = p->visit;
  p->visit = 0;
  if (!active() || owner != C.visit)
    return;
  C.waiting--;
  int i = index_of(p->id);
  const cJSON *row = lib_get(p->id);
  if (meta && i >= 0 && tonight_saved(row))
    tonight_read(C.movies + i, row, meta);
}
static int loading(void) {
  return app_now() - C.opened < 16 &&
         (C.waiting || (C.asked < LOOKUPS && C.scan < C.scanCount && (C.n || (C.canShare && !C.share))));
}
static void tick(float dt) {
  (void)dt;
  if (!active())
    return;
  refresh_movies();
  if (!C.guestAction && app_now() >= C.nextGuests) {
    refresh_guests();
    if (C.result[0] && !current_fits(time(NULL)))
      clear_result();
  }
  if (!loading() || C.asked >= LOOKUPS || C.scan >= C.scanCount)
    return;
  Pending *request = NULL;
  for (size_t i = 0; i < sizeof pending / sizeof *pending; i++)
    if (!pending[i].visit) {
      request = pending + i;
      break;
    }
  if (!request)
    return;
  while (C.scan < C.scanCount) {
    int i = lookup.next % C.scanCount;
    lookup.next = (i + 1) % C.scanCount;
    C.scan++;
    if (i >= C.n && (!C.canShare || C.share))
      continue;
    if (sb_meta_cached("movie", C.ids[i]))
      continue;
    request->visit = C.visit;
    strcpy(request->id, C.ids[i]);
    C.asked++;
    C.waiting++;
    sb_meta("movie", request->id, received, request);
    break;
  }
}

static void pick(void) {
  if (C.groupBlocked)
    return;
  refresh_movies();
  if (!guest_genres())
    return;
  time_t now = time(NULL);
  if (C.result[0] && !current_fits(now))
    clear_result();
  int last = index_of(C.result), from = last >= 0 || !C.n ? last : C.start % C.n;
  while (1) {
    int i = last < 0 && from >= 0 && tonight_fits(C.movies + from, now, finish(), genre(), C.guestMasks, C.ns)
                ? from : tonight_choose(C.movies, C.n, from, now, finish(), genre(), C.guestMasks, C.ns);
    if (i < 0) {
      C.notice = last >= 0 ? NO_OTHER : NO_MATCH;
      return;
    }
    const cJSON *row = lib_get(C.ids[i]);
    if (!tonight_saved(row)) {
      C.movies[i].minutes = 0;
      continue;
    }
    strcpy(C.result, C.ids[i]);
    C.notice = NONE;
    return;
  }
}

static void open_pick(int play) {
  if (!C.result[0])
    return;
  if (!current_fits(time(NULL))) {
    clear_result();
    C.notice = NO_MATCH;
    return;
  }
  Item item;
  sb_fill_item(&item, lib_get(C.result), "movie");
  strcpy(item.id, C.result);
  dismiss();
  if (play)
    app_play_from_start(&item);
  else
    app_open_item(&item);
}

static void guests_confirmed(int ok, const char *error, void *ud) {
  (void)error;
  if (!active() || (uintptr_t)ud != C.guestRequest || !C.guestAction)
    return;
  int action = C.guestAction;
  C.guestAction = GUEST_IDLE;
  C.guestsConfirmed = ok;
  refresh_guests();
  if (!ok) {
    C.notice = GROUP_UNAVAILABLE;
    return;
  }
  if (action == GUEST_LIST) {
    focus_guest(C.ng ? C.guests[0].id : DONE);
  } else if (!C.groupBlocked) {
    if (action == GUEST_PICK)
      pick();
    else
      open_pick(action == GUEST_PLAY);
  }
}

static void confirm_guests(int action) {
  C.guestAction = action;
  C.guestRequest = ++guestRequest;
  movie_confirm_guests(guests_confirmed, (void *)C.guestRequest);
}

static int enabled(int row) {
  return row != SHARE ? (row != OPEN || C.result[0]) : C.share || C.canShare;
}
static void change(int row, int dir, int wrap) {
  time_t now = time(NULL);
  if (row == FINISH) {
    if (C.firstFinish + (SLOTS - 1) * 1800 <= now) {
      C.firstFinish = tonight_first_finish(now);
      C.slot = DEFAULT_SLOT;
      clear_result();
      return;
    }
    int first = 0;
    while (C.firstFinish + first * 1800 <= now)
      first++;
    int slot = C.slot + dir;
    if (slot < first || slot >= SLOTS) {
      if (!wrap && C.slot >= first)
        return;
      slot = dir > 0 && C.slot >= first ? first : SLOTS - 1;
      if (C.slot < first)
        slot = first;
    }
    if (C.slot == slot)
      return;
    C.slot = slot;
  } else {
    int next = C.genre + dir;
    if (!tonight_genre_name(next)) {
      if (!wrap)
        return;
      next = 0;
    }
    C.genre = next;
  }
  clear_result();
}

static void toggle_guest(int id) {
  if (C.guestAction)
    return;
  refresh_guests();
  if (id == DONE) {
    C.group = C.groupBlocked = 0;
    C.focus = GROUP;
    if (C.notice == GROUP_CHANGED || C.notice == GROUP_UNAVAILABLE)
      C.notice = NONE;
    return;
  }
  if (guest_index(id) < 0)
    return;
  focus_guest(id);
  int i = selected_index(id);
  if (i >= 0) {
    C.ns--;
    memmove(C.selected + i, C.selected + i + 1, (size_t)(C.ns - i) * sizeof C.selected[0]);
  } else if (C.ns < C.guestCap)
    C.selected[C.ns++] = id;
  clear_result();
}
static void activate(int row) {
  if ((C.guestAction && row != CLOSE) || !enabled(row))
    return;
  switch (row) {
  case FINISH:
  case GENRE:
    change(row, 1, 1);
    break;
  case GROUP:
    C.group = 1;
    C.guestTop = 0;
    C.guestFocus = DONE;
    if (C.notice == GROUP_UNAVAILABLE)
      C.notice = NONE;
    confirm_guests(GUEST_LIST);
    break;
  case SHARE:
    if (!movie_share(!movie_sharing()))
      toast(T("Could not change genre sharing."), 2400, NULL);
    refresh_guests();
    break;
  case PICK:
    if (C.ns && !C.groupBlocked)
      confirm_guests(GUEST_PICK);
    else
      pick();
    break;
  case OPEN:
    if (C.ns)
      confirm_guests(GUEST_OPEN);
    else
      open_pick(0);
    break;
  case CLOSE:
    dismiss();
    break;
  }
}

static int key(int k) {
  if (!active())
    return 1;
  if (k == K_EXIT) {
    dismiss();
  } else if (C.group) {
    if (k == K_BACK) {
      C.group = 0;
      C.guestAction = GUEST_IDLE;
    } else if (C.guestAction) {
      return 1;
    } else if (k == K_OK) {
      toggle_guest(C.guestFocus);
    } else if (k == K_UP || k == K_DOWN) {
      int i = C.guestFocus == DONE ? C.ng : guest_index(C.guestFocus);
      i += k == K_UP ? -1 : 1;
      if (i >= 0 && i <= C.ng)
        focus_guest(i == C.ng ? DONE : C.guests[i].id);
    }
  } else if (k == K_BACK) {
    dismiss();
  } else if (C.guestAction) {
    return 1;
  } else if (k == K_UP || k == K_DOWN) {
    int step = k == K_UP ? -1 : 1;
    int row = C.focus + step;
    while (row >= 0 && row < ROWS && !enabled(row))
      row += step;
    if (row >= 0 && row < ROWS)
      C.focus = row;
  } else if (k == K_OK) {
    activate(C.focus);
  } else if (k == K_PLAY && C.result[0]) {
    if (C.ns)
      confirm_guests(GUEST_PLAY);
    else
      open_pick(1);
  } else if ((k == K_LEFT || k == K_RIGHT) && (C.focus == FINISH || C.focus == GENRE)) {
    change(C.focus, k == K_LEFT ? -1 : 1, 0);
  }
  return 1;
}

static void hover(int row, int step) {
  (void)step;
  if (active() && !C.group && !C.guestAction && enabled(row))
    C.focus = row;
}
static void click(int row, int step) {
  if (!active() || C.group || (C.guestAction && row != CLOSE) || !enabled(row))
    return;
  C.focus = row;
  if (step)
    change(row, step, 0);
  else
    activate(row);
}
static void guest_hover(int id, int unused) {
  (void)unused;
  if (active() && C.group && !C.guestAction && (id == DONE || guest_index(id) >= 0))
    focus_guest(id);
}
static void guest_click(int id, int unused) {
  (void)unused;
  if (active() && C.group)
    toggle_guest(id);
}
static void back_click(int unused, int unused2) {
  (void)unused;
  (void)unused2;
  key(K_BACK);
}
static void guest_page(int step, int unused) {
  (void)unused;
  if (!active() || !C.group || C.guestAction || C.ng <= VISIBLE_GUESTS)
    return;
  int top = C.guestTop + step * VISIBLE_GUESTS;
  if (top < 0)
    top = 0;
  if (top > C.ng - VISIBLE_GUESTS)
    top = C.ng - VISIBLE_GUESTS;
  C.guestTop = top;
  focus_guest(C.guests[top].id);
}

static float x_at(float x, float w) {
  return app_rtl() ? SB_W - x - w : x;
}
static void text(const char *label, float x, float y, float w, int px, int weight, uint32_t ink) {
  text_draw(label, x_at(x, 0), y, px, weight, ink, 0, w, ALIGN_START);
}
static void wrap(const char *label, float x, float y, float w, int lines, int px, uint32_t ink) {
  text_draw_wrapped(label, x_at(x, 0), y, w, lines, px, 500, ink, 0, ALIGN_START, px * 1.35f);
}
static const char *clock_label(time_t now, time_t at, char buf[48]) {
  struct tm local, today;
  if (!localtime_r(&at, &local) || !localtime_r(&now, &today))
    return "";
  sb_fmt_clock(&local, !strcmp(i18n_lang(), "en"), buf, 48);
  if (local.tm_year != today.tm_year || local.tm_yday > today.tm_yday)
    return T1("Tomorrow at {t}", "t", buf);
  return buf;
}

static void arrow(int row, int dir, float x, float y, int sel) {
  float hx = x_at(x, 48);
  int k = app_mirror_key(dir < 0 ? K_LEFT : K_RIGHT);
  icon_draw(k == K_LEFT ? "k_left" : "k_right", hx + 9, y + 16, 30, sel ? NOIR_INK : WHITE_A(216));
  hit_add(hx, y, 48, 62, hover, click, row, dir);
}
static void row_draw(int row, const char *label, const char *value, float y) {
  float x = 266, w = 580;
  int sel = C.focus == row;
  int cta = row == PICK || row == OPEN;
  int selector = row == FINISH || row == GENRE;
  float labelWidth = !value ? w - 40 : selector ? 230 : 340;
  int labelPx = 26;
  while (labelPx > 20 && text_width(label, labelPx, 600, 0) > labelWidth)
    labelPx--;
  if (cta)
    noir_cta(x_at(x, w), y, w, 62, 16, sel, 1);
  else
    noir_pill(x_at(x, w), y, w, 62, 16, sel, 0);
  hit_add(x_at(x, w), y, w, 62, hover, click, row, 0);
  uint32_t labelInk;
  if (cta) {
    labelInk = sel ? ACC_FG : WHITE_A(250);
  } else {
    labelInk = sel ? NOIR_INK : WHITE_A(246);
  }
  text(label, x + 20, y + 31 - text_line_height(labelPx) / 2.0f, labelWidth, labelPx, cta ? 700 : 600, labelInk);
  if (value) {
    float right = x + w - (selector ? 57 : 20);
    float valueWidth = selector ? 213 : 176;
    int px = 25;
    while (px > 18 && text_width(value, px, 550, 0) > valueWidth)
      px--;
    text_draw(value, x_at(right, 0), y + 31 - text_line_height(px) / 2.0f,
              px, 550, sel ? NOIR_INK_SUB : WHITE_A(214), 0, valueWidth, ALIGN_END);
  }
  if (selector) {
    arrow(row, -1, x + 259, y, sel);
    arrow(row, 1, x + w - 50, y, sel);
  }
}

static void draw_guests(void) {
  float x = 486, w = 948, y = 296;
  text(T("Watch with"), x, y - 52, w, 31, TEXT_DISPLAY, WHITE_A(252));
  if (C.guestAction) {
    wrap(T("Checking profile locks…"), x, y + 16, w, 3, 27, WHITE_A(216));
    return;
  }
  if (C.notice == GROUP_UNAVAILABLE)
    wrap(T("Couldn’t check profile locks. Try again."), x, y + 16, w, 3, 27, WHITE_A(216));
  else if (!C.ng)
    wrap(T("No other profiles are available for a joint pick."), x, y + 16, w, 3, 27, WHITE_A(216));
  for (int i = C.guestTop; i < C.ng && i < C.guestTop + VISIBLE_GUESTS; i++) {
    int id = C.guests[i].id;
    int sel = C.guestFocus == id;
    int chosen = selected_index(id) >= 0;
    float ry = y + (i - C.guestTop) * 71;
    noir_pill(x_at(x, w), ry, w, 62, 16, sel, chosen && !sel);
    text(C.guests[i].name, x + 22, ry + 15, w - 100, 28, sel ? 650 : 550, sel ? NOIR_INK : WHITE_A(246));
    if (chosen) {
      uint32_t chk = sel ? NOIR_INK : ACC2;
      icon_draw("check", x_at(x + w - 64, 32), ry + 15, 32, chk);
    }
    hit_add(x_at(x, w), ry, w, 62, guest_hover, guest_click, id, 0);
  }
  if (C.ng > VISIBLE_GUESTS) {
    char page[40];
    snprintf(page, sizeof page, "%d–%d / %d", C.guestTop + 1, C.guestTop + VISIBLE_GUESTS, C.ng);
    text(page, x, 745, w - 132, 22, 500, WHITE_A(190));
    for (int step = -1; step <= 1; step += 2) {
      int available = step < 0 ? C.guestTop > 0 : C.guestTop + VISIBLE_GUESTS < C.ng;
      float bx = x_at(x + w - (step < 0 ? 118 : 52), 52);
      gfx_rrect(bx, 730, 52, 49, 12, WHITE_A(available ? 24 : 9));
      icon_draw(step < 0 ? "k_up" : "k_down", bx + 12, 741, 28, WHITE_A(available ? 230 : 80));
      if (available)
        hit_act(bx, 730, 52, 49, guest_page, step, 0);
    }
  }
  int doneSel = C.guestFocus == DONE;
  noir_cta(x_at(x, w), 796, w, 62, 16, doneSel, 1);
  uint32_t doneInk = doneSel ? ACC_FG : WHITE_A(250);
  text(T("Done"), x + 22, 811, w - 44, 26, 700, doneInk);
  hit_add(x_at(x, w), 796, w, 62, guest_hover, guest_click, DONE, 0);
}

static void draw(void) {
  if (!active())
    return;
  hit_act(0, 0, SB_W, SB_H, back_click, 0, 0);
  noir_scrim(0.78f);
  noir_card_frame(NULL, 220, 120, 1480, 840, 34);
  hit_shield(220, 120, 1480, 840);
  text_draw(T("Pick for tonight"), x_at(266, 0), 154, 44, TEXT_DISPLAY, WHITE_A(255), -0.8f, 1388, ALIGN_START);
  noir_divider(266, 218, 1388, 0.9f);
  if (C.group) {
    draw_guests();
    return;
  }
  time_t now = time(NULL);
  char time[48], count[24];
  snprintf(count, sizeof count, "%d", C.ns);
  row_draw(FINISH, T("Finish by"), clock_label(now, finish(), time), 246);
  row_draw(GENRE, T("Genre"), T(tonight_genre_name(C.genre)), 320);
  row_draw(GROUP, T("Watch with"), C.ns ? T1("{n} selected", "n", count) : T("Just me"), 394);
  if (enabled(SHARE))
    row_draw(SHARE, T("Share my genres"), C.share ? T("On") : T("Off"), 468);
  row_draw(PICK, C.result[0] ? T("Pick another") : T("Pick a movie"), NULL, 586);
  if (enabled(OPEN))
    row_draw(OPEN, T("Open movie"), NULL, 660);
  row_draw(CLOSE, T("Close"), NULL, 734);

  float x = 904, w = 740;
  float sx = x_at(x, w);
  gfx_rrect_v(sx, 246, w, 476, 24, RGBA(255, 255, 255, 18), RGBA(255, 255, 255, 7));
  gfx_ring(sx, 246, w, 476, 24, 1.2f, WHITE_A(34));
  x += 32;
  w -= 64;
  const cJSON *result = C.result[0] && !C.guestAction ? lib_get(C.result) : NULL;
  if (result && tonight_saved(result)) {
    int i = index_of(C.result);
    int minutes = i >= 0 ? C.movies[i].minutes : 0;
    char duration[64];
    sb_fmt_runtime(minutes, duration, sizeof duration);
    float textW = w;
    const char *pu = js_str(result, "poster", "");
    if (pu[0]) {
      float pw = 184, ph = 276, py = 280;
      float pbox = x_at(x + w - pw, pw);
      GLuint ptex = img_get_shaped(pu, (int)pw, (int)ph, 14, 0);
      gfx_shadow(pbox, py + 12, pw, ph, 14, 28, BLACK_A(150));
      if (!img_shaped_failed(pu, (int)pw, (int)ph, 14, 0))
        ph_picture(ptex, pbox, py, pw, ph, 14, WHITE_A(255));
      else
        ph_surface(pbox, py, pw, ph, 14);
      gfx_ring(pbox, py, pw, ph, 14, 1.2f, WHITE_A(48));
      textW = w - pw - 28;
    }
    gfx_rrect(x_at(x, 42), 274, 42, 4, 2, ACC2);
    wrap(js_str(result, "name", ""), x, 290, textW, 2, 38, WHITE_A(254));
    float dw = fminf(textW, text_width(duration, 24, 650, 0) + 32);
    float dbox = x_at(x, dw);
    gfx_rrect(dbox, 398, dw, 40, 20, col_alpha(ACC2 | 0xff000000u, 0.22f));
    gfx_ring(dbox, 398, dw, 40, 20, 1.0f, col_alpha(ACC2 | 0xff000000u, 0.56f));
    text(duration, x + 16, 418 - text_line_height(24) / 2.0f, dw - 32, 24, 650, WHITE_A(248));
    /* the hour alone, though it may be past midnight: "Ends at Tomorrow at…" is no sentence */
    const char *ends = clock_label(now + 60 * minutes, now + 60 * minutes, time);
    text(T1("Ends at {t}", "t", ends), x, 456, textW, 26, 650, WHITE_A(238));
    noir_divider(x_at(x, textW), 498, textW, 0.65f);
    const char *why = C.ns ? T("Matches a shared genre from each selected profile and fits your finish time.")
                          : C.genre ? T1("Matches {genre} and fits your finish time.", "genre",
                                        T(tonight_genre_name(C.genre)))
                                    : T("Unwatched and fits your finish time.");
    wrap(why, x, 516, textW, 3, 25, WHITE_A(212));
  }
  const char *status = C.guestAction ? T("Checking profile locks…")
                       : C.notice == GROUP_UNAVAILABLE ? T("Couldn’t check profile locks. Try again.")
                       : C.groupBlocked ? T("Your group changed. Choose who’s watching again.")
                       : loading() ? T("Checking saved movies…")
                       : C.notice == NO_OTHER ? T("No other saved movie fits these choices.")
                       : !C.n ? T("Save an unwatched movie to get a pick.")
                       : C.notice == NO_MATCH ? T("No saved movie with a known runtime fits these choices.")
                       : NULL;
  if (status)
    wrap(status, x, result ? 633 : 286, w, 3, 26, WHITE_A(215));
  if (enabled(SHARE))
    wrap(T("Only your taste genres are shared with eligible profiles on this account. You can turn sharing off here at any time."),
         x, 763, w, 4, 24, WHITE_A(190));
}

static Screen sheet = { .key = key, .tick = tick, .draw = draw, .instantClose = 1 };

void tonight_show(void) {
  if (app_overlay || SCR != SCR_LIB || !sb_signed_in())
    return;
  dismiss();
  if (!++visit)
    visit++;
  C.visit = visit;
  C.scope = store_scope_serial();
  C.profile = prof_current();
  if (lookup.scope != C.scope || lookup.profile != C.profile) {
    lookup.scope = C.scope;
    lookup.profile = C.profile;
    lookup.next = 0;
  }
  C.firstFinish = tonight_first_finish(time(NULL));
  C.slot = DEFAULT_SLOT;
  C.guestFocus = DONE;
  unsigned start = 0;
  plat_random(&start, sizeof start);
  C.start = (int)(start >> 1);
  C.opened = app_now();
  collect();
  refresh_guests();
  app_overlay = &sheet;
}
