#ifndef SB_RECENT_H
#define SB_RECENT_H
#include <string.h>
#include <strings.h>

#define RECENT_MAX 8
#define QUERY_CAP 64 /* a query with its end: 63 Latin letters, or about 31 Arabic or Russian ones */
typedef struct {
  char q[RECENT_MAX][QUERY_CAP];
  int n;
} Recent;

static inline void recent_remove(Recent *h, int i) {
  if (i < 0 || i >= h->n)
    return;
  --h->n;
  if (i < h->n)
    memmove(h->q[i], h->q[i + 1], (size_t)(h->n - i) * sizeof h->q[0]);
  memset(h->q[h->n], 0, sizeof h->q[0]);
}
static inline void recent_commit(Recent *h, const char *q) {
  while (*q == ' ')
    ++q;
  size_t n = strlen(q);
  while (n && q[n - 1] == ' ')
    --n;
  if (!n || n >= sizeof h->q[0])
    return;
  char label[QUERY_CAP] = {0};
  memcpy(label, q, n);
  for (int i = 0; i < h->n; i++)
    if (!strcasecmp(h->q[i], label)) {
      recent_remove(h, i);
      break;
    }
  if (h->n == RECENT_MAX)
    recent_remove(h, RECENT_MAX - 1);
  memmove(h->q[1], h->q[0], (size_t)h->n * sizeof h->q[0]);
  memcpy(h->q[0], label, sizeof label);
  ++h->n;
}
#endif
