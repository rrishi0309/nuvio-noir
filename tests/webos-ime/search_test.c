/* Use the TV Search screen and text buffer, substituting only the panel, clock,
   input and data providers. No UI renderer, accounts or outbound traffic. */
#include <assert.h>
#define SB_IME_TEST 1
#define SB_SEARCH_TEST 1
static int supported = 1, panels, reshows;
static void reshow_panel(void) {
  ++reshows;
}
static int show_panel(void) {
  ++panels;
  return supported;
}
static void close_panel(void) {}
#include "../../src/platform/webos/search_ime.c"
#include "../../src/screens/search.c"

Scr SCR = SCR_SEARCH;
TopNav topNav;
Screen *app_overlay;
SDL_bool SDL_IsTextInputActive(void) { return SDL_FALSE; }
unsigned anim_moves;
static int rtl, saves, phoneSeq, scope = 1, requests, opens;
static const char *phoneText;
static double now = 1;
static void *suggestToken, *catToken;
double app_now(void) {
  return now;
}
int plat_mem_total_mb(void) {
  return 2048;
}
unsigned store_scope_serial(void) {
  return scope;
}
const char *store_get(const char *key, const char *fallback) {
  return fallback;
}
cJSON *store_node(const char *key) {
  return NULL;
}
void store_set(const char *key, const char *value) {}
int store_set_node(const char *key, cJSON *node) {
  assert(!strcmp(key, "searchHistory"));
  ++saves;
  cJSON_Delete(node);
  return 1;
}
void app_glow_kick(void) {}
void topnav_leave(void) {
  topNav.active = 0;
}
void topnav_focus(void) {
  topNav.active = 1;
}
void nudge_start(Nudge *n, int k) {}
int app_rtl(void) {
  return rtl;
}
int app_mirror_key(int k) {
  return !rtl ? k : k == K_LEFT ? K_RIGHT : k == K_RIGHT ? K_LEFT : k;
}
void app_open_item(const Item *it) {
  assert(!strcmp(it->id, "tt1"));
  ++opens;
}
int form_touch(void) {
  return 0;
}
int httpd_search_extend(const char *url) {
  return 1;
}
int httpd_url(const char *suffix, char *out, size_t cap) {
  return 1;
}
int httpd_typed(int since, char *out, size_t cap) {
  if (out && phoneSeq > since)
    snprintf(out, cap, "%s", phoneText);
  return phoneSeq;
}
void itemlist_clear(ItemList *list) {
  free(list->items);
  *list = (ItemList){ 0 };
}
void itemlist_free(ItemList *list) {
  if (list)
    itemlist_clear(list);
  free(list);
}
const char *sb_poster_of(const Item *it, char *buf, size_t cap) {
  return "";
}
unsigned net_get_bg(const char *url, int timeoutMs, NetCb cb, void *ud) {
  return 1;
}
void net_cancel(unsigned id) {}
void net_link_reset(void) {}
int best_on(void) {
  return 0;
}
void player_choose_best(const char *type, const char *id, const char *vid) {}
void streams_show(const char *type, const char *id, const char *vid, const char *title, const char *label) {}
int text_line_height(int px) {
  return px * 5 / 4;
}
int sb_search_defs(const char *q, CatalogDef *out, int max) {
  assert(max >= 1);
  *out = (CatalogDef){ 0 };
  snprintf(out->url, sizeof out->url, "https://fixture.invalid/catalog");
  snprintf(out->type, sizeof out->type, "movie");
  return 1;
}
unsigned sb_suggest(const char *q, void (*cb)(ItemList *, char[6][128], int, void *), void *ud) {
  assert(cb == on_sug);
  suggestToken = ud;
  return ++requests;
}
unsigned sb_search_catalog(const char *url, const char *type, int n, int bg, void (*cb)(ItemList *, int, void *),
                           void *ud) {
  assert(cb == on_cat);
  catToken = ud;
  return ++requests;
}
static ItemList *result(const char *id, const char *name) {
  ItemList *list = calloc(1, sizeof *list);
  list->n = 1;
  list->items = calloc(1, sizeof(Item));
  snprintf(list->items->id, sizeof list->items->id, "%s", id);
  snprintf(list->items->type, sizeof list->items->type, "movie");
  snprintf(list->items->name, sizeof list->items->name, "%s", name);
  return list;
}
static int press(int k) {
  return search_ime_key(k, 0) || key(k);
}
int main(void) {
  enter(NULL);
  assert(!webos_ime_active() && S.zone == QUERY_FIELD);
  search_open_keyboard();
  assert(press(K_OK) && panels == 1 && webos_ime_active());
  panel_state(1, now);
  ime_key(0xff0d, now);
  ime_tick();
  assert(webos_ime_active() && !requests && !saves);
  panel_leave(now + .05);
  now += .35;
  ime_tick();
  assert(webos_ime_active() && panels == 2 && !requests && !saves);
  panel_state(1, now);
  assert(press(K_DOWN) && S.zone == QUERY_FIELD);
  panel_state(0, now);
  ime_tick();
  now += 3;
  ime_tick();
  assert(webos_ime_active());
  insert_text("Odyssey");
  panel_state(1, now);
  ime_key(0xff0d, now);
  ime_tick();
  assert(!webos_ime_active() && S.focusResults && requests == 2 && saves == 1);
  assert(press(K_OK) && panels == 2 && !opens);
  now += .3;
  on_cat(result("tt1", "Odyssey"), 0, catToken);
  assert(focused() && !strcmp(focused()->id, "tt1"));
  on_sug(result("tt2", "Odyssey 2"), NULL, 0, suggestToken);
  assert(S.ri == 0 && !strcmp(focused()->id, "tt1") && S.items.n == 2); /* what comes later goes behind it */
  assert(press(K_OK) && opens == 1 && saves == 1);
  leave();
  enter(NULL);
  assert(focused() && S.ri == 0 && !webos_ime_active());
  assert(press(K_BACK) && S.zone == QUERY_FIELD);
  query_activate(0, 0);
  assert(webos_ime_active() && !strcmp(input.text, "Odyssey"));
  panel_state(1, now);
  insert_text(" 3");
  now += 1;
  assert(press(K_BACK) && !webos_ime_active() && !strcmp(S.q, "Odyssey 3"));
  assert(press(K_BACK) && search_ime_key(K_BACK, 1));
  now += .3;
  assert(!press(K_BACK));
  assert(press(K_OK) && webos_ime_active());
  panel_state(1, now);
  now += .3;
  assert(press(K_OK) && S.focusResults);
  now += .3;
  assert(press(K_OK) && webos_ime_active());
  on_cat(result("tt3", "Odyssey 3"), 0, catToken);
  assert(!focused() && S.zone == QUERY_FIELD);
  assert(press(K_YELLOW) && !webos_ime_active() && show_keys());
  assert(press(K_YELLOW) && S.zone == QUERY_FIELD);
  /* A keyboard plugged into the TV: Enter after typing searches. It used to open the LG keyboard over the results. */
  int shown = panels, asked = requests, kept = saves;
  text_in("Du");
  text_in("ne");
  assert(S.zone == QUERY_FIELD && kbTyped);
  assert(press(K_OK) && !webos_ime_active() && panels == shown);
  assert(!strcmp(S.q, "Odyssey 3Dune") && S.focusResults && requests == asked + 2 && saves == kept + 1);
  S.focusResults = 0;
  assert(press(K_OK) && webos_ime_active() && panels == shown + 1); /* pressed again it is the box's own OK */
  /* While the LG keyboard is up nobody is done typing, however long the pause */
  insert_text(" 2");
  ime_tick();
  assert(!strcmp(S.q, "Odyssey 3Dune 2") && !S.whole);
  now += 30;
  assert(!typing_done());
  ime_key(0xff0d, now);
  ime_tick();
  assert(typing_done() && S.whole);
  S.focusResults = 0;
  now += .3;
  supported = 0;
  assert(press(K_OK) && !webos_ime_active() && show_keys());
  text_in("X");
  assert(kbTyped && S.q[0]);
  int beforeClear = saves;
  key_activate(NK + 2, 0);
  assert(!S.q[0] && !kbTyped && saves == beforeClear);
  text_in("AB");
  key_activate(NK + 1, 0);
  assert(!strcmp(S.q, "A") && !kbTyped && saves == beforeClear);
  remote_keys(0, 0);
  supported = 1;
  query_clear(0, 0);
  rtl = 1;
  assert(press(app_mirror_key(K_LEFT)) && S.zone == HISTORY);
  assert(press(K_BACK) && S.zone == QUERY_FIELD);
  rtl = 0;
  phoneText = "Odyssey";
  phoneSeq++;
  now += 1;
  search_open_keyboard();
  phone_tick();
  assert(!webos_ime_active() && focused() && !strcmp(S.q, "Odyssey"));
  /* A phone submission replaces the grid, even if the old and new titles overlap. */
  phoneText = "Odys";
  phoneSeq++;
  now += 1;
  phone_tick();
  assert(!focused() && S.focusResults && !S.items.n && !S.nsug);
  on_cat(result("tt9", "Odysseus"), 0, catToken);
  assert(focused() && !strcmp(focused()->id, "tt9"));
  leave();
  phoneText = "stale";
  phoneSeq++;
  enter(NULL);
  phone_tick();
  assert(!strcmp(S.q, "Odys"));
  char names[6][128] = { "Odysseus returns" };
  on_sug(result("tt10", "Odysseus returns"), names, 1, suggestToken);
  S.zone = 1;
  S.si = 0;
  assert(press(K_OK) && !strcmp(S.q, names[0]));
  assert(!S.items.n && !S.nsug && S.focusResults);
  query_clear(0, 0);
  on_cat(result("tt10", "Odysseus returns"), 0, catToken);
  on_sug(result("tt11", "Odysseus"), names, 1, suggestToken);
  assert(!S.q[0] && !S.items.n && !S.nsug && !S.loading && !S.focusResults);
  leave();
  scope++;
  enter(NULL);
  assert(!S.q[0] && !S.items.n && !recent.n);
  recentOff = 1;
  search_open_keyboard();
  insert_text("Private");
  ime_key(0xff0d, now);
  ime_tick();
  assert(!recent.n && S.focusResults);
  on_cat(NULL, 0, catToken);
  on_sug(NULL, NULL, 0, suggestToken);
  assert(S.allFailed && !S.loading && !S.focusResults);
  leave();
  now += 1;
  search_open_keyboard();
  panel_state(1, now);
  panel_leave(now);
  int count = panels;
  assert(press(K_BACK) && !webos_ime_active());
  now += 1;
  ime_tick();
  assert(panels == count);
  search_open_keyboard();
  panel_state(1, now);
  panel_leave(now);
  leave();
  now += 1;
  ime_tick();
  assert(!webos_ime_active() && panels == count + 1);
  puts("TV Search opening, return, dictation, delayed replies, fallback, RTL and phone handoff passed");
}
