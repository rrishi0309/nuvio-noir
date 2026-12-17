#include "core/dialogue.h"
#include "core/subfold.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

void dialogue_append(char *field, size_t cap, const char *utf8) {
  size_t n = strlen(field);
  if (!strcmp(utf8, "\b")) {
    if (n) {
      do {
        n--;
      } while (n && (field[n] & 0xc0) == 0x80);
      field[n] = 0;
    }
    return;
  }
  const unsigned char *p = (const unsigned char *)utf8;
  while (*p) {
    const unsigned char *a = p;
    if (sub_next(&p) < 32)
      continue;
    size_t bytes = (size_t)(p - a);
    if (n + bytes >= cap)
      break;
    memcpy(field + n, a, bytes);
    n += bytes;
    field[n] = 0;
  }
}

/* Treat punctuation, line breaks and runs of whitespace as a single space. */
static unsigned next_word_char(const unsigned char **p) {
  unsigned c = sub_lower(sub_next(p));
  if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
    return c;
  return c <= 0xa0 || (c >= 0x2000 && c <= 0x206f) || c == 0x3000 ? ' ' : c;
}

int dialogue_begin(Dialogue *d, const char *query) {
  d->count = d->partial = d->length = 0;
  const unsigned char *p = (const unsigned char *)query;
  while (*p && d->length < DIALOGUE_QUERY) {
    unsigned c = next_word_char(&p);
    if (c != ' ' || (d->length && d->query[d->length - 1] != ' '))
      d->query[d->length++] = c;
  }
  if (d->length && d->query[d->length - 1] == ' ')
    d->length--;
  /* KMP bounds work even for very long or repetitive untrusted cues. */
  d->prefix[0] = 0;
  for (int i = 1, k = 0; i < d->length; i++) {
    while (k && d->query[k] != d->query[i])
      k = d->prefix[k - 1];
    if (d->query[k] == d->query[i])
      k++;
    d->prefix[i] = k;
  }
  return d->length;
}

void dialogue_add(Dialogue *d, double start, double delay, const char *text) {
  if (!text || !d->length || !isfinite(start + delay) || start + delay > INT_MAX)
    return;
  const unsigned char *p = (const unsigned char *)text;
  int space = 0, k = 0;
  while (*p) {
    unsigned c = next_word_char(&p);
    if (space && c == ' ')
      continue;
    space = c == ' ';
    while (k && d->query[k] != c)
      k = d->prefix[k - 1];
    if (d->query[k] == c && ++k == d->length) {
      if (d->count == DIALOGUE_RESULTS) {
        d->partial = 1;
        return;
      }
      DialogueHit *h = &d->hits[d->count++];
      h->time = fmax(0, start + delay);
      /* Start long excerpts a little before the match, on a character boundary. */
      const unsigned char *a = (const unsigned char *)text;
      if (p - a > 192) {
        a = p - 192;
        while ((*a & 0xc0) == 0x80)
          a++;
      }
      size_t n = 0;
      while (*a) {
        const unsigned char *s = a;
        unsigned ch = sub_next(&a);
        size_t bytes = (size_t)(a - s);
        if (n + bytes >= sizeof h->line)
          break;
        if (ch < 32)
          h->line[n++] = ' ';
        else {
          memcpy(h->line + n, s, bytes);
          n += bytes;
        }
      }
      h->line[n] = 0;
      return;
    }
  }
}

static int compare(const void *a, const void *b) {
  double t = ((const DialogueHit *)a)->time, u = ((const DialogueHit *)b)->time;
  return t < u ? -1 : t > u;
}

void dialogue_sort(Dialogue *d) {
  qsort(d->hits, d->count, sizeof *d->hits, compare);
}
