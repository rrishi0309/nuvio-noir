/* Run the actual Settings key handlers and catalogue builders against synthetic account data. */
#define SB_BOARD_OPTIONS_TEST 1
#include "../../src/screens/board_options.c"
#include "core/channel.h"
#include <assert.h>

static cJSON *state;
static int disableA;
static unsigned scope;
static CatalogDef defs[8];
static ColSet imported;
Screen *app_overlay;
const char *T(const char *en) { return en; }
unsigned store_scope_serial(void) { return scope; }
cJSON *store_node(const char *key) { return cJSON_GetObjectItemCaseSensitive(state, key); }
void store_remove(const char *key) { cJSON_DeleteItemFromObjectCaseSensitive(state, key); }
int store_set_node(const char *key, cJSON *node) {
  store_remove(key);
  return cJSON_AddItemToObject(state, key, node);
}
const char *store_get(const char *key, const char *fallback) {
  if (disableA && !strcmp(key, "adOn_a"))
    return "false";
  return js_str(state, key, fallback);
}
cJSON *anime_addons_merge(cJSON *raw) { return raw; }
int anime_addon_is_local(const cJSON *ad) { return 0; }
const ColSet *colstore(void) { return &imported; }
void board_invalidate(void) {}
static int rebuilt, recents, told;
void board_live_changed(void) { rebuilt++; }
int recent_channels(Item *out, int max) {
  if (recents && max > 0)
    *out = (Item){ .id = "ch", .type = "tv", .name = "Channel" };
  return max < recents ? max : recents;
}
void recent_channels_clear(void) { recents = 0; }
static int withChannels, opened;
int board_live_shortcuts(BoardChoice *out, int cap) {
  if (!withChannels || cap < 1)
    return 0;
  *out = (BoardChoice){ .key = "2:7", .title = "Formula 1" };
  return 1;
}
void board_live_open(const char *id) {
  assert(!strcmp(id, "2:7") && !app_overlay);
  opened++;
}
void board_kinds_stale(void) {}
void toast(const char *msg, int ms, const char *key) {
  assert(!strcmp(msg, "Recent channels cleared"));
  told++;
}

static void test_home(void) {
  state = cJSON_Parse("{\"acctKind\":\"nuvio\",\"addons\":[{\"transportUrl\":\"https://fixture.invalid/private/manifest.json\","
                      "\"manifest\":{\"id\":\"a\",\"name\":\"Fixture\",\"catalogs\":[{\"type\":\"movie\",\"id\":\"first\"},"
                      "{\"type\":\"movie\",\"id\":\"second\"},{\"type\":\"series\",\"id\":\"other\"},"
                      "{\"type\":\"movie\",\"id\":\"gone\"}]}}],\"nvHomeCats\":["
                      "{\"addon_id\":\"a\",\"type\":\"movie\",\"catalog_id\":\"second\",\"custom_title\":\"Mine\",\"order\":1},"
                      "{\"addon_id\":\"a\",\"type\":\"movie\",\"catalog_id\":\"gone\",\"enabled\":false}],"
                      "\"savedCollections\":[{\"name\":\"Pins\",\"items\":[{\"id\":\"a\"}]}]}");
  assert(state);
  cJSON *remote = cJSON_Duplicate(store_node("nvHomeCats"), 1);
  Collection collection = { .id = "import", .title = "Pins", .nfolders = 1 };
  imported = (ColSet){ &collection, 1 };
  load();
  assert(O.n == 6 && O.split == 2 && !strcmp(O.rows[2].title, "Mine"));
  assert(sb_home_defs_all(defs, 8) == 3 && !strcmp(defs[0].title, "Mine"));
  key(K_OK);
  assert(O.rows[0].selected && !O.rows[1].selected);
  key(K_DOWN);
  key(K_OK);
  assert(O.rows[1].selected && strcmp(O.rows[0].key, O.rows[1].key));
  key(K_DOWN);
  key(K_OK);
  assert(!O.rows[2].selected && !js_arr(store_node("homeRows"), "order"));
  assert(sb_home_defs(defs, 8) == 2 && strstr(defs[0].path, "/first"));
  assert(sb_all_defs(defs, 8) == 4); /* Catalogue tab unaffected */
  key(K_OK);
  key(K_RIGHT);
  assert(O.index == 3 && !strcmp(O.rows[3].title, "Mine"));
  assert(sb_home_defs(defs, 8) == 3 && strstr(defs[0].path, "/first") && !strcmp(defs[1].title, "Mine"));
  char *local = cJSON_PrintUnformatted(store_node("homeRows"));
  assert(local && !strstr(local, "private") && !strstr(local, "Pins"));
  free(local);
  key(K_DOWN);
  key(K_DOWN);
  key(K_OK);
  assert(!store_node("homeRows") && !O.rows[0].selected && !O.rows[1].selected);
  assert(cJSON_Compare(store_node("nvHomeCats"), remote, 1));
  assert(sb_home_defs_all(defs, 8) == 3 && !strcmp(defs[0].title, "Mine"));
  key(K_DOWN);
  assert(!O.index);
  key(K_UP);
  assert(O.index == O.n - 1);
  scope++;
  focus(0, 0);
  key(K_OK);
  assert(!store_node("homeRows")); /* a stale panel cannot pin to a different profile */
  cJSON_Delete(remote);
  cJSON_Delete(state);
}
static void test_live(void) {
  state = cJSON_Parse("{\"addons\":[{\"transportUrl\":\"https://a.invalid/manifest.json?test=fixture\","
                      "\"manifest\":{\"id\":\"a\",\"name\":\"One\",\"behaviorHints\":{\"epgProvider\":true},\"catalogs\":[{\"type\":\"tv\",\"id\":\"live\",\"extra\":["
                      "{\"name\":\"genre\",\"isRequired\":true,\"options\":[\"News\",\"A & B\"]},"
                      "{\"name\":\"region\",\"isRequired\":true,\"options\":[\"us\"]},{\"name\":\"skip\"},{\"name\":\"date\"}]}]}},"
                      "{\"transportUrl\":\"https://b.invalid/manifest.json\",\"manifest\":{\"id\":\"b\",\"name\":\"Two\","
                      "\"catalogs\":[{\"type\":\"tv\",\"id\":\"two\",\"extra\":[{\"name\":\"genre\",\"options\":[\"News\",\"Sports\"]}]},"
                      "{\"type\":\"tv\",\"id\":\"search\",\"extra\":[{\"name\":\"search\",\"isRequired\":true}]}]}}]}");
  assert(state);
  O.live = 1;
  O.scope = scope;
  load();
  assert(sb_live_defs(NULL, 0) && sb_live_defs(defs, 8) == 2);
  assert(defs[0].epg && !defs[1].epg && !strstr(defs[0].url, "date="));
  assert(O.n == 7 && O.split == 3 && O.rows[0].selected && O.rows[3].selected);
  withChannels = 1;
  load();
  assert(O.n == 8 && O.shortcuts == 7);
  app_overlay = &(Screen){0};
  key(K_CH_DOWN);
  assert(O.index == 7);
  key(K_OK);
  assert(opened == 1 && !store_node("liveRows"));
  scope++;
  key(K_OK);
  assert(opened == 1);
  O.scope = scope;
  /* the last row forgets the recent channels, then goes; the channel shortcuts above it still open */
  recents = 3;
  load();
  assert(O.n == 9 && O.clear == 8 && O.shortcuts == 7 && !strcmp(O.rows[8].title, "Clear recent channels"));
  app_overlay = &(Screen){0};
  focus(8, 0);
  rebuilt = 0;
  key(K_LEFT);
  assert(recents == 3);
  key(K_OK);
  assert(!recents && told == 1 && rebuilt == 1 && opened == 1 && app_overlay);
  assert(O.n == 8 && O.clear == -1 && O.index == 7 && !store_node("liveRows"));
  withChannels = 0;
  load();
  focus(4, 0);
  key(K_OK);
  assert(sb_live_defs(defs, 8) == 2 && strstr(defs[1].url, "genre=News"));
  focus(1, 0);
  key(K_OK);
  assert(O.n == 6 && O.rows[1].selected && O.rows[3].selected);
  assert(sb_live_defs(defs, 8) == 2 && strcmp(defs[0].key, defs[1].key));
  assert(strstr(defs[1].url, "region=us&genre=A%20%26%20B.json?test=fixture") && defs[1].skip);
  focus(5, 0);
  key(K_OK);
  assert(sb_live_defs(defs, 8) == 1 && strstr(defs[0].url, "A%20%26%20B"));
  disableA = 1;
  load();
  assert(O.rows[0].selected && O.rows[O.split].selected && sb_live_defs(defs, 8) == 3);
  assert(!defs[0].extra[0] && !strcmp(defs[2].extra, "genre=Sports"));
  assert(sb_live_defs(defs, 1) == 1 && sb_live_defs(defs, 0) == 0);
  focus(0, 0);
  key(K_OK);
  disableA = 0;
  load();
  assert(O.rows[0].selected && !O.rows[1].selected && sb_live_defs(defs, 8) == 2);
  cJSON *b = cJSON_GetArrayItem(store_node("addons"), 1);
  cJSON *cat = cJSON_GetArrayItem(js_arr(js_obj(b, "manifest"), "catalogs"), 0);
  cJSON *opts = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(js_arr(cat, "extra"), 0), "options");
  for (int i = 0; i < 100; i++) {
    char label[32];
    snprintf(label, sizeof label, "Category %d", i);
    assert(cJSON_AddItemToArray(opts, cJSON_CreateString(label)));
  }
  focus(2, 0);
  key(K_OK);
  assert(O.n == 106 && sb_live_defs(defs, 8) == 8);
  focus(O.n - 1, 0);
  key(K_OK);
  assert(sb_live_defs(defs, 8) == 1 && !strcmp(defs[0].extra, "genre=Category%2099"));
  cJSON_DeleteItemFromArray(opts, 101);
  assert(sb_live_defs(defs, 8) == 8); /* missing category falls back to all rows */
  cJSON_Delete(state);
}
static void test_channel(void) {
  Item a[] = { { .id = "one", .type = "tv" }, { .id = "other", .type = "movie" },
               { .id = "one", .type = "tv" }, { .type = "tv" }, { .id = "two", .type = "tv" } };
  ItemList list = { a, 5, 5 };
  assert(channel_next(&list, 0, 1) == 4 && channel_next(&list, 0, -1) == 4);
  assert(channel_next(&list, 4, 1) == 0 && channel_next(&list, 4, -1) == 2);
  assert(channel_next(&list, 1, 1) == -1 && channel_next(&list, 5, 1) == -1);
  list.n = 4;
  assert(channel_next(&list, 0, 1) == -1);
}
int main(void) {
  test_home();
  test_live();
  test_channel();
  puts("Home, Live TV and channel fixtures passed");
  return 0;
}
