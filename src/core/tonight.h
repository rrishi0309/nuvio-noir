#ifndef SB_TONIGHT_CORE_H
#define SB_TONIGHT_CORE_H

#include "cJSON.h"
#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef uint32_t TonightGenres;
typedef struct {
  TonightGenres genres;
  time_t released;
  int minutes, unreleased;
} TonightMovie;

int tonight_saved(const cJSON *row);
int tonight_taste_source(const cJSON *row); /* saved, non-dropped movies, including watched titles */
TonightGenres tonight_genres(const cJSON *row);
void tonight_read(TonightMovie *out, const cJSON *row, const cJSON *meta);
const char *tonight_genre_name(int index); /* 0 is any genre, NULL marks the end */
TonightGenres tonight_genre(const char *name);
time_t tonight_first_finish(time_t now); /* next local half hour */
int tonight_fits(const TonightMovie *movie, time_t now, time_t finish,
                 TonightGenres genre, const TonightGenres *guests, int count);
/* Walk forward from the last pick, omitting it. Ties stay in library order. */
int tonight_choose(const TonightMovie *movies, int n, int last, time_t now, time_t finish,
                   TonightGenres genre, const TonightGenres *guests, int count);

#endif
