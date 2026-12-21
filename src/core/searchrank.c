#include "core/searchrank.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- letters ---- */
/* U+00C0 to U+017F without their accents. '?' is spelled out below, ' ' is no letter */
static const char LATIN[] = "aaaaaa?ceeeeiiii" /* C0 */
                            "dnooooo ouuuuy??" /* D0 */
                            "aaaaaa?ceeeeiiii" /* E0 */
                            "dnooooo ouuuuy?y" /* F0 */
                            "aaaaaaccccccccdd" /* 100 */
                            "ddeeeeeeeeeegggg" /* 110 */
                            "gggghhhhiiiiiiii" /* 120 */
                            "ii??jjkkklllllll" /* 130 */
                            "lllnnnnnnnnnoooo" /* 140 */
                            "oo??rrrrrrssssss" /* 150 */
                            "ssttttttuuuuuuuu" /* 160 */
                            "uuuuwwyyyzzzzzzs"; /* 170 */
_Static_assert(sizeof LATIN == 0xc0 + 1, "one letter each");
/* U+1E00 to U+1EFF, by where each letter's run starts */
static const struct {
  unsigned short from;
  char to;
} EXTRA[] = { { 0x1e00, 'a' }, { 0x1e02, 'b' }, { 0x1e08, 'c' }, { 0x1e0a, 'd' }, { 0x1e14, 'e' }, { 0x1e1e, 'f' },
              { 0x1e20, 'g' }, { 0x1e22, 'h' }, { 0x1e2c, 'i' }, { 0x1e30, 'k' }, { 0x1e36, 'l' }, { 0x1e3e, 'm' },
              { 0x1e44, 'n' }, { 0x1e4c, 'o' }, { 0x1e54, 'p' }, { 0x1e58, 'r' }, { 0x1e60, 's' }, { 0x1e6a, 't' },
              { 0x1e72, 'u' }, { 0x1e7c, 'v' }, { 0x1e80, 'w' }, { 0x1e8a, 'x' }, { 0x1e8e, 'y' }, { 0x1e90, 'z' },
              { 0x1e96, 'h' }, { 0x1e97, 't' }, { 0x1e98, 'w' }, { 0x1e99, 'y' }, { 0x1e9a, 'a' }, { 0x1e9b, 's' },
              { 0x1ea0, 'a' }, { 0x1eb8, 'e' }, { 0x1ec8, 'i' }, { 0x1ecc, 'o' }, { 0x1ee4, 'u' }, { 0x1ef2, 'y' },
              { 0x1efa, 'l' }, { 0x1efc, 'v' }, { 0x1efe, 'y' } };

static unsigned next_char(const char **s) { /* broken UTF-8 comes out as a space */
  const unsigned char *p = (const unsigned char *)*s;
  int n = *p < 0x80 ? 1 : (*p & 0xe0) == 0xc0 ? 2 : (*p & 0xf0) == 0xe0 ? 3 : (*p & 0xf8) == 0xf0 ? 4 : 0;
  unsigned c = n == 1 ? *p : n ? *p & (0x7fu >> n) : ' ';
  for (int i = 1; i < n; i++) {
    if ((p[i] & 0xc0) != 0x80) {
      n = 0;
      c = ' ';
      break;
    }
    c = c << 6 | (p[i] & 0x3f);
  }
  *s += n ? n : 1;
  return c;
}
static int put_char(char *out, unsigned c) {
  if (c < 0x80) {
    out[0] = (char)c;
    return 1;
  }
  if (c < 0x800) {
    out[0] = (char)(0xc0 | c >> 6);
    out[1] = (char)(0x80 | (c & 0x3f));
    return 2;
  }
  if (c < 0x10000) {
    out[0] = (char)(0xe0 | c >> 12);
    out[1] = (char)(0x80 | (c >> 6 & 0x3f));
    out[2] = (char)(0x80 | (c & 0x3f));
    return 3;
  }
  out[0] = (char)(0xf0 | c >> 18);
  out[1] = (char)(0x80 | (c >> 12 & 0x3f));
  out[2] = (char)(0x80 | (c >> 6 & 0x3f));
  out[3] = (char)(0x80 | (c & 0x3f));
  return 4;
}
/* One character's folded spelling. "" leaves it out and joins its neighbours, " " parts words */
static int fold_char(unsigned c, char out[8]) {
  if (c >= 'A' && c <= 'Z')
    c += 32;
  if (c < 0x80) {
    if (c == '\'' || c == '`')
      return 0;
    if (c == '&') {
      memcpy(out, " and ", 5);
      return 5;
    }
    out[0] = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? (char)c : ' ';
    return 1;
  }
  if (c < 0xc0) { /* signs, all but the few that sit inside a word */
    if (c == 0xad || c == 0xb4)
      return 0;
    out[0] = c == 0xb2 ? '2' : c == 0xb3 ? '3' : c == 0xb9 ? '1' : c == 0xaa ? 'a' : c == 0xba ? 'o' : ' ';
    return 1;
  }
  if (c < 0x180) {
    const char *two = c == 0xc6 || c == 0xe6     ? "ae"
                      : c == 0xde || c == 0xfe   ? "th"
                      : c == 0xdf                ? "ss"
                      : c == 0x132 || c == 0x133 ? "ij"
                      : c == 0x152 || c == 0x153 ? "oe"
                                                 : NULL;
    if (two) {
      memcpy(out, two, 2);
      return 2;
    }
    out[0] = LATIN[c - 0xc0];
    return 1;
  }
  if ((c >= 0x300 && c < 0x370) || (c >= 0x5b0 && c < 0x5c8) || (c >= 0x610 && c < 0x61b) || c == 0x640 ||
      (c >= 0x64b && c < 0x660) || c == 0x670 || (c >= 0x200b && c < 0x2010) || c == 0x2018 || c == 0x2019 ||
      c == 0x2b9 || c == 0x2bc || (c >= 0x202a && c < 0x202f) || (c >= 0xfe00 && c < 0xfe10) || c == 0xfeff)
    return 0; /* marks on the letter before, direction marks and curly apostrophes */
  if (c >= 0x1e00 && c < 0x1f00) {
    if (c == 0x1e9e) {
      memcpy(out, "ss", 2);
      return 2;
    }
    size_t i = sizeof EXTRA / sizeof EXTRA[0];
    while (--i && EXTRA[i].from > c)
      ;
    out[0] = EXTRA[i].to;
    return 1;
  }
  switch (c) {
    // clang-format off
  case 0x1a0: case 0x1a1: case 0x1d1: case 0x1d2: out[0] = 'o'; return 1;
  case 0x1af: case 0x1b0: case 0x1d3: case 0x1d4: out[0] = 'u'; return 1;
  case 0x1cd: case 0x1ce: out[0] = 'a'; return 1;
  case 0x1cf: case 0x1d0: out[0] = 'i'; return 1;
  case 0x18f: case 0x259: out[0] = 'e'; return 1;
  case 0x218: case 0x219: out[0] = 's'; return 1;
  case 0x21a: case 0x21b: out[0] = 't'; return 1;
  case 0x386: case 0x3ac: c = 0x3b1; break; /* Greek without its stress */
  case 0x388: case 0x3ad: c = 0x3b5; break;
  case 0x389: case 0x3ae: c = 0x3b7; break;
  case 0x38a: case 0x3af: case 0x390: case 0x3aa: case 0x3ca: c = 0x3b9; break;
  case 0x38c: case 0x3cc: c = 0x3bf; break;
  case 0x38e: case 0x3cd: case 0x3b0: case 0x3ab: case 0x3cb: c = 0x3c5; break;
  case 0x38f: case 0x3ce: c = 0x3c9; break;
  case 0x3c2: c = 0x3c3; break;
  case 0x401: case 0x451: c = 0x435; break; /* Cyrillic: the dots are often left off */
  case 0x622: case 0x623: case 0x625: case 0x671: c = 0x627; break; /* Arabic: one alef, yeh and heh */
  case 0x649: case 0x6cc: c = 0x64a; break;
  case 0x629: c = 0x647; break;
  case 0x6a9: c = 0x643; break;
  // clang-format on
  default:
    if (c >= 0x391 && c <= 0x3a9)
      c += 32;
    else if (c >= 0x410 && c <= 0x42f)
      c += 32;
    else if (c >= 0x400 && c <= 0x40f)
      c += 80;
    else if ((c >= 0x490 && c <= 0x4bf) || (c >= 0x4d0 && c <= 0x52f))
      c |= 1;
    else if (c >= 0x660 && c <= 0x669)
      c = '0' + (c - 0x660);
    else if (c >= 0x6f0 && c <= 0x6f9)
      c = '0' + (c - 0x6f0);
    else if (c >= 0xff01 && c <= 0xff5e) /* full width */
      return fold_char(c - 0xfee0, out);
    else if ((c >= 0x2000 && c < 0x2c00) || (c >= 0x3000 && c < 0x3005) || (c >= 0x3008 && c < 0x3021) || c == 0x30fb ||
             c == 0x60c || c == 0x61b || c == 0x61f || c == 0x5be || (c >= 0xfe10 && c < 0xfe70) || c >= 0x1f000)
      c = ' ';
  }
  return put_char(out, c);
}
size_t search_fold(const char *s, char *out, size_t cap) {
  size_t n = 0, word = 0; /* word: where the last one starts */
  if (!cap)
    return 0;
  while (s && *s) {
    const char *at = s;
    char b[8];
    int k = fold_char(next_char(&s), b);
    if (!k) {
      /* l'Avventura is two words, Ocean's is one */
      if ((*at == '\'' || !strncmp(at, "\xe2\x80\x99", 3)) && n == word + 1 && (out[word] == 'l' || out[word] == 'd'))
        b[k++] = ' ';
      else
        continue;
    }
    for (int i = 0; i < k; i++) {
      if (b[i] == ' ') {
        if (n && out[n - 1] != ' ' && n + 1 < cap)
          out[n++] = ' ';
        word = n;
        continue;
      }
      int len = i ? 1 : k > 1 && (unsigned char)b[0] >= 0x80 ? k : 1;
      if (n + (size_t)len >= cap) {
        s = "";
        break;
      }
      memcpy(out + n, b + i, (size_t)len);
      n += (size_t)len;
      i += len - 1;
    }
  }
  while (n && out[n - 1] == ' ')
    n--;
  out[n] = 0;
  return n;
}

/* ---- words ---- */
#define MAX_WORDS 24
typedef struct {
  const char *s[MAX_WORDS];
  int len[MAX_WORDS], n;
} Words;
static void split(const char *s, Words *w) {
  w->n = 0;
  while (*s && w->n < MAX_WORDS) {
    size_t n = strcspn(s, " ");
    w->s[w->n] = s;
    w->len[w->n++] = (int)n;
    s += n + (s[n] == ' ');
  }
}
static int digit(char c) {
  return c >= '0' && c <= '9';
}
static int word_is(const Words *w, int i, const char *s) {
  return (int)strlen(s) == w->len[i] && !memcmp(w->s[i], s, (size_t)w->len[i]);
}
/* 2 is also II and two. Not the pronoun I, nor a letter on its own that a digit did not ask for */
static int number(const Words *w, int i, int digits) {
  static const char *const R[] = { "", "", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix", "x" }, *const N[] = {
    "", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten"
  };
  if (digit(w->s[i][0])) {
    int v = w->len[i] <= 2 ? atoi(w->s[i]) : 0;
    return digits && v <= 10 && (w->len[i] == 1 || word_is(w, i, "10")) ? v : 0;
  }
  if (!digits)
    for (int v = 1; v <= 10; v++)
      if ((v > 1 && word_is(w, i, R[v])) || word_is(w, i, N[v]))
        return v;
  return 0;
}
static int same_word(const Words *a, int i, const Words *b, int j) {
  if (a->len[i] == b->len[j] && !memcmp(a->s[i], b->s[j], (size_t)a->len[i]))
    return 1;
  int v = number(a, i, 1), u = v ? number(b, j, 0) : (v = number(a, i, 0)) ? number(b, j, 1) : 0;
  return v && v == u;
}
/* the start of a word, as one still being typed is. Part of a number is another number: F1 is not F11 */
static int starts_word(const Words *q, int i, const Words *t, int j) {
  int n = q->len[i];
  return n < t->len[j] && !memcmp(q->s[i], t->s[j], (size_t)n) && !(digit(q->s[i][n - 1]) && digit(t->s[j][n]));
}
static int article(const Words *w) {
  static const char *const A[] = { "the", "a",  "an",  "le",  "la",  "les", "l",  "el", "los",
                                   "las", "il", "gli", "der", "das", "die", "de", "het" };
  if (w->n > 1)
    for (size_t i = 0; i < sizeof A / sizeof A[0]; i++)
      if (word_is(w, 0, A[i]))
        return 1;
  return 0;
}
static Words without_first(const Words *w) {
  Words o = { .n = w->n - 1 };
  memcpy(o.s, w->s + 1, (size_t)o.n * sizeof o.s[0]);
  memcpy(o.len, w->len + 1, (size_t)o.n * sizeof o.len[0]);
  return o;
}
static int joined(const Words *w, char *out, size_t cap, unsigned char *ends) { /* ends[k]: a word ends after k bytes */
  int n = 0;
  if (ends)
    memset(ends, 0, cap);
  for (int i = 0; i < w->n && n + w->len[i] < (int)cap; i++) {
    memcpy(out + n, w->s[i], (size_t)w->len[i]);
    n += w->len[i];
    if (ends)
      ends[n] = 1;
  }
  out[n] = 0;
  return n;
}
/* Edits between two short names (a swap of neighbours is one), or more than most */
static int edits(const char *a, int n, const char *b, int m, int most) {
  if (n > 40 || m > 40 || abs(n - m) > most)
    return most + 1;
  int d[3][42];
  for (int j = 0; j <= m; j++)
    d[0][j] = j;
  for (int i = 1; i <= n; i++) {
    int *up2 = d[(i + 1) % 3], *up = d[(i + 2) % 3], *row = d[i % 3], least = i;
    row[0] = i;
    for (int j = 1; j <= m; j++) {
      int v = up[j - 1] + (a[i - 1] != b[j - 1]);
      if (up[j] + 1 < v)
        v = up[j] + 1;
      if (row[j - 1] + 1 < v)
        v = row[j - 1] + 1;
      if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1] && up2[j - 2] + 1 < v)
        v = up2[j - 2] + 1;
      row[j] = v;
      if (v < least)
        least = v;
    }
    if (least > most)
      return most + 1;
  }
  return d[n % 3][m];
}
static int misspelt(const char *a, int n, const char *b, int m) {
  int most = n < 4 || m < 3 ? 0 : n < 7 ? 1 : 2;
  if (!most || edits(a, n, b, m, most) > most)
    return 0;
  for (int i = 0, j = 0;; i++, j++) { /* Rocky 3 is no misspelling of Rocky 2 */
    while (i < n && !digit(a[i]))
      i++;
    while (j < m && !digit(b[j]))
      j++;
    if (i == n || j == m)
      return i == n && j == m;
    if (a[i] != b[j])
      return 0;
  }
}
static int match(const Words *q, const Words *t) {
  if (!q->n || !t->n)
    return SEARCH_LOOSE;
  int same = 0;
  while (same < q->n && same < t->n && same_word(q, same, t, same))
    same++;
  if (same == q->n)
    return t->n == q->n ? SEARCH_EXACT : SEARCH_PREFIX;
  /* spiderman is Spider-Man */
  char cq[SEARCH_TEXT], ct[SEARCH_TEXT];
  unsigned char ends[SEARCH_TEXT];
  int nq = joined(q, cq, sizeof cq, NULL), nt = joined(t, ct, sizeof ct, ends);
  if (nq > 2 && nq <= nt && !memcmp(cq, ct, (size_t)nq)) {
    if (nq == nt)
      return SEARCH_EXACT;
    if (ends[nq] && nq > 3)
      return SEARCH_PREFIX;
    if (nq > 5 && q->n == 1 && !(digit(cq[nq - 1]) && digit(ct[nq])))
      return SEARCH_PARTIAL;
  }
  if (same == q->n - 1 && same < t->n && starts_word(q, same, t, same))
    return SEARCH_PARTIAL;
  for (int at = 1; at + q->n <= t->n; at++) {
    int k = 0;
    while (k < q->n && same_word(q, k, t, at + k))
      k++;
    if (k == q->n || (k == q->n - 1 && starts_word(q, k, t, at + k)))
      return SEARCH_INSIDE;
  }
  int all = 1;
  for (int i = 0; i < q->n && all; i++) {
    all = 0;
    for (int j = 0; j < t->n && !all; j++)
      all = same_word(q, i, t, j) || starts_word(q, i, t, j);
  }
  if (all)
    return SEARCH_WORDS;
  if (misspelt(cq, nq, ct, nt))
    return SEARCH_NEAR;
  for (int i = 0; i < q->n; i++) {
    int near = 0;
    for (int j = 0; j < t->n && !near; j++)
      near = same_word(q, i, t, j) || starts_word(q, i, t, j) || misspelt(q->s[i], q->len[i], t->s[j], t->len[j]);
    if (!near)
      return SEARCH_LOOSE;
  }
  return SEARCH_NEAR;
}
static int tier_of(const char *query, const char *name) {
  Words q, t;
  split(query, &q);
  split(name, &t);
  int best = match(&q, &t), qa = article(&q), ta = article(&t);
  if (best == SEARCH_EXACT || (!qa && !ta))
    return best;
  Words qs = qa ? without_first(&q) : q, ts = ta ? without_first(&t) : t;
  int bare = match(&qs, &ts);
  return bare > best ? bare : best;
}

/* ---- the query ---- */
static int parse_year(const char *s) {
  if (strlen(s) != 4 || strspn(s, "0123456789") != 4)
    return 0;
  int y = atoi(s);
  return y >= 1900 && y < 2100 ? y : 0;
}
void search_read(SearchQuery *q, const char *text) {
  memset(q, 0, sizeof *q);
  search_fold(text, q->text, sizeof q->text);
  memcpy(q->base, q->text, sizeof q->base);
  char *last = strrchr(q->base, ' ');
  if (last && (q->year = parse_year(last + 1)))
    *last = 0;
}
void search_ask(const char *text, int withYear, char *out, size_t cap) {
  size_t n = 0;
  while (*text) {
    const char *at = text;
    int space = (unsigned char)*text <= ' ';
    next_char(&text);
    size_t len = (size_t)(text - at);
    if (space && (!n || out[n - 1] == ' '))
      continue;
    if (n + len >= cap)
      break;
    if (space)
      out[n] = ' ';
    else
      memcpy(out + n, at, len);
    n += len;
  }
  while (n > 1 && strchr(" .,;?!", out[n - 1]))
    n--;
  out[n] = 0;
  char *last = strrchr(out, ' '), y[5] = "";
  if (withYear || !last || last == out)
    return;
  size_t open = last[1] == '(';
  if (strlen(last + 1) != 4 + 2 * open || (open && last[6] != ')'))
    return;
  memcpy(y, last + 1 + open, 4);
  if (parse_year(y))
    *last = 0;
}
int search_year(const Item *it) {
  if (it->catalog.year)
    return it->catalog.year;
  char y[5] = "";
  memcpy(y, it->metaLine, strnlen(it->metaLine, 4));
  return parse_year(y);
}

/* ---- titles ---- */
/* some addons write the year into the name: Dune (2021) */
static int name_year(const char *name, size_t *len) {
  size_t n = strlen(name);
  char y[5] = "";
  *len = n;
  if (n < 8 || name[n - 1] != ')' || name[n - 6] != '(')
    return 0;
  memcpy(y, name + n - 5, 4);
  int year = parse_year(y);
  if (year)
    *len = n - 6;
  return year;
}
static size_t fold_name(const char *name, char *out, size_t cap) {
  char bare[256];
  size_t n;
  name_year(name, &n);
  snprintf(bare, sizeof bare, "%.*s", (int)(n < sizeof bare ? n : sizeof bare - 1), name);
  return search_fold(bare, out, cap);
}
static int is_main(const char *query, const char *name) {
  const char *end = strchr(name, ':'), *dash = strstr(name, " - ");
  if (!dash)
    dash = strstr(name, " \xe2\x80\x93 ");
  if (dash && (!end || dash < end))
    end = dash;
  if (!end || end == name || end - name > 120)
    return 0;
  char part[128], folded[SEARCH_TEXT];
  snprintf(part, sizeof part, "%.*s", (int)(end - name), name);
  search_fold(part, folded, sizeof folded);
  return tier_of(query, folded) == SEARCH_EXACT;
}
int search_tier(const SearchQuery *q, const char *name, int year) {
  char t[SEARCH_TEXT];
  size_t n;
  if (!q->text[0])
    return SEARCH_LOOSE;
  if (!year)
    year = name_year(name, &n);
  fold_name(name, t, sizeof t);
  int whole = tier_of(q->text, t);
  if (!q->year)
    return whole;
  if (whole >= SEARCH_INSIDE)
    whole += SEARCH_YEAR; /* Blade Runner 2049: the number is part of the name */
  int bare = tier_of(q->base, t);
  if (bare > SEARCH_LOOSE && year == q->year)
    bare += SEARCH_YEAR;
  return bare > whole ? bare : whole;
}
int search_fits(const SearchQuery *q, const Item *it) {
  int year = search_year(it), tier = search_tier(q, it->name, year);
  if (tier >= SEARCH_WORDS)
    return !q->year || tier >= SEARCH_YEAR || !year || abs(year - q->year) < 2;
  /* "dune 20" is on its way to a year */
  const char *last = strrchr(q->text, ' ');
  char y[12];
  if (!last || !year || strlen(last + 1) > 3)
    return 0;
  snprintf(y, sizeof y, "%d", year);
  if (strncmp(y, last + 1, strlen(last + 1)))
    return 0;
  SearchQuery typed = { .year = 0 };
  snprintf(typed.text, sizeof typed.text, "%.*s", (int)(last - q->text), q->text);
  return search_tier(&typed, it->name, year) >= SEARCH_WORDS;
}
static size_t id_space(const char *id) { /* the length of its prefix, 0 when it names no catalogue */
  if (id[0] == 't' && id[1] == 't' && digit(id[2]))
    return 2;
  const char *c = strchr(id, ':');
  return c ? (size_t)(c - id) : 0;
}
static unsigned name_key(const char *name) { /* one for every spelling, article or not. 0 when it has no letters */
  char f[SEARCH_TEXT];
  unsigned h = 2166136261u;
  if (!fold_name(name, f, sizeof f))
    return 0;
  Words w;
  split(f, &w);
  for (int i = article(&w); i < w.n; i++)
    for (int k = 0; k < w.len[i]; k++)
      h = (h ^ (unsigned char)w.s[i][k]) * 16777619u;
  return h ? h : 1;
}
static int item_year(const Item *it) {
  size_t n;
  int y = search_year(it);
  return y ? y : name_year(it->name, &n);
}
static int same_title(const Item *a, unsigned ka, int ya, const Item *b, unsigned kb, int yb) {
  if (strcmp(a->type, b->type))
    return !strcmp(a->id, b->id) && id_space(a->id) == 2; /* other catalogues number films and series alike */
  if (!strcmp(a->id, b->id))
    return 1;
  if (ka != kb || !strcmp(a->type, "tv"))
    return 0; /* (two addons' channels are two ways to watch) */
  if (ya && yb && abs(ya - yb) > 1) /* a premiere abroad can fall in the year before */
    return 0;
  size_t s = id_space(a->id);
  if (s && s == id_space(b->id) && !strncmp(a->id, b->id, s))
    return 0;
  return ka || !strcasecmp(a->name, b->name);
}
int search_same(const Item *a, const Item *b) {
  return same_title(a, name_key(a->name), item_year(a), b, name_key(b->name), item_year(b));
}

/* ---- order ---- */
static float fame(const CatalogMetrics *m) { /* popularity and votes on one scale */
  float p = m->hasPopularity ? log10f(1 + (float)m->popularity) / 3.5f : -1;
  float v = m->hasVotes && m->votes > 0 ? log10f(1 + (float)m->votes) / 5 : -1;
  return fminf(fmaxf(p, v), 1);
}
static int whole_name_near(const char *query, const char *name) {
  char f[SEARCH_TEXT], cq[SEARCH_TEXT], ct[SEARCH_TEXT];
  Words q, t;
  fold_name(name, f, sizeof f);
  split(query, &q);
  split(f, &t);
  int nq = joined(&q, cq, sizeof cq, NULL), nt = joined(&t, ct, sizeof ct, NULL);
  return nq > 5 && misspelt(cq, nq, ct, nt);
}
SearchRank search_rank(const SearchQuery *q, const Item *it, int source, int place) {
  SearchRank r = {
    .pop = fame(&it->catalog), .year = item_year(it), .place = place, .source = source, .key = name_key(it->name)
  };
  r.tier = (short)search_tier(q, it->name, r.year);
  int base = r.tier % SEARCH_YEAR;
  r.near = base == SEARCH_NEAR;
  r.main = (short)(base == SEARCH_PREFIX &&
                   is_main(r.tier >= SEARCH_YEAR && r.year == q->year ? q->base : q->text, it->name));
  /* Interstelar is a film. Most people typing it want Interstellar */
  if (base == SEARCH_NEAR && r.pop > 0.55f && whole_name_near(r.year == q->year ? q->base : q->text, it->name))
    r.tier = (short)(r.tier + SEARCH_PREFIX - SEARCH_NEAR);
  return r;
}
static float score(const SearchRank *r) {
  float first = 1 / (1 + 0.2f * (float)r->place);
  float recent = r->year ? fminf(fmaxf((float)(r->year - 1950) / 80, 0), 1) : 0.3f;
  /* Between films of one name the year says more than where an addon listed them */
  if (r->tier % SEARCH_YEAR == SEARCH_EXACT)
    return 0.6f * (r->pop < 0 ? 0.3f : r->pop) + 0.35f * recent + 0.05f * first;
  return 0.75f * (r->pop < 0 ? 0.45f * first : r->pop) + 0.15f * recent + 0.1f * first + (r->main ? 0.12f : 0);
}
int search_rank_cmp(const SearchRank *a, const SearchRank *b) {
  if (a->tier != b->tier)
    return b->tier - a->tier;
  float x = score(a), y = score(b);
  if (x != y)
    return x > y ? -1 : 1;
  return a->place != b->place ? a->place - b->place : a->source - b->source;
}
static void fill(char *to, const char *from, size_t cap) {
  if (!to[0])
    snprintf(to, cap, "%s", from);
}
/* What the other addon knew and this one did not */
static void complete(Item *to, const Item *from) {
  fill(to->poster, from->poster, sizeof to->poster);
  fill(to->background, from->background, sizeof to->background);
  fill(to->logo, from->logo, sizeof to->logo);
  fill(to->description, from->description, sizeof to->description);
  fill(to->metaLine, from->metaLine, sizeof to->metaLine);
}
static void combine(Item *it, SearchRank *r, const Item *other, const SearchRank *o, int fixed) {
  /* An IMDb id opens with every addon. Otherwise the first source keeps the card */
  int imdb = id_space(it->id) == 2, theirs = id_space(other->id) == 2;
  if (fixed)
    complete(it, other);
  else if (theirs > imdb || (theirs == imdb && o->source < r->source)) {
    Item mine = *it;
    *it = *other;
    complete(it, &mine);
  } else
    complete(it, other);
  SearchRank now = o->tier > r->tier ? *o : *r;
  now.main = r->main || o->main;
  now.pop = fmaxf(r->pop, o->pop);
  now.year = r->year ? r->year : o->year;
  now.place = r->place < o->place ? r->place : o->place;
  now.source = r->source < o->source ? r->source : o->source;
  *r = now;
}
static void put_in_order(Item *items, SearchRank *ranks, int n) {
  int *from = malloc((size_t)n * sizeof *from);
  if (!from)
    return; /* found all the same, in the order they came */
  for (int i = 0; i < n; i++) {
    int j = i;
    while (j && search_rank_cmp(&ranks[i], &ranks[from[j - 1]]) < 0) {
      from[j] = from[j - 1];
      j--;
    }
    from[j] = i;
  }
  for (int i = 0; i < n; i++) { /* each cycle of moves once, through one spare */
    if (from[i] == i)
      continue;
    Item it = items[i];
    SearchRank r = ranks[i];
    int at = i;
    while (from[at] != i) {
      items[at] = items[from[at]];
      ranks[at] = ranks[from[at]];
      int next = from[at];
      from[at] = at;
      at = next;
    }
    items[at] = it;
    ranks[at] = r;
    from[at] = at;
  }
  free(from);
}
int search_merge(const SearchQuery *q, Item *items, SearchRank *ranks, int n, int max, int keep, const Item *add,
                 int nadd, int source) {
  if (keep > n)
    keep = n;
  for (int i = 0; i < nadd; i++) {
    if (!add[i].id[0])
      continue;
    SearchRank r = search_rank(q, &add[i], source, i);
    int at = 0;
    while (at < n && !same_title(&items[at], ranks[at].key, ranks[at].year, &add[i], r.key, r.year))
      at++;
    if (at < n) {
      combine(&items[at], &ranks[at], &add[i], &r, at < keep);
      continue;
    }
    if (n == max) { /* the least of those not on screen gives way */
      int least = keep;
      for (int k = keep + 1; k < n; k++)
        if (search_rank_cmp(&ranks[k], &ranks[least]) > 0)
          least = k;
      if (least >= n || search_rank_cmp(&r, &ranks[least]) >= 0)
        continue;
      at = least;
    } else
      n++;
    items[at] = add[i];
    ranks[at] = r;
  }
  if (n - keep > 1)
    put_in_order(items + keep, ranks + keep, n - keep);
  return n;
}
