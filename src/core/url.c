#include "core/url.h"
#include <ctype.h>
#include <string.h>
#include <strings.h>

int http_origin(const char *url, HttpOrigin *out) {
  *out = (HttpOrigin){ 0 };
  if (!url)
    return 0;
  int https = !strncasecmp(url, "https://", 8);
  if (!https && strncasecmp(url, "http://", 7))
    return 0;
  const char *host = url + (https ? 8 : 7), *end = host + strcspn(host, "/?#");
  for (const char *p = host; p < end; p++) {
    if (*p == '@')
      host = p + 1;
    else if (*p <= ' ' || *p == '\\' || (unsigned char)*p == 127)
      return 0;
  }
  const char *hostEnd = host;
  const char *port = end;
  if (host < end && *host == '[') {
    host++;
    hostEnd = memchr(host, ']', (size_t)(end - host));
    if (!hostEnd)
      return 0;
    port = hostEnd + 1;
    for (const char *p = host; p < hostEnd; p++)
      if (!isxdigit((unsigned char)*p) && *p != ':' && *p != '.')
        return 0;
  } else {
    hostEnd = host + strcspn(host, ":/?#");
    port = hostEnd;
    for (const char *p = host; p < hostEnd; p++)
      if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
            (*p >= '0' && *p <= '9') || *p == '.' || *p == '-' || *p == '_'))
        return 0;
  }
  size_t n = (size_t)(hostEnd - host);
  if (!n || n >= sizeof out->host)
    return 0;
  unsigned number = https ? 443 : 80;
  if (port < end) {
    if (*port++ != ':' || port == end)
      return 0;
    number = 0;
    for (; port < end; port++) {
      if (*port < '0' || *port > '9')
        return 0;
      number = number * 10 + (unsigned)(*port - '0');
      if (number > 65535)
        return 0;
    }
    if (!number)
      return 0;
  }
  memcpy(out->host, host, n);
  out->port = number;
  out->https = https;
  return 1;
}
