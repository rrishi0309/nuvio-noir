/* Nuvio's Home settings ("nvHomeCats"): checking a list that came down, and what it says of one catalogue. Pure work on
   the trees it is given (tested alone in tests/nuvio). */
#ifndef SB_NUVIO_HOME_H
#define SB_NUVIO_HOME_H
#include "cJSON.h"

typedef struct {
  const cJSON *ad, *cat;
  int ai, ci, idx, listed, ord;
  const char *title; /* the title Nuvio gives it, or NULL */
} CatRef;

int nv_home_items_ok(const cJSON *items); /* an array of items this build can read */
const cJSON *nv_home_item(const cJSON *items, const cJSON *ad, const char *type, const char *id);
int nv_home_hidden(const cJSON *it);
int nv_home_cmp(const CatRef *a, const CatRef *b);
int nv_home_ref(const cJSON *items, CatRef *r);
/* Device-only keys distinguish configured copies of the same addon without persisting private URLs. */
void nv_row_key(char out[20], char kind, const char *name, const char *type, const char *id);
void nv_home_key(const CatRef *r, char out[20]);
int nv_home_local(const cJSON *prefs, CatRef *r); /* after nv_home_ref: hide locally or promote in local order */
#endif
