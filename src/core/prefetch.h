#ifndef SB_PREFETCH_H
#define SB_PREFETCH_H
#include "core/net.h"

/* One title-page scope, up to eight background requests in any twelve seconds. */
enum { PREFETCH_REQUESTS = 8, PREFETCH_STREAMS = 4 };
int prefetch_get(const char *url, size_t maxBody, NetCb cb, void *ud);
int prefetch_addon(const char *url, size_t maxBody, NetCb cb, void *ud);
void prefetch_cancel(void);

#endif
