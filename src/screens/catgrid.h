#ifndef SB_CATGRID_H
#define SB_CATGRID_H
#include "core/app.h"
typedef struct {
  CatalogDef def;
  char title[96];
  int discover, tv;
} CatParams;
extern Screen catScreen;
void catgrid_open_discover(int tv); /* 0 movies, 1 TV */
#endif
