/* Log text scrubbing and sealing, the same rules as the web app's helper so a bundle from either opens with
   the same tool. The patterns are those regular expressions written out by hand, pass after pass in the same
   order, with their exact matching rules (greedy runs, word boundaries on ASCII letters, digits and '_',
   lengths counted in UTF-16 units, JavaScript's whitespace set). */
#include "core/logseal.h"
#include "sbcrypto.h"
#include "uecc/uECC.h"
#include <zlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>

typedef struct {
  char *p;
  size_t n, cap;
} Buf;
static void b_put(Buf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    b->cap = (b->n + n + 1) * 2 + 64;
    b->p = realloc(b->p, b->cap);
  }
  memcpy(b->p + b->n, s, n);
  b->n += n;
  b->p[b->n] = 0;
}
static void b_str(Buf *b, const char *s) {
  b_put(b, s, strlen(s));
}
static char *b_done(Buf *b) {
  if (!b->p) {
    b->p = malloc(1);
    b->p[0] = 0;
  }
  return b->p;
}

static int is_alpha(int c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
static int is_digit(int c) {
  return c >= '0' && c <= '9';
}
static int is_alnum(int c) {
  return is_alpha(c) || is_digit(c);
}
static int is_word(int c) {
  return is_alnum(c) || c == '_';
}
static int is_hex(int c) {
  return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
/* the byte length of the UTF-8 character at s (1 for a stray byte) and its code point */
static int u8(const unsigned char *s, uint32_t *cp) {
  if (s[0] < 0x80) {
    *cp = s[0];
    return 1;
  }
  if ((s[0] & 0xe0) == 0xc0 && s[1] && (s[1] & 0xc0) == 0x80) {
    *cp = ((s[0] & 0x1fu) << 6) | (s[1] & 0x3f);
    return 2;
  }
  if ((s[0] & 0xf0) == 0xe0 && s[1] && s[2] && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80) {
    *cp = ((s[0] & 0x0fu) << 12) | ((s[1] & 0x3fu) << 6) | (s[2] & 0x3f);
    return 3;
  }
  if ((s[0] & 0xf8) == 0xf0 && s[1] && s[2] && s[3] && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80 && (s[3] & 0xc0) == 0x80) {
    *cp = ((s[0] & 0x07u) << 18) | ((s[1] & 0x3fu) << 12) | ((s[2] & 0x3fu) << 6) | (s[3] & 0x3f);
    return 4;
  }
  *cp = s[0];
  return 1;
}
static int js_space(uint32_t c) {
  return c == ' ' || (c >= 9 && c <= 13) || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 ||
         c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000 || c == 0xfeff;
}
static int units(uint32_t cp) {
  return cp > 0xffff ? 2 : 1;
} /* a JavaScript string's length counts UTF-16 units */
/* A link can include apostrophes and other URL punctuation. */
static int link_ch(const unsigned char *s, const char *extra, int *n) {
  uint32_t cp;
  *n = u8(s, &cp);
  if (!s[0] || js_space(cp) || cp == '"' || cp == '<' || cp == '>')
    return 0;
  return !(cp < 128 && extra && strchr(extra, (int)cp));
}
static unsigned hex_quad(const char *s) {
  unsigned value = 0;
  for (int i = 0; i < 4; i++) {
    if (!is_hex((unsigned char)s[i]))
      return 0xffffffffu;
    unsigned c = (unsigned char)s[i];
    value = 16 * value + (is_digit((int)c) ? c - '0' : (c | 32) - 'a' + 10);
  }
  return value;
}
static void b_codepoint(Buf *b, unsigned cp) {
  if (cp < 0x20 || cp == 0x7f)
    cp = ' '; /* escaped line breaks must not split a producer's log entry */
  if (cp >= 0xd800 && cp <= 0xdfff)
    cp = 0xfffd;
  char bytes[4];
  int n;
  if (cp < 0x80) {
    bytes[0] = (char)cp;
    n = 1;
  } else if (cp < 0x800) {
    bytes[0] = (char)(0xc0 | (cp >> 6));
    n = 2;
  } else if (cp < 0x10000) {
    bytes[0] = (char)(0xe0 | (cp >> 12));
    n = 3;
  } else {
    bytes[0] = (char)(0xf0 | (cp >> 18));
    n = 4;
  }
  for (int i = 1; i < n; i++)
    bytes[i] = (char)(0x80 | ((cp >> (6 * (n - i - 1))) & 0x3f));
  b_put(b, bytes, (size_t)n);
}
static int path_start(const char *text, const char *p) {
  if (p != text && !strchr(" \t\r\n\"'([{=:", p[-1]))
    return 0;
  return (p[0] == '/' && p[1] && !strchr("/ \t\r\n", p[1])) ||
         !strncmp(p, "./", 2) || !strncmp(p, "../", 3) || !strncmp(p, "~/", 2) ||
         (is_alpha((unsigned char)p[0]) && p[1] == ':' && (p[2] == '\\' || p[2] == '/')) ||
         (p[0] == '\\' && p[1] == '\\' && is_alnum((unsigned char)p[2]));
}
static const char *path_end(const char *text, const char *p) {
  /* Quoted paths may contain spaces and apostrophes. For other paths, the rest of the line is ambiguous. */
  const char *end = p + strcspn(p, "\n\r");
  if (p != text && p[-1] == '"') {
    for (const char *quote = end; quote > p; quote--)
      if (quote[-1] == '"')
        return quote - 1;
  }
  return end;
}
static char *unescape_log(const char *s) {
  Buf b = { 0 };
  for (const char *p = s; *p;) {
    if (path_start(s, p) && (p[0] == '\\' || p[1] == ':')) {
      p = path_end(s, p);
      b_str(&b, "[path]");
      continue;
    }
    if (*p == '\\' && p[1]) {
      if (strchr("\\/\"", p[1])) {
        b_put(&b, p + 1, 1);
        p += 2;
        continue;
      }
      if (strchr("bfnrt", p[1])) {
        b_str(&b, " ");
        p += 2;
        continue;
      }
      if (p[1] == 'u') {
        unsigned cp = hex_quad(p + 2);
        if (cp != 0xffffffffu) {
          p += 6;
          if (cp >= 0xd800 && cp <= 0xdbff && p[0] == '\\' && p[1] == 'u') {
            unsigned low = hex_quad(p + 2);
            if (low >= 0xdc00 && low <= 0xdfff) {
              cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
              p += 6;
            }
          }
          b_codepoint(&b, cp);
          continue;
        }
      }
    }
    b_put(&b, p++, 1);
  }
  return b_done(&b);
}

static size_t scheme_len(const char *s) {
  if (!strncasecmp(s, "https://", 8))
    return 8;
  if (!strncasecmp(s, "http://", 7))
    return 7;
  return 0;
}

/* [A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}: the end of a match starting at s, or 0 */
static int local_ch(int c) {
  return is_alnum(c) || c == '.' || c == '_' || c == '%' || c == '+' || c == '-';
}
static int dom_ch(int c) {
  return is_alnum(c) || c == '.' || c == '-';
}
static size_t email_at(const char *s) {
  size_t i = 0;
  while (local_ch((unsigned char)s[i]))
    i++;
  if (!i || s[i] != '@')
    return 0;
  const char *d = s + i + 1;
  size_t D = 0;
  while (dom_ch((unsigned char)d[D]))
    D++;
  for (size_t e = D ? D - 1 : 0; e >= 1 && e < D; e--) {
    if (d[e] != '.')
      continue;
    size_t L = 0;
    while (is_alpha((unsigned char)d[e + 1 + L]))
      L++;
    if (L >= 2)
      return i + 1 + e + 1 + L;
  }
  return 0;
}
static char *pass_email(const char *s, const char *rep) {
  Buf b = { 0 };
  size_t i = 0, n = strlen(s);
  while (i < n) {
    if (local_ch((unsigned char)s[i])) {
      size_t m = email_at(s + i);
      if (m) {
        b_str(&b, rep);
        i += m;
        continue;
      }
      size_t j = i;
      while (local_ch((unsigned char)s[j]))
        j++;
      b_put(&b, s + i, j - i);
      i = j;
      continue;
    } /* every later start in this run meets the same '@' (or none): no match either */
    b_put(&b, s + i, 1);
    i++;
  }
  return b_done(&b);
}

/* A title's id tells what was watched as plainly as its name: tt0111161, tmdb:603, kitsu:1376 -> [title] */
static size_t title_id(const char *s) {
  static const char *const kinds[] = { "tmdb:", "tvdb:", "trakt:", "kitsu:", "mal:", "anilist:", "anidb:" };
  size_t n = 0, need = 1;
  if (s[0] == 't' && s[1] == 't') {
    n = 2;
    need = 5;
  } else
    for (size_t i = 0; !n && i < sizeof kinds / sizeof *kinds; i++)
      if (!strncmp(s, kinds[i], strlen(kinds[i])))
        n = strlen(kinds[i]);
  if (!n)
    return 0;
  size_t d = n;
  while (is_digit((unsigned char)s[d]))
    d++;
  return d - n >= need && !is_alnum((unsigned char)s[d]) ? d : 0;
}
static char *pass_titles(const char *s) {
  Buf b = { 0 };
  for (size_t i = 0; s[i];) {
    size_t n = !i || !is_alnum((unsigned char)s[i - 1]) ? title_id(s + i) : 0;
    if (n)
      b_str(&b, "[title]");
    else
      b_put(&b, s + i, n = 1);
    i += n;
  }
  return b_done(&b);
}

static char *pass_keys(const char *s);

/* ---- the app log line (kept on the TV) ---- */
char *logscrub_line(const char *line) {
  char *decoded = unescape_log(line);
  /* A dotted key may consist entirely of runs shorter than the token limit.
     Suppress labeled credentials before they reach the persistent log. */
  if (strcasestr(decoded, "key") || strcasestr(decoded, "bearer") || strcasestr(decoded, "token") ||
      strcasestr(decoded, "passw") || strcasestr(decoded, "secret")) {
    char *clean = pass_keys(decoded);
    free(decoded);
    decoded = clean;
  }
  line = decoded;
  size_t n = strlen(line);
  if (n > 2000) {
    n = 2000;
    while (n && ((unsigned char)line[n] & 0xc0) == 0x80)
      n--;
  } /* .slice(0, 2000) */
  char *s = malloc(n + 1);
  memcpy(s, line, n);
  free(decoded);
  s[n] = 0;
  /* (https?:\/\/[^\s"'<>?#]+)[?#][^\s"'<>]* -> $1?… */
  {
    Buf b = { 0 };
    size_t i = 0;
    while (i < n) {
      size_t sl = scheme_len(s + i), j = i + sl;
      int k, any = 0;
      if (sl) {
        while (link_ch((unsigned char *)s + j, "?#", &k)) {
          j += k;
          any = 1;
        }
      }
      if (sl && any && (s[j] == '?' || s[j] == '#')) {
        b_put(&b, s + i, j - i);
        b_str(&b, "?\xe2\x80\xa6");
        j++;
        while (link_ch((unsigned char *)s + j, NULL, &k))
          j += k;
        i = j;
        continue;
      }
      b_put(&b, s + i, 1);
      i++;
    }
    free(s);
    s = b_done(&b);
    n = strlen(s);
  }
  /* [A-Za-z0-9_\-]{24,} -> … */
  {
    Buf b = { 0 };
    size_t i = 0;
    while (i < n) {
      size_t j = i;
      while (is_word((unsigned char)s[j]) || s[j] == '-')
        j++;
      if (j - i >= 24) {
        b_str(&b, "\xe2\x80\xa6");
        i = j;
        continue;
      }
      if (j > i) {
        b_put(&b, s + i, j - i);
        i = j;
        continue;
      }
      b_put(&b, s + i, 1);
      i++;
    }
    free(s);
    s = b_done(&b);
  }
  {
    char *t = pass_email(s, "<email>");
    free(s);
    s = pass_titles(t);
    free(t);
  }
  for (char *p = s; *p; p++) {
    unsigned char c = (unsigned char)*p;
    if (c <= 8 || (c >= 11 && c <= 31))
      *p = ' ';
  }
  return s;
}

/* ---- the shared bundle ---- */
static const char *KW[] = { "authKey",       "auth_key", "apikey", "api_key", "token", "access_token",
                            "refresh_token", "password", "passwd", "secret", "bearer",
                            "x-goog-api-key", "geminiKey", "gemini_key", "api-key" };
static int g2_ch(const unsigned char *s, int *n) {
  uint32_t cp;
  *n = u8(s, &cp);
  return s[0] && (cp == '"' || cp == '\'' || cp == ':' || cp == '=' || js_space(cp));
}
static int g3_ch(const unsigned char *s, int *n, int *u) {
  uint32_t cp;
  *n = u8(s, &cp);
  *u = units(cp);
  return s[0] && !js_space(cp) && !strchr("\"'&,;<>", (int)(cp < 128 ? cp : 1));
}
/* (authKey|…|bearer)(["'\s:=]+)([^\s"'&,;<>]{4,}) gi -> $1$2[redacted] */
static char *pass_keys(const char *s) {
  Buf b = { 0 };
  size_t i = 0, n = strlen(s);
  while (i < n) {
    int hit = 0;
    for (size_t w = 0; w < sizeof KW / sizeof KW[0] && !hit; w++) {
      size_t kl = strlen(KW[w]);
      if (strncasecmp(s + i, KW[w], kl))
        continue;
      size_t ends[256];
      int ne = 0;
      size_t j = i + kl;
      int k;
      while (ne < 256 && g2_ch((const unsigned char *)s + j, &k)) {
        j += k;
        ends[ne++] = j;
      }
      for (int e = ne - 1; e >= 0 && !hit; e--) { /* the greedy run first, then shorter */
        size_t g = ends[e];
        int u, cnt = 0;
        while (g3_ch((const unsigned char *)s + g, &k, &u)) {
          g += k;
          cnt += u;
        }
        if (cnt >= 4) {
          b_put(&b, s + i, ends[e] - i);
          b_str(&b, "[redacted]");
          i = g;
          hit = 1;
        }
      }
    }
    if (!hit) {
      b_put(&b, s + i, 1);
      i++;
    }
  }
  return b_done(&b);
}
static int seg_bad(const char *s, size_t n) {
  size_t u = 0;
  for (size_t i = 0; i < n;) {
    uint32_t cp;
    int k = u8((const unsigned char *)s + i, &cp);
    u += units(cp);
    i += k;
  }
  if (u >= 20)
    return 1;
  for (size_t i = 0; i < n; i++)
    if (s[i] == '=' || s[i] == '|' || s[i] == '%')
      return 1;
  if (n < 16)
    return 0;
  for (size_t i = 0; i < n; i++)
    if (!(is_alnum((unsigned char)s[i]) || s[i] == '+' || s[i] == '_' || s[i] == '-'))
      return 0;
  return 1;
}
/* a link keeps its scheme, host and plain path; credentials, query, fragment and token-like parts go */
static void link_clean(Buf *b, const char *u, size_t n) {
  size_t sl = scheme_len(u), h = sl, j = sl;
  while (j < n && u[j] != '@' && u[j] != '/')
    j++;
  if (j < n && u[j] == '@' && j + 1 < n && u[j + 1] != '/' && u[j + 1] != '?' && u[j + 1] != '#')
    h = j + 1; /* (?:[^@\/]*@)? when a host follows */
  size_t he = h;
  while (he < n && u[he] != '/' && u[he] != '?' && u[he] != '#')
    he++;
  if (he == h) {
    b_str(b, "[link]");
    return;
  }
  size_t pe = he;
  while (pe < n && u[pe] != '?' && u[pe] != '#')
    pe++;
  b_put(b, u, sl);
  b_put(b, u + h, he - h);
  if (memchr(u + he, '\'', pe - he)) {
    b_str(b, "/[…]"); /* a quoted or punctuation-containing path may hold a private name */
    return;
  }
  if (pe == he)
    return;
  for (size_t a = he;;) { /* split('/') of the path: its first part is the empty one before the leading '/' */
    size_t z = a;
    while (z < pe && u[z] != '/')
      z++;
    if (seg_bad(u + a, z - a))
      b_str(b, "[\xe2\x80\xa6]");
    else
      b_put(b, u + a, z - a);
    if (z >= pe)
      break;
    b_put(b, "/", 1);
    a = z + 1;
  }
}
static char *pass_links(const char *s) {
  Buf b = { 0 };
  size_t i = 0, n = strlen(s);
  while (i < n) {
    size_t sl = scheme_len(s + i), j = i + sl;
    int k;
    if (!sl && path_start(s, s + i)) {
      i = (size_t)(path_end(s, s + i) - s);
      b_str(&b, "[path]");
      continue;
    }
    if (sl && link_ch((const unsigned char *)s + j, NULL, &k)) {
      while (link_ch((const unsigned char *)s + j, NULL, &k))
        j += k;
      link_clean(&b, s + i, j - i);
      i = j;
      continue;
    }
    b_put(&b, s + i, 1);
    i++;
  }
  return b_done(&b);
}
static int wb(const char *s, size_t i, size_t n) {
  int a = i > 0 && is_word((unsigned char)s[i - 1]), c = i < n && is_word((unsigned char)s[i]);
  return a != c;
} /* \b */
/* \b(?:\d{1,3}\.){3}\d{1,3}\b -> [ip] */
static size_t ip_at(const char *s, size_t i, size_t n) {
  if (!wb(s, i, n))
    return 0;
  size_t j = i;
  for (int g = 0; g < 4; g++) {
    size_t d = j;
    while (is_digit((unsigned char)s[j]))
      j++;
    if (j == d || j - d > 3)
      return 0;
    if (g < 3) {
      if (s[j] != '.')
        return 0;
      j++;
    }
  }
  return wb(s, j, n) ? j - i : 0;
}
static char *pass_ip(const char *s) {
  Buf b = { 0 };
  size_t i = 0, n = strlen(s);
  while (i < n) {
    size_t m = is_digit((unsigned char)s[i]) ? ip_at(s, i, n) : 0;
    if (m) {
      b_str(&b, "[ip]");
      i += m;
      continue;
    }
    b_put(&b, s + i, 1);
    i++;
  }
  return b_done(&b);
}
/* \b[0-9a-fA-F]{40}\b -> the first 8 and … */
static char *pass_hash(const char *s) {
  Buf b = { 0 };
  size_t i = 0, n = strlen(s);
  while (i < n) {
    if (is_hex((unsigned char)s[i]) && wb(s, i, n) && i + 40 <= n) {
      size_t j = i;
      while (j < i + 40 && is_hex((unsigned char)s[j]))
        j++;
      if (j == i + 40 && wb(s, j, n)) {
        b_put(&b, s + i, 8);
        b_str(&b, "\xe2\x80\xa6");
        i = j;
        continue;
      }
    }
    b_put(&b, s + i, 1);
    i++;
  }
  return b_done(&b);
}
/* \b(?=[A-Za-z0-9+_-]*\d)(?=[A-Za-z0-9+_-]*[A-Za-z])[A-Za-z0-9+_-]{24,}={0,2} -> [redacted] */
static int tok_ch(int c) {
  return is_alnum(c) || c == '+' || c == '_' || c == '-';
}
static char *pass_tokens(const char *s) {
  Buf b = { 0 };
  size_t i = 0, n = strlen(s);
  while (i < n) {
    if (tok_ch((unsigned char)s[i]) && wb(s, i, n)) {
      size_t j = i;
      int dg = 0, al = 0;
      while (tok_ch((unsigned char)s[j])) {
        dg |= is_digit((unsigned char)s[j]);
        al |= is_alpha((unsigned char)s[j]);
        j++;
      }
      if (j - i >= 24 && dg && al) {
        if (s[j] == '=')
          j++;
        if (s[j] == '=')
          j++;
        b_str(&b, "[redacted]");
        i = j;
        continue;
      }
    }
    b_put(&b, s + i, 1);
    i++;
  }
  return b_done(&b);
}
/* Logs kept across an upgrade may still contain the old producers' raw text. */
static char *pass_service_lines(const char *text) {
  static const char *const privatePrefixes[] = {
    "[nuvio] addon waiting for its manifest:", "[nuvio] manifest failed ", "[addon] streams from ",
    "[btr] rate limit from ", "[subs] addon ", "[best] first in the addon's list:", "[video] ev {", "[video] reply {",
    "[video] load {", "[video] volume 0 {", "[video] screen saver request not answered:",
    "[video] screen saver request refused", "[cast] play \"", "[anime] taste: "
  };
  Buf b = { 0 };
  for (const char *p = text; *p;) {
    const char *end = p + strcspn(p, "\n");
    const char *tag = *p == '[' ? p : memchr(p, ' ', (size_t)(end - p));
    if (tag && *tag == ' ')
      tag++;
    int redact = 0;
    if (tag && tag < end) {
      for (size_t i = 0; i < sizeof privatePrefixes / sizeof *privatePrefixes; i++)
        redact |= !strncmp(tag, privatePrefixes[i], strlen(privatePrefixes[i]));
      if (!strncmp(tag, "[best] ", 7)) {
        const char *summary = strstr(tag, " | ");
        redact |= summary && summary < end;
      } else if (!strncmp(tag, "[trailer] ", 10) || !strncmp(tag, "[clips] ", 8) || !strncmp(tag, "[yt] ", 5)) {
        const char *named = strstr(tag, " -> "), *video = strstr(tag, " unresolved"); /* (a title, a video's name or id) */
        redact |= (named && named < end) || (video && video < end);
      } else if (!strncmp(tag, "[luna] ", 7)) {
        const char *failure = strstr(tag, " failed: "), *refusal = strstr(tag, " refused");
        redact |= (failure && failure < end) || (refusal && refusal < end);
      }
    }
    if (redact) {
      b_put(&b, p, (size_t)(tag - p));
      b_str(&b, "[private service data]");
    } else
      b_put(&b, p, (size_t)(end - p));
    if (*end)
      b_put(&b, end++, 1);
    p = end;
  }
  return b_done(&b);
}
char *logscrub_share(const char *text) {
  char *(*passes[])(const char *) = { pass_service_lines, pass_keys, pass_links, NULL, pass_ip, pass_hash, pass_tokens,
                                     pass_titles };
  char *s = unescape_log(text);
  for (size_t p = 0; p < sizeof passes / sizeof passes[0]; p++) {
    char *t = passes[p] ? passes[p](s) : pass_email(s, "[email]");
    free(s);
    s = t;
  }
  return s;
}

static size_t diag_private_field(const char *s) {
  static const char *const keys[] = {
    "account", "accountName", "account_name", "account name", "user", "username", "userId", "displayName",
    "profileName", "email", "authorization", "cookie", "auth", "authKey", "auth_key", "apikey", "api_key",
    "token", "access_token", "accessToken", "refresh_token", "refreshToken", "debridToken", "debrid_token",
    "rd_token", "password", "passwd", "secret", "bearer", "serial", "serialNumber", "mac", "macAddress",
    "device_name", "hardware_id", "mediaId", "sessionId", "errorText",
    "x-goog-api-key", "geminiKey", "gemini_key", "api-key"
  };
  for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
    size_t n = strlen(keys[i]);
    if (strncasecmp(s, keys[i], n) || is_word((unsigned char)s[n]))
      continue;
    const char *p = s + n;
    if (*p == '"' || *p == '\'')
      p++;
    while (*p == ' ' || *p == '\t')
      p++;
    if (*p == ':' || *p == '=' || (!strcmp(keys[i], "bearer") && p > s + n))
      return n;
  }
  return 0;
}
static int diag_url(const char *s) {
  if ((s[0] == '/' && s[1] == '/') || !strncasecmp(s, "magnet:?", 8))
    return 1;
  if (!is_alpha((unsigned char)*s))
    return 0;
  s++;
  while (is_alnum((unsigned char)*s) || (*s && strchr("+.-", *s)))
    s++;
  return !strncmp(s, "://", 3);
}
static size_t diag_colon_address(const char *s) {
  const char *p = s;
  int colons = 0;
  for (; is_hex((unsigned char)*p) || *p == ':' || *p == '.'; p++)
    colons += *p == ':';
  /* Ignore time-of-day in the app log's ISO timestamp and human timestamps. */
  if (colons < 2 || (colons == 2 && p - s >= 8 && s[2] == ':' && s[5] == ':' &&
                     is_digit(s[0]) && is_digit(s[1]) && is_digit(s[3]) && is_digit(s[4]) &&
                     is_digit(s[6]) && is_digit(s[7]) && (p - s == 8 || s[8] == '.')))
    return 0;
  if (*p == '%') {
    p++;
    while (is_word((unsigned char)*p) || *p == '-' || *p == '.')
      p++;
  }
  return (size_t)(p - s);
}
static size_t diag_dash_mac(const char *s) {
  const char *p = s;
  for (int i = 0; i < 6; i++) {
    if (!is_hex((unsigned char)p[0]) || !is_hex((unsigned char)p[1]) || (i < 5 && p[2] != '-'))
      return 0;
    p += i < 5 ? 3 : 2;
  }
  return !is_hex((unsigned char)*p) ? (size_t)(p - s) : 0;
}
char *logscrub_diag(const char *text) {
  Buf b = { 0 };
  char *unescaped = unescape_log(text);
  char *decoded = pass_service_lines(unescaped);
  free(unescaped);
  text = decoded;
  const char *p = text;
  while (*p) {
    while (*p && *p != '\n') {
      int n;
      size_t key = p == text || !is_word((unsigned char)p[-1]) ? diag_private_field(p) : 0;
      size_t addr = p == text || !is_hex((unsigned char)p[-1]) ? diag_colon_address(p) : 0;
      if (!addr && (p == text || !is_hex((unsigned char)p[-1])))
        addr = diag_dash_mac(p);
      if (key) {
        /* A labeled value can contain spaces. Drop it and the rest of that line. */
        b_put(&b, p, key);
        b_str(&b, "=[redacted]");
        p += strcspn(p, "\n");
      } else if (diag_url(p)) {
        if (p != text && p[-1] == '"')
          p = path_end(text, p);
        else {
          uint32_t cp;
          while (*p && (n = u8((const unsigned char *)p, &cp)) && !js_space(cp))
            p += n;
        }
        b_str(&b, "[link]");
      } else if (path_start(text, p)) {
        p = path_end(text, p);
        b_str(&b, "[path]");
      } else if (addr) {
        b_str(&b, "[ip]");
        p += addr;
      } else {
        uint32_t cp;
        n = u8((const unsigned char *)p, &cp);
        static const uint32_t min[] = { 0, 0, 0x80, 0x800, 0x10000 };
        if ((cp < 0x20 && cp != '\t') || cp == 0x7f)
          b_str(&b, " ");
        else if ((n == 1 && cp >= 0x80) || cp < min[n] || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
          b_str(&b, "\xef\xbf\xbd");
        else
          b_put(&b, p, (size_t)n);
        p += n;
      }
    }
    if (*p)
      b_put(&b, p++, 1);
  }
  free(decoded);
  char *strict = b_done(&b), *shared = logscrub_share(strict);
  free(strict);
  return shared;
}

/* ---- the code and the seal ---- */
int plat_random(void *buf, int n); /* (platform/plat.h) */
static int rnd(unsigned char *b, size_t n) {
  return plat_random(b, (int)n);
}
static int ecc_rng(uint8_t *dest, unsigned size) {
  return rnd(dest, size);
}
int logseal_code(char out[5]) {
  static const char A[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
  unsigned char b[4];
  if (!rnd(b, 4))
    return 0;
  for (int i = 0; i < 4; i++)
    out[i] = A[b[i] & 31]; /* 256 = 8 x 32: no bias */
  out[4] = 0;
  return 1;
}
static unsigned char *gzip_of(const char *text, size_t len, size_t *outLen) { /* as zlib.gzipSync */
  z_stream z;
  memset(&z, 0, sizeof z);
  if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK)
    return NULL;
  uLong cap = deflateBound(&z, (uLong)len);
  unsigned char *gz = malloc(cap);
  z.next_in = (Bytef *)text;
  z.avail_in = (uInt)len;
  z.next_out = gz;
  z.avail_out = (uInt)cap;
  int rc = deflate(&z, Z_FINISH);
  *outLen = z.total_out;
  deflateEnd(&z);
  if (rc != Z_STREAM_END) {
    free(gz);
    return NULL;
  }
  return gz;
}
static char *b64(const unsigned char *d, size_t n) {
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  char *o = malloc((n + 2) / 3 * 4 + 1), *p = o;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)d[i] << 16 | (i + 1 < n ? (uint32_t)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
    *p++ = A[v >> 18 & 63];
    *p++ = A[v >> 12 & 63];
    *p++ = i + 1 < n ? A[v >> 6 & 63] : '=';
    *p++ = i + 2 < n ? A[v & 63] : '=';
  }
  *p = 0;
  return o;
}
size_t logseal_unb64(const char *s, unsigned char *out, size_t cap) {
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  uint32_t v = 0;
  int bits = 0;
  size_t n = 0;
  for (; *s && n < cap; s++) {
    const char *k = *s == '=' ? NULL : strchr(A, *s);
    if (!k)
      continue;
    v = v << 6 | (uint32_t)(k - A);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out[n++] = (unsigned char)(v >> bits);
    }
  }
  return n;
}
char *logseal_seal(const char *code, const unsigned char devPub[65], const char *text, size_t len) {
  const struct uECC_Curve_t *cv = uECC_secp256r1();
  uECC_set_rng(ecc_rng);
  if (devPub[0] != 4 || !uECC_valid_public_key(devPub + 1, cv))
    return NULL;
  uint8_t eph[65], priv[32], shared[32];
  eph[0] = 4;
  if (!uECC_make_key(eph + 1, priv, cv) || !uECC_shared_secret(devPub + 1, priv, shared, cv))
    return NULL;
  char pre[64];
  int pl = snprintf(pre, sizeof pre, "stremioorigin-logs-v1|%s|", code);
  size_t kl = (size_t)pl + 65 + 32;
  uint8_t *km = malloc(kl), key[32];
  memcpy(km, pre, (size_t)pl);
  memcpy(km + pl, eph, 65);
  memcpy(km + pl + 65, shared, 32);
  sbc_sha256(km, kl, key);
  free(km);
  memset(priv, 0, sizeof priv);
  memset(shared, 0, sizeof shared);
  size_t gl;
  unsigned char *gz = gzip_of(text, len, &gl);
  if (!gz)
    return NULL;
  /* the page holds ~64 KB: keep the newest part. Text compresses unevenly (the newest lines may hardly compress), so
     the cut is estimated again until it fits */
  size_t from = 0;
  for (int k = 0; gl > 40000 && k < 12; k++) {
    size_t have = len - from, keep = (size_t)((double)have * 40000 / gl * (k ? 0.9 : 1.0));
    if (keep >= have)
      keep = have - have / 10;
    from = len - keep;
    while (from < len && ((unsigned char)text[from] & 0xc0) == 0x80)
      from++;
    free(gz);
    gz = gzip_of(text + from, len - from, &gl);
    if (!gz)
      return NULL;
  }
  if (gl > 40000) { /* (still over: the newest 39 000 bytes, which gzip cannot grow past 40 000) */
    from = len > 39000 ? len - 39000 : 0;
    while (from < len && ((unsigned char)text[from] & 0xc0) == 0x80)
      from++;
    free(gz);
    gz = gzip_of(text + from, len - from, &gl);
    if (!gz)
      return NULL;
  }
  size_t n = 4 + 65 + 12 + 16 + gl;
  unsigned char *out = malloc(n);
  memcpy(out, "SBL3", 4);
  memcpy(out + 4, eph, 65);
  if (!rnd(out + 69, 12)) {
    free(gz);
    free(out);
    return NULL;
  }
  char aad[16];
  int al = snprintf(aad, sizeof aad, "SBL3|%s", code);
  sbc_gcm_encrypt(key, 256, out + 69, (const uint8_t *)aad, (size_t)al, gz, gl, out + 97, out + 81);
  memset(key, 0, sizeof key);
  free(gz);
  char *r = b64(out, n);
  free(out);
  return r;
}
