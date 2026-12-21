/* What a profile keeps about Live TV on this device: the channels last watched, and reminders. Main thread only. */
#ifndef SB_LIVEKEPT_H
#define SB_LIVEKEPT_H
#include "core/stremio.h"
#include <time.h>

#define LIVEKEPT_RECENT 12
void recent_channel_add(const char *id, const char *name, const char *logo, const char *poster); /* it showed a picture */
int recent_channels(Item *out, int max); /* newest first */
void recent_channels_clear(void);

#define REMINDERS_MAX 20
#define REMIND_BEFORE 300 /* seconds */
typedef struct {
  char channel[64]; /* "" for a Formula 1 session, whose channel is looked for when it comes */
  char name[96]; /* the channel's */
  char title[160];
  time_t start, end;
} Reminder;
int reminder_on(const char *channel, time_t start, const char *title);
int reminder_add(const Reminder *r, time_t now); /* 0 when the list is full or it could not be kept */
void reminder_remove(const char *channel, time_t start, const char *title);
int reminders(Reminder *out, int max, time_t now); /* soonest first */
int reminder_due(time_t now, Reminder *out); /* one that comes due is given once, and is gone */
#endif
