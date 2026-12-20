#pragma once
#include "cJSON.h"
#include <time.h>

#define TVMIX_KEY "tvMix"
#define TVMIX_TITLES 12
#define TVMIX_EPISODES 60

typedef enum { TVMIX_OFF, TVMIX_SEQUENTIAL, TVMIX_SHUFFLE } TvMixMode;
typedef struct {
  char type[16], id[64];
  TvMixMode mode;
} TvMixTitle;

typedef struct {
  char vid[80];
} TvMixVideo;

typedef struct {
  TvMixVideo videos[TVMIX_EPISODES];
  int count;
} TvMixPool;

typedef struct {
  TvMixVideo video;
  int title;
} TvMixEntry;

typedef struct {
  TvMixTitle titles[TVMIX_TITLES];
  TvMixEntry entries[TVMIX_EPISODES];
  int count;
} TvMixQueue;

int tvmix_read(const cJSON *node, TvMixTitle titles[TVMIX_TITLES]);
cJSON *tvmix_write(const TvMixTitle *titles, int count);
int tvmix_saved(const cJSON *item, const char *type);
int tvmix_still_eligible(const TvMixTitle *title, const cJSON *item, const cJSON *videos, const char *id, time_t now);
void tvmix_collect(TvMixPool *pool, const TvMixTitle *title, const cJSON *item, const cJSON *videos, time_t now,
                   unsigned (*random_value)(void));
void tvmix_interleave(TvMixQueue *queue, const TvMixTitle *titles, const TvMixPool *pools, int count);
