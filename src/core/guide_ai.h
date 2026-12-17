#ifndef SB_GUIDE_AI_H
#define SB_GUIDE_AI_H
#include "core/net.h"
#include "cJSON.h"

#define GUIDE_KEY_CAP 256
#define GUIDE_SOURCES 3
typedef struct {
  int season, episode;
  char overview[1536];
} GuideSource;
typedef struct {
  int count;
  GuideSource source[GUIDE_SOURCES]; /* most recent first */
} GuideContext;

void guide_context(GuideContext *out, const cJSON *videos, const int *watched, const cJSON *selected);
int guide_valid_key(const char *key);
int guide_has_key(void);
int guide_enabled(void);
int guide_save_key(const char *key); /* never grants consent */
int guide_consent(int enable);
int guide_clear(void);
enum { GUIDE_RECAP, GUIDE_PEOPLE };
unsigned guide_request(const GuideContext *ctx, int kind, NetCb cb, void *ud);
const char *guide_answer(const cJSON *response); /* borrowed, NULL if blocked or incomplete */
#endif
