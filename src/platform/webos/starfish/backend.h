#ifndef NOIR_STARFISH_BACKEND_H
#define NOIR_STARFISH_BACKEND_H
#include "demux.h"

typedef struct {
  SfFormat format;
  int loaded, ended, buffering, presented, dropped;
  double time, buffered;
  const char *failure; /* static reason, never service text */
} SfStatus;

int sf_start(unsigned id, const char *url, const char *app, const char *window, double at);
void sf_stop(unsigned id);
void sf_pause(unsigned id, int paused);
void sf_seek(unsigned id, double at);
void sf_poll(unsigned id, SfStatus *status);
int sf_releasing(void);
#endif
