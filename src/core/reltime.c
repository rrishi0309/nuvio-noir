#include "core/reltime.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sb_fmt_clock(const struct tm *local, int ampm, char *out, size_t cap) {
  int h = local->tm_hour;
  if (ampm)
    snprintf(out, cap, "%d:%02d %s", h % 12 ? h % 12 : 12, local->tm_min, h < 12 ? "AM" : "PM");
  else
    snprintf(out, cap, "%02d:%02d", h, local->tm_min);
}

static int two_digits(const char *p) {
  return isdigit((unsigned char)p[0]) && isdigit((unsigned char)p[1]) ? (p[0] - '0') * 10 + (p[1] - '0') : -1;
}
static int parse_offset(const char *p, long *off, const char **end) {
  int sign = *p++ == '-' ? -1 : 1;
  int hh = two_digits(p), mm = 0;
  if (hh < 0 || hh > 14)
    return 0;
  p += 2;
  int colon = *p == ':';
  p += colon;
  if (colon || isdigit((unsigned char)*p)) {
    mm = two_digits(p);
    if (mm < 0 || mm > 59)
      return 0;
    p += 2;
  }
  if (isdigit((unsigned char)*p))
    return 0;
  *off = sign * (hh * 3600L + mm * 60L);
  if (end)
    *end = p;
  return 1;
}
int sb_parse_programme_time(const char *r, time_t *out) {
  if (!r || strlen(r) < 16 || r[4] != '-' || r[7] != '-' || r[10] != 'T' || r[13] != ':')
    return 0;
  int century = two_digits(r), year = two_digits(r + 2), month = two_digits(r + 5), day = two_digits(r + 8);
  int hour = two_digits(r + 11), minute = two_digits(r + 14), second = 0;
  if (century < 19 || year < 0 || month < 1 || month > 12 || day < 1 || day > 31 ||
      hour < 0 || hour > 23 || minute < 0 || minute > 59)
    return 0;
  const char *p = r + 16;
  if (*p == ':') {
    second = two_digits(p + 1);
    if (second < 0 || second > 59)
      return 0;
    p += 3;
    if (*p == '.') {
      if (!isdigit((unsigned char)*++p))
        return 0;
      while (isdigit((unsigned char)*p))
        p++;
    }
  }
  long off = 0;
  if (*p == '+' || *p == '-') {
    if (!parse_offset(p, &off, &p))
      return 0;
  } else if (*p == 'Z')
    p++;
  if (*p)
    return 0;
  struct tm tm = { .tm_year = century * 100 + year - 1900, .tm_mon = month - 1, .tm_mday = day,
                   .tm_hour = hour, .tm_min = minute, .tm_sec = second };
  time_t utc = timegm(&tm);
  if (tm.tm_mday != day || utc == (time_t)-1)
    return 0; /* timegm normalizes an impossible day into the next month */
  int64_t adjusted = (int64_t)utc - off;
  *out = (time_t)adjusted;
  return (int64_t)*out == adjusted;
}

int sb_parse_release(const char *r, time_t *out) {
  struct tm tm;
  memset(&tm, 0, sizeof tm);
  if (!r || strlen(r) < 10 || sscanf(r, "%d-%d-%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) != 3 || tm.tm_year < 1900 ||
      tm.tm_mon < 1 || tm.tm_mon > 12 || tm.tm_mday < 1 || tm.tm_mday > 31)
    return 0;
  tm.tm_year -= 1900;
  tm.tm_mon -= 1;
  long off = 0;
  const char *p = r + 10;
  int used = 0;
  if ((*p == 'T' || *p == ' ') && sscanf(p + 1, "%d:%d%n", &tm.tm_hour, &tm.tm_min, &used) == 2) {
    p += 1 + used;
    if (*p == ':') {
      tm.tm_sec = atoi(++p);
      while (isdigit((unsigned char)*p))
        p++;
    }
    if (*p == '.')
      while (isdigit((unsigned char)*++p))
        ;
    if ((*p == '+' || *p == '-') && !parse_offset(p, &off, NULL))
      return 0;
  }
  *out = timegm(&tm) - (time_t)off;
  return 1;
}
