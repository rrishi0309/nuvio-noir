/* A Stremio account's profiles on this device (core/stprof.c) over the real store: the list, each profile's own data
   swapped in and back byte for byte, the account's own profile kept, the PIN, removing, and signing out. */
#include "core/stprof.h"
#include "core/store.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#undef remove
extern int remove(const char *path);
static int refuseBackupDelete;
int fixture_remove(const char *path) {
  if (refuseBackupDelete && strstr(path, "state.json.bak")) {
    errno = EACCES;
    return -1;
  }
  return remove(path);
}
void plat_thread_background(int nice) {
  (void)nice;
}

static int fails, checks;
#define CHECK(c, what)                               \
  do {                                               \
    checks++;                                        \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)
static int has_file(const char *dir, const char *name) {
  char p[1300];
  struct stat st;
  snprintf(p, sizeof p, "%s/acct/%s.json", dir, name);
  return stat(p, &st) == 0;
}
static void put_lib(const char *id, const char *name) {
  char j[160];
  snprintf(j, sizeof j, "{\"%s\":{\"_id\":\"%s\",\"name\":\"%s\"}}", id, id, name);
  store_set_node("lib", cJSON_Parse(j));
}
static void copy_state(const char *path, const char *json) {
  FILE *f = fopen(path, "wb");
  CHECK(f != NULL, "open state fixture");
  if (f) {
    CHECK(fputs(json, f) >= 0, "write state fixture");
    CHECK(fclose(f) == 0, "close state fixture");
  }
}
static void pin_recovery(const char *dir, int kid) {
  cJSON *row = cJSON_GetArrayItem(store_node("spProfiles"), 1);
  CHECK(row && cJSON_AddItemToObject(row, "movieGenres", cJSON_Parse("[\"Comedy\"]")), "opt in while unlocked");
  store_set_node("spProfiles", store_node("spProfiles"));
  CHECK(store_flush(), "persist unlocked opt-in");
  store_init(dir); /* a clean start saves the previous unlocked state as .bak */
  char path[1300], backup[1300], corrupt[1300], unreadable[1300];
  snprintf(path, sizeof path, "%s/state.json", dir);
  snprintf(backup, sizeof backup, "%s/state.json.bak", dir);
  snprintf(corrupt, sizeof corrupt, "%s/state.json.corrupt", dir);
  snprintf(unreadable, sizeof unreadable, "%s/state.json.unreadable", dir);
  struct stat st;
  CHECK(!stat(backup, &st), "unlocked snapshot exists");
  char *stale = cJSON_PrintUnformatted(store_node("spProfiles"));
  CHECK(stale && strstr(stale, "movieGenres"), "unlocked snapshot has sharing");
  if (stale) {
    copy_state(corrupt, stale);
    copy_state(unreadable, stale);
    free(stale);
  }
  char moved[1320];
  snprintf(moved, sizeof moved, "%s.saved", path);
  CHECK(!rename(path, moved) && !mkdir(path, 0700), "block replacement of state file");
  CHECK(!sp_pin_set(kid, "1234"), "report failed PIN write");
  CHECK(!sp_pin_check(kid, "") && !js_arr(cJSON_GetArrayItem(store_node("spProfiles"), 1), "movieGenres"),
        "failed PIN write still protects current session");
  CHECK(!remove(path) && !rename(moved, path), "restore writable state file");
  CHECK(sp_pin_set(kid, "1234"), "retry persists PIN");
  CHECK(stat(backup, &st) && stat(corrupt, &st) && stat(unreadable, &st), "stale recovery copies retired");
  store_init(dir);
  CHECK(!sp_pin_check(kid, "") && sp_pin_check(kid, "1234"), "PIN was flushed before restart");
  copy_state(path, "{");
  store_init(dir); /* corruption now recovers from the locked, revoked snapshot */
  row = cJSON_GetArrayItem(store_node("spProfiles"), 1);
  CHECK(row && !js_arr(row, "movieGenres") && !sp_pin_check(kid, ""), "recovery retains PIN and revoked sharing");

  CHECK(sp_pin_set(kid, ""), "unlock to check backup cleanup failure");
  CHECK(cJSON_AddItemToObject(row, "movieGenres", cJSON_Parse("[\"Drama\"]")), "opt in again");
  store_set_node("spProfiles", store_node("spProfiles"));
  CHECK(store_flush(), "save unlocked roster");
  store_init(dir);
  refuseBackupDelete = 1;
  CHECK(sp_pin_set(kid, "1234"), "replace a stale backup if removing it fails");
  refuseBackupDelete = 0;
  copy_state(path, "{");
  store_init(dir);
  row = cJSON_GetArrayItem(store_node("spProfiles"), 1);
  CHECK(row && !js_arr(row, "movieGenres") && !sp_pin_check(kid, ""), "failed unlink cannot restore sharing");
  CHECK(store_flush() && !remove(backup) && !mkdir(backup, 0700), "block backup replacement");
  refuseBackupDelete = 1;
  CHECK(!sp_pin_set(kid, "1234"), "report failure when the backup cannot be retired or replaced");
  refuseBackupDelete = 0;
  CHECK(sp_pin_set(kid, "1234") && stat(backup, &st), "retry cleans up once the error clears");
}
int main(int argc, char **argv) {
  if (argc < 2)
    return 2;
  const char *dir = argv[1];
  store_init(dir);
  store_set_node("user", cJSON_Parse("{\"_id\":\"u/1\",\"email\":\"a@b.c\"}"));

  /* no list: nothing changes for an account that never made a profile */
  CHECK(sp_count() == 0 && sp_current() == 0 && !sp_local_only() && !*sp_name(), "no profiles to begin with");
  sp_select(2);
  CHECK(sp_current() == 0, "nothing to select without a list");
  CHECK(!sp_add("", "Main") && sp_count() == 0, "no name: no profile");

  /* the first one added makes the account's own first, and stays on it, its data untouched */
  put_lib("tt1", "A's film");
  store_set_node("streams", cJSON_Parse("{\"tt1_x\":{\"addon\":\"a\"}}"));
  store_set_node("seriesTrackPrefs", cJSON_Parse("[{\"key\":\"series:tt1\",\"audio\":\"fra\"}]"));
  store_set("rememberSeriesTracks", "false");
  store_set("releaseGroups", "+studio");
  store_set_node("tvMix", cJSON_Parse("[{}]"));
  store_set_node("episodeOrders", cJSON_Parse("{\"tt1\":\"air\"}"));
  int kid = sp_add("Kids", "Alice");
  CHECK(kid == 2 && sp_count() == 2 && sp_current() == SP_MAIN, "Kids is 2, the account's own is the one in use");
  NvProfile p;
  CHECK(sp_get(0, &p) && p.index == SP_MAIN && !strcmp(p.name, "Alice") && !p.pin, "the account's own, by its name");
  CHECK(sp_get(1, &p) && p.index == 2 && !strcmp(p.name, "Kids") && p.color != 0, "the new one, with a colour");
  CHECK(!strcmp(sp_name(), "Alice") && !sp_local_only(), "the account's own syncs");
  CHECK(cJSON_GetObjectItem(store_node("lib"), "tt1") != NULL, "its data stayed where it was");
  CHECK(sp_add("kids", "x") == 2 && sp_count() == 2, "the same name again: the same profile, not another");
  char *before = cJSON_PrintUnformatted(store_node("lib"));
  char *beforeStreams = cJSON_PrintUnformatted(store_node("streams"));

  /* switching: each its own list, progress and streams, and back exactly */
  sp_select(kid);
  CHECK(sp_current() == kid && sp_local_only() && !strcmp(sp_name(), "Kids"), "Kids in use, and local only");
  CHECK(!store_node("lib") && !store_node("streams"), "a new profile starts empty");
  CHECK(!store_node("episodeOrders") && !store_node("releaseGroups") && !store_node("tvMix"), "private picks");
  CHECK(!store_node("seriesTrackPrefs") && !store_node("rememberSeriesTracks"), "track choices stay with the viewer");
  CHECK(cJSON_IsArray(store_node("spProfiles")) && store_node("user"), "the list and the account stay");
  put_lib("tt2", "Cartoon");
  store_set("recsLang1", "hi");
  for (int i = 0; i < 20; i++) {
    sp_select(SP_MAIN);
    CHECK(cJSON_IsObject(store_node("episodeOrders")) && cJSON_IsArray(store_node("tvMix")) &&
              !strcmp(store_get("releaseGroups", ""), "+studio"), "saved picks restored");
    char *now = cJSON_PrintUnformatted(store_node("lib")), *ns = cJSON_PrintUnformatted(store_node("streams"));
    CHECK(cJSON_GetArraySize(store_node("seriesTrackPrefs")) == 1 &&
              !strcmp(store_get("rememberSeriesTracks", ""), "false"), "track choices and switch return together");
    CHECK(now && !strcmp(now, before) && ns && !strcmp(ns, beforeStreams), "the account's own is back byte for byte");
    CHECK(!strcmp(store_get("recsLang1", ""), ""), "and Kids' language did not follow");
    free(now);
    free(ns);
    sp_select(kid);
    CHECK(cJSON_GetObjectItem(store_node("lib"), "tt2") != NULL && !cJSON_GetObjectItem(store_node("lib"), "tt1"),
          "Kids has its own title only");
    CHECK(!strcmp(store_get("recsLang1", ""), "hi"), "and its language");
  }
  free(before);
  free(beforeStreams);
  CHECK(store_node("user") != NULL, "the account is not part of a profile");

  /* the PIN */
  CHECK(sp_pin_check(kid, "1234"), "no PIN: any is fine");
  pin_recovery(dir, kid);
  CHECK(sp_get(1, &p) && p.pin, "the list says it is locked");
  CHECK(sp_pin_check(kid, "1234") && !sp_pin_check(kid, "1235") && !sp_pin_check(kid, ""), "only its PIN opens it");
  CHECK(sp_pin_check(SP_MAIN, "1234") && sp_get(0, &p) && !p.pin, "another profile is not locked by it");
  char *kept = cJSON_PrintUnformatted(store_node("spProfiles"));
  CHECK(kept && !strstr(kept, "1234"), "the PIN itself is not kept");
  free(kept);
  sp_pin_set(kid, "");
  CHECK(sp_pin_check(kid, "x") && sp_get(1, &p) && !p.pin, "no PIN again");

  /* a name and a colour of its own */
  CHECK(!sp_rename(kid, "") && !sp_rename(kid, "alice") && !sp_rename(kid, "ALICE"), "no name, or another's: refused");
  CHECK(sp_rename(kid, "Junior") && sp_get(1, &p) && !strcmp(p.name, "Junior"), "renamed");
  CHECK(sp_rename(kid, "junior") && sp_rename(kid, "Kids") && !strcmp(sp_name(), "Kids"), "its own name again is fine");
  sp_set_color(kid, 0x43A047);
  CHECK(sp_get(1, &p) && p.color == 0x43A047 && sp_get(0, &p) && p.color != 0x43A047, "its colour, not another's");
  sp_set_color(kid, 0xFFFFFFFFu);
  CHECK(sp_get(1, &p) && p.color == 0xFFFFFF, "a colour is kept to its three bytes");
  CHECK(!sp_rename(9, "Nine"), "one that is not there");

  /* adding up to the limit, removing */
  CHECK(sp_add("Three", "x") == 3 && sp_add("Four", "x") == 4 && sp_add("Five", "x") == 5 && sp_add("Six", "x") == 6,
        "up to six");
  CHECK(sp_add("Seven", "x") == 0 && sp_count() == SP_MAX, "no seventh");
  CHECK(!sp_remove(SP_MAIN), "the account's own cannot go");
  CHECK(!sp_remove(kid), "the one in use cannot go");
  CHECK(!sp_remove(9), "one that is not there cannot go");
  sp_select(3);
  put_lib("tt3", "Three's");
  sp_select(SP_MAIN);
  char s3[160], d[1300];
  sp_scope(3, s3, sizeof s3);
  CHECK(has_file(dir, s3), "Three's data waits in a file");
  CHECK(sp_remove(3) && sp_count() == SP_MAX - 1 && !has_file(dir, s3), "removed with its data");
  CHECK(sp_add("Again", "x") == 3, "its place is used again");
  sp_select(3);
  CHECK(!store_node("lib"), "and never with the old one's data");
  sp_select(SP_MAIN);
  for (int i = 2; i <= SP_MAX; i++)
    sp_remove(i);
  CHECK(sp_count() == 0 && sp_current() == 0 && !sp_local_only(), "only the account's own left: no list, as at first");
  CHECK(cJSON_GetObjectItem(store_node("lib"), "tt1") != NULL, "and its data is where it was");
  snprintf(d, sizeof d, "%s/acct", dir);

  /* the list goes with the account when it is set aside, and signing out leaves nothing */
  sp_add("Kids", "Alice");
  sp_select(2);
  put_lib("tt2", "Cartoon");
  sp_select(SP_MAIN);
  sp_forget();
  CHECK(sp_count() == 0 && sp_current() == 0, "signed out: no profiles");
  sp_scope(2, s3, sizeof s3);
  CHECK(!has_file(dir, s3), "and no file of theirs");
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
