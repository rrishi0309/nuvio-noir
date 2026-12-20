/* Share a snapshot of favourite genres with the other profiles on this TV.
   Keep it on the local roster, so picking a guest never opens another
   profile's state, saved titles, recommendations or viewing history. */
#include "core/movieguests.h"
#include "core/json.h"
#include "core/prof.h"
#include "core/store.h"
#include "core/stremio.h"
#include "core/tonight.h"
#include <stdio.h>
#include <string.h>

static const char *roster(void) {
  return acct_is_nuvio() ? "nvProfiles" : "spProfiles";
}
static int eligible(const cJSON *row) {
  if (!row || !*js_str(row, "name", ""))
    return 0;
  if (!acct_is_nuvio())
    return !*js_str(row, "pin", "");
  /* A PIN verified earlier in this session does not make a locked profile
     available as a guest. Wait for both halves of a new roster. */
  return !nv_profiles_loading() && nv_profile_locks_fresh() && js_bool(row, "pinVerified", 0) &&
         !js_bool(row, "pin", 1) && nv_profile_can_open((int)js_num(row, "i", 0));
}
static cJSON *current(void) {
  int id = prof_current();
  if (id <= 0 || !sb_signed_in())
    return NULL;
  cJSON *row;
  cJSON_ArrayForEach(row, store_node(roster()))
    if (js_num(row, "i", 0) == id)
      return row;
  return NULL;
}
int movie_can_share(void) {
  return eligible(current());
}
int movie_sharing(void) {
  return js_arr(current(), "movieGenres") != NULL;
}

static cJSON *favourites(void) {
  int votes[32] = { 0 };
  const cJSON *item;
  cJSON_ArrayForEach(item, store_node("lib")) {
    if (strcmp(js_str(item, "type", ""), "movie") || js_bool(item, "removed", 1) || js_bool(item, "temp", 0) ||
        !strcmp(js_str(item, "nvStatus", ""), "dropped"))
      continue;
    const char *id = js_str(item, "_id", "");
    if (!*id || strlen(id) >= sizeof(((Item *)0)->id))
      continue;
    const cJSON *meta = sb_meta_cached("movie", id);
    const cJSON *genres = js_arr(meta, "genres"), *g;
    if (!genres || !genres->child)
      genres = js_arr(item, "genres");
    TonightGenres mask = 0;
    cJSON_ArrayForEach(g, genres)
      mask |= tonight_genre(cJSON_IsString(g) ? g->valuestring : js_str(g, "name", ""));
    for (int i = 0; mask; i++, mask >>= 1)
      votes[i] += mask & 1;
  }
  const char *names[6];
  int n = 0;
  while (n < 6) {
    int best = 0;
    for (int i = 1; i < 32; i++)
      if (votes[i] > votes[best])
        best = i;
    if (!votes[best])
      break;
    names[n++] = tonight_genre_name(best + 1);
    votes[best] = 0;
  }
  return n ? cJSON_CreateStringArray(names, n) : NULL;
}

int movie_share(int on) {
  cJSON *row = current();
  if (!row || (on && !eligible(row)))
    return 0;
  if (!!on == movie_sharing())
    return 1;
  if (on) {
    cJSON *list = favourites();
    if (!list || !cJSON_AddItemToObject(row, "movieGenres", list)) {
      cJSON_Delete(list);
      return 0;
    }
  } else
    cJSON_DeleteItemFromObjectCaseSensitive(row, "movieGenres");
  const char *key = roster();
  store_set_node(key, store_node(key));
  int saved = store_flush();
  if (!saved && on) {
    cJSON_DeleteItemFromObjectCaseSensitive(row, "movieGenres");
    store_set_node(key, store_node(key));
  }
  if (!on && !store_forget_copies())
    return 0;
  return saved;
}

void movie_confirm_guests(void (*cb)(int ok, const char *err, void *ud), void *ud) {
  if (acct_is_nuvio())
    nv_confirm_guest_profiles(cb, ud);
  else
    cb(1, NULL, ud);
}

int movie_guests(MovieGuest *out, int cap) {
  const cJSON *self = current();
  if (!out || cap <= 0 || !eligible(self) || (acct_is_nuvio() && !nv_guest_profiles_fresh()))
    return 0;
  const cJSON *row;
  int count = 0;
  cJSON_ArrayForEach(row, store_node(roster())) {
    const cJSON *list = js_arr(row, "movieGenres");
    if (row == self || !list || js_num(row, "i", 0) <= 0 || !eligible(row))
      continue;
    MovieGuest *p = out + count;
    p->id = (int)js_num(row, "i", 0);
    snprintf(p->name, sizeof p->name, "%s", js_str(row, "name", ""));
    p->n = 0;
    const cJSON *g;
    cJSON_ArrayForEach(g, list) {
      if (p->n == 6)
        break;
      if (cJSON_IsString(g) && tonight_genre(g->valuestring)) {
        snprintf(p->genres[p->n], sizeof p->genres[0], "%s", g->valuestring);
        p->n++;
      }
    }
    if (p->n && ++count == cap)
      break;
  }
  return count;
}
