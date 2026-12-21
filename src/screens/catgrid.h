#ifndef SB_CATGRID_H
#define SB_CATGRID_H
#include "core/app.h"
typedef struct {
  CatalogDef def;
  char title[96];
  int discover, tv;
  char channel[sizeof(((Item *)0)->id)];
} CatParams;
extern Screen catScreen;
int catgrid_discover_available(void);
int catgrid_is_discover(void);
int catgrid_is_channels(void);
int catgrid_channel_step(const char *id, int step, Item *out);
const Item *catgrid_channel(const char *id); /* one in the list that is open, or NULL */
void catgrid_open_discover(int tv); /* 0 movies, 1 TV */
#endif
