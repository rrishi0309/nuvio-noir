#ifndef SB_URL_H
#define SB_URL_H

typedef struct {
  char host[256];
  unsigned port;
  int https;
} HttpOrigin;

/* Parse the origin of an absolute HTTP URL. Userinfo, path, query and fragment are excluded. */
int http_origin(const char *url, HttpOrigin *out);

#endif
