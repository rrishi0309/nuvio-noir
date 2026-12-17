#pragma once
#include <stddef.h>

#define DIALOGUE_RESULTS 256
#define DIALOGUE_QUERY 96
typedef struct {
  double time;
  char line[256];
} DialogueHit;
typedef struct {
  DialogueHit hits[DIALOGUE_RESULTS];
  int count, partial, length;
  unsigned query[DIALOGUE_QUERY];
  int prefix[DIALOGUE_QUERY];
} Dialogue;

/* Collect matches without retaining any pointers into a decoder or subtitle list. */
int dialogue_begin(Dialogue *d, const char *query);
void dialogue_add(Dialogue *d, double start, double delay, const char *text);
void dialogue_sort(Dialogue *d);
void dialogue_append(char *field, size_t cap, const char *utf8);
