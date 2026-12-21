#include "core/tonight.h"
#include "core/json.h"
#include "core/nuvio_merge.h"
#include "core/reltime.h"
#include "core/stremio.h"
#include "core/upnext.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

static const char *const genres[] = {
  "Any genre", "Action", "Adventure", "Animation", "Biography", "Comedy", "Crime", "Documentary",
  "Drama", "Family", "Fantasy", "Film-Noir", "History", "Horror", "Music", "Musical", "Mystery",
  "Romance", "Sci-Fi", "Short", "Sport", "Thriller", "TV Movie", "War", "Western"
};

const char *tonight_genre_name(int index) {
  return index >= 0 && index < (int)(sizeof genres / sizeof *genres) ? genres[index] : NULL;
}

TonightGenres tonight_genre(const char *name) {
  if (!name)
    return 0;
  if (!strcasecmp(name, "Science Fiction") || !strcasecmp(name, "Science-Fiction"))
    name = "Sci-Fi";
  if (!strcasecmp(name, "Film Noir"))
    name = "Film-Noir";
  for (int i = 1; tonight_genre_name(i); i++)
    if (!strcasecmp(name, genres[i]))
      return UINT32_C(1) << (i - 1);
  return 0;
}

static NmStatus saved_status(const cJSON *row) {
  const char *id = js_str(row, "_id", "");
  if (!*id || strlen(id) >= sizeof(((Item *)0)->id) || !row->string || strcmp(row->string, id) ||
      strcmp(js_str(row, "type", ""), "movie") || js_bool(row, "removed", 1) || js_bool(row, "temp", 0))
    return NM_UNSET;
  return nm_status(row);
}

int tonight_saved(const cJSON *row) {
  NmStatus status = saved_status(row);
  const cJSON *state = js_obj(row, "state");
  if (sb_place_done(js_num(state, "timeOffset", 0), js_num(state, "duration", 0), 0))
    return 0; /* left in its credits: seen */
  return status != NM_UNSET && status != NM_COMPLETED && status != NM_DROPPED &&
         *js_str(row, "name", "") && !lib_movie_watched(row);
}

int tonight_taste_source(const cJSON *row) {
  NmStatus status = saved_status(row);
  return status != NM_UNSET && status != NM_DROPPED;
}

TonightGenres tonight_genres(const cJSON *row) {
  const cJSON *node;
  TonightGenres out = 0;
  cJSON_ArrayForEach(node, js_arr(row, "genres"))
    out |= tonight_genre(cJSON_IsString(node) ? node->valuestring : js_str(node, "name", ""));
  return out;
}

static int release_time(const char *text, time_t *at) {
  if (!sb_parse_release(text, at))
    return 0;
  if (strlen(text) != 10)
    return 1;
  /* Date-only movie releases are local days. Check that the parser didn't
     normalize an invalid date before converting its UTC calendar to local. */
  struct tm day;
  char date[16];
  if (!gmtime_r(at, &day) || !strftime(date, sizeof date, "%Y-%m-%d", &day) || strcmp(text, date))
    return 0;
  day.tm_isdst = -1;
  *at = mktime(&day);
  return 1;
}

static void read_release(TonightMovie *out, const cJSON *row) {
  const char *fields[] = { "released", "firstAired", "release_date", "releaseInfo" };
  for (size_t i = 0; i < sizeof fields / sizeof *fields; i++) {
    const char *text = js_str(row, fields[i], "");
    time_t at;
    if (!strcasecmp(text, "TBA") || !strcasecmp(text, "Coming Soon"))
      out->unreleased = 1;
    if (release_time(text, &at) && at > out->released)
      out->released = at;
  }
  const char *status = js_str(row, "status", "");
  if (!strcasecmp(status, "Planned") || !strcasecmp(status, "In Production") ||
      !strcasecmp(status, "Post Production") || !strcasecmp(status, "Rumored") || sb_video_is_tba(row))
    out->unreleased = 1;
}

void tonight_read(TonightMovie *out, const cJSON *row, const cJSON *meta) {
  *out = (TonightMovie){ 0 };
  const char *id = js_str(row, "_id", "");
  if (strcmp(js_str(meta, "id", id), id) || strcmp(js_str(meta, "type", "movie"), "movie"))
    meta = NULL;
  CatalogMetrics saved, fresh;
  catalog_metrics_read(&saved, row);
  catalog_metrics_read(&fresh, meta);
  out->minutes = fresh.runtime ? fresh.runtime : saved.runtime;
  out->genres = tonight_genres(meta);
  if (!out->genres)
    out->genres = tonight_genres(row);
  read_release(out, row);
  read_release(out, meta);
  /* A release year is useful when the source omitted an actual date. */
  int year = fresh.year ? fresh.year : saved.year;
  if (!out->released && year > 1970) {
    struct tm start = { .tm_year = year - 1900, .tm_mday = 1, .tm_isdst = -1 };
    time_t at = mktime(&start);
    if (at != (time_t)-1)
      out->released = at;
  }
}

time_t tonight_first_finish(time_t now) {
  struct tm local;
  if (!localtime_r(&now, &local))
    return now + 1800;
  return now + 60 * (30 - local.tm_min % 30) - local.tm_sec;
}

int tonight_fits(const TonightMovie *movie, time_t now, time_t finish,
                 TonightGenres genre, const TonightGenres *guests, int count) {
  if (movie->minutes <= 0 || movie->unreleased || movie->released > now ||
      difftime(finish, now) < movie->minutes * 60.0 || (genre && !(movie->genres & genre)))
    return 0;
  for (int i = 0; i < count; i++)
    if (!(movie->genres & guests[i]))
      return 0;
  return 1;
}

int tonight_choose(const TonightMovie *movies, int n, int last, time_t now, time_t finish,
                   TonightGenres genre, const TonightGenres *guests, int count) {
  int i = last;
  for (int seen = 0; seen < n; seen++) {
    i = i + 1 == n ? 0 : i + 1;
    if (i != last && tonight_fits(movies + i, now, finish, genre, guests, count))
      return i;
  }
  return -1;
}
