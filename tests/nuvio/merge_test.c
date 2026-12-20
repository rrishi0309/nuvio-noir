/* The Nuvio merge, alone: tests/nuvio/run.sh builds this under AddressSanitizer with nuvio_merge.c and cJSON. */
#include "core/nuvio_merge.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, what)                               \
  do {                                               \
    checks++;                                        \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)

#define NOW 1800000000000.0
static cJSON *J(const char *s) {
  cJSON *j = cJSON_Parse(s);
  if (!j) {
    printf("bad json: %s\n", s);
    exit(2);
  }
  return j;
}
static cJSON *item(const char *id, const char *type, int removed, const char *mtime, const char *lastW, double off,
                   double dur, const char *vid) {
  char b[900];
  snprintf(
      b, sizeof b,
      "{\"_id\":\"%s\",\"name\":\"N %s\",\"type\":\"%s\",\"poster\":\"\",\"background\":\"\",\"removed\":%s,\"temp\":false,\"_ctime\":\"2026-01-01T00:00:00.000Z\",\"_mtime\":\"%s\",\"state\":{\"lastWatched\":\"%s\",\"timeOffset\":%.0f,\"duration\":%.0f,\"timesWatched\":0,\"video_id\":\"%s\",\"watched\":\"\"}}",
      id, id, type, removed ? "true" : "false", mtime, lastW, off, dur, vid);
  return J(b);
}
#define OLD "2026-01-01T00:00:00.000Z" /* before the tests' edits */
#define NEW "2027-01-01T00:00:00.000Z" /* before NOW */
static NmIn base(cJSON *lib, cJSON *rl, cJSON *rp, cJSON *rw) {
  NmIn in;
  memset(&in, 0, sizeof in);
  in.lib = lib;
  in.rLib = rl;
  in.rProg = rp;
  in.rWat = rw;
  in.now = NOW;
  in.profile = 2;
  in.client = "c1";
  return in;
}
static int has_changed(const NmOut *o, const char *id) {
  for (int i = 0; i < o->nChanged; i++)
    if (!strcmp(js_str(o->changed[i], "_id", ""), id))
      return 1;
  return 0;
}
static cJSON *obj_with(cJSON *a) {
  cJSON *o = cJSON_CreateObject();
  if (a)
    cJSON_AddItemToObject(o, js_str(a, "_id", ""), a);
  return o;
}

static void t_pull_new_title(void) {
  cJSON *
      lib = cJSON_CreateObject(),
     *rl = J(
         "[{\"content_id\":\"tt1\",\"content_type\":\"movie\",\"name\":\"One\",\"poster\":\"p\",\"added_at\":1700000000000}]"),
     *rp = J("[]"), *rw = J("[]");
  NmIn in = base(lib, rl, rp, rw);
  NmOut o;
  nm_merge(&in, &o);
  cJSON *l = cJSON_GetObjectItem(lib, "tt1");
  CHECK(l && !js_bool(l, "removed", 1), "a saved title comes down visible");
  CHECK(has_changed(&o, "tt1"), "and is reported");
  CHECK(!strcmp(js_str(l, "poster", ""), "p"), "with its poster");
  CHECK(!o.writes, "nothing to send back");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(rl);
  cJSON_Delete(rp);
  cJSON_Delete(rw);
}
static void t_removed_here_stays(void) {
  cJSON *lib = obj_with(item("tt1", "movie", 1, NEW, OLD, 0, 0, "")),
        *rl = J("[{\"content_id\":\"tt1\",\"content_type\":\"movie\",\"name\":\"One\"}]"), *e = J("[]"),
        *ids = J("[\"tt1\"]");
  NmIn in = base(lib, rl, e, e);
  in.prevIds = ids;
  cJSON_AddNumberToObject(cJSON_GetObjectItem(lib, "tt1"), NM_LIBRARY_EDIT, -NOW);
  NmOut o;
  nm_merge(&in, &o);
  CHECK(js_bool(cJSON_GetObjectItem(lib, "tt1"), "removed", 0), "removed on the TV stays removed");
  NmWrite *w = o.writes;
  CHECK(w && !strcmp(w->rpc, "sync_delete_library_items") && !w->next, "one per-item delete");
  CHECK(w && !strcmp(w->body,
                     "{\"p_profile_id\":2,\"p_origin_client_id\":\"c1\",\"p_keys\":[{\"content_id\":\"tt1\",\"content_type\":\"movie\"}]}"),
        "delete uses the typed key, profile and client");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(rl);
  cJSON_Delete(e);
  cJSON_Delete(ids);
}
static void t_removed_on_phone(void) {
  cJSON *lib = obj_with(item("tt1", "movie", 0, OLD, OLD, 0, 0, "")), *e = J("[]"), *ids = J("[\"tt1\"]");
  NmIn in = base(lib, e, e, e);
  in.prevIds = ids;
  NmOut o;
  nm_merge(&in, &o);
  CHECK(js_bool(cJSON_GetObjectItem(lib, "tt1"), "removed", 0), "removed on the phone goes here too");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
  cJSON_Delete(ids);
}
static void t_library_edits_only(void) {
  cJSON *lib = obj_with(item("tv-add", "series", 0, NEW, OLD, 0, 0, "")),
        *rl = J("[{\"content_id\":\"phone-add\",\"content_type\":\"movie\"},"
                "{\"content_id\":\"old-tombstone\",\"content_type\":\"movie\"},"
                "{\"content_id\":\"phone-readd\",\"content_type\":\"movie\",\"added_at\":1800000000001}]"),
        *e = J("[]"), *ids = J("[\"old-tombstone\",\"phone-readd\"]");
  cJSON_AddItemToObject(lib, "old-tombstone", item("old-tombstone", "movie", 1, NEW, NEW, 0, 0, ""));
  cJSON_AddItemToObject(lib, "phone-readd", item("phone-readd", "movie", 1, NEW, NEW, 0, 0, ""));
  cJSON_AddItemToObject(lib, "old-cache", item("old-cache", "movie", 0, NEW, NEW, 0, 0, ""));
  cJSON_AddNumberToObject(cJSON_GetObjectItem(lib, "phone-readd"), NM_LIBRARY_EDIT, -NOW);
  cJSON_AddNumberToObject(cJSON_GetObjectItem(lib, "tv-add"), NM_LIBRARY_EDIT, NOW);
  NmIn in = base(lib, rl, e, e);
  in.prevIds = ids;
  NmOut o;
  nm_merge(&in, &o);
  NmWrite *w = o.writes;
  CHECK(w && !strcmp(w->rpc, "sync_push_library_items") && !w->next, "one per-item upsert");
  cJSON *body = w ? J(w->body) : NULL;
  const cJSON *rows = js_arr(body, "p_items");
  CHECK(cJSON_GetArraySize(rows) == 1 && !strcmp(js_str(rows->child, "content_id", ""), "tv-add"),
        "only the TV addition goes up");
  CHECK(!js_bool(cJSON_GetObjectItem(lib, "old-tombstone"), "removed", 1), "untracked tombstone cannot remove a phone title");
  CHECK(!js_bool(cJSON_GetObjectItem(lib, "phone-readd"), "removed", 1), "newer phone re-addition wins");
  cJSON_Delete(body);
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(rl);
  cJSON_Delete(e);
  cJSON_Delete(ids);
}
static void t_capped_no_push(void) {
  cJSON *lib = obj_with(item("tt9", "movie", 0, NEW, OLD, 0, 0, "")), *e = J("[]"), *ids = J("[\"tt9\"]");
  NmIn in = base(lib, e, e, e);
  in.prevIds = ids;
  in.libCapped = 1;
  cJSON_AddNumberToObject(cJSON_GetObjectItem(lib, "tt9"), NM_LIBRARY_EDIT, NOW);
  NmOut o;
  nm_merge(&in, &o);
  CHECK(!o.writes, "absence on a capped pull does not justify an upsert");
  CHECK(!js_bool(cJSON_GetObjectItem(lib, "tt9"), "removed", 0), "nor anything inferred from it");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
  cJSON_Delete(ids);
}
static void t_progress_down(void) {
  cJSON *
      lib = cJSON_CreateObject(),
     *e = J("[]"),
     *rp = J(
         "[{\"content_id\":\"tt5\",\"content_type\":\"series\",\"video_id\":\"tt5:1:2\",\"season\":1,\"episode\":2,\"position\":1000,\"duration\":90000,\"last_watched\":1795000000000,\"progress_key\":\"tt5_s1e2\"},{\"content_id\":\"tt5\",\"content_type\":\"series\",\"video_id\":\"tt5:1:1\",\"season\":1,\"episode\":1,\"position\":5,\"duration\":90000,\"last_watched\":1794000000000,\"progress_key\":\"tt5_s1e1\"}]");
  NmIn in = base(lib, e, rp, e);
  NmOut o;
  nm_merge(&in, &o);
  const cJSON *s = js_obj(cJSON_GetObjectItem(lib, "tt5"), "state");
  CHECK(s && !strcmp(js_str(s, "video_id", ""), "tt5:1:2"), "the newest row decides");
  CHECK(js_num(s, "timeOffset", 0) == 1000, "at its position");
  CHECK(!o.writes, "nothing changed here: nothing sent");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
  cJSON_Delete(rp);
}
static void t_progress_after_removal(void) {
  cJSON *lib = J("{}"), *empty = J("[]");
  cJSON *rows = J("[{\"content_id\":\"resume\",\"position_ms\":9000,\"last_watched\":1800000000000},"
                  "{\"content_id\":\"episode\",\"season\":1,\"episode\":2,\"position\":7000,\"last_watched\":1800000000000},"
                  "{\"content_id\":\"replay\",\"position\":7000,\"last_watched\":1800000000000},"
                  "{\"content_id\":\"old\",\"position\":9000,\"last_watched\":1795000000000},"
                  "{\"content_id\":\"tie\",\"position\":9000,\"last_watched\":\"" NEW "\"},"
                  "{\"content_id\":\"zero\",\"position\":0,\"last_watched\":1800000000000},"
                  "{\"content_id\":\"saved\",\"position\":9000,\"last_watched\":1800000000000}]");
  const cJSON *row;
  cJSON_ArrayForEach(row, rows) {
    const char *id = js_str(row, "content_id", "");
    int series = !strcmp(id, "episode"), removed = strcmp(id, "saved") != 0;
    cJSON_AddItemToObject(lib, id, item(id, series ? "series" : "movie", removed, NEW, OLD, 7000, 120000,
                                        series ? "episode:1:1" : id));
  }
  NmIn in = base(lib, empty, rows, empty);
  in.prevP = empty;
  NmOut out;
  nm_merge(&in, &out);
  cJSON_ArrayForEach(row, rows) {
    const char *id = js_str(row, "content_id", "");
    const cJSON *l = js_obj(lib, id);
    CHECK(js_bool(l, "removed", 0) == (strcmp(id, "saved") != 0), "phone playback does not change Library membership");
    CHECK(js_bool(l, "temp", 0) == (!strcmp(id, "resume") || !strcmp(id, "episode")), id);
  }
  CHECK(js_num(js_obj(js_obj(lib, "resume"), "state"), "timeOffset", 0) == 9000 && has_changed(&out, "resume"),
        "new positive phone progress restores the resume card");
  CHECK(!out.writes, "phone playback on removed titles makes no TV edits");
  nm_out_free(&out);
  nm_merge(&in, &out);
  CHECK(!out.writes && !out.nChanged, "the same progress snapshot is a no-op");
  nm_out_free(&out);
  cJSON_Delete(rows);
  cJSON_Delete(empty);
  cJSON_Delete(lib);
}
static void t_progress_up(void) {
  cJSON *
      lib = obj_with(item("tt6", "movie", 0, NEW, NEW, 7000, 120000, "tt6")),
     *e = J("[]"),
     *rp = J(
         "[{\"content_id\":\"tt7\",\"content_type\":\"movie\",\"video_id\":\"tt7\",\"position_ms\":9,\"duration_ms\":100000,\"last_watched\":1,\"progress_key\":\"tt7\"}]");
  cJSON_AddNumberToObject(cJSON_GetObjectItem(lib, "tt6"), NM_PROGRESS_EDIT, NOW);
  NmIn in = base(lib, e, rp, e);
  NmOut o;
  nm_merge(&in, &o);
  NmWrite *w = o.writes;
  CHECK(w && !strcmp(w->rpc, "sync_push_watch_progress") && !w->next, "one batch goes up");
  CHECK(w && strstr(w->body, "\"tt6\"") && !strstr(w->body, "\"tt7\""), "only TV edits go up");
  CHECK(w && strstr(w->body, "\"p_profile_id\":2") && strstr(w->body, "\"p_origin_client_id\":\"c1\""),
        "for this profile and client");
  CHECK(w && !strstr(w->body, "position_ms"), "only Nuvio's fields");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
  cJSON_Delete(rp);
}
static void t_progress_finished(void) {
  cJSON *
      lib = obj_with(item("tt6", "movie", 0, NEW, NEW, 0, 120000, "tt6")),
     *e = J("[]"),
     *rp = J(
         "[{\"content_id\":\"tt6\",\"content_type\":\"movie\",\"video_id\":\"tt6\",\"position\":9,\"duration\":100000,\"last_watched\":1,\"progress_key\":\"tt6\"}]");
  cJSON_AddNumberToObject(cJSON_GetObjectItem(lib, "tt6"), NM_PROGRESS_EDIT, -NOW);
  NmIn in = base(lib, e, rp, e);
  NmOut o;
  nm_merge(&in, &o);
  CHECK(o.writes && !strcmp(o.writes->rpc, "sync_delete_watch_progress") && strstr(o.writes->body, "tt6"),
        "a finished title's row is deleted");
  CHECK(o.writes && !o.writes->next, "only the deletion goes up");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
  cJSON_Delete(rp);
}
static void t_progress_newer_phone(void) {
  cJSON *lib = obj_with(item("tt6", "series", 0, NEW, "2027-01-01T00:00:00.100Z", 7000, 120000, "tt6:1:2")),
        *e = J("[]"),
        *rp = J("[{\"content_id\":\"tt6\",\"content_type\":\"series\",\"video_id\":\"tt6:1:2\","
                "\"season\":1,\"episode\":2,\"position\":9000,\"duration\":120000,"
                "\"last_watched\":\"2027-01-01T01:00:00.200+01:00\",\"progress_key\":\"server-key\"}]");
  cJSON *l = cJSON_GetObjectItem(lib, "tt6");
  double earlier = 1798761600100.0;
  cJSON_AddNumberToObject(l, NM_PROGRESS_EDIT, earlier);
  NmIn in = base(lib, e, rp, e);
  NmOut o;
  nm_merge(&in, &o);
  CHECK(!o.writes, "a newer phone position on an opaque key is protected, even in the same second");
  CHECK(js_num(js_obj(l, "state"), "timeOffset", 0) == 9000, "newer phone position comes down");
  nm_out_free(&o);
  cJSON_AddNumberToObject(l, NM_PROGRESS_EDIT, earlier + 300);
  nm_merge(&in, &o);
  CHECK(o.writes && strstr(o.writes->body, "\"progress_key\":\"server-key\""), "TV reuses the server's opaque key");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
  cJSON_Delete(rp);
}
static void t_opaque_episode(void) {
  cJSON *lib = J("{}"), *empty = J("[]");
  cJSON *rows = J("[{\"content_id\":\"show\",\"content_type\":\"series\",\"video_id\":\"provider-video\","
                  "\"season\":0,\"episode\":5,\"position\":9000,\"duration\":120000,"
                  "\"last_watched\":1795000000000,\"progress_key\":\"row-key\"},"
                  "{\"content_id\":\"show\",\"video_id\":\"show\",\"position\":1000,"
                  "\"duration\":120000,\"last_watched\":1794000000000,\"progress_key\":\"show\"}]");
  NmIn in = base(lib, empty, rows, empty);
  NmOut out;
  nm_merge(&in, &out);
  cJSON *l = cJSON_GetObjectItem(lib, "show"), *state = cJSON_GetObjectItem(l, "state");
  CHECK(!strcmp(js_str(state, "nvProgressKey", ""), "row-key"), "pull stores the server key apart from the video ID");
  nm_out_free(&out);

  nm_progress_playback(state, "show", "provider-video", -1, -1);
  cJSON_AddNumberToObject(l, NM_PROGRESS_EDIT, NOW);
  nm_merge(&in, &out);
  CHECK(out.writes && strstr(out.writes->body, "\"progress_key\":\"row-key\"") &&
        strstr(out.writes->body, "\"season\":0,\"episode\":5"), "resume preserves the original key and coordinates");
  nm_out_free(&out);

  nm_progress_playback(state, "show", "another-provider-video", 1, 8);
  cJSON_ReplaceItemInObject(state, "video_id", cJSON_CreateString("another-provider-video"));
  nm_merge(&in, &out);
  CHECK(out.writes && strstr(out.writes->body, "\"progress_key\":\"show_s1e8\"") &&
        strstr(out.writes->body, "\"season\":1,\"episode\":8"), "a new opaque video uses its metadata");
  nm_out_free(&out);

  nm_progress_playback(state, "show", "provider:123:99", -1, -1);
  cJSON_ReplaceItemInObject(state, "video_id", cJSON_CreateString("provider:123:99"));
  nm_merge(&in, &out);
  CHECK(!out.writes, "an unresolved series video writes neither the series key nor guessed coordinates");
  nm_out_free(&out);
  cJSON_Delete(rows);
  cJSON_Delete(lib);
  cJSON_Delete(empty);
}

static void t_progress_batches(void) {
  cJSON *lib = cJSON_CreateObject(), *e = J("[]");
  for (int i = 0; i < 2 * NM_PROGRESS_WRITE_LIMIT + 1; i++) {
    char id[24];
    snprintf(id, sizeof id, "new%d", i);
    cJSON *l = item(id, "movie", 0, NEW, NEW, 7000, 120000, id);
    cJSON_AddNumberToObject(l, NM_PROGRESS_EDIT, NOW);
    cJSON_AddItemToObject(lib, id, l);
  }
  NmIn in = base(lib, e, e, e);
  NmOut o;
  in.progCapped = 1;
  nm_merge(&in, &o);
  CHECK(!o.writes, "unknown rows beyond a capped progress pull are held");
  nm_out_free(&o);
  in.progCapped = 0;
  nm_merge(&in, &o);
  int batches = 0, rows = 0;
  for (NmWrite *w = o.writes; w; w = w->next) {
    cJSON *body = J(w->body);
    int count = cJSON_GetArraySize(js_arr(body, "p_entries"));
    CHECK(count > 0 && count <= NM_PROGRESS_WRITE_LIMIT, "each progress batch obeys the limit");
    rows += count;
    batches++;
    cJSON_Delete(body);
  }
  CHECK(batches == 3 && rows == 101, "all TV edits go up after a complete snapshot");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
}
static void t_watched(void) {
  cJSON *
      lib = obj_with(item("tt8", "series", 0, OLD, OLD, 0, 0, "")),
     *e = J("[]"),
     *rw = J(
         "[{\"content_id\":\"tt8\",\"content_type\":\"series\",\"title\":\"E\",\"season\":1,\"episode\":3,\"watched_at\":1795000000000}]"),
     *pw = J("[\"tt8|1|2\"]");
  cJSON *s = cJSON_GetObjectItem(cJSON_GetObjectItem(lib, "tt8"), "state");
  cJSON_AddItemToObject(s, "nvEps", J("[\"1:2\"]"));
  NmIn in = base(lib, e, e, rw);
  in.prevW = pw;
  NmOut o;
  nm_merge(&in, &o);
  const cJSON *a = js_arr(s, "nvEps");
  int has3 = 0, has2 = 0;
  const cJSON *x;
  cJSON_ArrayForEach(x, a) {
    has3 |= !strcmp(x->valuestring, "1:3");
    has2 |= !strcmp(x->valuestring, "1:2");
  }
  CHECK(has3, "an episode watched on the phone is watched here");
  CHECK(!has2, "one unwatched on the phone is unwatched here");
  CHECK(!o.writes, "nothing new to send");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
  cJSON_Delete(rw);
  cJSON_Delete(pw);
}
static void t_watched_up(void) {
  cJSON *lib = obj_with(item("tv-watch", "movie", 0, NEW, NEW, 0, 0, "")), *e = J("[]"),
        *rw = J("[{\"content_id\":\"phone-watch\",\"content_type\":\"movie\",\"watched_at\":1795000000000}]");
  cJSON *l = cJSON_GetObjectItem(lib, "tv-watch");
  cJSON *s = cJSON_GetObjectItem(l, "state");
  cJSON_ReplaceItemInObject(s, "timesWatched", cJSON_CreateNumber(1));
  cJSON_AddNumberToObject(cJSON_AddObjectToObject(l, NM_WATCHED_EDITS), NM_WATCHED_TITLE, NOW);
  cJSON *legacy = item("old-watch", "movie", 0, NEW, NEW, 0, 0, "");
  cJSON_ReplaceItemInObject(cJSON_GetObjectItem(legacy, "state"), "timesWatched", cJSON_CreateNumber(1));
  cJSON_AddItemToObject(lib, "old-watch", legacy);
  NmIn in = base(lib, e, e, rw);
  NmOut o;
  nm_merge(&in, &o);
  NmWrite *w = o.writes;
  CHECK(w && !strcmp(w->rpc, "sync_push_watched_items") && !w->next, "watched here goes up in one batch");
  CHECK(w && strstr(w->body, "tv-watch") && !strstr(w->body, "phone-watch") && !strstr(w->body, "old-watch"),
        "a fresh edit never replays phone rows or cached watched marks");
  CHECK(w && strstr(w->body, "\"p_origin_client_id\":\"c1\""), "the watched push identifies its origin");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
  cJSON_Delete(rw);
}
static void t_watched_remove(void) {
  cJSON *lib = obj_with(item("show", "series", 0, NEW, NEW, 0, 0, "")), *e = J("[]"),
        *rw = J("[{\"content_id\":\"show\",\"content_type\":\"series\",\"season\":1,\"episode\":1,\"watched_at\":1795000000000},"
                "{\"content_id\":\"show\",\"content_type\":\"series\",\"season\":1,\"episode\":2,\"watched_at\":1800000000001},"
                "{\"content_id\":\"show\",\"content_type\":\"series\",\"season\":1,\"episode\":3,\"watched_at\":1795000000000}]");
  cJSON *l = cJSON_GetObjectItem(lib, "show"), *s = cJSON_GetObjectItem(l, "state");
  cJSON *edits = cJSON_AddObjectToObject(l, NM_WATCHED_EDITS);
  cJSON_AddNumberToObject(edits, "1:1", -NOW);
  cJSON_AddNumberToObject(edits, "1:2", -NOW);
  cJSON_AddItemToObject(s, "watchedEpisodes", J("[\"show:1:1\"]"));
  cJSON_AddItemToObject(s, "nvEps", J("[]"));
  NmIn in = base(lib, e, e, rw);
  NmOut o;
  nm_merge(&in, &o);
  NmWrite *w = o.writes;
  CHECK(w && !strcmp(w->rpc, "sync_delete_watched_items") && !w->next, "one explicit watched delete");
  cJSON *body = w ? J(w->body) : NULL;
  const cJSON *keys = js_arr(body, "p_keys");
  CHECK(cJSON_GetArraySize(keys) == 1 && js_num(keys->child, "episode", 0) == 1,
        "newer phone mark and unedited episode survive the TV deletion");
  CHECK(cJSON_GetArraySize(js_arr(s, "nvEps")) == 2, "both phone marks are present locally");
  CHECK(!js_arr(s, "watchedEpisodes"), "the old encoding cannot reinstate a removed episode");
  cJSON_Delete(body);
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(e);
  cJSON_Delete(rw);
}
static void t_phone_removal_wins(void) {
  cJSON *l = item("old", "movie", 0, NEW, NEW, 8000, 120000, "old");
  cJSON *lib = obj_with(l), *empty = J("[]"), *seen = J("[\"old\"]");
  cJSON_AddNumberToObject(l, NM_LIBRARY_EDIT, NOW);
  cJSON_AddNumberToObject(l, NM_PROGRESS_EDIT, NOW);
  cJSON_AddNumberToObject(cJSON_AddObjectToObject(l, NM_WATCHED_EDITS), NM_WATCHED_TITLE, NOW);
  cJSON *state = cJSON_GetObjectItem(l, "state");
  cJSON_ReplaceItemInObject(state, "timesWatched", cJSON_CreateNumber(1));
  NmIn in = base(lib, empty, empty, empty);
  in.prevIds = in.prevW = in.prevP = seen;
  in.libCapped = in.watCapped = in.progCapped = 1;
  NmOut o;
  nm_merge(&in, &o);
  CHECK(!o.writes && !o.nChanged, "capped reads hold all pending edits");
  nm_out_free(&o);

  in.libCapped = in.watCapped = in.progCapped = 0;
  nm_merge(&in, &o);
  CHECK(!o.writes && o.nChanged == 1, "phone removals drop pending TV edits in all three collections");
  CHECK(js_bool(l, "removed", 0) && js_num(state, "timeOffset", -1) == 0 &&
        js_num(state, "timesWatched", -1) == 0, "the saved title, position and watched mark clear locally");
  CHECK(!js_num(l, NM_LIBRARY_EDIT, 0) && !js_num(l, NM_PROGRESS_EDIT, 0) &&
        !js_num(js_obj(l, NM_WATCHED_EDITS), NM_WATCHED_TITLE, 0), "discarded edits are no longer pending");
  CHECK(o.retired && !cJSON_GetArraySize(o.libIds) && !cJSON_GetArraySize(o.pKeys) &&
        !cJSON_GetArraySize(o.wKeys), "a complete empty reply consumes the observed absences");
  NmOut applied = o;
  in.prevIds = applied.libIds;
  in.prevP = applied.pKeys;
  in.prevW = applied.wKeys;

  cJSON_ReplaceItemInObject(l, "removed", cJSON_CreateFalse());
  cJSON_ReplaceItemInObject(state, "timeOffset", cJSON_CreateNumber(12000));
  cJSON_ReplaceItemInObject(state, "duration", cJSON_CreateNumber(120000));
  cJSON_ReplaceItemInObject(state, "video_id", cJSON_CreateString("old"));
  cJSON_ReplaceItemInObject(state, "timesWatched", cJSON_CreateNumber(1));
  cJSON_AddNumberToObject(l, NM_LIBRARY_EDIT, NOW + 1000);
  cJSON_AddNumberToObject(l, NM_PROGRESS_EDIT, NOW + 1000);
  cJSON_AddNumberToObject(cJSON_GetObjectItem(l, NM_WATCHED_EDITS), NM_WATCHED_TITLE, NOW + 1000);
  nm_merge(&in, &o);
  int writes = 0;
  for (NmWrite *w = o.writes; w; w = w->next)
    writes += !strncmp(w->rpc, "sync_push_", 10);
  CHECK(writes == 3 && !js_bool(l, "removed", 1) && js_num(state, "timeOffset", 0) == 12000 &&
        js_num(state, "timesWatched", 0) == 1, "new save, playback and watched revisions all produce writes");
  nm_out_free(&o);
  nm_out_free(&applied);

  cJSON_DeleteItemFromObject(l, NM_PROGRESS_EDIT);
  in.prevIds = in.prevP = in.prevW = seen;
  nm_merge(&in, &o);
  CHECK(!o.writes && js_num(state, "timeOffset", -1) == 0, "phone clears a cached position without a TV edit too");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(empty);
  cJSON_Delete(seen);
}

static void t_library_type_identity(void) {
  cJSON *local = item("same-id", "movie", 0, NEW, NEW, 0, 0, "");
  cJSON *lib = obj_with(local), *empty = J("[]");
  cJSON *snapshot = J("[{\"content_id\":\"same-id\",\"content_type\":\"series\"}]");
  cJSON *seen = J("[\"movie\\nsame-id\"]");
  cJSON_AddNumberToObject(local, NM_LIBRARY_EDIT, NOW);
  NmIn in = base(lib, snapshot, empty, empty);
  in.prevIds = seen;
  NmOut out;
  nm_merge(&in, &out);
  CHECK(!out.writes && js_bool(local, "removed", 0) && !js_num(local, NM_LIBRARY_EDIT, 0),
        "the same ID under a different type cannot revive a deleted library row");
  nm_out_free(&out);
  cJSON_Delete(lib);
  cJSON_Delete(empty);
  cJSON_Delete(snapshot);
  cJSON_Delete(seen);
}
static void t_full_progress_page(void) {
  cJSON *empty = J("[]"), *page = cJSON_CreateArray();
  for (int i = 0; i < NM_PROGRESS_PULL_LIMIT; i++) {
    char id[32];
    snprintf(id, sizeof id, "row%d", i);
    cJSON *row = cJSON_CreateObject();
    cJSON_AddStringToObject(row, "content_id", id);
    cJSON_AddStringToObject(row, "content_type", "series");
    cJSON_AddNumberToObject(row, "season", 1);
    cJSON_AddNumberToObject(row, "episode", 2);
    cJSON_AddNumberToObject(row, "last_watched", NOW - 1000);
    cJSON_AddItemToArray(page, row);
  }
  cJSON *match = item("row0", "series", 0, NEW, NEW, 8000, 120000, "row0:1:2");
  cJSON *absent = item("absent", "movie", 0, NEW, NEW, 8000, 120000, "absent");
  cJSON *lib = obj_with(match), *seen = J("[\"absent\"]");
  cJSON_AddItemToObject(lib, "absent", absent);
  cJSON_AddNumberToObject(match, NM_PROGRESS_EDIT, NOW);
  cJSON_AddNumberToObject(absent, NM_PROGRESS_EDIT, NOW);
  NmIn in = base(lib, empty, page, empty);
  in.prevP = seen;
  in.progCapped = in.progDeltaIncomplete = 1;
  NmOut out;
  nm_merge(&in, &out);
  CHECK(!out.writes, "a full page with incomplete delta history holds progress writes");
  nm_out_free(&out);
  in.progDeltaIncomplete = 0;
  nm_merge(&in, &out);
  CHECK(out.writes && !out.writes->next && out.writes->edits && !out.writes->edits->next &&
        !strcmp(out.writes->edits->id, "row0"), "a full 200-row page permits a newer exact episode edit");
  CHECK(js_num(absent, NM_PROGRESS_EDIT, 0) == NOW, "an ambiguous absence remains pending");
  nm_out_free(&out);
  in.progDeleted = seen;
  nm_merge(&in, &out);
  CHECK(!js_num(absent, NM_PROGRESS_EDIT, 0), "an exact delta deletion still wins on a truncated snapshot");
  nm_out_free(&out);
  cJSON_Delete(seen);
  cJSON_Delete(lib);
  cJSON_Delete(page);
  cJSON_Delete(empty);
}

static void t_tv_readd(void) {
  cJSON *lib = obj_with(item("old", "movie", 0, NEW, NEW, 0, 0, ""));
  cJSON *local = cJSON_GetObjectItem(lib, "old"), *empty = J("[]");
  cJSON *events = J("[{\"operation\":\"delete\",\"event_id\":2,\"content_id\":\"old\",\"content_type\":\"movie\"}]");
  cJSON *history = J("[]"), *ack = J("[\"movie\\nold\"]");
  cJSON *rows = nm_reconcile_delta(NM_LIBRARY, empty, events, history, ack, NULL);
  NmIn in = base(lib, rows, empty, empty);
  in.prevIds = history;
  cJSON_AddNumberToObject(local, NM_LIBRARY_EDIT, NOW);
  NmOut out;
  nm_merge(&in, &out);
  CHECK(out.writes && !strcmp(out.writes->rpc, "sync_push_library_items"), "a TV re-add survives its acknowledged delete echo");
  nm_out_free(&out);
  cJSON_Delete(rows);

  cJSON_AddItemToArray(events, J("{\"operation\":\"upsert\",\"event_id\":1,\"content_id\":\"old\",\"content_type\":\"movie\"}"));
  rows = nm_reconcile_delta(NM_LIBRARY, empty, events, history, ack, NULL);
  in.rLib = rows;
  nm_merge(&in, &out);
  CHECK(!out.writes && js_bool(local, "removed", 0) && !cJSON_GetArraySize(ack),
        "an intervening server upsert lets a subsequent server deletion win again");
  nm_out_free(&out);
  cJSON_Delete(rows);
  cJSON_Delete(history);
  cJSON_Delete(ack);
  cJSON_Delete(events);
  cJSON_Delete(empty);
  cJSON_Delete(lib);
}

static void t_delta_removals(void) {
  cJSON *snapshot = J("[{\"content_id\":\"old\",\"content_type\":\"movie\",\"progress_key\":\"opaque-key\"}]");
  cJSON *deletes = J("[{\"operation\":\"delete\",\"content_id\":\"old\",\"content_type\":\"movie\",\"progress_key\":\"opaque-key\"}]");
  cJSON *progressDelete = J("[{\"operation\":\"delete\",\"progress_key\":\"opaque-key\"}]");
  const char *keys[] = { "movie\nold", "old", "old" };
  for (int kind = 0; kind < NM_COLLECTIONS; kind++) {
    cJSON *history = J("[]");
    cJSON *final = nm_reconcile_delta(kind, snapshot, kind == NM_PROGRESS ? progressDelete : deletes, history, NULL, NULL);
    CHECK(cJSON_IsArray(final) && !cJSON_GetArraySize(final), "a deletion after the snapshot removes its row");
    int matched = 0;
    const cJSON *k;
    cJSON_ArrayForEach(k, history)
      matched |= cJSON_IsString(k) && !strcmp(k->valuestring, keys[kind]);
    CHECK(matched, "a deleted row keeps its local identity in server history");
    cJSON_Delete(final);
    cJSON_Delete(history);
  }
  cJSON *events = J("[{\"operation\":\"upsert\",\"event_id\":2,\"content_id\":\"old\","
                    "\"content_type\":\"movie\",\"name\":\"Resaved\"},"
                    "{\"operation\":\"delete\",\"event_id\":1,\"content_id\":\"old\",\"content_type\":\"movie\"}]");
  cJSON *history = J("[]");
  cJSON *final = nm_reconcile_delta(NM_LIBRARY, snapshot, events, history, NULL, NULL);
  CHECK(cJSON_GetArraySize(final) == 1 && !strcmp(js_str(cJSON_GetArrayItem(final, 0), "name", ""), "Resaved"),
        "a later upsert supersedes a deletion");
  cJSON_Delete(final);
  cJSON_Delete(history);
  cJSON_Delete(events);
  cJSON_Delete(snapshot);
  cJSON_Delete(deletes);
  cJSON_Delete(progressDelete);
}

static void t_big(void) { /* linear: 20000 rows against a library of 20000 */
  cJSON *lib = cJSON_CreateObject(), *rl = cJSON_CreateArray(), *e = J("[]");
  for (int i = 0; i < 20000; i++) {
    char b[160];
    snprintf(b, sizeof b, "{\"content_id\":\"tt%d\",\"content_type\":\"movie\",\"name\":\"x\"}", i);
    cJSON_AddItemToArray(rl, J(b));
    snprintf(b, sizeof b, "tt%d", i);
    cJSON_AddItemToObject(lib, b, item(b, "movie", 0, OLD, OLD, 0, 0, ""));
  }
  NmIn in = base(lib, rl, e, e);
  NmOut o;
  nm_merge(&in, &o);
  CHECK(cJSON_GetArraySize(o.libIds) == 20000, "a big library merges whole");
  nm_out_free(&o);
  cJSON_Delete(lib);
  cJSON_Delete(rl);
  cJSON_Delete(e);
}
static void t_sparse_status_delta(void) {
  cJSON *snapshot = J("[{\"content_id\":\"a\",\"content_type\":\"movie\",\"name\":\"A\","
                      "\"status\":\"completed\",\"status_updated_at\":1800000000000}]");
  cJSON *events = J("[{\"operation\":\"upsert\",\"content_id\":\"a\",\"content_type\":\"movie\","
                    "\"status\":\"plantowatch\",\"status_updated_at\":1700000000000}]");
  cJSON *history = J("[]");
  cJSON *rows = nm_reconcile_delta(NM_LIBRARY, snapshot, events, history, NULL, NULL);
  CHECK(cJSON_GetArraySize(rows) == 1 && !strcmp(js_str(rows->child, "status", ""), "completed") &&
        !strcmp(js_str(rows->child, "name", ""), "A"), "stale sparse event preserves newer snapshot status and metadata");
  cJSON_Delete(rows);
  cJSON_ReplaceItemInObject(events->child, "status_updated_at", cJSON_CreateNumber(NOW + 1));
  rows = nm_reconcile_delta(NM_LIBRARY, snapshot, events, history, NULL, NULL);
  CHECK(cJSON_GetArraySize(rows) == 1 && !strcmp(js_str(rows->child, "status", ""), "plantowatch") &&
        !strcmp(js_str(rows->child, "name", ""), "A"), "newer sparse event changes only status");
  cJSON_Delete(rows);
  cJSON_Delete(history);
  cJSON_Delete(snapshot);
  cJSON_Delete(events);
}

static void t_status_sync(void) {
  cJSON *lib = J("{}"), *empty = J("[]");
  cJSON *remote = J("[{\"content_id\":\"a\",\"content_type\":\"series\",\"name\":\"The show\","
                    "\"status\":\"hold\",\"status_updated_at\":1795000000000,\"added_at\":1700000000000,"
                    "\"description\":\"Phone\",\"imdb_rating\":8.4,\"poster_shape\":\"SQUARE\","
                    "\"genres\":[\"Drama\"],\"addon_base_url\":\"fixture\"}]");
  NmIn in = base(lib, remote, empty, empty);
  NmOut out;
  nm_merge(&in, &out);
  cJSON *it = cJSON_GetObjectItem(lib, "a");
  CHECK(nm_status(it) == NM_HOLD && !out.writes, "phone edit imports with no echo");
  CHECK(js_num(it, "imdbRating", 0) == 8.4, "IMDb rating imported for My List");
  CHECK(cJSON_GetArraySize(js_arr(it, "genres")) == 1, "phone genres available for local movie picks");
  nm_out_free(&out);
  CHECK(!nm_status_activity(it, NOW - 1e10, 0), "old progress leaves a manual pause alone");
  CHECK(nm_status_choose(it, NM_DROPPED, NOW), "TV chooses a newer status");
  in.libCapped = 1;
  nm_merge(&in, &out);
  CHECK(!out.writes && js_num(it, NM_LIBRARY_EDIT, 0) == NOW, "incomplete library holds pending status");
  nm_out_free(&out);
  in.libCapped = 0;
  nm_merge(&in, &out);
  CHECK(out.writes && !out.writes->next && !strcmp(out.writes->rpc, "sync_push_library_items"),
        "newer TV choice writes just one batch");
  cJSON *body = out.writes ? J(out.writes->body) : J("{}");
  const cJSON *r = cJSON_GetArrayItem(js_arr(body, "p_items"), 0);
  CHECK(js_num(body, "p_profile_id", 0) == 2 && !strcmp(js_str(body, "p_origin_client_id", ""), "c1"),
        "status write belongs to the active profile and client");
  CHECK(!strcmp(js_str(r, "status", ""), "dropped") && js_num(r, "status_updated_at", 0) == NOW &&
        js_num(r, "added_at", 0) == 1700000000000., "wire spelling and independent status clock");
  CHECK(js_num(r, "imdb_rating", 0) == 8.4 && !strcmp(js_str(r, "description", ""), "Phone") &&
        cJSON_GetArraySize(js_arr(r, "genres")) == 1 && !strcmp(js_str(r, "addon_base_url", ""), "fixture") &&
        !strcmp(js_str(r, "poster_shape", ""), "SQUARE"), "status write preserves phone metadata");
  cJSON_Delete(body);
  nm_out_free(&out);
  cJSON *row = remote->child;
  cJSON_ReplaceItemInObject(row, "status_updated_at", cJSON_CreateNumber(NOW + 500));
  cJSON_ReplaceItemInObject(row, "status", cJSON_CreateString("watching"));
  nm_merge(&in, &out);
  CHECK(!out.writes && nm_status(it) == NM_WATCHING && !js_num(it, NM_LIBRARY_EDIT, 0),
        "newer phone status supersedes a pending TV edit");
  nm_out_free(&out);
  cJSON_ReplaceItemInObject(row, "status", cJSON_CreateNull());
  nm_merge(&in, &out);
  CHECK(!out.writes && nm_status(it) == NM_WATCHING, "legacy remote rows preserve the local choice");
  nm_out_free(&out);
  CHECK(nm_status_activity(it, NOW + 500, 1) && js_num(it, NM_STATUS_AT, 0) == NOW + 501,
        "same-tick series completion advances the status clock");
  CHECK(nm_status_activity(it, NOW + 600, 0) && nm_status(it) == NM_WATCHING, "rewatching a show");
  cJSON *known = J("[\"series\\na\"]");
  in.prevIds = known;
  in.rLib = empty;
  nm_merge(&in, &out);
  CHECK(js_bool(it, "removed", 0) && !out.writes, "pending status never revives a deleted save");
  nm_out_free(&out);
  CHECK(!nm_status_choose(it, NM_HOLD, NOW + 700), "removed title cannot be edited");
  CHECK(!nm_status_allowed("tv", NM_COMPLETED) && !nm_status_allowed("movie", NM_HOLD) &&
        !nm_status_allowed("movie", NM_WATCHING) && nm_status_allowed("movie", NM_PLAN) &&
        nm_status_allowed("anime", NM_WATCHING), "chooser types follow Smart TV 1.6.2");
  cJSON_Delete(known);
  cJSON_Delete(lib);
  cJSON_Delete(empty);
  cJSON_Delete(remote);
}

static void t_late_movie(void) {
  cJSON *it = item("film", "movie", 0, NEW, NEW, 42000, 300000, "film");
  cJSON *lib = obj_with(it), *empty = J("[]"), *seen = J("[\"film\"]");
  cJSON *watched = J("[{\"content_id\":\"film\",\"content_type\":\"movie\",\"watched_at\":1795000000000}]");
  NmIn in = base(lib, empty, empty, watched);
  in.prevP = seen;
  NmOut out;
  nm_merge(&in, &out);
  CHECK(js_num(js_obj(it, "state"), "timeOffset", 0) == 42000 && !out.writes,
        "late movie completion cannot clear a newer synced rewatch");
  nm_out_free(&out);
  nm_merge(&in, &out);
  CHECK(!js_num(js_obj(it, "state"), "timeOffset", 0), "a known old watch cannot mask a later phone removal");
  nm_out_free(&out);
  cJSON_Delete(lib);
  cJSON_Delete(empty);
  cJSON_Delete(seen);
  cJSON_Delete(watched);
}

static void t_rewatch(void) {
  cJSON *empty = J("[]"), *lib = J("{}");
  cJSON *saved = J("[{\"content_id\":\"s\",\"content_type\":\"series\",\"status\":\"completed\","
                   "\"status_updated_at\":1794000000000,\"added_at\":1700000000000}]");
  cJSON *positions = J("[{\"content_id\":\"s\",\"content_type\":\"series\",\"video_id\":\"opaque\","
                       "\"season\":1,\"episode\":2,\"position\":50000,\"duration\":120000,"
                       "\"last_watched\":1797000000000,\"progress_key\":\"key\"}]");
  cJSON *watched = J("[{\"content_id\":\"s\",\"content_type\":\"series\",\"season\":1,\"episode\":2,"
                     "\"watched_at\":1795000000000}]");
  NmIn in = base(lib, saved, positions, watched);
  NmOut out;
  nm_merge(&in, &out);
  cJSON *it = cJSON_GetObjectItem(lib, "s");
  const cJSON *state = js_obj(it, "state");
  CHECK(nm_status(it) == NM_WATCHING && js_num(state, "timeOffset", 0) == 50000 &&
        cJSON_GetArraySize(js_arr(state, "nvEps")) == 1, "older completion preserves a phone rewatch and history");
  nm_out_free(&out);
  cJSON_AddNumberToObject(it, NM_PROGRESS_EDIT, NOW);
  cJSON *seen = J("[\"s_s1e2\"]");
  in.prevP = seen;
  in.rProg = empty;
  nm_merge(&in, &out);
  CHECK(js_num(state, "timeOffset", 0) == 50000 && js_num(it, NM_PROGRESS_EDIT, 0) == NOW &&
        out.writes && !strcmp(out.writes->rpc, "sync_push_watch_progress"),
        "late clear paired with an older completion cannot erase a new TV rewatch");
  nm_out_free(&out);
  in.rProg = positions;
  cJSON_ReplaceItemInObject(watched->child, "watched_at", cJSON_CreateNumber(NOW + 50));
  cJSON_ReplaceItemInObject(watched->child, "episode", cJSON_CreateNumber(3));
  nm_merge(&in, &out);
  CHECK(js_num(state, "timeOffset", 0) == 50000, "finishing another episode does not reset this one");
  nm_out_free(&out);
  cJSON_ReplaceItemInObject(watched->child, "episode", cJSON_CreateNumber(2));
  nm_merge(&in, &out);
  CHECK(!js_num(state, "timeOffset", 0) && !js_num(it, NM_PROGRESS_EDIT, 0),
        "newer completion of the matching opaque episode retires stale progress");
  nm_out_free(&out);
  cJSON_ReplaceItemInObject(watched->child, "watched_at", cJSON_CreateNumber(NOW + 100));
  cJSON_DeleteItemFromObject(watched->child, "season");
  cJSON_DeleteItemFromObject(watched->child, "episode");
  nm_merge(&in, &out);
  CHECK(nm_status(it) == NM_COMPLETED && !js_num(state, "timeOffset", 0) && !*js_str(state, "video_id", ""),
        "finished series stays finished with no stale Up next anchor");
  nm_out_free(&out);
  cJSON_ReplaceItemInObject(positions->child, "last_watched", cJSON_CreateNumber(NOW + 150));
  cJSON_ReplaceItemInObject(positions->child, "position", cJSON_CreateNumber(115000));
  nm_merge(&in, &out);
  CHECK(nm_status(it) == NM_COMPLETED, "a progress save during the finale credits preserves Completed");
  nm_out_free(&out);
  cJSON_ReplaceItemInObject(positions->child, "position", cJSON_CreateNumber(50000));
  cJSON_ReplaceItemInObject(positions->child, "last_watched", cJSON_CreateNumber(NOW + 200));
  nm_merge(&in, &out);
  CHECK(nm_status(it) == NM_WATCHING && js_num(state, "timeOffset", 0) == 50000,
        "newer rewatch wins with the opposite arrival order");
  nm_out_free(&out);
  cJSON_Delete(seen);
  cJSON_Delete(lib);
  cJSON_Delete(positions);
  cJSON_Delete(watched);
  cJSON_Delete(saved);
  cJSON_Delete(empty);
}

int main(void) {
  t_status_sync();
  t_sparse_status_delta();
  t_rewatch();
  t_late_movie();
  t_pull_new_title();
  t_removed_here_stays();
  t_removed_on_phone();
  t_library_edits_only();
  t_capped_no_push();
  t_progress_down();
  t_progress_after_removal();
  t_progress_up();
  t_progress_finished();
  t_progress_newer_phone();
  t_opaque_episode();
  t_progress_batches();
  t_watched();
  t_watched_up();
  t_watched_remove();
  t_phone_removal_wins();
  t_library_type_identity();
  t_delta_removals();
  t_tv_readd();
  t_full_progress_page();
  t_big();
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
