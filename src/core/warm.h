/* Detail's background lookup. Call from the main thread. */
#ifndef SB_WARM_H
#define SB_WARM_H
#include "core/best.h"

#define WARM_GROUPS 23
#define WARM_PER_GROUP 150
#define WARM_STREAMS 1000

typedef struct { const Stream *pick; int count, checking; } WarmInfo;
void warm_start(const char *type, const char *vid, int durMin); /* once when Detail knows what Play targets */
void warm_cancel(void);                                       /* when Detail leaves */
void warm_tick(void);                                         /* cancels on playback or a change of profile/addons */
int warm_info(const char *type, const char *vid, WarmInfo *out); /* pick borrowed until the next warm update */
/* Replay groups by addon index, then cancel an in-flight warm lookup. The mask includes empty answers. */
typedef void (*WarmPartCb)(const StreamGroup *g, int idx, void *ud);
unsigned long long warm_sources(const char *type, const char *vid, WarmPartCb cb, void *ud);
#endif
