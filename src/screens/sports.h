/* Sport on the viewer's own channels: what is on now and in the next 24 hours, the Formula 1 weekend, and reminders. */
#ifndef SB_SPORTS_H
#define SB_SPORTS_H
#include "core/app.h"

extern Screen sportScreen;
void sports_open(void);
void sports_tick(void); /* every frame, whatever is on screen: reminders */
int sports_channel_step(const char *id, int step, Item *out); /* the channel above or below in the list */
void live_find_open(void); /* the app's Search, with Back returning here */
#endif
