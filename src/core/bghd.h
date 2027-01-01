/* the Full HD copy of a title page's backdrop (core/app.c: bg_tick). Header only, so the test needs nothing else */
#ifndef SB_BGHD_H
#define SB_BGHD_H
#include <stdio.h>
#include <string.h>

/* TMDB serves the same picture at exactly 1920x1080 (400-500 KB; "original" can be 4K and several MB). Any other host: 0.
   Metahub is left out on purpose: the 1920x1080 picture it has for a title is different artwork from its 1280x720 one */
static inline int bg_hd_url(const char *url, char *out, size_t cap) {
  static const char host[] = "https://image.tmdb.org/t/p/w1280/";
  if (!url || strncmp(url, host, sizeof host - 1) || !url[sizeof host - 1])
    return 0;
  int n = snprintf(out, cap, "https://image.tmdb.org/t/p/w1920_and_h1080_multi_faces/%s", url + sizeof host - 1);
  return n > 0 && (size_t)n < cap;
}
#endif
