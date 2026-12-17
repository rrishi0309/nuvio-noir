#pragma once
/* Shared, locale-independent folding for subtitle matching. */
static inline unsigned sub_next(const unsigned char **p) {
  const unsigned char *s = *p;
  unsigned c = *s++;
  if (c >= 0xc0 && c < 0xe0 && (*s & 0xc0) == 0x80) {
    c = (c & 31) << 6 | (*s++ & 63);
  } else if (c >= 0xe0 && c < 0xf0 && (s[0] & 0xc0) == 0x80 && (s[1] & 0xc0) == 0x80) {
    c = (c & 15) << 12 | (s[0] & 63) << 6 | (s[1] & 63);
    s += 2;
  } else if (c >= 0xf0 && (s[0] & 0xc0) == 0x80 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80) {
    c = (c & 7) << 18 | (s[0] & 63) << 12 | (s[1] & 63) << 6 | (s[2] & 63);
    s += 3;
  }
  *p = s;
  return c;
}
static inline unsigned sub_lower(unsigned c) {
  if (c >= 'A' && c <= 'Z')
    return c + 32;
  if (c >= 0xc0 && c <= 0xde && c != 0xd7)
    return c + 32;
  if (c >= 0x391 && c <= 0x3a9)
    return c + 32;
  if (c >= 0x410 && c <= 0x42f)
    return c + 32;
  if (c >= 0x400 && c <= 0x40f)
    return c + 80;
  return c;
}
