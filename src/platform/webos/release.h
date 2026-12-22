#pragma once
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

/* Keep the numeric release for codec and display decisions. A build suffix
   (e.g. Rockhopper release 4.10.2-31) isn't part of the webOS version. */
static inline int webos_version_number(char out[32], const char *s, int starfish) {
  if (!s || *s < '1' || *s > '9')
    return 0;
  const char *p = s;
  int fields = 0;
  for (;;) {
    size_t n = strspn(p, "0123456789");
    if (!n || n > (fields ? 6 : 2) || fields == 4)
      return 0;
    fields++;
    p += n;
    if (*p != '.')
      break;
    p++;
  }
  if (fields < 2)
    return 0;
  size_t len = (size_t)(p - s);
  if (*p == '-' || *p == '_') {
    p++;
    size_t n = strspn(p, "0123456789");
    if (!n)
      return 0;
    p += n;
  }
  if (*p && !(starfish && strchr(" \t\r\n", *p)))
    return 0;
  memcpy(out, s, len);
  out[len] = 0;
  return 1;
}

static inline int webos_read_text(const char *path, char *buf, size_t cap) {
  FILE *f = fopen(path, "r");
  if (!f)
    return 0;
  size_t n = fread(buf, 1, cap, f);
  int ok = n < cap && !ferror(f) && !memchr(buf, 0, n);
  fclose(f);
  if (ok)
    buf[n] = 0;
  return ok;
}

/* Prefer Nyx. Never mistake a nested field, ambiguous key or firmware build for the OS. */
static inline void webos_read_release(char out[32], const char *nyx, const char *starfish) {
  out[0] = 0;
  char buf[8192];
  if (webos_read_text(nyx, buf, sizeof buf) && !strstr(buf, "\\u0000")) {
    cJSON *j = cJSON_ParseWithOpts(buf, NULL, 1);
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, "webos_release");
    if (cJSON_IsObject(j) && v) {
      const cJSON *other = v->next;
      while (other && strcmp(other->string, "webos_release"))
        other = other->next;
      if (!other)
        webos_version_number(out, cJSON_GetStringValue(v), 0);
    }
    cJSON_Delete(j);
  }
  if (!*out && webos_read_text(starfish, buf, sizeof buf)) {
    for (const char *p = buf; (p = strstr(p, "release ")); p += 8)
      if ((p == buf || strchr(" \t\r\n", p[-1])) && webos_version_number(out, p + 8, 1))
        return;
  }
}
