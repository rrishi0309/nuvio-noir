/* The best stream for this TV: Settings > Playback > "Play the best stream automatically". Play starts,
   without the list, the stream that suits this TV and this connection. What the TV can show and decode is
   asked once (its panel, HDR / Dolby Vision, the codecs its media engine takes), the connection is measured
   once when the setting is switched on. Each stream is read from its own text: resolution, HDR, audio,
   source, size (with the running time: its bitrate), seeds. Debrid files are taken at the best quality the
   TV and the line carry, P2P streams need live peers. Picture mode also considers marked editions and upload dates. */
#include "core/best.h"
#include "core/fmtfacts.h"
#include "core/playpolicy.h"
#include "core/soundpath.h"
#include "core/i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <limits.h>
#ifndef SB_BEST_PURE
#include "core/addons.h"
#include "core/app.h"
#include "core/audiolang.h"
#include "core/json.h"
#include "core/net.h"
#include "core/p2p.h"
#include "core/store.h"
#include "core/subs.h"
#include "core/video.h"
#include "platform/plat.h"
#include <pthread.h>
#include <time.h>
#include <SDL2/SDL.h>
#endif

/* ---- reading the text ----------------------------------------------------------------------------- */
/* \b as the web reads it: letters, digits and _ are word characters, everything else (UTF-8 bytes included) is not */
static int wch(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
static int is_dig(unsigned char c) {
  return c >= '0' && c <= '9';
}
static int word_at(const char *s, const char *p, size_t n, int before, int after) {
  return (!before || p == s || !wch((unsigned char)p[-1])) && (!after || !wch((unsigned char)p[n]));
}
static int find_w(const char *s, const char *w, int before, int after) {
  size_t n = strlen(w);
  for (const char *p = s; (p = strstr(p, w)); p++)
    if (word_at(s, p, n, before, after))
      return 1;
  return 0;
}
static int has_word(const char *s, const char *w) {
  return find_w(s, w, 1, 1);
}
/* Decorative Latin forms used by addon formatters. Preserve other Unicode, including language flags. */
static char fold_char(uint32_t cp) {
  if (cp >= 0xff01 && cp <= 0xff5e)
    return (char)(cp - 0xfee0); /* full-width ASCII */
  if (cp >= 0x1d400 && cp <= 0x1d6a3) {
    unsigned block = (cp - 0x1d400) / 26, letter = (cp - 0x1d400) % 26;
    /* Script, fraktur, double-struck and italic have holes filled by the Letterlike Symbols below. */
    static const uint32_t holes[26] = {
      [3] = 0x0000080, [6] = 0x00219b2, [7] = 0x0004050, [8] = 0x2020184, [10] = 0x203a084,
    };
    if (!(holes[block] & (1u << letter)))
      return (char)((block % 2 ? 'a' : 'A') + letter);
  }
  if (cp >= 0x1d7ce && cp <= 0x1d7ff)
    return (char)('0' + (cp - 0x1d7ce) % 10);
  static const struct {
    uint32_t start;
    char first, count;
  } ranges[] = {
    { 0x2460, '1', 9 }, { 0x2474, '1', 9 }, { 0x2488, '1', 9 }, { 0x2776, '1', 9 },
    { 0x2780, '1', 9 }, { 0x278a, '1', 9 }, { 0x249c, 'a', 26 }, { 0x24b6, 'A', 26 },
    { 0x24d0, 'a', 26 }, { 0x1f110, 'A', 26 }, { 0x1f130, 'A', 26 },
    { 0x1f150, 'A', 26 }, { 0x1f170, 'A', 26 },
  };
  for (size_t i = 0; i < sizeof ranges / sizeof *ranges; i++)
    if (cp - ranges[i].start < (unsigned)ranges[i].count)
      return (char)(ranges[i].first + cp - ranges[i].start);
  static const struct {
    uint32_t cp;
    char plain;
  } letters[] = {
    { 0x00aa, 'a' }, { 0x00b2, '2' }, { 0x00b3, '3' }, { 0x00b9, '1' }, { 0x00ba, 'o' },
    { 0x0262, 'G' }, { 0x026a, 'I' }, { 0x0274, 'N' }, { 0x0280, 'R' }, { 0x028f, 'Y' },
    { 0x0299, 'B' }, { 0x029c, 'H' }, { 0x029f, 'L' }, { 0x02b0, 'h' }, { 0x02b2, 'j' },
    { 0x02b3, 'r' }, { 0x02b7, 'w' }, { 0x02b8, 'y' }, { 0x02e1, 'l' }, { 0x02e2, 's' },
    { 0x02e3, 'x' }, { 0x1d00, 'A' }, { 0x1d04, 'C' }, { 0x1d05, 'D' }, { 0x1d07, 'E' },
    { 0x1d0a, 'J' }, { 0x1d0b, 'K' }, { 0x1d0d, 'M' }, { 0x1d0f, 'O' }, { 0x1d18, 'P' },
    { 0x1d1b, 'T' }, { 0x1d1c, 'U' }, { 0x1d20, 'V' }, { 0x1d21, 'W' }, { 0x1d22, 'Z' },
    { 0x1d2c, 'A' }, { 0x1d2e, 'B' }, { 0x1d30, 'D' }, { 0x1d31, 'E' }, { 0x1d33, 'G' },
    { 0x1d34, 'H' }, { 0x1d35, 'I' }, { 0x1d36, 'J' }, { 0x1d37, 'K' }, { 0x1d38, 'L' },
    { 0x1d39, 'M' }, { 0x1d3a, 'N' }, { 0x1d3c, 'O' }, { 0x1d3e, 'P' }, { 0x1d3f, 'R' },
    { 0x1d40, 'T' }, { 0x1d41, 'U' }, { 0x1d42, 'W' }, { 0x1d43, 'a' }, { 0x1d47, 'b' },
    { 0x1d48, 'd' }, { 0x1d49, 'e' }, { 0x1d4d, 'g' }, { 0x1d4f, 'k' }, { 0x1d50, 'm' },
    { 0x1d52, 'o' }, { 0x1d56, 'p' }, { 0x1d57, 't' }, { 0x1d58, 'u' }, { 0x1d5b, 'v' },
    { 0x1d62, 'i' }, { 0x1d63, 'r' }, { 0x1d64, 'u' }, { 0x1d65, 'v' }, { 0x1d9c, 'c' },
    { 0x1da0, 'f' }, { 0x1dbb, 'z' }, { 0x2070, '0' }, { 0x2071, 'i' }, { 0x2074, '4' },
    { 0x2075, '5' }, { 0x2076, '6' }, { 0x2077, '7' }, { 0x2078, '8' }, { 0x2079, '9' },
    { 0x207a, '+' }, { 0x207b, '-' }, { 0x207c, '=' }, { 0x207d, '(' }, { 0x207e, ')' },
    { 0x207f, 'n' }, { 0x2080, '0' }, { 0x2081, '1' }, { 0x2082, '2' }, { 0x2083, '3' },
    { 0x2084, '4' }, { 0x2085, '5' }, { 0x2086, '6' }, { 0x2087, '7' }, { 0x2088, '8' },
    { 0x2089, '9' }, { 0x208a, '+' }, { 0x208b, '-' }, { 0x208c, '=' }, { 0x208d, '(' },
    { 0x208e, ')' }, { 0x2090, 'a' }, { 0x2091, 'e' }, { 0x2092, 'o' }, { 0x2093, 'x' },
    { 0x2095, 'h' }, { 0x2096, 'k' }, { 0x2097, 'l' }, { 0x2098, 'm' }, { 0x2099, 'n' },
    { 0x209a, 'p' }, { 0x209b, 's' }, { 0x209c, 't' }, { 0x2102, 'C' }, { 0x210a, 'g' },
    { 0x210b, 'H' }, { 0x210c, 'H' }, { 0x210d, 'H' }, { 0x210e, 'h' }, { 0x2110, 'I' },
    { 0x2111, 'I' }, { 0x2112, 'L' }, { 0x2113, 'l' }, { 0x2115, 'N' }, { 0x2119, 'P' },
    { 0x211a, 'Q' }, { 0x211b, 'R' }, { 0x211c, 'R' }, { 0x211d, 'R' }, { 0x2124, 'Z' },
    { 0x2128, 'Z' }, { 0x212a, 'K' }, { 0x212c, 'B' }, { 0x212d, 'C' }, { 0x212f, 'e' },
    { 0x2130, 'E' }, { 0x2131, 'F' }, { 0x2133, 'M' }, { 0x2134, 'o' }, { 0x2139, 'i' },
    { 0x2145, 'D' }, { 0x2146, 'd' }, { 0x2147, 'e' }, { 0x2148, 'i' }, { 0x2149, 'j' },
    { 0x24ea, '0' }, { 0x24ff, '0' }, { 0x2c7c, 'j' }, { 0x2c7d, 'V' }, { 0xa730, 'F' },
    { 0xa731, 'S' }, { 0xa7af, 'Q' }, { 0xa7f2, 'C' }, { 0xa7f3, 'F' }, { 0xa7f4, 'Q' },
    { 0x107a5, 'q' }, { 0x1d6a4, 'i' }, { 0x1d6a5, 'j' },
  };
  size_t lo = 0, hi = sizeof letters / sizeof *letters;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (cp == letters[mid].cp)
      return letters[mid].plain;
    if (cp < letters[mid].cp)
      hi = mid;
    else
      lo = mid + 1;
  }
  return 0;
}
static int label_codepoint(const unsigned char *p, uint32_t *cp) {
  *cp = *p;
  if (*p < 0x80)
    return 1;
  if (*p < 0xc2 || *p > 0xf4)
    return 0;
  int n = *p >= 0xf0 ? 4 : *p >= 0xe0 ? 3 : 2;
  uint32_t v = *p & (0x7fu >> n);
  for (int i = 1; i < n; i++) {
    if ((p[i] & 0xc0) != 0x80)
      return 0; /* includes NUL if a field was cut mid-character */
    v = (v << 6) | (p[i] & 0x3f);
  }
  if ((n == 3 && v < 0x800) || (n == 4 && v < 0x10000) || (v >= 0xd800 && v <= 0xdfff) || v > 0x10ffff)
    return 0;
  *cp = v;
  return n;
}
static int label_space(uint32_t cp) {
  return cp == ' ' || (cp >= 9 && cp <= 13) || cp == 0xa0 || cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200a) ||
         cp == 0x2028 || cp == 0x2029 || cp == 0x202f || cp == 0x205f || cp == 0x3000 || cp == 0xfeff;
}
static void fold_label(const char *s, char *out, size_t cap, int joined) {
  if (!cap)
    return;
  size_t o = 0;
  int space = 0, folded = 0;
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
    uint32_t cp;
    int n = label_codepoint(p, &cp);
    if (!n) {
      p++;
      continue;
    }
    if (joined && label_space(cp)) {
      space = o != 0;
      folded = 0;
      p += n;
      continue;
    }
    if ((cp >= 0x200b && cp <= 0x200f) || (cp == 0xfeff) ||
        (folded && (cp == 0xfe0e || cp == 0xfe0f))) {
      p += n;
      continue;
    }
    char a = n == 1 ? (char)cp : label_space(cp) ? ' ' : fold_char(cp);
    folded = n > 1 && a != 0;
    int bytes = a ? 1 : n;
    if (o + (size_t)(bytes + space) >= cap)
      break;
    if (space)
      out[o++] = ' ';
    if (a)
      out[o++] = !joined && a >= 'A' && a <= 'Z' ? (char)(a + ('a' - 'A')) : a;
    else {
      memcpy(out + o, p, (size_t)n);
      o += (size_t)n;
    }
    p += n;
    space = 0;
  }
  out[o] = 0;
}
void best_fold_label(const char *s, char *out, size_t cap) {
  fold_label(s, out, cap, 0);
}
static StreamCache cache_label(const char *raw, const char **service) {
  char label[sizeof((Stream *)0)->name + sizeof((Stream *)0)->title + sizeof((Stream *)0)->labelTitle];
  fold_label(raw, label, sizeof label, 1);
  for (char *p = label; *p; p++)
    if (*p >= 'A' && *p <= 'Z')
      *p += 'a' - 'A';
  int pending = has_word(label, "uncached") || strstr(label, "not cached") || strstr(label, "not-cached") ||
                strstr(label, "needs to download") || strstr(label, "download]") ||
                strstr(label, "⏳") || strstr(label, "⌛");
  int ready = has_word(label, "cached") || has_word(label, "instant") || strstr(label, "⚡");
  for (const char *p = label; (p = strchr(p, '[')); p++) {
    size_t n = strspn(p + 1, "abcdefghijklmnopqrstuvwxyz");
    if (n < 2 || n > 3)
      continue;
    const char *tag = p + 1 + n;
    if (*tag == '+' && tag[1] == ']')
      ready = 1;
    if (!strncmp(tag, "⬇]", strlen("⬇]")) || !strncmp(tag, "⬇️]", strlen("⬇️]")))
      pending = 1;
  }
  static const char *const codes[] = { "RD", "AD", "PM", "TB", "DL", "ED", "OC" };
  for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) {
    for (const char *p = label; (p = strcasestr(p, codes[i])); p += 2) {
      if (!word_at(label, p, 2, 1, 1))
        continue;
      const char *tag = p + 2 + strspn(p + 2, " \t");
      int bracket = p > label && p[-1] == '[';
      if (!strncmp(tag, "⬇", strlen("⬇")) || (bracket && *tag == '-' && tag[1] == ']'))
        pending = 1;
      if (*tag == '+' || !strncmp(tag, "⚡", strlen("⚡")))
        ready = 1, *service = codes[i];
      else if (bracket && *tag == ']' && !*service)
        *service = codes[i]; /* a leading bolt or explicit cached flag can supply the status */
    }
  }
  return pending ? STREAM_CACHE_PENDING : ready ? STREAM_CACHE_READY : STREAM_CACHE_UNKNOWN;
}
StreamCache best_stream_cache_label(const char *name, const char *description) {
  char raw[sizeof((Stream *)0)->name + sizeof((Stream *)0)->title];
  snprintf(raw, sizeof raw, "%s %s", name, description);
  const char *service = NULL;
  return cache_label(raw, &service);
}
StreamCache best_stream_cache(const Stream *s, char *service, size_t cap) {
  if (service && cap)
    service[0] = 0;
  if (s->p2p || (strncasecmp(s->url, "http://", 7) && strncasecmp(s->url, "https://", 8)))
    return STREAM_CACHE_UNKNOWN;
  StreamCache cache = s->cache;
  if (cache == STREAM_CACHE_PENDING || (cache == STREAM_CACHE_READY && (!service || !cap)))
    return cache;
  char raw[sizeof s->name + sizeof s->title + sizeof s->labelTitle];
  snprintf(raw, sizeof raw, "%s %s %s", s->name, s->title, s->labelTitle);
  const char *code = NULL;
  StreamCache read = cache_label(raw, &code);
  if (cache == STREAM_CACHE_UNKNOWN)
    cache = read;
  if (cache == STREAM_CACHE_READY && service && cap) {
    if (code && read != STREAM_CACHE_PENDING)
      snprintf(service, cap, "%s+", code);
    else
      snprintf(service, cap, "Instant");
  }
  return cache;
}
static void blank(char *s, const char *set) {
  for (; *s; s++)
    if (strchr(set, *s))
      *s = ' ';
}
/* after p: an optional space, then an optional dash (the web's " ?-?") */
static const char *opt_sp_dash(const char *p) {
  if (*p == ' ')
    p++;
  if (*p == '-')
    p++;
  return p;
}

/* The addon's text for parsing, with folded letter styles and spaces. */
void best_stream_info(const Stream *s, char *out, size_t cap) {
  char raw[sizeof s->name + sizeof s->title + sizeof s->filename + sizeof s->labelTitle];
  snprintf(raw, sizeof raw, "%s %s %s %s", s->name[0] ? s->name : s->addon, s->title, s->filename, s->labelTitle);
  fold_label(raw, out, cap, 1);
}

const char *best_res_of(const char *label) {
  char s[2048];
  best_fold_label(label, s, sizeof s);
  blank(s, "_");
  if (strstr(s, "2160p") || has_word(s, "4k") || has_word(s, "uhd"))
    return "4K";
  if (strstr(s, "1440p") || has_word(s, "2k"))
    return "1440p";
  if (strstr(s, "1080p") || has_word(s, "fhd"))
    return "1080p";
  if (strstr(s, "720p"))
    return "720p";
  if (strstr(s, "576p") || strstr(s, "480p") || has_word(s, "sd"))
    return "SD";
  return "";
}
/* Dolby Vision as best_hdr_of and the scoring both read it; s is lower case, "._" already blanked. dvp5, dvp7 and dvp8
   are the profile tags ("HDR.DVP8" is a hybrid), whole words as "dv" is: "dvp" inside another word never counts */
static int dv_named(const char *s) {
  return has_word(s, "dv") || has_word(s, "dovi") || has_word(s, "dolby vision") || has_word(s, "dolbyvision") ||
         has_word(s, "dvp5") || has_word(s, "dvp7") || has_word(s, "dvp8") || has_word(s, "dvhe") || has_word(s, "dvh1");
}
int best_dv_profile(const char *label) {
  char text[2048];
  best_fold_label(label, text, sizeof text);
  blank(text, "_");
  for (const char *p = text; *p; p++) {
    if (p != text && wch((unsigned char)p[-1]))
      continue;
    if ((!strncmp(p, "dvhe.0", 6) || !strncmp(p, "dvh1.0", 6)) &&
        (p[6] == '5' || p[6] == '7' || p[6] == '8') && !wch((unsigned char)p[7]))
      return p[6] - '0'; /* The trailing number is a codec level, not compatibility ID. */
  }
  static const char *const tags[] = { "dolby vision", "dolby.vision", "dolbyvision", "dovi", "dv" };
  for (size_t i = 0; i < sizeof tags / sizeof *tags; i++) {
    size_t n = strlen(tags[i]);
    for (const char *p = text; (p = strstr(p, tags[i])); p += n) {
      if (!word_at(text, p, n, 1, 0))
        continue;
      const char *q = p + n;
      if (*q == 'p' && is_dig((unsigned char)q[1])) {
        q++;
      } else {
        if (wch((unsigned char)*q))
          continue;
        q += strspn(q, " .-:(");
        if (!strncmp(q, "profile", 7))
          q += 7 + strspn(q + 7, " .-:(");
        if (*q == 'p')
          q += 1 + strspn(q + 1, " .-:(");
      }
      if (*q != '5' && *q != '7' && *q != '8')
        continue;
      if (*q == '8' && q[1] == '.' && (q[2] == '1' || q[2] == '4') && !wch((unsigned char)q[3]))
        return 80 + q[2] - '0';
      if (!wch((unsigned char)q[1]) && (q[1] != '.' || !is_dig((unsigned char)q[2])))
        return *q - '0';
    }
  }
  return 0;
}
/* an HDR word, not the letters ("HDRip" is a source): the picture a TV without Dolby Vision falls back to */
static int hdr_base_named(const char *s) {
  return has_word(s, "hdr") || has_word(s, "hdr10") || has_word(s, "hdr10plus") || has_word(s, "hdr10p");
}
void best_hdr_of(const char *label, char *out, size_t cap) {
  char s[2048];
  best_fold_label(label, s, sizeof s);
  blank(s, "._");
  int dv = dv_named(s);
  const char *h = (find_w(s, "hdr10+", 1, 0) || find_w(s, "hdr10 +", 1, 0) || has_word(s, "hdr10plus") ||
                   has_word(s, "hdr10 plus") || has_word(s, "hdr10p"))
                      ? "HDR10+"
                  : has_word(s, "hdr10")        ? "HDR10"
                  : (has_word(s, "hdr") && !dv) ? "HDR"
                  : has_word(s, "hlg")          ? "HLG"
                                                : "";
  snprintf(out, cap, "%s%s%s", dv ? "DV" : "", dv && *h ? " · " : "", h);
}
int best_native_dv_mkv(const char *device) {
  const char *p = device ? strstr(device, "webOS ") : NULL;
  int major, minor = 0;
  return p && sscanf(p + 6, "%d.%d", &major, &minor) >= 1 && (major > 10 || (major == 10 && minor >= 3));
}
/* "dts", the web's " ?-?", then what must follow (and a word end after it when asked) */
static int dts_then(const char *s, const char *tail, int end) {
  size_t n = strlen(tail);
  for (const char *p = s; (p = strstr(p, "dts")); p++) {
    const char *q = opt_sp_dash(p + 3);
    if (!strncmp(q, tail, n) && (!end || !wch((unsigned char)q[n])))
      return 1;
  }
  return 0;
}
static int dts_hd_ma(const char *s) {
  for (const char *p = s; (p = strstr(p, "dts")); p++) {
    const char *q = opt_sp_dash(p + 3);
    if (!strncmp(q, "hd", 2) && !strncmp(opt_sp_dash(q + 2), "ma", 2))
      return 1;
  }
  return 0;
}
/* "dd" / "aac" then " ?[257] ?[01]" (5.1 written as 5 1, 51...), with the web's word ends when asked */
static int codec_ch(const char *s, const char *w, int bounds) {
  size_t n = strlen(w);
  for (const char *p = s; (p = strstr(p, w)); p++) {
    if (bounds && p > s && wch((unsigned char)p[-1]))
      continue;
    const char *q = p + n;
    if (*q == ' ')
      q++;
    if (*q != '2' && *q != '5' && *q != '7')
      continue;
    q++;
    if (*q == ' ')
      q++;
    if (*q != '0' && *q != '1')
      continue;
    q++;
    if (!bounds || !wch((unsigned char)*q))
      return 1;
  }
  return 0;
}
static const char *const ddplus_names[] = {
  "ddpa", "ddp", "dd+", "eac3", "e-ac3", "eac-3", "e-ac-3", "ec-3", "dolby digital plus"
};
static const char *ddplus_at(const char *s) {
  const char *first = NULL;
  for (size_t i = 0; i < sizeof ddplus_names / sizeof *ddplus_names; i++) {
    const char *name = ddplus_names[i];
    size_t n = strlen(name);
    for (const char *p = s; (p = strstr(p, name)); p += n)
      if (word_at(s, p, n, 1, 0) && (!wch((unsigned char)p[n]) || is_dig((unsigned char)p[n]))) {
        if (!first || p < first)
          first = p;
        break;
      }
  }
  return first;
}
/* Recognize a codec at a word boundary, including a joined channel count. */
static size_t audio_codec_len(const char *s) {
  static const char *const names[] = {
    "truehd", "dolby digital", "ac3", "ac-3", "dd", "dts", "aac",
    "opus", "flac", "mp3", "pcm", "lpcm", "vorbis"
  };
  const char *const *lists[] = { ddplus_names, names };
  const size_t counts[] = { sizeof ddplus_names / sizeof *ddplus_names, sizeof names / sizeof *names };
  for (size_t i = 0; i < sizeof lists / sizeof *lists; i++)
    for (size_t j = 0; j < counts[i]; j++) {
      size_t n = strlen(lists[i][j]);
      if (!strncmp(s, lists[i][j], n) && (!wch((unsigned char)s[n]) || is_dig((unsigned char)s[n])))
        return n;
    }
  return 0;
}
static int multiple_audio_codecs(const char *s) {
  int count = 0;
  for (const char *p = s; *p; p++) {
    if (p > s && wch((unsigned char)p[-1]))
      continue;
    size_t n = audio_codec_len(p);
    if (n) {
      if (++count == 2)
        return 1;
      p += n - 1;
    }
  }
  return 0;
}
/* Some formatters put the codec and its modifier in adjacent badges, e.g.
   "[DDP5.1] [Atmos]". Only cross punctuation to a standalone modifier. */
static size_t dolby_modifier(const char *s, int plus) {
  size_t prefix = 0;
  if (!strncmp(s, "dolby ", 6)) {
    prefix = 6;
    s += prefix;
  }
  if (!strncmp(s, "atmos", 5) && !wch((unsigned char)s[5]))
    return prefix + 5;
  if (plus && !strncmp(s, "joc", 3) && !wch((unsigned char)s[3]))
    return prefix + 3;
  return 0;
}
/* In "DD+ 5.1 | Atmos TrueHD" the bar starts a new track. In
   "TrueHD Atmos DD+ 5.1" the modifier stays on the first track. */
static const char *leading_modifier(const char *s, const char *codec, int plus, int multiple) {
  const char *p = codec;
  while (p > s && strchr(multiple ? " \t-" : " \t|,/[]-", p[-1]))
    p--;
  const char *word = p;
  while (word > s && wch((unsigned char)word[-1]))
    word--;
  if (word == p || !dolby_modifier(word, plus))
    return NULL;
  const char *before = word;
  while (before > s && before[-1] == ' ')
    before--;
  if (before - s >= 5 && !strncmp(before - 5, "dolby", 5)) {
    before -= 5;
    word = before;
    while (before > s && before[-1] == ' ')
      before--;
  }
  if (multiple && before > s && !strchr("|,/[(;\n+", before[-1]))
    return NULL;
  while (before > s && wch((unsigned char)before[-1]))
    before--;
  return sound_atmos_label(before, plus) ? word : NULL;
}
static int dolby_track(const char *s, const char *start, int plus, char *out, size_t cap) {
  size_t len = strcspn(start, "/|;\n,[]()");
  size_t codecLen = audio_codec_len(start);
  for (size_t i = codecLen ? codecLen : 1; i < len; i++)
    if (!strncmp(start + i, " + ", 3) ||
        (!wch((unsigned char)start[i - 1]) && audio_codec_len(start + i))) {
      len = i;
      break;
    }
  snprintf(out, cap, "%.*s", (int)len, start);
  if (!strstr(s, "atmos") && !(plus && strstr(s, "joc")))
    return 0;
  int multiple = multiple_audio_codecs(s);
  const char *end = start + len;
  if (*end && ((!multiple && strchr("|,/[]();", *end)) || !strncmp(end, " + ", 3))) {
    const char *next = end + strspn(end, " \t|,/[]();+");
    size_t n = dolby_modifier(next, plus);
    if (n) {
      const char *after = next + n;
      after += strspn(after, " \t-");
      if (!audio_codec_len(after))
        return 1;
    }
  }
  return leading_modifier(s, start, plus, multiple) != NULL;
}
void best_audio_of(const char *label, char *out, size_t cap) {
  char s[2048];
  best_fold_label(label, s, sizeof s);
  blank(s, "._");
  const char *au = "", *start = s, *plus = ddplus_at(s), *truehd = strstr(s, "truehd");
  if (truehd) {
    au = "TrueHD";
    start = truehd;
  } else if (dts_then(s, "x", 1) || has_word(s, "dts:x"))
    au = "DTS:X";
  else if (dts_hd_ma(s) || dts_then(s, "ma", 1))
    au = "DTS-HD MA";
  else if (dts_then(s, "hd", 0))
    au = "DTS-HD";
  else if (has_word(s, "dts"))
    au = "DTS";
  else if (plus) {
    au = "EAC3";
    start = plus;
  } else if (has_word(s, "dd") || codec_ch(s, "dd", 1) || has_word(s, "ac3") || has_word(s, "ac-3") ||
           strstr(s, "dolby digital"))
    au = "AC3";
  else if (has_word(s, "aac") || codec_ch(s, "aac", 0) || strstr(s, "aac2"))
    au = "AAC";
  else if (has_word(s, "opus"))
    au = "Opus";
  else if (has_word(s, "flac"))
    au = "FLAC";
  else if (has_word(s, "mp3"))
    au = "MP3";
  else if (has_word(s, "lpcm") || has_word(s, "pcm"))
    au = "LPCM";
  else if (has_word(s, "vorbis"))
    au = "Vorbis";
  char track[2048];
  int adjacent = 0;
  if (truehd || (plus && start == plus)) {
    adjacent = dolby_track(s, start, !truehd, track, sizeof track);
    start = track;
  }
  int eac3 = !strcmp(au, "EAC3");
  int atmos = (!*au || eac3 || !strcmp(au, "TrueHD")) && (adjacent || sound_atmos_label(start, eac3));
  atmos |= eac3 && (has_word(start, "ddpa") || codec_ch(start, "ddpa", 1));
  char a[24];
  snprintf(a, sizeof a, "%s%s%s", au, *au && atmos ? " " : "", atmos ? "Atmos" : "");
  /* Start at the named Dolby codec so a preceding DV profile or size can't become its channel count. */
  char ch[8] = "";
  if (*a)
    for (const char *p = start; *p; p++)
      if (p[0] >= '1' && p[0] <= '9' && (p == start || !is_dig((unsigned char)p[-1])) &&
          p[1] == ' ' && (p[2] == '0' || p[2] == '1') && !is_dig((unsigned char)p[3])) {
        if (p[0] == '8' && p[2] == '1' && best_dv_profile(label) == 81)
          continue;
        const char *unit = p + 3 + strspn(p + 3, " ");
        if (!strncmp(unit, "gb", 2) || !strncmp(unit, "gib", 3) ||
            !strncmp(unit, "mb", 2) || !strncmp(unit, "mib", 3))
          continue;
        snprintf(ch, sizeof ch, "%c.%c", p[0], p[2]);
        break;
      }
  snprintf(out, cap, "%s%s%s", a, ch[0] ? " " : "", ch);
}
/* the file size in MB from "29.26 GB", "700 MB", "1,4 GiB" */
static double size_mb(const char *t) {
  for (const char *p = t; *p; p++) {
    if (!is_dig((unsigned char)*p))
      continue;
    const char *q = p;
    while (is_dig((unsigned char)*q))
      q++;
    if ((*q == '.' || *q == ',') && is_dig((unsigned char)q[1])) {
      q++;
      while (is_dig((unsigned char)*q))
        q++;
    }
    const char *e = q;
    while (*e == ' ')
      e++;
    char u[4] = { 0 };
    for (int i = 0; i < 3 && e[i]; i++)
      u[i] = (char)(e[i] >= 'A' && e[i] <= 'Z' ? e[i] + 32 : e[i]);
    int ul = !strncmp(u, "gb", 2)    ? 2
             : !strncmp(u, "gib", 3) ? 3
             : !strncmp(u, "mb", 2)  ? 2
             : !strncmp(u, "mib", 3) ? 3
                                     : 0;
    if (!ul || wch((unsigned char)e[ul]))
      continue;
    char num[48];
    size_t n = (size_t)(q - p) < sizeof num - 1 ? (size_t)(q - p) : sizeof num - 1;
    memcpy(num, p, n);
    num[n] = 0;
    char *c = strchr(num, ',');
    if (c)
      *c = '.';
    double v = atof(num);
    return v * (u[0] == 'g' ? (ul == 3 ? 1073.741824 : 1000) : (ul == 3 ? 1.048576 : 1));
  }
  return 0;
}
static int ci_eq(const char *p, const char *w) {
  for (; *w; p++, w++) {
    char c = *p >= 'A' && *p <= 'Z' ? *p + 32 : *p;
    if (c != *w)
      return 0;
  }
  return 1;
}
static int num_at(const char *p) {
  long v = 0;
  while (is_dig((unsigned char)*p) && v < 100000000)
    v = v * 10 + (*p++ - '0');
  return (int)v;
}
/* the seeds a P2P stream stream announces ("👤 484", "Seeders: 12", "12 seeds"), -1 when it does not say */
static int seeds_of(const char *t) {
  for (const char *p = t; (p = strstr(p, "\xf0\x9f\x91\xa4")); p++) {
    const char *q = p + 4;
    while (*q == ' ')
      q++;
    if (is_dig((unsigned char)*q))
      return num_at(q);
  }
  for (const char *p = t; *p; p++) {
    if (!ci_eq(p, "seed") || (p > t && wch((unsigned char)p[-1])))
      continue;
    const char *q = p + 4;
    if (ci_eq(q, "er"))
      q += 2;
    if (*q == 's' || *q == 'S')
      q++;
    while (*q == ' ')
      q++;
    if (*q == ':' || *q == '=')
      q++;
    while (*q == ' ')
      q++;
    if (is_dig((unsigned char)*q))
      return num_at(q);
  }
  for (const char *p = t; *p; p++) {
    if (!is_dig((unsigned char)*p))
      continue;
    const char *q = p;
    while (is_dig((unsigned char)*q))
      q++;
    while (*q == ' ')
      q++;
    if (ci_eq(q, "seed"))
      return num_at(p);
  }
  return -1;
}
static int res_n(const char *r) {
  return !strcmp(r, "4K")      ? 2160
         : !strcmp(r, "1440p") ? 1440
         : !strcmp(r, "1080p") ? 1080
         : !strcmp(r, "720p")  ? 720
         : !strcmp(r, "SD")    ? 480
                               : 0;
}
static double by_res(int r, double r2160, double r1440, double r1080, double r720, double r480) {
  return r == 2160 ? r2160 : r == 1440 ? r1440 : r == 1080 ? r1080 : r == 720 ? r720 : r480;
}
/* Number#toFixed(1): half-way cases round up on the exact decimal value, as the web shows sizes */
static void to_fixed1(double v, char *out, size_t cap) {
  if (!isfinite(v) || v < 0) {
    snprintf(out, cap, "0.0");
    return;
  }
  if (v >= 1e15) { /* "%.20f" below would not fit b */
    snprintf(out, cap, "%.1f", v);
    return;
  }
  char b[64];
  snprintf(b, sizeof b, "%.20f", v);
  char *d = strchr(b, '.');
  if (!d) {
    snprintf(out, cap, "%.60s.0", b);
    return;
  }
  int up = d[2] >= '5';
  d[2] = 0;
  if (up) {
    char *p = d + 1;
    for (;;) {
      if (p == d)
        p--;
      if (p < b) {
        memmove(b + 1, b, strlen(b) + 1);
        b[0] = '1';
        break;
      }
      if (*p == '9') {
        *p = '0';
        p--;
        continue;
      }
      (*p)++;
      break;
    }
  }
  snprintf(out, cap, "%s", b);
}

/* another track named beside a DTS / TrueHD one ("DTS-HD MA 5.1 + AC3", "TrueHD Atmos / DD 5.1"): the file has a
   sound this TV plays */
static int other_audio(const char *l) {
  return ddplus_at(l) || strstr(l, "e ac3") || strstr(l, "dolby digital") ||
         has_word(l, "dd") || codec_ch(l, "dd", 1) || has_word(l, "ac3") || has_word(l, "ac-3") ||
         has_word(l, "aac") || codec_ch(l, "aac", 0) || has_word(l, "mp3") || has_word(l, "opus") ||
         has_word(l, "flac");
}
int best_dolby_companion(const char *label, char *out, size_t cap) {
  if (!cap)
    return 0;
  char s[2048];
  best_fold_label(label, s, sizeof s);
  blank(s, "._");
  const char *p = ddplus_at(s);
  int plus = p != NULL;
  if (!p)
    for (const char *q = s; *q; q++)
      if ((q == s || !wch((unsigned char)q[-1])) &&
          ((!strncmp(q, "dd", 2) && (word_at(s, q, 2, 1, 1) || codec_ch(q, "dd", 1))) ||
           (!strncmp(q, "ac3", 3) && word_at(s, q, 3, 1, 1)) || (!strncmp(q, "ac-3", 4) && word_at(s, q, 4, 1, 1)) ||
           !strncmp(q, "dolby digital", 13))) {
        p = q;
        break;
      }
  if (!p) {
    out[0] = 0;
    return 0;
  }
  char track[2048];
  if (plus) {
    if (dolby_track(s, p, 1, track, sizeof track - sizeof " atmos"))
      strcat(track, " atmos");
  } else {
    snprintf(track, sizeof track, "%.*s", (int)strcspn(p, "\n"), p);
    char *next = strstr(track, "truehd");
    if (next)
      *next = 0;
  }
  best_audio_of(track, out, cap);
  const char *codec = plus ? "EAC3" : "AC3";
  if (strncmp(out, codec, strlen(codec)))
    snprintf(out, cap, "%s", codec);
  if (!plus) {
    char *at = strstr(out, " Atmos");
    if (at)
      memmove(at, at + 6, strlen(at + 6) + 1);
  }
  return 1;
}
const char *best_converted_audio(const char *audio) {
  const char *ch = strrchr(audio, ' ');
  return !strncmp(audio, "DTS", 3) && ch && ch[1] >= '1' && ch[1] <= '5' && ch[2] == '.' &&
                 (ch[1] < '5' || ch[3] == '0')
             ? "AC3 2.0"
             : "AC3 5.1";
}

/* ---- the score ------------------------------------------------------------------------------------ */
/* One stream for this TV, as one sum: the picture it gives here (capped at the panel), its source, audio and
   bitrate, minus a little for whatever needs the TV's fallback (Dolby Vision on a panel without it plays its HDR
   / SDR base, HDR is tone-mapped, a DTS / TrueHD track leans on the file's other tracks), plus how surely it
   plays (a debrid file is there, a P2P stream has its seeds). Only what can't play at all is left out: cams, debrid
   files not cached yet, P2P streams without peers. */
/* the languages a stream's text names (its audio, as addons write it: words, short tags, flags), against the user's
   audio and subtitle languages: a stream in the first language first, then the second (Force original language: the
   title's own, then the default); one naming only others (a Russian dub for a French viewer) last, played only when
   nothing else can be; none named, the original: as it was */
static char prefAudio[8], prefSubs[8];
void best_set_langs(const char *audio, const char *subs) {
  snprintf(prefAudio, sizeof prefAudio, "%s", audio ? audio : "");
  snprintf(prefSubs, sizeof prefSubs, "%s", subs ? subs : "");
}
/* the languages of the choice being scored, while best_pick_l / best_lang_tier run; NULL: the old pair above, read
   as the web app reads it (its 18 languages, subtitle words not told apart) */
static const BestLangs *curLangs;
/* the preferences of the choice being scored (ceiling, source types, stream type); NULL: the defaults */
static const BestOrder *curOrd;
static const struct {
  const char *code, *w[9], *flag, *flag2;
  int indian; /* the India flag names Hindi only when no other Indian language is named */
} LANG[] = {
  { "eng", { "english", "eng", NULL }, "\xf0\x9f\x87\xac\xf0\x9f\x87\xa7", "\xf0\x9f\x87\xba\xf0\x9f\x87\xb8", 0 },
  { "fre",
    { "french", "fre", "fra", "vf", "vff", "vfq", "vfi", "truefrench", "francais" },
    "\xf0\x9f\x87\xab\xf0\x9f\x87\xb7",
    NULL, 0 },
  { "spa",
    { "spanish", "spa", "esp", "castellano", "latino", "espanol", NULL },
    "\xf0\x9f\x87\xaa\xf0\x9f\x87\xb8",
    "\xf0\x9f\x87\xb2\xf0\x9f\x87\xbd", 0 },
  { "ger", { "german", "ger", "deu", "deutsch", NULL }, "\xf0\x9f\x87\xa9\xf0\x9f\x87\xaa", NULL, 0 },
  { "ita", { "italian", "ita", "italiano", NULL }, "\xf0\x9f\x87\xae\xf0\x9f\x87\xb9", NULL, 0 },
  { "por",
    { "portuguese", "por", "dublado", "portugues", NULL },
    "\xf0\x9f\x87\xb5\xf0\x9f\x87\xb9",
    "\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7", 0 },
  { "rus", { "russian", "rus", NULL }, "\xf0\x9f\x87\xb7\xf0\x9f\x87\xba", NULL, 0 },
  { "ukr", { "ukrainian", "ukr", NULL }, "\xf0\x9f\x87\xba\xf0\x9f\x87\xa6", NULL, 0 },
  { "pol", { "polish", "pol", "lektor", NULL }, "\xf0\x9f\x87\xb5\xf0\x9f\x87\xb1", NULL, 0 },
  { "tur", { "turkish", "tur", NULL }, "\xf0\x9f\x87\xb9\xf0\x9f\x87\xb7", NULL, 0 },
  { "ara", { "arabic", "ara", NULL }, "\xf0\x9f\x87\xb8\xf0\x9f\x87\xa6", NULL, 0 },
  { "dut", { "dutch", "nld", NULL }, "\xf0\x9f\x87\xb3\xf0\x9f\x87\xb1", NULL, 0 },
  { "hin", { "hindi", "hin", NULL }, "\xf0\x9f\x87\xae\xf0\x9f\x87\xb3", NULL, 1 },
  { "jpn", { "japanese", "jpn", NULL }, "\xf0\x9f\x87\xaf\xf0\x9f\x87\xb5", NULL, 0 },
  { "kor", { "korean", "kor", NULL }, "\xf0\x9f\x87\xb0\xf0\x9f\x87\xb7", NULL, 0 },
  { "chi", { "chinese", "chi", "mandarin", NULL }, "\xf0\x9f\x87\xa8\xf0\x9f\x87\xb3", NULL, 0 },
  { "swe", { "swedish", "swe", NULL }, "\xf0\x9f\x87\xb8\xf0\x9f\x87\xaa", NULL, 0 },
  { "heb", { "hebrew", "heb", NULL }, "\xf0\x9f\x87\xae\xf0\x9f\x87\xb1", NULL, 0 },
  /* the rest by their full names only: their short tags (tam, tel, mal, kan...) are ordinary words and names */
  { "tam", { "tamil", NULL }, NULL, NULL, 1 },
  { "tel", { "telugu", NULL }, NULL, NULL, 1 },
  { "mal", { "malayalam", NULL }, NULL, NULL, 1 },
  { "kan", { "kannada", NULL }, NULL, NULL, 1 },
  { "ben", { "bengali", "bangla", NULL }, NULL, NULL, 1 },
  { "mar", { "marathi", NULL }, NULL, NULL, 1 },
  { "pan", { "punjabi", NULL }, NULL, NULL, 1 },
  { "tha", { "thai", NULL }, "\xf0\x9f\x87\xb9\xf0\x9f\x87\xad", NULL, 0 },
  { "ind", { "indonesian", NULL }, "\xf0\x9f\x87\xae\xf0\x9f\x87\xa9", NULL, 0 },
  { "vie", { "vietnamese", NULL }, "\xf0\x9f\x87\xbb\xf0\x9f\x87\xb3", NULL, 0 },
  { "dan", { "danish", NULL }, "\xf0\x9f\x87\xa9\xf0\x9f\x87\xb0", NULL, 0 },
  { "nor", { "norwegian", NULL }, "\xf0\x9f\x87\xb3\xf0\x9f\x87\xb4", NULL, 0 },
  { "fin", { "finnish", NULL }, "\xf0\x9f\x87\xab\xf0\x9f\x87\xae", NULL, 0 },
  { "gre", { "greek", NULL }, "\xf0\x9f\x87\xac\xf0\x9f\x87\xb7", NULL, 0 },
  { "cze", { "czech", NULL }, "\xf0\x9f\x87\xa8\xf0\x9f\x87\xbf", NULL, 0 },
  { "hun", { "hungarian", NULL }, "\xf0\x9f\x87\xad\xf0\x9f\x87\xba", NULL, 0 },
  { "rum", { "romanian", NULL }, "\xf0\x9f\x87\xb7\xf0\x9f\x87\xb4", NULL, 0 }
};
#define NLANG (int)(sizeof LANG / sizeof LANG[0])
#define NLANG_WEB 18 /* the web app's own languages: the old pair reads only these, as it does */
_Static_assert(sizeof LANG / sizeof LANG[0] <= 64, "the language mask is 64 bits");
typedef uint64_t LangMask;
#define LBIT(i) (UINT64_C(1) << (i))
/* "tamil subs", "subs tamil", "hindi esub": the word names the subtitles, not the sound */
static int subs_word(const char *p, size_t n) {
  static const char *const W[] = { "sub", "subs", "subbed", "subtitle", "subtitles", "esub", "esubs", "sdh", NULL };
  for (int k = 0; W[k]; k++)
    if (strlen(W[k]) == n && !strncmp(p, W[k], n))
      return 1;
  return 0;
}
static int audio_word(const char *l, const char *w) {
  size_t n = strlen(w);
  for (const char *p = l; (p = strstr(p, w)); p++) {
    if (!word_at(l, p, n, 1, 1))
      continue;
    const char *q = p + n;
    while (*q == ' ')
      q++;
    size_t m = 0;
    while (wch((unsigned char)q[m]))
      m++;
    if (m && subs_word(q, m))
      continue; /* the next word says subtitles */
    const char *e = p;
    while (e > l && e[-1] == ' ')
      e--;
    const char *b = e;
    while (b > l && wch((unsigned char)b[-1]))
      b--;
    if (e > b && subs_word(b, (size_t)(e - b)))
      continue; /* so does the one before */
    return 1;
  }
  return 0;
}
static int lang_index(const char *code);
/* two-letter codes as addons list a stream's languages ("✓ KO · SUB (EN)", "🗣 HI | TA | TE"): only in capitals, only
   inside such a list (after a ✓ / 🗣 / 🔊 mark, or beside another code), never after "SUB": "IT" or "HI" in a name is
   no language */
static const char *const ISO2[][2] = {
  { "eng", "EN" }, { "fre", "FR" }, { "spa", "ES" }, { "ger", "DE" }, { "ita", "IT" }, { "por", "PT" }, { "rus", "RU" },
  { "ukr", "UK" }, { "pol", "PL" }, { "tur", "TR" }, { "ara", "AR" }, { "dut", "NL" }, { "hin", "HI" }, { "jpn", "JA" },
  { "kor", "KO" }, { "chi", "ZH" }, { "swe", "SV" }, { "heb", "HE" }, { "tam", "TA" }, { "tel", "TE" }, { "mal", "ML" },
  { "kan", "KN" }, { "ben", "BN" }, { "mar", "MR" }, { "pan", "PA" }, { "tha", "TH" }, { "ind", "ID" }, { "vie", "VI" },
  { "dan", "DA" }, { "nor", "NO" }, { "fin", "FI" }, { "gre", "EL" }, { "cze", "CS" }, { "hun", "HU" }, { "rum", "RO" }
};
static int iso2_at(const char *s, const char *p) { /* index into ISO2 of a lone two-capital token at p, else -1 */
  if (!(p[0] >= 'A' && p[0] <= 'Z' && p[1] >= 'A' && p[1] <= 'Z') || (p > s && wch((unsigned char)p[-1])) ||
      wch((unsigned char)p[2]))
    return -1;
  for (int i = 0; i < (int)(sizeof ISO2 / sizeof ISO2[0]); i++)
    if (p[0] == ISO2[i][1][0] && p[1] == ISO2[i][1][1])
      return i;
  return -1;
}
/* the separator ending just before q (spaces skipped): its start, or NULL */
static const char *sep_before(const char *s, const char *q) {
  while (q > s && q[-1] == ' ')
    q--;
  if (q > s && strchr("|/+,", q[-1]))
    return q - 1;
  if (q - s >= 2 && (unsigned char)q[-2] == 0xc2 && (unsigned char)q[-1] == 0xb7)
    return q - 2; /* · */
  return NULL;
}
static int mark_before(const char *s, const char *q) {
  while (q > s && q[-1] == ' ')
    q--;
  static const char *const M[] = { "\xe2\x9c\x93", "\xe2\x9c\x94", "\xf0\x9f\x97\xa3", "\xf0\x9f\x94\x8a",
                                   "\xf0\x9f\x8e\xa7", "\xe2\x99\xaa", "\xe2\x99\xac", "\xf0\x9f\x8c\x90", NULL };
  for (int k = 0; M[k]; k++) {
    size_t n = strlen(M[k]);
    if ((size_t)(q - s) >= n && !memcmp(q - n, M[k], n))
      return 1;
  }
  return (size_t)(q - s) >= 6 && !strncasecmp(q - 6, "audio:", 6);
}
static LangMask codes_named(const char *raw) {
  LangMask m = 0;
  for (const char *p = raw; *p; p++) {
    int c = iso2_at(raw, p);
    if (c < 0)
      continue;
    /* back over the list it is in: other codes and separators, to what opens it */
    const char *q = p;
    int inList = 0, subs = 0;
    for (;;) {
      if (mark_before(raw, q)) {
        inList = 1;
        break;
      }
      const char *sp = sep_before(raw, q);
      const char *w = sp ? sp : q;
      while (w > raw && w[-1] == ' ')
        w--;
      const char *b = w;
      while (b > raw && wch((unsigned char)b[-1]))
        b--;
      if (w - b >= 3 && (!strncasecmp(b, "sub", 3)))
        subs = 1; /* "SUB EN · FR", "Subs: EN" */
      if (subs || !sp || w - b != 2 || iso2_at(raw, b) < 0)
        break;
      inList = 1; /* beside another code */
      q = b;
    }
    const char *a = p + 2;
    while (*a == ' ')
      a++;
    if (!inList && !subs && ((*a && strchr("|/+,", *a)) || ((unsigned char)a[0] == 0xc2 && (unsigned char)a[1] == 0xb7))) {
      const char *n = a + ((unsigned char)*a == 0xc2 ? 2 : 1);
      while (*n == ' ')
        n++;
      if (iso2_at(raw, n) >= 0)
        inList = 1; /* a code follows */
    }
    if (!strncasecmp(p + 2, " sub", 4))
      subs = 1; /* "EN SUB" */
    if (inList && !subs) {
      int i = lang_index(ISO2[c][0]);
      if (i >= 0)
        m |= LBIT(i);
    }
    p++;
  }
  return m;
}
static LangMask langs_named(const char *raw, const char *l) {
  int strict = curLangs != NULL, nl = strict ? NLANG : NLANG_WEB, otherIndian = 0;
  LangMask m = strict ? codes_named(raw) : 0; /* (the web app reads no codes) */
  for (int i = 0; i < nl; i++) {
    int f = (m & LBIT(i)) != 0;
    for (int k = 0; k < 9 && LANG[i].w[k] && !f; k++)
      if (strict ? audio_word(l, LANG[i].w[k]) : has_word(l, LANG[i].w[k]))
        f = 1;
    if (f) {
      m |= LBIT(i);
      if (LANG[i].indian && strcmp(LANG[i].code, "hin"))
        otherIndian = 1;
    }
  }
  for (int i = 0; i < nl; i++)
    if (!(m & LBIT(i)) && ((LANG[i].flag && strstr(raw, LANG[i].flag)) || (LANG[i].flag2 && strstr(raw, LANG[i].flag2))) &&
        !(strict && LANG[i].indian && otherIndian))
      m |= LBIT(i); /* a flag (India's: Hindi, unless another Indian language is named) */
  return m;
}
static int lang_index(const char *code) {
  if (code && !strcmp(code, "pob"))
    code = "por";
  for (int i = 0; i < NLANG; i++)
    if (code && !strcmp(LANG[i].code, code))
      return i;
  return -1;
}
int best_lang_known(const char *code) {
  return lang_index(code) >= 0;
}
static int is_multi(const char *l) { /* a MULTI / dual-audio release, whose tracks the text rarely lists */
  return has_word(l, "multi") || has_word(l, "dual") || strstr(l, "multi audio") != NULL;
}
/* with curLangs: 0 names the first language, 1 the second, 2 none named / English / multi, 3 only others; -1 none
   wanted (Auto audio track off) */
static int tier_of(const char *raw, const char *l, LangMask *mOut) {
  int ip = lang_index(curLangs->pri), ifb = lang_index(curLangs->fb), ie = lang_index("eng");
  LangMask m = langs_named(raw, l);
  int multi = is_multi(l);
  if (mOut)
    *mOut = m;
  if (ip < 0)
    return -1;
  if (m & LBIT(ip))
    return 0;
  if (ifb >= 0 && (m & LBIT(ifb)))
    return 1;
  if (!m || (m & LBIT(ie)) || multi)
    return 2;
  return 3;
}
static int lang_score(const char *raw, const char *l) {
  int ia, is, sc = 0;
  LangMask m;
  if (curLangs) {
    int t = tier_of(raw, l, &m);
    ia = lang_index(curLangs->pri);
    is = lang_index(curLangs->subs);
    if (t == 0)
      sc += 60;
    else if (t == 1)
      sc += 30;
    else if (t == 3)
      sc -= 160;
    else if (t == 2 && m && !(m & LBIT(lang_index("eng"))))
      sc -= 20; /* multi, naming only others */
  } else {
    int ie = lang_index("eng");
    ia = lang_index(prefAudio);
    is = lang_index(prefSubs);
    if (ia < 0)
      ia = ie; /* (no audio language set: English) */
    m = langs_named(raw, l);
    int multi = is_multi(l);
    if (ia >= 0 && m) {
      if (m & LBIT(ia))
        sc += 60;
      else if (ie >= 0 && (m & LBIT(ie)))
        sc += 0;
      else if (multi)
        sc -= 20;
      else
        sc -= 160;
    } /* the user's audio named: first; else English (as one with none named, the original); only others named: last */
  }
  if (is >= 0 && is != ia) {
    const char *sw[] = { "vost", "vostfr", "subbed", "subs", "sub", NULL };
    int subWord = 0;
    for (int k = 0; sw[k]; k++)
      if (has_word(l, sw[k]))
        subWord = 1;
    if (subWord && (m & LBIT(is)))
      sc += 12;
  }
  return sc;
}
/* the source a stream's text names: REMUX 4, BluRay 3, WEB 2, HDTV 1, none 0 (l: lowered, blanked text) */
static int quality_rank(const char *l) {
  return strstr(l, "remux")                                                                           ? 4
         : (strstr(l, "bluray") || strstr(l, "blu ray") || strstr(l, "bdrip") || strstr(l, "brrip")) ? 3
         : (strstr(l, "webdl") || strstr(l, "web dl") || strstr(l, "webrip") || has_word(l, "web"))  ? 2
         : strstr(l, "hdtv")                                                                         ? 1
                                                                                                     : 0;
}
/* the highest resolution played: the panel's own, or the user's ceiling when lower */
static int ceiling_of(const TvCaps *c, const BestOrder *o) {
  int panel = c->maxRes ? c->maxRes : 1080;
  return o && o->res > 0 && o->res < panel ? o->res : panel;
}
static int is_p2p(const Stream *s) {
  return sb_playback_p2p(s);
}
static unsigned qmask_of(const BestOrder *o) {
  unsigned m = o ? o->qmask & 15u : 0;
  return m ? m : 15u;
}
/* 1 when the stream's source is a ticked type, or none is named */
static int qok_of(const BestRate *r, unsigned m) {
  return r->rank < 1 || r->rank > 4 || ((m >> (4 - r->rank)) & 1u);
}
const char *best_source_of(const char *label) {
  char t[2048];
  best_fold_label(label ? label : "", t, sizeof t);
  blank(t, "._-[]()");
  static const char *const N[] = { "", "HDTV", "WEB", "Blu-ray", "REMUX" };
  return N[quality_rank(t)];
}
const BestEdition best_editions[EDITION_COUNT] = {
  { EDITION_IMAX, "imax", "IMAX" },
  { EDITION_ENCORE, "encore", "Encore" },
  { EDITION_EXTENDED, "extended", "Extended" },
  { EDITION_DIRECTOR, "director", "Director’s cut" },
  { EDITION_UNRATED, "unrated", "Unrated" },
  { EDITION_REMASTERED, "remastered", "Remastered" },
  { EDITION_FINAL, "final", "Final cut" },
  { EDITION_ULTIMATE, "ultimate", "Ultimate edition" },
  { EDITION_SPECIAL, "special", "Special edition" },
  { EDITION_THEATRICAL, "theatrical", "Theatrical cut" },
  { EDITION_UNCUT, "uncut", "Uncut" },
  { EDITION_RESTORED, "restored", "Restored" },
  { EDITION_OPEN_MATTE, "openmatte", "Open matte" },
  { EDITION_COLLECTOR, "collector", "Collector’s edition" },
  { EDITION_ANNIVERSARY, "anniversary", "Anniversary edition" },
};
int best_edition_preference(const char *id) {
  /* Legacy "auto" and "encore" both mean no preference now. Encore is
     still a searchable file label, never a ranking rule. */
  for (int i = 0; i < EDITION_COUNT; i++)
    if (best_editions[i].bit != EDITION_ENCORE && !strcmp(id, best_editions[i].id))
      return (int)best_editions[i].bit;
  return 0;
}
unsigned best_edition_mask(const BestOrder *o) {
  return o && o->picture && o->edition > 0 ? (unsigned)o->edition & ~EDITION_ENCORE : 0;
}

static int edition_token(const char *p, const char *token) {
  size_t n = strlen(token);
  return !strncmp(p, token, n) && (!p[n] || p[n] == ' ');
}
/* Parse each field on its own. Keep the title before a release year out of the tag search,
   but accept explicit {edition-...} tags and technical labels even when they precede a year. */
static unsigned edition_field(const char *field) {
  if (!*field)
    return 0;
  char text[sizeof((Stream *)0)->title];
  best_fold_label(field, text, sizeof text);
  char *w = text;
  for (const char *p = text; *p; p++) {
    if (*p == '\'')
      continue;
    if (!strncmp(p, "’", 3)) {
      p += 2;
      continue;
    }
    if (isalnum((unsigned char)*p))
      *w++ = *p;
    else if (w > text && w[-1] != ' ')
      *w++ = ' ';
  }
  *w = 0;
  unsigned tags = 0;
  int technical = 0;
  const char *prev = "";
  for (char *word = text; *word;) {
    char *next = strchr(word, ' ');
    if (next)
      *next++ = 0;
    else
      next = word + strlen(word);
    if (!technical && strlen(word) == 4 && (!strncmp(word, "19", 2) || !strncmp(word, "20", 2)) &&
        isdigit((unsigned char)word[2]) && isdigit((unsigned char)word[3])) {
      tags = 0;
      technical = 1;
    }
    if (!strcmp(word, "edition") || !strcmp(word, "4k") || !strcmp(word, "2160p") ||
        !strcmp(word, "1080p") || !strcmp(word, "720p"))
      technical = 1;
    int edition = edition_token(next, "edition"), cut = edition_token(next, "cut");
    if (strcmp(prev, "non") && strcmp(prev, "no") && strcmp(prev, "not")) {
      if (!strcmp(word, "imax") || !strcmp(word, "imaxenhanced"))
        tags |= EDITION_IMAX;
      else if (!strcmp(word, "encore"))
        tags |= EDITION_ENCORE;
      else if (!strcmp(word, "extended") || !strcmp(word, "extendedcut"))
        tags |= EDITION_EXTENDED;
      else if (((!strcmp(word, "directors") || !strcmp(word, "director")) && cut) || !strcmp(word, "directorscut"))
        tags |= EDITION_DIRECTOR;
      else if (!strcmp(word, "unrated"))
        tags |= EDITION_UNRATED;
      else if (!strcmp(word, "remastered") || !strcmp(word, "remaster"))
        tags |= EDITION_REMASTERED;
      else if ((!strcmp(word, "final") && cut) || !strcmp(word, "finalcut"))
        tags |= EDITION_FINAL;
      else if (!strcmp(word, "ultimate") && (edition || cut))
        tags |= EDITION_ULTIMATE;
      else if (!strcmp(word, "special") && edition)
        tags |= EDITION_SPECIAL;
      else if (!strcmp(word, "theatrical"))
        tags |= EDITION_THEATRICAL;
      else if (!strcmp(word, "uncut") && (word != text || !isalpha((unsigned char)*next) || edition || cut))
        tags |= EDITION_UNCUT;
      else if (!strcmp(word, "restored") || !strcmp(word, "restoration"))
        tags |= EDITION_RESTORED;
      else if (!strcmp(word, "openmatte") || (!strcmp(word, "open") && edition_token(next, "matte")))
        tags |= EDITION_OPEN_MATTE;
      else if ((!strcmp(word, "collectors") || !strcmp(word, "collector")) && edition)
        tags |= EDITION_COLLECTOR;
      else if (!strcmp(word, "anniversary") && edition)
        tags |= EDITION_ANNIVERSARY;
    }
    prev = word;
    word = next;
  }
  return tags;
}
unsigned best_edition(const Stream *s) {
  const char *file = s->filename;
  for (const char *p = file; *p; p++)
    if (*p == '/' || *p == '\\')
      file = p + 1;
  return edition_field(file) | edition_field(s->title) | edition_field(s->labelTitle) |
         edition_field(s->name) | edition_field(s->editionLabel);
}

double best_size_mb(const Stream *s) {
  if (isfinite(s->size) && s->size > 0 && s->size < 1e14)
    return s->size / 1e6;
  char label[2048];
  best_stream_info(s, label, sizeof label);
  double mb = size_mb(label);
  return isfinite(mb) && mb > 0 && mb <= 1e8 ? mb : 0;
}

static int rate(const Stream *s, const TvCaps *c, double mbps, double dur, BestRate *o,
                const FmtFactsInput *setup) {
  char t[2048], l[2048];
  best_stream_info(s, t, sizeof t);
  best_fold_label(t, l, sizeof l);
  blank(l, "._-[]()");
  int p2p = s->p2p;
  static const char *CAM[] = { "cam", "camrip",   "hdcam", "ts",       "hdts",  "telesync",
                               "tc",  "telecine", "scr",   "screener", "dvdscr" };
  for (size_t i = 0; i < sizeof CAM / sizeof CAM[0]; i++)
    if (has_word(l, CAM[i]))
      return 0;
  StreamCache cache = best_stream_cache(s, NULL, 0);
  if (cache == STREAM_CACHE_PENDING)
    return 0;
  int sd = p2p ? seeds_of(t) : -1;
  if (p2p && sd >= 0 && sd < 8)
    return 0; /* a P2P stream needs a healthy swarm: a thin one stalls */
  StreamFormat fmt;
  best_stream_format(s, &fmt);
  FmtSource route = { 0 };
  if (setup) {
    route = fmtfacts_resolve_source(s, &fmt, setup);
    if (route.unplayable)
      return 0;
  }
  const char *rl = fmt.res;
  int r = res_n(rl), rr = r ? r : 720;
  const char *hd = fmt.hdr, *au = fmt.audio;
  char a0[32];
  snprintf(a0, sizeof a0, "%s", au);
  {
    char *sp = strchr(a0, ' ');
    if (sp)
      *sp = 0;
  }
  if (r > ceiling_of(c, curOrd))
    return 0; /* above the panel's resolution (or the ceiling the user set): left out */
  double sc = by_res(rr, 400, 340, 300, 200, 80);
  if (!r)
    sc -= 40;
  int qrank = !strcmp(fmt.source, "REMUX") ? 4 : !strcmp(fmt.source, "Blu-ray") ? 3 :
              !strcmp(fmt.source, "WEB") ? 2 : !strcmp(fmt.source, "HDTV");
  static const int QSC[] = { 0, 4, 20, 24, 30 };
  sc += QSC[qrank];
  if (hd[0] && strcmp(hd, "SDR"))
    sc += c->hdr ? 12 : -10;
  int dv = !strncmp(hd, "DV", 2), hdrBase = fmt.hdrBase;
  int codec = sound_codec(au), atm = strstr(au, "Atmos") != NULL;
  int dm = setup ? setup->dtsMode : best_dts_mode();
  int thd = codec == SOUND_TRUEHD, truehdPass = sound_codec_passes(codec, c->pass);
  int profile7Hdr = dv && thd && truehdPass && fmt.dv7Hint;
  int fallbackHdr = profile7Hdr || (dv && setup && !route.dv && c->hdr && (hdrBase || fmt.dvProfile == 7));
  if (fallbackHdr) {
    dv = 0;
    hdrBase = 1;
  }
  int weak = dv && !c->dv && !hdrBase;
  int hdr10First =
      c->dv && c->hdr && best_dv_prefer(); /* (the setting: HDR10 streams stand where Dolby Vision ones did;
                                              only on a display that reports HDR10 too: else DV stays first) */
  weak |= fallbackHdr && c->dv && !hdr10First;
  if (dv)
    sc += c->dv ? (hdr10First ? 0 : 92) : (hdrBase ? -5 : -30); /* the TV's own Dolby Vision first; without it the HDR
                                                                   base plays */
  else if (hdr10First && hdrBase)
    sc += 92;
  int dts = dm != 2 && (codec == SOUND_DTS || codec == SOUND_DTSHD);
  int cdts = dm != 1 && (c->dts || sound_codec_passes(codec, c->pass));
  int truehd = c->truehd || (c->pass & SOUND_PASS_TRUEHD);
  int dd = !dts && !thd &&
           ((!strcmp(a0, "EAC3") && c->noeac3) ||
            (!strcmp(a0, "AC3") && c->noac3)); /* Dolby Digital (Plus) on a device without it (some Android ones) */
  int alternate = (thd && !truehd) || (dts && !cdts);
  int companion = alternate && fmt.companion[0];
  int nativePlus = companion && sound_codec(fmt.companion) == SOUND_EAC3 && !c->noeac3;
  int mute =
      ((dts && !cdts && dm != 1) || (thd && !truehd) || dd) &&
      !fmt.otherAudio; /* nothing else named: the sound is the one this TV can't decode (DTS set to Convert: it will be) */
  if ((dts && cdts) || (thd && truehd))
    sc += 16; /* the TV decodes the special track: the best sound it can give */
  else if (nativePlus)
    sc += 12;
  else if (dts || thd || dd) {
    sc -= 45; /* the file's other tracks have to stand in */
    weak = 1;
  } else if (!strcmp(a0, "EAC3"))
    sc += 14;
  else if (!strcmp(a0, "AC3"))
    sc += 12;
  else if (!strcmp(a0, "AAC"))
    sc += 8;
  else if (!strcmp(a0, "Opus") || !strcmp(a0, "FLAC"))
    sc -= 15;
  /* Reward Atmos on the track this route can use, including an original DD+
     companion. A TrueHD label alone earns nothing on a conversion path. */
  char fallback[32] = "";
  if (companion || (thd && !truehd && atm && !fmt.otherAudio))
    snprintf(fallback, sizeof fallback, "%s", companion ? fmt.companion : best_converted_audio(au));
  int atmos = setup ? route.atmos : companion ? strstr(fallback, "Atmos") != NULL : atm;
  if (atmos && !c->noeac3 && (companion || codec == SOUND_EAC3))
    sc += 34;
  else if (atmos && thd && truehdPass)
    sc += 52;
  else if (atm && thd && !truehdPass && !companion)
    sc -= 18;
  if (!strcmp(fmt.codec, "AV1") && !c->av1) {
    sc -= 200; /* nothing to fall back to: the picture won't decode */
    weak = 1;
  }
  sc += lang_score(t, l); /* the user's languages (settings) */
  double mb = isfinite(s->size) && s->size > 0 && s->size < 1e14 ? s->size / 1e6 : size_mb(t);
  if (!isfinite(mb) || mb < 0 || mb > 1e8)
    mb = 0; /* a size no file has (a label's "99999999999 GB" too): none */
  double need = mb > 0 ? mb * 8 / (dur * 60) : by_res(rr, 22, 12, 8, 4, 2);
  if (mb > 0) {
    /* File bitrate includes audio and extras. Give it diminishing weight, with
       the same 8 points at the reference rate and no flat cutoff for remuxes. */
    double reference = by_res(rr, 20, 10, 6, 3, 1.5);
    sc += 24 * need / (2 * reference + need);
  }
  double line = mbps ? mbps : (p2p ? 40 : 100),
         cap = p2p ? fmin(line, sd > 0 ? 2 + sd * 1.5 : 4) : line; /* a swarm gives roughly 1.5 Mbps a seed */
  sc +=
      p2p ? (sd < 0 ? -80 : fmin(45, 7 * log(sd + 1) / M_LN2) - 35) : 40; /* seeds unknown: its health can't be told */
  if (cache == STREAM_CACHE_READY)
    sc += 12;
  if (!o)
    return 1;
  o->s = s;
  o->sc = sc;
  o->need = need;
  o->cap = cap;
  o->mute = mute;
  o->res = r;
  o->weak = weak;
  o->sized = mb > 0;
  o->tier = curLangs ? tier_of(t, l, NULL) : -1;
  o->rank = qrank;
  o->edition = best_edition(s);
  o->place = 0;
  o->cache = cache;
  o->group[0] = 0;
  o->groupPref = 0;
  o->groupOutput = (unsigned)(dv | (atmos << 1) | (route.losesAtmos << 2) | (fallbackHdr << 3));
  if (curOrd && curOrd->groups.n && best_release_group(s, o->group))
    o->groupPref = best_group_pref(&curOrd->groups, o->group);
  /* the summary: "4K  ·  DV HDR10  ·  EAC3 Atmos 5.1  ·  29.3 GB  ·  484 seeds" */
  char parts[5][48];
  int np = 0;
  if (*rl)
    snprintf(parts[np++], 48, "%s", rl);
  if (fallbackHdr)
    snprintf(parts[np++], 48, "HDR10");
  else if (hd[0]) {
    char h2[32];
    size_t k = 0;
    for (const char *p = hd; *p && k + 1 < sizeof h2;) {
      if (!strncmp(p, " \xc2\xb7 ", 4)) {
        h2[k++] = ' ';
        p += 4;
      } else
        h2[k++] = *p++;
    }
    h2[k] = 0;
    snprintf(parts[np++], 48, "%s", h2);
  }
  if (setup && !atmos) {
    char *at = strstr(fallback, " Atmos");
    if (at)
      memmove(at, at + 6, strlen(at + 6) + 1);
    at = strstr(fmt.audio, " Atmos");
    if (at)
      memmove(at, at + 6, strlen(at + 6) + 1);
    else if (!strncmp(fmt.audio, "Atmos", 5))
      fmt.audio[0] = 0;
  }
  if (fallback[0]) {
    int ac3 = !strncmp(fallback, "AC3", 3);
    snprintf(parts[np++], 48, "%s%s", ac3 ? "DD" : "DD+", fallback + (ac3 ? 3 : 4));
  } else if (au[0])
    snprintf(parts[np++], 48, "%s", au);
  if (mb) {
    if (mb >= 1000) {
      char f[64];
      to_fixed1(mb / 1000, f, sizeof f);
      snprintf(parts[np++], 48, "%.40s GB", f);
    } else
      snprintf(parts[np++], 48, "%.0f MB", floor(mb + 0.5));
  }
  if (p2p) {
    if (sd >= 0) {
      char n[16];
      snprintf(n, sizeof n, "%d", sd);
      snprintf(parts[np++], 48, "%s", T1("{n} seeds", "n", n));
    }
  } else
    snprintf(parts[np++], 48, "%s", T("Direct"));
  size_t k = 0;
  o->sum[0] = 0;
  for (int i = 0; i < np; i++)
    k += snprintf(o->sum + k, k < sizeof o->sum ? sizeof o->sum - k : 0, "%s%s", i ? "  \xc2\xb7  " : "", parts[i]);
  return 1;
}
static const TvCaps FALLBACK = { .maxRes = 1080 };
/* c NULL: the kept caps, else a 1080p panel (a caller asking only for the summary line); mbps < 0: the measured speed
 */
int best_rate(const Stream *s, const TvCaps *c, double mbps, double durMin, BestRate *out) {
  if (!c)
    c = best_caps();
  if (!c)
    c = &FALLBACK;
  if (mbps < 0)
    mbps = best_net_mbps();
  const BestOrder *was = curOrd;
  BestOrder prefs;
  if (!curOrd) { /* the setting as it is now (the ceiling) */
    best_order_load(&prefs);
    curOrd = &prefs;
  }
  int ok = rate(s, c, mbps, durMin > 0 ? durMin : 100, out, NULL);
  curOrd = was;
  return ok;
}
/* "The line carries it": a debrid / http file of a known size needs the line to give 2.5 times its average bitrate
   (its size over the running time). Its peaks run well above the average (a Blu-ray remux's reach twice it), and the
   speed was measured on three connections to a nearby server, where the player pulls one from the debrid host, often
   far away: on 80-100 Mbps a 50-60 GB film buffered with the 1.3 used before. A P2P stream keeps 1.3: a swarm's cap
   is already a guess from its seeds (see rate), and a p2p:// address an addon gave as its url (no P2P flag: rate caps
   it by the line, as a direct stream) is played by the swarm all the same. So does a stream whose size is not named
   (its need is a guess from the resolution). An estimate, not a promise: the line is the one measured when the setting
   was switched on (before any test, 100 Mbps; 40 for a flagged swarm) */
#define FIT_DIRECT 2.5
#define FIT_GUESS 1.3
int best_rate_fits(const BestRate *r) {
  return r->need * (is_p2p(r->s) || !r->sized ? FIT_GUESS : FIT_DIRECT) <= r->cap;
}
/* Picture mode: a stream the line should carry (best_rate_fits) first; then the preferences (pref_cmp: an unticked
   source type last, a P2P stream first when P2P is preferred), the highest resolution (never above the panel's or the
   ceiling set), sound that plays here, and the score. When neither fits, the same preferences, resolution and sound,
   then the lighter one (the lower average bitrate), then the score. Ties keep the addon order. */
/* the preferences' place in the ranking, right after "fits the line": a source type the user unticked loses (1 the
   candidate wins, -1 loses, 0 level); with p2p set (and p2pFirst) a P2P stream beats a direct one. Defaults: 0 */
static int pref_cmp(const BestRate *a, const BestRate *b, const BestOrder *ord, int p2pFirst) {
  unsigned m = qmask_of(ord);
  if (m != 15u) {
    int qa = qok_of(a, m), qb = qok_of(b, m);
    if (qa != qb)
      return qa > qb ? 1 : -1;
  }
  if (p2pFirst && ord && ord->stype == 2 && !!is_p2p(a->s) != !!is_p2p(b->s))
    return is_p2p(a->s) ? 1 : -1;
  return 0;
}
/* At equal resolution, outweigh the normal Dolby, sound and bitrate bonuses only on
   a compatible, direct file in the requested language. Keep custom ranking unchanged. */
static int edition_bonus(const BestRate *r, const BestOrder *ord) {
  if (r->weak || r->mute || is_p2p(r->s) || !(r->edition & best_edition_mask(ord)))
    return 0;
  /* Keep the explicit HDR10 bonus ahead of editions, but still break ties
     between two HDR10 releases in favour of the requested cut. */
  if (r->tier <= 0)
    return best_dv_prefer() ? 28 : 180;
  return r->tier == 2 ? 28 : 0;
}
/* Run only after the existing ranking criteria tie. Equal scores can describe
   different codecs, language tiers or outputs, so compare those too. */
static int group_wins(const BestRate *a, const BestRate *b) {
  if (a->groupPref <= b->groupPref || a->weak || b->weak || a->mute || b->mute ||
      !best_rate_fits(a) || !best_rate_fits(b) || a->res != b->res || a->edition != b->edition ||
      a->tier != b->tier || a->rank != b->rank || a->cache != b->cache || a->sized != b->sized ||
      a->need != b->need || is_p2p(a->s) != is_p2p(b->s) || a->groupOutput != b->groupOutput ||
      strcmp(a->sum, b->sum))
    return 0;
  StreamFormat af, bf;
  best_stream_format(a->s, &af);
  best_stream_format(b->s, &bf);
  return af.dvProfile == bf.dvProfile && af.dvLevel == bf.dvLevel && af.dvCompat == bf.dvCompat &&
         af.dv7Hint == bf.dv7Hint && af.hdrBase == bf.hdrBase && af.hi10 == bf.hi10 && af.fileAtmos == bf.fileAtmos &&
         !strcmp(af.codec, bf.codec) && !strcmp(af.hdr, bf.hdr) && !strcmp(af.audio, bf.audio) &&
         !strcmp(af.companion, bf.companion);
}
static void group_summary(BestRate *r, const BestOrder *order) {
  if (!order || !r->groupPref)
    return;
  size_t used = strlen(r->sum);
  snprintf(r->sum + used, sizeof r->sum - used, "%s%s", used ? "  ·  " : "",
           best_group_reason(&order->groups, r->group));
}
static int better_rate(const BestRate *candidate, const BestRate *best, const BestOrder *ord) {
  if (!best->s)
    return 1;
  int fits = best_rate_fits(candidate);
  int bestFits = best_rate_fits(best);
  if (fits != bestFits)
    return fits;
  int pd = pref_cmp(candidate, best, ord, 1);
  if (pd)
    return pd > 0;
  if (candidate->res != best->res)
    return candidate->res > best->res;
  if (candidate->mute != best->mute)
    return candidate->mute < best->mute;
  if (!fits && candidate->need != best->need)
    return candidate->need < best->need;
  /* A late reply must give the same winner as a single combined list, including when
     one provider supplies no dates. A newer upload wins a tie between comparable files. */
  double a = candidate->sc, b = best->sc;
  if (fits) {
    a += edition_bonus(candidate, ord);
    b += edition_bonus(best, ord);
  }
  if (a != b)
    return a > b;
  if (candidate->s->uploadDay != best->s->uploadDay)
    return candidate->s->uploadDay > best->s->uploadDay;
  return group_wins(candidate, best);
}
/* ---- the ranking order ---- */
static const char *const CRIT[BEST_C_N] = { "lang", "res", "quality", "size", "direct", "addon" };
static const int CRIT_DEFAULT[BEST_C_N] = { BEST_C_RES,    BEST_C_LANG,   BEST_C_QUALITY,
                                            BEST_C_SIZE,   BEST_C_DIRECT, BEST_C_ADDON };
int best_crit_count(void) {
  return BEST_C_N;
}
const char *best_crit_id(int c) {
  return c >= 0 && c < BEST_C_N ? CRIT[c] : "";
}
void best_order_format(const BestOrder *o, char *out, size_t cap) {
  size_t n = 0;
  if (!out || !cap)
    return;
  out[0] = 0;
  for (int i = 0; o && i < o->n; i++) {
    int w = snprintf(out + n, cap - n, "%s%s", i ? "," : "", best_crit_id(o->c[i]));
    if (w < 0 || (size_t)w >= cap - n)
      break;
    n += (size_t)w;
  }
}
void best_order_parse(const char *list, BestOrder *o) {
  int seen[BEST_C_N] = { 0 };
  memset(o, 0, sizeof *o);
  for (const char *p = list ? list : ""; *p;) {
    while (*p == ',' || *p == ' ')
      p++;
    const char *e = p;
    while (*e && *e != ',')
      e++;
    size_t len = (size_t)(e - p);
    while (len && p[len - 1] == ' ')
      len--;
    for (int i = 0; i < BEST_C_N; i++)
      if (strlen(CRIT[i]) == len && !strncasecmp(p, CRIT[i], len) && !seen[i]) {
        seen[i] = 1;
        o->c[o->n++] = i;
        break;
      }
    p = *e ? e + 1 : e;
  }
  for (int i = 0; i < BEST_C_N; i++)
    if (!seen[CRIT_DEFAULT[i]])
      o->c[o->n++] = CRIT_DEFAULT[i];
}
void best_order_for(const char *rank, const char *list, BestOrder *o) {
  if (rank && !strcmp(rank, "lang")) {
    best_order_parse("lang,res,quality,size,direct,addon", o);
  } else if (rank && !strcmp(rank, "custom")) {
    best_order_parse(list, o);
  } else {
    memset(o, 0, sizeof *o);
    o->picture = 1;
    return;
  }
}
#ifdef SB_BEST_PURE
static BestOrder testOrder = { .picture = 1 };
void best_set_order(const BestOrder *o) {
  if (o)
    testOrder = *o;
  else
    best_order_for("picture", "", &testOrder);
}
void best_order_load(BestOrder *o) {
  *o = testOrder;
}
static int testDvPrefer;
void best_set_dv_prefer(int on) {
  testDvPrefer = on;
}
int best_dv_prefer(void) {
  return testDvPrefer;
}
#endif
/* -1 the candidate loses on this criterion, 1 it wins, 0 they are level (or the criterion cannot tell) */
static int cmp_criterion(int k, const BestRate *a, const BestRate *b, const BestOrder *ord) {
  int d = 0;
  switch (k) {
  case BEST_C_LANG:
    if (a->tier < 0 || b->tier < 0)
      return 0; /* no language wanted (Auto audio track off): nothing to order by */
    d = b->tier - a->tier;
    break;
  case BEST_C_RES:
    d = (a->res ? a->res : 720) - (b->res ? b->res : 720);
    break;
  case BEST_C_QUALITY:
    d = a->rank - b->rank;
    break;
  case BEST_C_SIZE:
    if (a->sized != b->sized)
      d = a->sized - b->sized;
    else if (a->sized)
      d = a->need > b->need ? 1 : a->need < b->need ? -1 : 0;
    break;
  case BEST_C_DIRECT: {
    int pv = ord && ord->stype == 2 ? 3 : 0; /* prefer P2P: it comes first */
    int ra = is_p2p(a->s) ? pv : a->cache == STREAM_CACHE_READY ? 2 : 1;
    int rb = is_p2p(b->s) ? pv : b->cache == STREAM_CACHE_READY ? 2 : 1;
    d = ra - rb;
    break;
  }
  case BEST_C_ADDON:
    d = b->place - a->place;
    break;
  }
  return d > 0 ? 1 : d < 0 ? -1 : 0;
}
/* The same rules as better_rate, with the user's order: a stream the line carries first (locked), then each criterion
   in turn, sound that plays here (mute) and a picture that plays here (weak) right after the resolution (or before
   the first criterion that is not the language or the resolution, so size and quality never rank an unplayable one
   first); then, when
   none fits, the lighter one, then the score; a tie keeps the earlier stream. When the language is the FIRST
   criterion, "fits the line" is not locked first: the language comes, then the fit, then the rest (a stream in the
   wanted language that does not fit still beats another language that does) */
static int better_ord(const BestRate *candidate, const BestRate *best, const BestOrder *ord) {
  if (!best->s)
    return 1;
  int fits = best_rate_fits(candidate);
  int bestFits = best_rate_fits(best);
  int langFirst = ord->n > 0 && ord->c[0] == BEST_C_LANG;
  if (!langFirst && fits != bestFits)
    return fits;
  if (!langFirst) {
    int pd = pref_cmp(candidate, best, ord, 0);
    if (pd)
      return pd > 0;
  }
  int playDone = 0;
  for (int i = 0; i < ord->n; i++) {
    int k = ord->c[i];
    if (!playDone && k != BEST_C_LANG && k != BEST_C_RES) { /* size, quality... never before the playable one */
      playDone = 1;
      if (candidate->mute != best->mute)
        return candidate->mute < best->mute;
      if (candidate->weak != best->weak)
        return candidate->weak < best->weak;
    }
    int d = cmp_criterion(k, candidate, best, ord);
    if (d)
      return d > 0;
    if (i == 0 && langFirst) {
      if (fits != bestFits)
        return fits;
      int pd = pref_cmp(candidate, best, ord, 0);
      if (pd)
        return pd > 0;
    }
    if (k == BEST_C_RES) {
      playDone = 1;
      if (candidate->mute != best->mute)
        return candidate->mute < best->mute;
      if (candidate->weak != best->weak)
        return candidate->weak < best->weak;
    }
  }
  if (!playDone) {
    if (candidate->mute != best->mute)
      return candidate->mute < best->mute;
    if (candidate->weak != best->weak)
      return candidate->weak < best->weak;
  }
  if (!fits && candidate->need != best->need)
    return candidate->need < best->need;
  if (candidate->sc != best->sc)
    return candidate->sc > best->sc;
  return group_wins(candidate, best);
}
static int better_by(const BestRate *candidate, const BestRate *best, const BestOrder *ord) {
  return !ord || ord->picture || !ord->n ? better_rate(candidate, best, ord) : better_ord(candidate, best, ord);
}
static const Stream *pick_ord(const Stream *const *list, int n, double durMin, const TvCaps *c, double mbps,
                              BestRate *out, const BestOrder *ord, const FmtFactsInput *setup) {
  if (!c) {
    c = best_caps();
    if (!c)
      c = &FALLBACK;
  }
  if (mbps < 0)
    mbps = best_net_mbps();
  if (durMin <= 0)
    durMin = 100;
  BestRate best = { 0 }, candidate;
  const BestOrder *wasOrd = curOrd;
  curOrd = ord;
  for (int i = 0; i < n; i++)
    if (list[i] && list[i]->url[0] && !(ord && ord->stype == 1 && is_p2p(list[i])) &&
        rate(list[i], c, mbps, durMin, &candidate, setup) && better_by(&candidate, &best, ord))
      best = candidate;
  curOrd = wasOrd;
  if (best.s && out) {
    group_summary(&best, ord);
    *out = best;
  }
  return best.s;
}
const Stream *best_pick(const Stream *const *list, int n, double durMin, const TvCaps *c, double mbps, BestRate *out) {
  return pick_ord(list, n, durMin, c, mbps, out, NULL, NULL);
}
const Stream *best_pick_o(const Stream *const *list, int n, double durMin, const TvCaps *c, double mbps, BestRate *out,
                          const BestLangs *langs, const BestOrder *ord) {
  const BestLangs *was = curLangs;
  curLangs = langs;
  const Stream *s = pick_ord(list, n, durMin, c, mbps, out, ord, NULL);
  curLangs = was;
  return s;
}
/* Use the same route-aware comparison for the pinned row, warm badges and
   autoplay. A separate Dolby shortlist used to override resolution and custom
   priorities, and could yield different picks when replies were grouped. */
const Stream *best_pick_for_setup_order(const Stream *const *list, int n, const FmtFactsInput *in, const BestLangs *langs,
                                       const BestOrder *order) {
  TvCaps panel = in->caps ? *in->caps : FALLBACK;
  panel.pass = in->pass;
  const BestLangs *was = curLangs;
  curLangs = langs;
  FmtFactsInput setup = *in;
  if (!setup.audioFallback && langs)
    setup.audioFallback = langs->fb;
  const Stream *s = pick_ord(list, n, setup.durMin, &panel, setup.mbps, NULL, order, &setup);
  curLangs = was;
  return s;
}
const Stream *best_pick_for_setup(const Stream *const *list, int n, const FmtFactsInput *in, const BestLangs *langs) {
  BestOrder order;
  best_order_load(&order);
  order.groups.n = 0; /* Background format badges use the baseline choice. */
  return best_pick_for_setup_order(list, n, in, langs, &order);
}
const Stream *best_pick_l(const Stream *const *list, int n, double durMin, const TvCaps *c, double mbps, BestRate *out,
                          const BestLangs *langs) {
  BestOrder ord;
  best_order_load(&ord); /* the setting as it is now */
  return best_pick_o(list, n, durMin, c, mbps, out, langs, &ord);
}
void best_first_reset(BestFirst *f) {
  memset(f, 0, sizeof *f);
}
void best_first_answered(BestFirst *f, int idx) {
  if (idx >= 0 && idx < BEST_FIRST_ADDONS)
    f->ans[idx] = 1;
}
void best_first_offer(BestFirst *f, const Stream *items, int n, int gi, int (*ok)(const Stream *)) {
  best_first_answered(f, gi);
  for (int i = 0; i < n; i++) {
    if (!items[i].url[0] || (ok && !ok(&items[i])))
      continue;
    if (!f->have || gi < f->at) { /* (strictly lower: on a tie the earlier one stays) */
      f->pick = items[i];
      f->have = 1;
      f->at = gi;
    }
    break;
  }
}
const Stream *best_first_ready(const BestFirst *f, int waitedOut, int *at) {
  if (!f->have)
    return NULL;
  for (int g = 0; !waitedOut && g < f->at && g < BEST_FIRST_ADDONS; g++)
    if (!f->ans[g])
      return NULL;
  if (at)
    *at = f->at;
  return &f->pick;
}
/* the audio languages a stream's text names (l: its lowercased, blanked text); curLangs decides the reading of audio
   words: a set one reads strictly (see langs_named) */
static LangMask audio_named(const Stream *s, const BestLangs *reading, char *l, size_t cap, int *tierOut) {
  char t[2048];
  best_stream_info(s, t, sizeof t);
  best_fold_label(t, l, cap);
  blank(l, "._-[]()");
  const BestLangs *was = curLangs;
  curLangs = reading;
  LangMask m = 0;
  if (tierOut)
    *tierOut = tier_of(t, l, &m);
  else
    m = langs_named(t, l);
  curLangs = was;
  return m;
}
int best_lang_tier(const Stream *s, const BestLangs *langs) {
  if (!s || !langs || !langs->pri[0])
    return 2;
  char l[2048];
  int r;
  audio_named(s, langs, l, sizeof l, &r);
  return r < 0 ? 2 : r;
}
/* ---- Sources in these languages only (Settings > Playback): a stream is hidden only when its text clearly names an
   audio language and none of the chosen ones. Left in: a stream naming none (the original, whatever it is), one that
   names a chosen language (also with others: "Spanish English"), and any MULTI / dual-audio release, whose tracks the
   text rarely lists. Subtitles never count: "ENG SUB ESP" names English audio and is hidden for Spanish only. Codes
   this reader does not know are ignored; with none known nothing is hidden */
int best_audio_hidden(const Stream *s, const char *const *codes, int n) {
  LangMask want = 0;
  for (int i = 0; s && i < n; i++) {
    int k = lang_index(codes[i]);
    if (k >= 0)
      want |= LBIT(k);
  }
  if (!want)
    return 0;
  static const BestLangs strict = { "eng", "", "" }; /* any set languages turn on the strict reading of audio words */
  char l[2048];
  LangMask m = audio_named(s, &strict, l, sizeof l, NULL);
  return m && !(m & want) && !is_multi(l);
}
int best_src_tier(const Stream *s, const BestLangs *langs, int showAll) {
#ifndef SB_BEST_PURE
  if (!showAll && best_stream_hidden(s))
    return BEST_TIER_HIDDEN;
#else
  (void)showAll;
#endif
  return best_lang_tier(s, langs);
}
int best_tiers_hidden(const signed char *tier, int n) {
  int h = 0;
  for (int i = 0; i < n; i++)
    h += tier[i] == BEST_TIER_HIDDEN;
  return h;
}
#ifndef SB_BEST_PURE
/* the chosen languages from the store ("streamOnlyLangs" while "streamOnly" is "custom"); the count, 0 = no filter */
static int only_codes(const char *out[16], char sig[96]) {
  int n = 0;
  size_t k = 0;
  if (sig)
    sig[0] = 0;
  if (strcmp(store_get("streamOnly", "all"), "custom"))
    return 0;
  const cJSON *list = store_node("streamOnlyLangs"), *e;
  cJSON_ArrayForEach(e, (cJSON_IsArray(list) ? list : NULL)) {
    if (!cJSON_IsString(e) || !e->valuestring[0] || n >= 16)
      continue;
    out[n++] = e->valuestring;
    if (sig)
      if (k < 95) { /* snprintf returns what it wanted to write: past the end, 96 - k would wrap around */
        size_t w = (size_t)snprintf(sig + k, 96 - k, "%s%s", k ? "," : "", e->valuestring);
        k = k + w < 95 ? k + w : 95;
      }
  }
  return n;
}
int best_only_langs_on(void) {
  const char *c[16];
  return only_codes(c, NULL) > 0;
}
void best_only_langs_sig(char sig[96]) {
  const char *c[16];
  only_codes(c, sig);
}
int best_stream_hidden(const Stream *s) {
  const char *c[16];
  int n = only_codes(c, NULL);
  return n > 0 && best_audio_hidden(s, c, n);
}
/* drops from items (n of them, kept in order) what the setting hides, except those keep() says to keep; the new count */
int best_hide_filter(Stream *items, int n, int (*keep)(const Stream *)) {
  const char *c[16];
  int cnt = only_codes(c, NULL), k = 0;
  if (cnt <= 0)
    return n;
  for (int i = 0; i < n; i++)
    if (!best_audio_hidden(&items[i], c, cnt) || (keep && keep(&items[i])))
      items[k++] = items[i];
  return k;
}
#endif
int best_langs_eq(const BestLangs *a, const BestLangs *b) {
  return !strcmp(a->pri, b->pri) && !strcmp(a->fb, b->fb) && !strcmp(a->subs, b->subs);
}
/* What an early pick has to be (see decide). Each test is the pick's own: the first tier of best_pick (res == the
   panel's), its "fits the line" rule (best_rate_fits, here with a measured line), its mute / stand-in flags and its
   language tier 0. P2P is left out: a debrid stream scores +40 where a swarm reaches +10, so a slow debrid addon would
   probably have a better one. So are YouTube entries (not an http(s) address), debrid files still being prepared, and
   a stream whose size is not named (its need is only a guess from the resolution). Subtitles are not asked for: they
   only nudge the score (+12) of a stream whose audio is not the wanted one */
static int ideal_ord(const BestRate *r, const TvCaps *c, double mbps, const BestLangs *langs, const BestOrder *ord) {
  if (!r || !r->s || !c || !isfinite(mbps) || mbps <= 0)
    return 0;
  if (r->res != ceiling_of(c, ord) || r->s->p2p || (ord && ord->stype == 2) || !qok_of(r, qmask_of(ord)))
    return 0; /* (the user's ceiling is the "panel" here; with P2P preferred nothing is ever ideal) */
  if (strncmp(r->s->url, "http://", 7) && strncmp(r->s->url, "https://", 8))
    return 0;
  if (best_stream_cache(r->s, NULL, 0) == STREAM_CACHE_PENDING || !r->sized)
    return 0;
  if (r->mute || r->weak || !best_rate_fits(r))
    return 0;
  return !langs || !langs->pri[0] || best_lang_tier(r->s, langs) == 0;
}
int best_pick_is_ideal(const BestRate *r, const TvCaps *c, double mbps, const BestLangs *langs) {
  BestOrder o;
  best_order_load(&o);
  return ideal_ord(r, c, mbps, langs, &o);
}
int best_pref_res(void) {
  BestOrder o;
  best_order_load(&o);
  if (o.res <= 0)
    return 0;
  const TvCaps *c = best_caps();
  return ceiling_of(c ? c : &FALLBACK, &o);
}
unsigned best_pref_quality_mask(void) {
  BestOrder o;
  best_order_load(&o);
  return qmask_of(&o);
}
int best_pref_stream_type(void) {
  BestOrder o;
  best_order_load(&o);
  return o.stype == 1 || o.stype == 2 ? o.stype : 0;
}
void best_badge(const BestRate *r, const BestLangs *langs, char *out, size_t cap) {
  if (!out || !cap)
    return;
  out[0] = 0;
  if (!r || !r->s)
    return;
  char tmp[64];
  const char *parts[4];
  int np = 0;
  if (langs && langs->pri[0]) {
    int tier = best_lang_tier(r->s, langs);
    const char *code = tier == 0 ? langs->pri : tier == 1 ? langs->fb : "";
    if (code[0]) {
#ifndef SB_BEST_PURE
      const char *nm = subs_lang_name(code);
      snprintf(tmp, sizeof tmp, "%s", nm ? T(nm) : code);
#else
      snprintf(tmp, sizeof tmp, "%s", code);
#endif
      parts[np++] = tmp;
    }
  }
  StreamFormat fmt;
  best_stream_format(r->s, &fmt);
  const char *res = fmt.res, *src = fmt.source;
  if (*res)
    parts[np++] = res;
  if (*src)
    parts[np++] = src;
  parts[np++] = is_p2p(r->s) ? T("P2P") : best_stream_cache(r->s, NULL, 0) == STREAM_CACHE_READY
                                             ? T("Debrid") : T("Direct");
  size_t k = 0;
  for (int i = 0; i < np && k + 1 < cap; i++) {
    int w = snprintf(out + k, cap - k, "%s%s", i ? " \xc2\xb7 " : "", parts[i]);
    if (w < 0 || (size_t)w >= cap - k)
      break;
    k += (size_t)w;
  }
}

/* ---- a row's tags ---------------------------------------------------------------------------------- */
/* skips what addons put before a name: spaces, dashes, brackets, and symbols and emoji (✎ ▣ 🎬, their variation
   selectors and zero-width joiners), none of which every font draws */
static const char *skip_marks(const char *p) {
  for (;;) {
    const unsigned char *u = (const unsigned char *)p;
    if (*u == ' ' || *u == '-' || *u == '_' || *u == '.' || *u == '|' || *u == '\n')
      p++;
    else if (u[0] == 0xf0 && u[1] == 0x9f && u[2] && u[3]) /* a field cut inside an emoji: never over its terminator */
      p += 4;
    else if (u[0] == 0xe2 && u[1] >= 0x80 && u[1] <= 0xaf && u[2])
      p += 3; /* U+2000 to U+2BFF: punctuation, arrows, symbols, dingbats, stars */
    else if (u[0] == 0xef && u[1] == 0xb8 && u[2])
      p += 3; /* a variation selector */
    else if (u[0] == 0xe3 && u[1] == 0x80 && u[2] >= 0x88 && u[2] <= 0x91)
      p += 3; /* 〈 〉 and such brackets */
    else
      return p;
  }
}

typedef struct {
  char name[256];
  StreamFormat fmt;
  int ext, eligible, priority;
} ReleaseKey;

static int strip_media_extension(char *name) {
  static const char *const extensions[] = { ".mkv", ".mp4", ".avi", ".m4v", ".ts", ".webm", ".mov" };
  size_t len = strlen(name);
  for (size_t i = 0; i < sizeof extensions / sizeof *extensions; i++) {
    size_t n = strlen(extensions[i]);
    if (len > n && !strcasecmp(name + len - n, extensions[i])) {
      name[len - n] = 0;
      return (int)i + 1;
    }
  }
  return 0;
}

static int group_id(const char *s, size_t len, char out[BEST_GROUP_LEN]) {
  if (len < 2 || len >= BEST_GROUP_LEN || !wch((unsigned char)s[0]) || s[0] == '_')
    return 0;
  int letters = 0;
  for (size_t i = 0; i < len; i++) {
    unsigned char c = (unsigned char)s[i];
    if (!wch(c))
      return 0;
    letters |= c != '_' && !is_dig(c);
    out[i] = (char)tolower(c);
  }
  out[len] = 0;
  return letters;
}

static int group_index(const BestGroups *groups, const char *id) {
  for (int i = 0; i < groups->n; i++)
    if (!strcasecmp(groups->entries[i].id, id))
      return i;
  return -1;
}
int best_group_pref(const BestGroups *groups, const char *id) {
  int i = group_index(groups, id);
  return i < 0 ? 0 : groups->entries[i].pref;
}
int best_group_set(BestGroups *groups, const char *id, int pref) {
  char token[BEST_GROUP_LEN];
  if (!group_id(id, strlen(id), token) || pref < -1 || pref > 1)
    return 0;
  int i = group_index(groups, token);
  if (!pref) {
    if (i >= 0) {
      groups->n--;
      memmove(&groups->entries[i], &groups->entries[i + 1], (groups->n - i) * sizeof groups->entries[0]);
    }
    return 1;
  }
  if (i < 0) {
    if (groups->n == BEST_GROUP_MAX)
      return 0;
    i = groups->n++;
  }
  snprintf(groups->entries[i].id, sizeof groups->entries[i].id, "%s", token);
  groups->entries[i].pref = pref;
  return 1;
}
void best_groups_parse(BestGroups *groups, const char *saved) {
  groups->n = 0;
  while (*saved) {
    size_t n = strcspn(saved, ",");
    char id[BEST_GROUP_LEN];
    if (n > 1 && (*saved == '+' || *saved == '-') && group_id(saved + 1, n - 1, id))
      best_group_set(groups, id, *saved == '+' ? 1 : -1);
    saved += n + (saved[n] == ',');
  }
}
void best_groups_format(const BestGroups *groups, char out[BEST_GROUP_PREF_CAP]) {
  size_t used = 0;
  out[0] = 0;
  for (int i = 0; i < groups->n; i++) {
    const BestGroup *g = &groups->entries[i];
    used += (size_t)snprintf(out + used, BEST_GROUP_PREF_CAP - used, "%s%c%s", i ? "," : "",
                             g->pref > 0 ? '+' : '-', g->id);
  }
}
const char *best_group_reason(const BestGroups *groups, const char *id) {
  int pref = best_group_pref(groups, id);
  if (pref > 0)
    return T1("Preferred release group: {group}", "group", id);
  if (pref < 0)
    return T1("Avoided release group: {group}", "group", id);
  return "";
}

static int group_tech_word(const char *s) {
  static const char *const tags[] = {
    "x264", "x265", "h264", "h265", "264", "265", "avc", "hevc", "av1", "xvid",
    "remux", "bdremux", "bluray", "bdrip", "brrip", "webdl", "webrip", "hdtv",
    "hdr", "hdr10", "hdr10plus", "hdr10+", "dv", "dovi", "atmos", "truehd", "eac3", "ac3", "ddp",
    "aac", "flac", "opus", "dts", "10bit", "8bit"
  };
  for (size_t i = 0; i < sizeof tags / sizeof *tags; i++)
    if (!strcmp(s, tags[i]))
      return 1;
  return 0;
}
static int group_suffix(const char *field, int file, char out[BEST_GROUP_LEN]) {
  size_t len = strcspn(field, "\r\n");
  char name[256];
  if (!len || len >= sizeof name)
    return 0;
  memcpy(name, field, len);
  name[len] = 0;
  if (strstr(name, "://") || strpbrk(name, "?&#%@|:") || !strncmp(name, "//", 2))
    return 0;
  char *start = name;
  for (char *p = name; *p; p++)
    if (*p == '/' || *p == '\\') {
      if (!file)
        return 0;
      start = p + 1;
    }
  start = (char *)skip_marks(start);
  for (char *p = start; *p; p++)
    *p = (char)tolower((unsigned char)*p);
  char *end = start + strlen(start);
  while (end > start && isspace((unsigned char)end[-1]))
    *--end = 0;
  strip_media_extension(start);
  char *dash = strrchr(start, '-');
  char id[BEST_GROUP_LEN];
  if (!dash || dash == start || isspace((unsigned char)dash[-1]) || !group_id(dash + 1, strlen(dash + 1), id))
    return 0;
  static const char *const common[] = {
    "dl", "rip", "proper", "repack", "repack2", "multi", "dual", "dub", "dubbed", "sub", "subs",
    "sdh", "sample", "imax", "extended", "unrated", "unratedcut", "nf", "amzn", "atvp", "dsnp", "hmax"
  };
  for (size_t i = 0; i < sizeof common / sizeof *common; i++)
    if (!strcmp(id, common[i]))
      return 0;
  for (size_t i = 0; i < sizeof ISO2 / sizeof *ISO2; i++)
    if (!strcasecmp(id, ISO2[i][1]))
      return 0;
  if (group_tech_word(id) || best_lang_known(id) || langs_named(id, id) || *best_res_of(id))
    return 0;
  *dash = 0;
  int webdl = dash - start >= 6 && !strcmp(dash - 6, "web-dl");
  blank(start, "._-[]()");
  end = dash;
  while (end > start && end[-1] == ' ')
    *--end = 0;
  const char *last = strrchr(start, ' ');
  if (!last || (!webdl && !group_tech_word(last + 1)) || !*best_res_of(start) ||
      (!quality_rank(start) && !dv_named(start) && !hdr_base_named(start)))
    return 0;
  char first[24];
  snprintf(first, sizeof first, "%.*s", (int)strcspn(start, " "), start);
  if (!*first || *best_res_of(first) || group_tech_word(first))
    return 0;
  snprintf(out, BEST_GROUP_LEN, "%s", id);
  return 1;
}
int best_release_group(const Stream *s, char out[BEST_GROUP_LEN]) {
  out[0] = 0;
  if (!s)
    return 0;
  if (group_suffix(s->filename, 1, out))
    return 1;
  char title[BEST_GROUP_LEN];
  int labelled = group_suffix(s->labelTitle, 0, out);
  if (group_suffix(s->title, 0, title)) {
    if (labelled && strcmp(out, title)) {
      out[0] = 0;
      return 0;
    }
    memcpy(out, title, strlen(title) + 1);
    return 1;
  }
  return labelled;
}

/* Generic filenames such as "video.mkv" occur on unrelated files. */
static void release_name(const char *src, ReleaseKey *key) {
  const char *start = src;
  for (const char *p = src; *p; p++)
    if (*p == '/' || *p == '\\')
      start = p + 1;
  start = skip_marks(start);
  size_t len = strcspn(start, "\r\n");
  if (!len || len >= sizeof key->name)
    return;
  char line[sizeof key->name];
  memcpy(line, start, len);
  line[len] = 0;
  char name[sizeof key->name];
  best_fold_label(line, name, sizeof name);
  len = strlen(name);
  while (len && isspace((unsigned char)name[len - 1]))
    name[--len] = 0;
  int ext = strip_media_extension(name);
  if (!ext)
    return;
  char format[sizeof key->name];
  snprintf(format, sizeof format, "%s", name);
  blank(format, "._-[]()");
  size_t first = strcspn(format, " ");
  char part[24];
  snprintf(part, sizeof part, "%.*s", (int)(first < sizeof part ? first : sizeof part - 1), format);
  if (!first || *best_res_of(part) || !*best_res_of(format) ||
      (!quality_rank(format) && !dv_named(format) && !hdr_base_named(format)))
    return;
  snprintf(key->name, sizeof key->name, "%s", name);
  key->ext = ext;
}

static ReleaseKey release_key(const Stream *s) {
  ReleaseKey key = { 0 };
  if (!s || is_p2p(s) || (strncasecmp(s->url, "http://", 7) && strncasecmp(s->url, "https://", 8)))
    return key;
  StreamCache cache = best_stream_cache(s, NULL, 0);
  key.eligible = 1;
  key.priority = cache == STREAM_CACHE_READY ? (s->debridVerified ? 3 : 2) : cache == STREAM_CACHE_UNKNOWN;
  release_name(s->filename, &key);
  best_stream_format(s, &key.fmt);
  return key;
}

static int different_audio(const char *a, const char *b) {
  if (!*a || !*b)
    return 0;
  const char *ca = strrchr(a, ' '), *cb = strrchr(b, ' ');
  return sound_codec(a) != sound_codec(b) || (!!strstr(a, "Atmos") != !!strstr(b, "Atmos")) ||
         (ca && cb && is_dig((unsigned char)ca[1]) && is_dig((unsigned char)cb[1]) && strcmp(ca, cb));
}

static int different_audio_hints(const StreamAudioHints *a, const StreamAudioHints *b) {
  if (a->count != b->count || a->incomplete != b->incomplete)
    return 1;
  for (int i = 0; i < a->count; i++) {
    const StreamAudioTrack *ta = &a->tracks[i], *tb = &b->tracks[i];
    if (ta->flags != tb->flags || ta->channels != tb->channels ||
        strcmp(ta->lang, tb->lang) || strcmp(ta->label, tb->label))
      return 1;
  }
  return 0;
}

static int same_release(const Stream *a, const Stream *b, const ReleaseKey *ka, const ReleaseKey *kb) {
  if (a->addonKey && b->addonKey ? a->addonKey == b->addonKey : !strcmp(a->addon, b->addon))
    return 0;
  if ((a->size > 0 && b->size > 0 && a->size != b->size) ||
      (a->hash[0] && b->hash[0] && strcasecmp(a->hash, b->hash)))
    return 0;
  /* A companion can change the playback route even when both rows name the same Atmos file. */
  if (ka->fmt.fileAtmos != kb->fmt.fileAtmos || different_audio(ka->fmt.audio, kb->fmt.audio) ||
      !!ka->fmt.companion[0] != !!kb->fmt.companion[0] ||
      different_audio(ka->fmt.companion, kb->fmt.companion) ||
      (ka->fmt.fileAtmos && different_audio_hints(&a->audioHints, &b->audioHints)))
    return 0;
  if (ka->fmt.dvProfile && kb->fmt.dvProfile && ka->fmt.dvProfile != kb->fmt.dvProfile)
    return 0;
  if ((ka->fmt.dvCompat >= 0 && kb->fmt.dvCompat >= 0 && ka->fmt.dvCompat != kb->fmt.dvCompat) ||
      (ka->fmt.dvLevel && kb->fmt.dvLevel && ka->fmt.dvLevel != kb->fmt.dvLevel))
    return 0;
  if (*ka->fmt.res && *kb->fmt.res && strcmp(ka->fmt.res, kb->fmt.res))
    return 0;
  if (a->releaseFile[0] && b->releaseFile[0])
    return !strcasecmp(a->releaseFile, b->releaseFile);
  if (!strcmp(a->url, b->url) && !strcmp(a->hdrs, b->hdrs) && !strcmp(a->rhdrs, b->rhdrs))
    return 1;
  if (a->size > 0 && a->size == b->size && strlen(a->hash) == 16 &&
      strspn(a->hash, "0123456789abcdefABCDEF") == 16 && !strcasecmp(a->hash, b->hash))
    return 1;
  return a->size > 0 && a->size == b->size && ka->name[0] && ka->ext == kb->ext &&
         !strcmp(ka->name, kb->name) && best_edition(a) == best_edition(b);
}

void best_stream_duplicates(const Stream *const *list, int n, unsigned char *duplicate) {
  if (n <= 0)
    return;
  memset(duplicate, 0, (size_t)n);
  ReleaseKey *keys = calloc((size_t)n, sizeof *keys);
  if (!keys)
    return;
  for (int i = 0; i < n; i++)
    keys[i] = release_key(list[i]);
  for (int priority = 3; priority >= 0; priority--)
    for (int i = 0; i < n; i++)
      if (keys[i].eligible && keys[i].priority == priority)
        for (int j = 0; j < n; j++)
          if (keys[j].eligible && !duplicate[j] &&
              (keys[j].priority > priority || (j < i && keys[j].priority == priority)) &&
              same_release(list[i], list[j], &keys[i], &keys[j])) {
            duplicate[i] = 1;
            break;
          }
  free(keys);
}

/* "Clayface.2026.2160p.AMZN.WEB-DL.DDP5.1.HDR.H.265-CHORTLE.mkv" read as "2026 2160p AMZN WEB-DL DDP5.1 HDR H 265-
   CHORTLE": the title the page already shows is cut off the front, the extension and the dots go */
static void tidy_release(const char *src, const char *title, char *out, size_t cap) {
  char b[300];
  size_t o = 0;
  const char *p = skip_marks(src);
  for (; *p && *p != '\n' && o + 1 < sizeof b; p++) {
    unsigned char c = (unsigned char)*p;
    if (c == '.' || c == '_')
      b[o++] = (p > src && is_dig((unsigned char)p[-1]) && is_dig((unsigned char)p[1]) &&
                !is_dig((unsigned char)p[2]) && (p - 1 == src || !is_dig((unsigned char)p[-2])))
                   ? '.'
                   : ' '; /* "5.1" keeps its dot */
    else if ((c == 0xf0 || c == 0xe2 || c == 0xef || c == 0xe3) && skip_marks(p) != p) {
      p = skip_marks(p) - 1; /* a symbol in the middle: a space instead */
      b[o++] = ' ';
    } else
      b[o++] = (char)c;
  }
  b[o] = 0;
  static const char *const EXT[] = { " mkv", " mp4", " avi", " m4v", " ts", " webm", " mov" };
  for (size_t i = 0; i < sizeof EXT / sizeof EXT[0]; i++) {
    size_t n = strlen(EXT[i]);
    if (o > n && !strcasecmp(b + o - n, EXT[i])) {
      o -= n;
      b[o] = 0;
      break;
    }
  }
  const char *r = b;
  if (title && *title) { /* the title's letters and digits, in order, are the start of the name: drop them */
    const char *t = title, *q = b;
    for (;;) {
      while (*t && !isalnum((unsigned char)*t))
        t++;
      if (!*t)
        break;
      while (*q && !isalnum((unsigned char)*q))
        q++;
      if (!*q || tolower((unsigned char)*t) != tolower((unsigned char)*q))
        break;
      t++;
      q++;
    }
    if (!*t) {
      while (*q == ' ' || *q == '-')
        q++;
      if (*q)
        r = q;
    }
  }
  char yr[300];
  if (r[0] == '(' && is_dig((unsigned char)r[1]) && is_dig((unsigned char)r[2]) && is_dig((unsigned char)r[3]) &&
      is_dig((unsigned char)r[4]) && r[5] == ')') { /* "(2026)" as "2026" */
    snprintf(yr, sizeof yr, "%.4s%s", r + 1, r + 6);
    r = yr;
  }
  size_t k = 0;
  int sp = 1;
  for (; *r && k + 1 < cap; r++) {
    if (*r == ' ') {
      if (!sp)
        out[k++] = ' ';
      sp = 1;
    } else {
      out[k++] = *r;
      sp = 0;
    }
  }
  while (k && out[k - 1] == ' ')
    k--;
  out[k] = 0;
}
static const char *codec_of(const char *l) {
  if (has_word(l, "av1"))
    return "AV1";
  if (has_word(l, "dvhe") || has_word(l, "dvh1") || has_word(l, "hevc") || has_word(l, "x265") || has_word(l, "h265") || strstr(l, "h 265") || has_word(l, "h.265"))
    return "HEVC";
  if (has_word(l, "avc") || has_word(l, "x264") || has_word(l, "h264") || strstr(l, "h 264") || has_word(l, "h.264"))
    return "AVC";
  return "";
}
/* Codec strings are profile.level. Compatibility must be named separately,
   never guessed from the level, extension or the audio channel count. */
static int dv_number(const char *p, int min, int max) {
  size_t n = strspn(p, "0123456789");
  if (!n || n > 2 || wch((unsigned char)p[n]) || (p[n] == '.' && is_dig((unsigned char)p[n + 1])))
    return -1;
  int v = p[0] - '0';
  if (n == 2)
    v = 10 * v + p[1] - '0';
  return v >= min && v <= max ? v : -1;
}
static void dv_details(const char *text, StreamFormat *o) {
  for (const char *p = text; *p; p++) {
    if (p != text && wch((unsigned char)p[-1]))
      continue;
    if ((!strncmp(p, "dvhe.0", 6) || !strncmp(p, "dvh1.0", 6)) &&
        (p[6] == '5' || p[6] == '7' || p[6] == '8') && p[7] == '.') {
      int level = dv_number(p + 8, 1, 15);
      if (level > 0)
        o->dvLevel = level;
      continue;
    }
    int compat = 0;
    const char *v = p;
    if (!strncmp(v, "dv", 2))
      v += 2 + strspn(v + 2, " ._-");
    if (!strncmp(v, "compatibility", 13) || !strncmp(v, "compat", 6)) {
      v += !strncmp(v, "compatibility", 13) ? 13 : 6;
      v += strspn(v, " ._-");
      if (!strncmp(v, "id", 2))
        v += 2;
      compat = 1;
    } else if (!strncmp(v, "cid", 3))
      v += 3, compat = 1;
    else if (!strncmp(v, "level", 5))
      v += 5;
    else if (*v == 'l' && is_dig((unsigned char)v[1]))
      v++;
    else
      continue;
    v += strspn(v, " ._:=");
    int value = dv_number(v, compat ? 0 : 1, 15);
    if (value < 0)
      continue;
    if (compat)
      o->dvCompat = value;
    else if (!o->dvLevel)
      o->dvLevel = value;
  }
}
/* A filename can omit JOC even when the addon names it. Require the same
   Dolby codec and compatible channels. Never reinterpret a structured track. */
static void enrich_dolby(StreamFormat *fmt, const char *const *fields, size_t n) {
  char *track = fmt->audio;
  int codec = sound_codec(track);
  if ((codec != SOUND_EAC3 && codec != SOUND_TRUEHD) || strstr(track, "Atmos"))
    return;
  const char *ch = strchr(track, ' ');
  for (size_t i = 0; i < n; i++) {
    if (!*fields[i])
      continue;
    char detail[32];
    best_audio_of(fields[i], detail, sizeof detail);
    if (!strstr(detail, "Atmos"))
      continue;
    fmt->fileAtmos = 1;
    const char *at = strstr(detail, " Atmos");
    if (!at || sound_codec(detail) != codec)
      continue;
    const char *other = at + 6;
    if (ch && *other && strcmp(ch, other))
      continue;
    char suffix[8];
    snprintf(suffix, sizeof suffix, "%.7s", ch ? ch : other);
    snprintf(track, sizeof fmt->audio, "%s Atmos%s", codec == SOUND_EAC3 ? "EAC3" : "TrueHD", suffix);
    return;
  }
}
void best_stream_format(const Stream *s, StreamFormat *o) {
  *o = (StreamFormat){ .dvCompat = -1, .res = "", .source = "", .codec = "" };
  const char *filename = s->filename;
  for (const char *p = filename; *p; p++)
    if (*p == '/' || *p == '\\')
      filename = p + 1;
  const char *fields[] = { s->videoTrack, filename, s->title, s->labelTitle, s->name };
  int rangeAt = -1;
  for (size_t i = 0; i < sizeof fields / sizeof *fields; i++) {
    char t[1024], flat[1024], hdr[32];
    best_fold_label(fields[i], t, sizeof t);
    if (!*t)
      continue;
    snprintf(flat, sizeof flat, "%s", t);
    blank(flat, "._-[]()");
    if (!*o->res)
      o->res = best_res_of(t);
    if (!*o->source && i)
      o->source = best_source_of(t);
    if (!*o->codec) {
      o->codec = codec_of(flat);
      o->hi10 = has_word(flat, "hi10p") ||
                (!strcmp(o->codec, "AVC") && (has_word(flat, "10bit") || has_word(flat, "10 bit")));
    }
    best_hdr_of(t, hdr, sizeof hdr);
    if (!hdr[0] && has_word(t, "sdr"))
      snprintf(hdr, sizeof hdr, "SDR");
    int profile = best_dv_profile(t);
    if (!o->hdr[0] && hdr[0]) {
      snprintf(o->hdr, sizeof o->hdr, "%s", hdr);
      rangeAt = (int)i;
      o->hdrBase = hdr_base_named(flat);
      o->dvProfile = profile;
      if (!strncmp(hdr, "DV", 2))
        dv_details(t, o);
      o->dv7Hint = has_word(flat, "fel") || has_word(flat, "mel");
    } else if (rangeAt > 0 && !strcmp(o->hdr, "HDR") && !strncmp(hdr, "HDR10", 5)) {
      snprintf(o->hdr, sizeof o->hdr, "%s", hdr);
    } else if (rangeAt > 0 && !strcmp(o->hdr, "DV") && !strncmp(hdr, "DV", 2) &&
               (!o->dvProfile || o->dvProfile == profile) && o->dvProfile != 5 && strstr(hdr, "HDR10")) {
      /* A secondary description can name the base layer of the same hybrid. */
      snprintf(o->hdr, sizeof o->hdr, "%s", hdr);
      o->hdrBase = 1;
    }
  }
  o->dv7Hint = o->dvProfile == 7 || (!o->dvProfile && !strncmp(o->hdr, "DV", 2) &&
               (o->dv7Hint || !strcmp(o->source, "REMUX") || !strcmp(o->source, "Blu-ray")));
  const char *audio[] = { s->audioTrack, filename, s->title, s->labelTitle, s->name };
  for (size_t i = 0; i < sizeof audio / sizeof *audio; i++) {
    best_audio_of(audio[i], o->audio, sizeof o->audio);
    if (!o->audio[0])
      continue;
    int codec = sound_codec(o->audio);
    if (!i) {
      best_audio_of(s->companionTrack, o->companion, sizeof o->companion);
      o->otherAudio = o->companion[0] != 0;
      /* Like the player, prefer a same-language DD+ Atmos track to a
         plain default track. Keep lossless tracks for passthrough. */
      if (codec != SOUND_TRUEHD && codec != SOUND_DTS && codec != SOUND_DTSHD &&
          !strstr(o->audio, "Atmos") && !strncmp(o->companion, "EAC3 Atmos", 10) &&
          !strstr(o->companion, " 2.0")) {
        char prior[sizeof o->audio];
        snprintf(prior, sizeof prior, "%s", o->audio);
        snprintf(o->audio, sizeof o->audio, "%s", o->companion);
        snprintf(o->companion, sizeof o->companion, "%s", prior);
      }
    } else if (codec == SOUND_TRUEHD || codec == SOUND_DTS || codec == SOUND_DTSHD) {
      char folded[1024];
      best_fold_label(audio[i], folded, sizeof folded);
      blank(folded, "._");
      o->otherAudio = other_audio(folded);
      best_dolby_companion(audio[i], o->companion, sizeof o->companion);
      if (o->otherAudio)
        o->fileAtmos = sound_atmos_label(folded, 1);
    }
    if (i && !o->otherAudio)
      enrich_dolby(o, audio + i + 1, sizeof audio / sizeof *audio - i - 1);
    break;
  }
  o->fileAtmos |= s->hasAtmosTrack || strstr(o->audio, "Atmos") || strstr(o->companion, "Atmos");
  /* A secondary label can identify Atmos even when it cannot describe the
     chosen track. Structured track declarations already supply file evidence. */
  if (!o->fileAtmos && !s->audioTrack[0])
    for (size_t i = 1; i < sizeof audio / sizeof *audio && !o->fileAtmos; i++) {
      char detail[32], folded[1024];
      best_fold_label(audio[i], folded, sizeof folded);
      if (!strstr(folded, "atmos") && !strstr(folded, "joc") && !strstr(folded, "ddpa"))
        continue;
      best_audio_of(folded, detail, sizeof detail);
      if (strstr(detail, "Atmos")) {
        o->fileAtmos = 1;
        break;
      }
      blank(folded, "._");
      int plus = ddplus_at(folded) != NULL;
      o->fileAtmos = (plus || sound_codec(detail) == SOUND_TRUEHD) &&
                     sound_atmos_label(folded, plus) && multiple_audio_codecs(folded);
    }
}
void best_stream_tags(const Stream *s, const BestLangs *langs, const char *title, StreamTags *o) {
  memset(o, 0, sizeof *o);
  o->seeds = -1;
  if (!s)
    return;
  char t[2048], l[2048];
  best_stream_info(s, t, sizeof t);
  best_fold_label(t, l, sizeof l);
  StreamFormat fmt;
  best_stream_format(s, &fmt);
  snprintf(o->res, sizeof o->res, "%s", fmt.res);
  snprintf(o->hdr, sizeof o->hdr, "%s", fmt.hdr);
  snprintf(o->audio, sizeof o->audio, "%s", fmt.audio);
  snprintf(o->source, sizeof o->source, "%s", fmt.source);
  snprintf(o->codec, sizeof o->codec, "%s", fmt.codec);
  char b[2048];
  snprintf(b, sizeof b, "%s", l);
  blank(b, "._-[]()");
  double mb = isfinite(s->size) && s->size > 0 && s->size < 1e14 ? s->size / 1e6 : size_mb(t);
  o->sizeMB = isfinite(mb) && mb > 0 && mb <= 1e8 ? mb : 0;
  o->seeds = seeds_of(t);
  /* the audio languages named, the user's first (those only as subtitles are left out by langs_named) */
  static const BestLangs none;
  const BestLangs *was = curLangs;
  curLangs = langs ? langs : &none;
  LangMask m = langs_named(t, b);
  curLangs = was;
  int first[2] = { langs ? lang_index(langs->pri) : -1, langs ? lang_index(langs->fb) : -1 }, n = 0, total = 0;
  for (int i = 0; i < NLANG; i++)
    total += (m >> i) & 1;
  o->multi = has_word(b, "multi") || has_word(b, "dual") || strstr(b, "multi audio") != NULL;
  size_t k = 0;
  for (int pass = 0; pass < 3 && n < 3; pass++)
    for (int i = 0; i < NLANG && n < 3; i++) {
      if (!((m >> i) & 1))
        continue;
      int rank = i == first[0] ? 0 : i == first[1] ? 1 : 2;
      if (rank != pass)
        continue;
      for (size_t q = 0; q < sizeof ISO2 / sizeof ISO2[0]; q++)
        if (!strcmp(ISO2[q][0], LANG[i].code)) {
          k += (size_t)snprintf(o->langs + k, sizeof o->langs - k, "%s%s", n ? " \xc2\xb7 " : "", ISO2[q][1]);
          n++;
          break;
        }
    }
  if (total > n)
    snprintf(o->langs + k, sizeof o->langs - k, " +%d", total - n);
  const char *name = s->filename[0] ? s->filename : s->title[0] ? s->title : s->name;
  tidy_release(name, title, o->release, sizeof o->release);
}

void best_raw_text(const Stream *s, char *out, size_t cap) {
  if (!cap)
    return;
  char src[sizeof s->name + sizeof s->title + sizeof s->filename + sizeof s->labelTitle];
  snprintf(src, sizeof src, "%s\n%s\n%s\n%s", s->name, s->title, s->filename, s->labelTitle);
  size_t k = 0;
  int pend = 0;
  for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
    if (p[0] == 0xe2 && p[1] == 0x80 && p[2] >= 0x8b && p[2] <= 0x8f) {
      p += 2;
      continue;
    }
    if (p[0] == 0xef && p[1] == 0xb8 && p[2] >= 0x80 && p[2] <= 0x8f) {
      p += 2;
      continue;
    }
    if (*p == '\n' || *p == ' ') {
      pend = pend || *p == '\n' ? 2 : 1;
      continue;
    }
    const char *sep = pend == 2 ? "  \xc2\xb7  " : " ";
    size_t sl = pend && k ? strlen(sep) : 0; /* the separator, the byte and the terminator all have to fit */
    if (k + sl + 2 > cap)
      break;
    memcpy(out + k, sep, sl);
    k += sl;
    pend = 0;
    out[k++] = (char)*p;
  }
  out[k] = 0;
}

#ifdef SB_BEST_PURE
int best_dts_mode(void) {
  return 0;
} /* the scoring test: Auto, as the web app scores */
#endif
#ifndef SB_BEST_PURE
/* the preferences from the store into o (best_order_for cleared them) */
static void best_prefs_read(BestOrder *o) {
  best_groups_parse(&o->groups, store_get(BEST_GROUP_KEY, ""));
  o->edition = best_edition_preference(store_get("prefEdition", "none"));
  const char *pr = store_get("prefRes", "auto");
  o->res = !strcmp(pr, "2160") ? 2160 : !strcmp(pr, "1080") ? 1080 : !strcmp(pr, "720") ? 720 : 0;
  const char *pt = store_get("prefStreamType", "both");
  o->stype = !strcmp(pt, "debrid") ? 1 : !strcmp(pt, "p2p") ? 2 : 0;
  unsigned m = 0;
  for (const char *p = store_get("prefQuality", ""); *p;) {
    while (*p == ',' || *p == ' ')
      p++;
    const char *e = p;
    while (*e && *e != ',')
      e++;
    size_t len = (size_t)(e - p);
    while (len && p[len - 1] == ' ')
      len--;
    if (len == 5 && !strncasecmp(p, "remux", 5))
      m |= BEST_Q_REMUX;
    else if (len == 6 && !strncasecmp(p, "bluray", 6))
      m |= BEST_Q_BLURAY;
    else if (len == 3 && !strncasecmp(p, "web", 3))
      m |= BEST_Q_WEB;
    else if (len == 4 && !strncasecmp(p, "hdtv", 4))
      m |= BEST_Q_HDTV;
    p = *e ? e + 1 : e;
  }
  o->qmask = m == 15u ? 0 : m; /* none (or all) ticked: no effect */
}
void best_order_load(BestOrder *o) {
  best_order_for(store_get("autoBestRank", "picture"), store_get("autoBestOrder", ""), o);
  best_prefs_read(o);
}
#if SB_BEST_ON_BY_DEFAULT
/* Android: on until switched off. The first time, the line is measured quietly in the background (as switching it on
   in Settings does); until then the choice assumes a fast line */
static void on_default_speed(int ok, double mbps, void *ud) {
  (void)mbps;
  (void)ud;
  if (ok && !*store_get("autoBest", ""))
    store_set("autoBest", "true");
}
int best_on(void) {
  if (!*store_get("autoBest", "")) {
    static int asked;
    if (!asked && !best_speed_busy()) {
      asked = 1;
      best_caps_probe(NULL, NULL);
      best_speed_run(on_default_speed, NULL);
    }
    return 1;
  }
  return !strcmp(store_get("autoBest", "false"), "true");
}
#else
int best_on(void) {
  return !strcmp(store_get("autoBest", "false"), "true");
}
#endif
int best_first_on(void) {
  return !strcmp(store_get("autoBestMode", "best"), "first");
}
int best_runtime(const cJSON *meta) {
  const cJSON *rt = meta ? cJSON_GetObjectItemCaseSensitive(meta, "runtime") : NULL;
  char b[64] = "";
  if (cJSON_IsString(rt) && rt->valuestring)
    snprintf(b, sizeof b, "%s", rt->valuestring);
  else if (cJSON_IsNumber(rt))
    snprintf(b, sizeof b, "%g", rt->valuedouble);
  return sb_runtime_min(b);
}
int best_dur(const cJSON *meta, const char *type) {
  int d = best_runtime(meta);
  return d ? d : (type && !strcmp(type, "series") ? 45 : 110);
}

/* ---- worker results, handed to the main thread ------------------------------------------------------ */
typedef enum { CAPS_GUESSED, CAPS_PANEL, CAPS_COMPLETE } CapsConfidence;
static pthread_mutex_t mailMu = PTHREAD_MUTEX_INITIALIZER;
static struct {
  int capsReady, dtsCfg, speedReady, speedOk;
  CapsConfidence confidence;
  TvCaps caps;
  double mbps;
} mail;

#if SB_WEBOS
static SoundPath soundPath;
static struct {
  SoundPath reply;
  unsigned replyGen, key;
  int ready, busy, answered;
  unsigned long sub;
  Uint32 subscribedAt, probedAt;
} sound;
static const char *const soundKeys[] = {
  "{\"category\":\"sound\",\"keys\":[\"soundOutput\",\"digitalSoundOutput\",\"eArcSupport\"],\"subscribe\":true}",
  "{\"category\":\"sound\",\"keys\":[\"soundOutput\",\"soundOutputDigital\",\"eArcSupport\"],\"subscribe\":true}",
  "{\"category\":\"sound\",\"keys\":[\"soundOutput\",\"digitalSoundOutput\"],\"subscribe\":true}",
  "{\"category\":\"sound\",\"keys\":[\"soundOutput\",\"soundOutputDigital\"],\"subscribe\":true}",
  "{\"category\":\"sound\",\"keys\":[\"soundOutput\"],\"subscribe\":true}"
};
static int sound_mode(void) {
  const char *mode = store_get("soundSystem", "auto");
  return !strcmp(mode, "receiver") ? SOUND_RECEIVER : !strcmp(mode, "speakers") ? SOUND_SPEAKERS : SOUND_AUTO;
}
static void sound_changed(int invalidate) {
  if (invalidate)
    video_audio_output_changed();
  fprintf(stderr, "[sound] revision=%u output=%s digital=%s eARC=%s formats=%s mask=%u report=%s\n",
          soundPath.revision, sound_reported_output(&soundPath), sound_digital_label(&soundPath),
          sound_earc_label(&soundPath), soundPath.formatsKnown ? "listed" : "unknown",
          sound_path_caps(&soundPath, sound_mode()), invalidate ? "reset" : "unchanged");
}
static void on_sound(const char *payload, void *ud) {
  (void)ud;
  int changed = sound_path_notification(&soundPath, payload);
  sound.answered = changed >= 0;
  if (changed > 0) {
    sound.probedAt = 0;
    sound_changed(1);
  }
}
const SoundPath *best_sound_path(void) {
  return &soundPath;
}
static void *sound_worker(void *arg) {
  char *r = plat_luna_call("luna://com.webos.service.arccontroller/getARCState", "{}", 1500);
  SoundPath p = { 0 };
  sound_path_receiver(&p, r);
  free(r);
  pthread_mutex_lock(&mailMu);
  sound.reply = p;
  sound.replyGen = (unsigned)(uintptr_t)arg;
  sound.ready = 1;
  pthread_mutex_unlock(&mailMu);
  return NULL;
}
static void sound_receiver_reply(const SoundPath *p, unsigned revision) {
  if (revision != soundPath.revision || p->link == SOUND_LINK_UNKNOWN ||
      (soundPath.link == p->link && soundPath.formatsKnown == p->formatsKnown && soundPath.formats == p->formats))
    return;
  /* A first capability list fills in the current route. A different active link
     (or a new set of advertised codecs) can mean a receiver was swapped. */
  int changed = soundPath.link != SOUND_LINK_UNKNOWN &&
                (soundPath.link != p->link || (soundPath.formatsKnown && p->formatsKnown && soundPath.formats != p->formats));
  soundPath.link = p->link;
  soundPath.formatsKnown = p->formatsKnown;
  soundPath.formats = p->formats;
  soundPath.revision++;
  sound_changed(changed);
}
static void sound_tick(void) {
  Uint32 now = SDL_GetTicks();
  if (!sound.answered && sound.key < sizeof soundKeys / sizeof *soundKeys &&
      (!sound.subscribedAt || now - sound.subscribedAt >= 3000)) {
    if (sound.sub)
      plat_luna_cancel(sound.sub);
    sound.subscribedAt = now ? now : 1;
    sound.sub = plat_luna_subscribe("luna://com.webos.settingsservice/getSystemSettings", soundKeys[sound.key++],
                                   on_sound, NULL);
  }
  if (sound.busy) {
    pthread_mutex_lock(&mailMu);
    int ready = sound.ready;
    unsigned gen = sound.replyGen;
    SoundPath p = sound.reply;
    sound.ready = 0;
    pthread_mutex_unlock(&mailMu);
    if (!ready)
      return;
    sound.busy = 0;
    sound_receiver_reply(&p, gen);
  }
  if (soundPath.out < SOUND_OUT_ARC ||
      (sound.probedAt && now - sound.probedAt < (soundPath.link == SOUND_LINK_INACTIVE ? 3000u : 10000u)))
    return;
  pthread_t t;
  sound.probedAt = now ? now : 1;
  if (!pthread_create(&t, NULL, sound_worker, (void *)(uintptr_t)soundPath.revision)) {
    sound.busy = 1;
    pthread_detach(t);
  }
}
#endif
unsigned best_audio_passthrough(void) {
#if SB_WEBOS
  return sound_path_caps(&soundPath, sound_mode());
#else
  return 0;
#endif
}
int best_tv_decodes_audio(void) {
#if SB_WEBOS
  int mode = sound_mode();
  if (mode == SOUND_SPEAKERS || soundPath.out == SOUND_OUT_LOCAL || soundPath.digital == SOUND_DIGITAL_PCM ||
      soundPath.link == SOUND_LINK_INACTIVE)
    return 1;
  if (mode == SOUND_RECEIVER || (soundPath.out >= SOUND_OUT_ARC && soundPath.digital == SOUND_DIGITAL_PASS))
    return 0;
#endif
  return !best_audio_passthrough();
}

/* ---- what the TV can show and decode ---------------------------------------------------------------- */
/* Reprobe older snapshots that treated any nonempty string as HDR/DV support. Keep playback lessons. */
#define CAPS_PROBE_VERSION 1
static TvCaps caps;
static int capsKnown = -1, capsAsking, capsTrusted; /* trusted: kept or handed over, not a guess for this run */
static int capsDtsBase; /* DTS as the TV's config says (or Android's decoders): what playback learned goes over it */
typedef struct {
  void (*cb)(const TvCaps *, void *);
  void *ud;
} CapsWait;
static CapsWait capsWaits[8];
static int nCapsWaits;
const TvCaps *best_caps(void) {
#if SB_CAPS_FROM_ENV
  /* Android: the display's and decoders' answer is ready at start (MainActivity hands it over as SB_TVCAPS), so the
     caps are known before any choice or resume, as the kept caps are on a TV */
  if (capsKnown <= 0 && getenv("SB_TVCAPS")) {
    const char *ov = getenv("SB_TVCAPS"), *p;
    int x;
    TvCaps c = { 1080, 0, 0, 0, 0, 0 };
    if ((p = strstr(ov, "maxRes=")) && sscanf(p + 7, "%d", &x) == 1)
      c.maxRes = x;
    if ((p = strstr(ov, "hdr=")) && sscanf(p + 4, "%d", &x) == 1)
      c.hdr = x;
    if ((p = strstr(ov, "dv=")) && sscanf(p + 3, "%d", &x) == 1)
      c.dv = x;
    if ((p = strstr(ov, "av1=")) && sscanf(p + 4, "%d", &x) == 1)
      c.av1 = x;
    if ((p = strstr(ov, "dts=")) && sscanf(p + 4, "%d", &x) == 1)
      c.dts = x;
    if ((p = strstr(ov, "truehd=")) && sscanf(p + 7, "%d", &x) == 1)
      c.truehd = x;
    if ((p = strstr(ov, ",ac3=")) && sscanf(p + 5, "%d", &x) == 1)
      c.noac3 = !x;
    if ((p = strstr(ov, "eac3=")) && sscanf(p + 5, "%d", &x) == 1)
      c.noeac3 = !x;
    capsDtsBase = c.dts;
    caps = c;
    capsKnown = 1;
    capsTrusted = 1;
    fprintf(stderr, "[best] device: %dp, HDR %d, Dolby Vision %d, AV1 %d, DTS %d, TrueHD %d, AC3 %d, EAC3 %d\n",
            c.maxRes, c.hdr, c.dv, c.av1, c.dts, c.truehd, !c.noac3, !c.noeac3);
  }
#endif
  if (capsKnown < 0) {
    const cJSON *n = store_node("tvCaps2");
    capsKnown = 0;
    double lines = js_num(n, "maxRes", 0);
    int hdr = js_bool(n, "hdr", -1), dv = js_bool(n, "dv", -1);
    if (js_num(n, "probeVersion", 0) == CAPS_PROBE_VERSION && (lines == 1080 || lines == 2160) && hdr >= 0 && dv >= 0) {
      caps.maxRes = (int)lines;
      caps.hdr = hdr;
      caps.dv = dv;
      caps.av1 = js_bool(n, "av1", 0);
      caps.truehd = js_bool(n, "truehd", 0);
      capsKnown = 1;
      capsTrusted = 1;
      capsDtsBase = js_bool(n, "dtsCfg", 0);
    }
  }
  if (capsKnown > 0) { /* what playback learned, each time: a "no" that expires gives the TV's own answer back */
    int l = best_learned("dts");
    caps.dts = l >= 0 ? l : capsDtsBase;
    caps.pass = best_audio_passthrough();
  }
  return capsKnown > 0 ? &caps : NULL;
}
/* the learned flags sit beside the asked ones in tvCaps2 ("dtsLearned", "hlsHevcOk", "dv81Hls", "dv5Hls"): kept when
 * the caps are asked again */
static const char *learned_key(const char *what) {
  return !strcmp(what, "dts") ? "dtsLearned" : what;
}
/* Settings > Audio > DTS sound: "auto" (playback finds out), "convert" (always converted), "off" (the TV plays it) */
int best_dts_mode(void) {
  const char *m = store_get("dtsMode", "auto");
  return !strcmp(m, "convert") ? 1 : !strcmp(m, "off") ? 2 : 0;
}
/* Settings > Playback > Dolby Vision: "auto" (its streams first, Blu-ray copies converted to it), "hdr10" (HDR10
   streams first, nothing converted to Dolby Vision) */
int best_dv_prefer(void) {
  return !strcmp(store_get("dvPrefer", "auto"), "hdr10");
}
/* a "no" counts for 14 days from when it was learned (its "<key>At", seconds), then the TV is tried again (a firmware
   update, or one bad stream taken for the TV's fault); one with no date (from 3.0.14 and before) no longer counts. A
   "yes" is kept */
#define LEARNED_NO_DAYS 14
static void at_key(const char *what, char *out, size_t cap) {
  snprintf(out, cap, "%sAt", learned_key(what));
}
int best_learned(const char *what) {
  const cJSON *n = store_node("tvCaps2"), *v = cJSON_GetObjectItemCaseSensitive(n, learned_key(what));
  if (!cJSON_IsBool(v))
    return -1;
  if (cJSON_IsTrue(v)) /* (a DTS "yes" is no longer learned: one kept from 3.0.14 and before came from 3 s of a track
                          the TV wasn't shown to play, and no longer counts) */
    return strcmp(learned_key(what), "dtsLearned") ? 1 : -1;
  char k[48];
  at_key(what, k, sizeof k);
  const cJSON *at = cJSON_GetObjectItemCaseSensitive(n, k);
  double age = cJSON_IsNumber(at) ? (double)time(NULL) - at->valuedouble : -1e18;
  return age > -86400 && age < LEARNED_NO_DAYS * 86400.0 ? 0 : -1; /* (a clock set back a day or more: tried again) */
}
void best_learn(const char *what, int yes) {
  if (best_learned(what) == !!yes)
    return;
  const cJSON *o = store_node("tvCaps2");
  cJSON *n = cJSON_IsObject(o) ? cJSON_Duplicate(o, 1) : cJSON_CreateObject();
  if (!n)
    return;
  char k[48];
  at_key(what, k, sizeof k);
  cJSON_DeleteItemFromObjectCaseSensitive(n, learned_key(what));
  cJSON_DeleteItemFromObjectCaseSensitive(n, k);
  cJSON_AddBoolToObject(n, learned_key(what), yes != 0);
  if (!yes)
    cJSON_AddNumberToObject(n, k, (double)time(NULL));
  store_set_node("tvCaps2", n);
  if (!strcmp(what, "dts") && capsKnown > 0)
    caps.dts = yes != 0;
  fprintf(stderr, "[best] learned: %s %s\n", what, yes ? "yes" : "no");
}
static const char *const dolbyLessons[] = { "hlsHevcOk", "dv81Hls", "dv5Hls", "dv81Fmp4", "dv5Fmp4",
                                            "dv81Fmp4Atmos", "dv5Fmp4Atmos", "dv81TsAtmos", "dv5TsAtmos" };
static const char *const fmp4Refusals[] = { "dv81Fmp4RefusedAt", "dv5Fmp4RefusedAt" };
void best_fmp4_result(int profile, int yes) {
  const char *lesson = profile == 5 ? "dv5Fmp4" : "dv81Fmp4";
  const char *pending = fmp4Refusals[profile == 5];
  if (yes) {
    store_remove(pending);
    best_learn(lesson, 1);
  } else if (best_learned(lesson) < 0) {
    const cJSON *at = store_node(pending);
    double now = (double)time(NULL);
    double age = cJSON_IsNumber(at) ? now - at->valuedouble : -86400;
    if (age > -86400 && age < LEARNED_NO_DAYS * 86400.0) {
      store_remove(pending);
      best_learn(lesson, 0);
    } else {
      store_set_node(pending, cJSON_CreateNumber(now));
      fprintf(stderr, "[best] %s: first TV refusal\n", lesson);
    }
  }
}
void best_reset_dolby_lessons(void) {
  const cJSON *o = store_node("tvCaps2");
  if (cJSON_IsObject(o)) {
    cJSON *n = cJSON_Duplicate(o, 1);
    if (!n)
      return;
    for (size_t i = 0; i < sizeof dolbyLessons / sizeof *dolbyLessons; i++) {
      char k[48];
      at_key(dolbyLessons[i], k, sizeof k);
      cJSON_DeleteItemFromObjectCaseSensitive(n, dolbyLessons[i]);
      cJSON_DeleteItemFromObjectCaseSensitive(n, k);
    }
    store_set_node("tvCaps2", n);
  }
  for (size_t i = 0; i < sizeof fmp4Refusals / sizeof *fmp4Refusals; i++)
    store_remove(fmp4Refusals[i]);
  fprintf(stderr, "[best] Dolby Vision lessons reset\n");
}
/* Firmware can report flags as booleans, numbers or strings. Unknown (-1) permits a fallback. */
static int tv_flag(const cJSON *obj, const char *key) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
  if (cJSON_IsBool(v))
    return cJSON_IsTrue(v);
  if (cJSON_IsNumber(v) && (v->valuedouble == 0 || v->valuedouble == 1))
    return (int)v->valuedouble;
  const char *s = cJSON_GetStringValue(v);
  if (s && (!strcasecmp(s, "true") || !strcasecmp(s, "on") || !strcmp(s, "1")))
    return 1;
  if (s && (!strcasecmp(s, "false") || !strcasecmp(s, "off") || !strcmp(s, "0")))
    return 0;
  return -1;
}
static const cJSON *tv_configs(const cJSON *reply) {
  return tv_flag(reply, "returnValue") == 0 ? NULL : js_obj(reply, "configs");
}
static int webos_major(void) {
  const char *d = plat_device_name(), *p = d ? strstr(d, "webOS ") : NULL;
  return p ? atoi(p + 6) : 0;
}
static void *caps_worker(void *arg) {
  (void)arg;
  TvCaps c = FALLBACK;
  char *r = plat_luna_call("luna://com.webos.service.tv.systemproperty/getSystemInfo", "{\"keys\":[\"UHD\"]}", 3000);
  cJSON *j = r ? cJSON_Parse(r) : NULL;
  free(r);
  int uhd = tv_flag(j, "returnValue") == 0 ? -1 : tv_flag(j, "UHD");
  if (uhd == 1)
    c.maxRes = 2160;
  cJSON_Delete(j);
  if (uhd < 0) {
    int lines = plat_panel_lines();
    if (lines >= 2160)
      c.maxRes = 2160; /* the service refused or kept quiet: the panel as SDL sees it */
    fprintf(stderr, "[best] no answer on the panel from the TV: %d lines from SDL; asked again next start\n", lines);
  }
  r = plat_luna_call("luna://com.webos.service.config/getConfigs",
                     "{\"configNames\":[\"tv.model.supportHDR\",\"tv.model.supportDolbyVisionHDR\"]}", 3000);
  j = r ? cJSON_Parse(r) : NULL;
  free(r);
  const cJSON *k = tv_configs(j);
  int hdr = tv_flag(k, "tv.model.supportHDR");
  int dv = tv_flag(k, "tv.model.supportDolbyVisionHDR");
  cJSON_Delete(j);
  /* The codecs: the TV's media engine has no query for them (the web asked its browser's canPlayType):
     - DTS: LG decoded it up to the 2019 sets, dropped it in 2020-2022, brought it back on some 2023/24 models only
       and dropped it again in 2025, so the release says nothing. A config key naming DTS is taken where the
       firmware has one (dtsCfg); what playback shows (best_learn) wins over it, and the player tries the TV's own
       decoder while nothing is known.
     - AV1: decoded from the 2020 sets on (webOS 5+), the 4K panels at least; earlier sets have no AV1 at all.
     - TrueHD: these TVs only pass it through to an eARC receiver and are silent without one: never counted.
     A wrong "no" only costs a little score; a wrong "yes" would pick a stream that plays without sound or
     picture, so every doubt is a no. */
  int v = webos_major(), dtsCfg = -1;
  c.dts = 0;
  c.av1 = v >= 6 || (v == 5 && c.maxRes == 2160);
  c.truehd = 0;
  r = plat_luna_call("luna://com.webos.service.config/getConfigs", "{\"configNames\":[\"tv.model.*\"]}", 3000);
  j = r ? cJSON_Parse(r) : NULL;
  free(r);
  k = tv_configs(j);
  /* Fill gaps from the wildcard query without overriding explicit negatives. */
  if (hdr < 0)
    hdr = tv_flag(k, "tv.model.supportHDR");
  if (dv < 0)
    dv = tv_flag(k, "tv.model.supportDolbyVisionHDR");
  c.hdr = hdr == 1;
  c.dv = dv == 1;
  if (cJSON_IsObject(k)) {
    const cJSON *e;
    cJSON_ArrayForEach(e, k) {
      if (!e->string || !cJSON_IsBool(e))
        continue; /* tv.model.supportDTS and the like, on firmware that has one */
      char lk[96];
      size_t q = 0;
      for (; e->string[q] && q + 1 < sizeof lk; q++)
        lk[q] = (char)(e->string[q] >= 'A' && e->string[q] <= 'Z' ? e->string[q] + 32 : e->string[q]);
      lk[q] = 0;
      if (strstr(lk, "dts") && !strstr(lk, "pass") && !strstr(lk, "spdif")) {
        dtsCfg = cJSON_IsTrue(e);
        fprintf(stderr, "[best] the TV's config: %s %s\n", e->string, dtsCfg ? "true" : "false");
      }
    }
  }
  cJSON_Delete(j);
  c.dts = dtsCfg == 1; /* what playback learned is applied on the main thread (caps_landed) */
  const char *ov = getenv("SB_TVCAPS"); /* testing: SB_TVCAPS="maxRes=2160,hdr=1,dv=1,av1=0,dts=1,truehd=0" */
  if (ov) {
    int x;
    const char *p;
    if ((p = strstr(ov, "maxRes=")) && sscanf(p + 7, "%d", &x) == 1)
      c.maxRes = x;
    if ((p = strstr(ov, "hdr=")) && sscanf(p + 4, "%d", &x) == 1)
      c.hdr = x;
    if ((p = strstr(ov, "dv=")) && sscanf(p + 3, "%d", &x) == 1)
      c.dv = x;
    if ((p = strstr(ov, "av1=")) && sscanf(p + 4, "%d", &x) == 1)
      c.av1 = x;
    if ((p = strstr(ov, "dts=")) && sscanf(p + 4, "%d", &x) == 1)
      c.dts = x;
    if ((p = strstr(ov, "truehd=")) && sscanf(p + 7, "%d", &x) == 1)
      c.truehd = x;
  }
  fprintf(stderr, "[best] TV: %dp, HDR %d, Dolby Vision %d, AV1 %d, DTS %d, TrueHD %d (webOS %d)\n", c.maxRes, c.hdr,
          c.dv, c.av1, c.dts, c.truehd, v);
  pthread_mutex_lock(&mailMu);
  mail.caps = c;
  mail.confidence = uhd < 0 ? CAPS_GUESSED : hdr < 0 || dv < 0 ? CAPS_PANEL : CAPS_COMPLETE;
  mail.dtsCfg = dtsCfg;
  mail.capsReady = 1;
  pthread_mutex_unlock(&mailMu);
  return NULL;
}
void best_caps_probe(void (*cb)(const TvCaps *c, void *ud), void *ud) {
  if (best_caps()) {
    if (cb)
      cb(&caps, ud);
    return;
  }
  if (cb && nCapsWaits < 8) {
    capsWaits[nCapsWaits].cb = cb;
    capsWaits[nCapsWaits].ud = ud;
    nCapsWaits++;
  }
  if (capsAsking)
    return;
  capsAsking = 1;
  pthread_t t;
  if (pthread_create(&t, NULL, caps_worker, NULL)) {
    capsAsking = 0;
    caps_worker(NULL);
    return;
  }
  pthread_detach(t);
}
static void caps_landed(const TvCaps *c, CapsConfidence confidence, int dtsCfg) {
  caps = *c;
  capsKnown = 1;
  capsTrusted = confidence != CAPS_GUESSED; /* A known resolution is enough for early autoplay. */
  capsAsking = 0;
  capsDtsBase = c->dts; /* (what playback learned goes over it in best_caps) */
  if (confidence == CAPS_COMPLETE) {
    cJSON *n = cJSON_CreateObject();
    cJSON_AddNumberToObject(n, "probeVersion", CAPS_PROBE_VERSION);
    cJSON_AddNumberToObject(n, "maxRes", c->maxRes);
    cJSON_AddBoolToObject(n, "hdr", c->hdr);
    cJSON_AddBoolToObject(n, "dv", c->dv);
    cJSON_AddBoolToObject(n, "av1", c->av1);
    cJSON_AddBoolToObject(n, "truehd", c->truehd);
    if (dtsCfg >= 0)
      cJSON_AddBoolToObject(n, "dtsCfg", dtsCfg);
    /* what playback taught stays */
    for (size_t i = 0; i <= sizeof dolbyLessons / sizeof *dolbyLessons; i++) {
      const char *key = i ? dolbyLessons[i - 1] : "dtsLearned";
      int v = best_learned(key); /* (an expired "no" is dropped) */
      if (v >= 0)
        cJSON_AddBoolToObject(n, key, v);
      if (v == 0) { /* with the day it was learned */
        char k[48];
        at_key(key, k, sizeof k);
        const cJSON *at = cJSON_GetObjectItemCaseSensitive(store_node("tvCaps2"), k);
        if (cJSON_IsNumber(at))
          cJSON_AddNumberToObject(n, k, at->valuedouble);
      }
    }
    store_set_node("tvCaps2", n);
  }
  best_caps(); /* what playback learned over the TV's answer, for the waiting ones too */
  int nw = nCapsWaits;
  CapsWait w[8];
  memcpy(w, capsWaits, sizeof w);
  nCapsWaits = 0;
  for (int i = 0; i < nw; i++)
    w[i].cb(&caps, w[i].ud);
}

/* ---- the line: three downloads for 7 s, the first second left out (connections still opening) ---------- */
#define SPEED_URL "https://speed.cloudflare.com/__down?bytes=50000000"
#define WARM_MS 1000
#define END_MS 7000
static struct {
  volatile int stop;
  Uint32 t0;
  long long bytes;
  pthread_mutex_t mu;
} SP = { 0, 0, 0, PTHREAD_MUTEX_INITIALIZER };
static int speedBusy;
static double speedAt;
static void (*speedCb)(int, double, void *);
static void *speedUd;
static volatile int speedDropped;
static int speed_sink(const unsigned char *p, size_t n, void *ud) {
  (void)p;
  (void)ud;
  Uint32 el = SDL_GetTicks() - SP.t0;
  if (SP.stop || el >= END_MS)
    return 0;
  if (n && el >= WARM_MS) {
    pthread_mutex_lock(&SP.mu);
    SP.bytes += (long long)n;
    pthread_mutex_unlock(&SP.mu);
  }
  return 1;
}
static void *speed_one(void *arg) {
  (void)arg;
  for (;;) {
    Uint32 el = SDL_GetTicks() - SP.t0;
    if (SP.stop || el >= END_MS)
      break;
    int st = net_stream_sync(SPEED_URL, (int)(END_MS - el) + 300, speed_sink, NULL);
    el = SDL_GetTicks() - SP.t0;
    if (st <= 0 || SP.stop || el >= END_MS - 500)
      break;
  } /* a download that finished early: another one */
  return NULL;
}
static void *speed_boss(void *arg) {
  (void)arg;
  pthread_t w[3];
  int nw = 0;
  for (int i = 0; i < 3; i++)
    if (!pthread_create(&w[nw], NULL, speed_one, NULL))
      nw++;
  while (!SP.stop && SDL_GetTicks() - SP.t0 < END_MS)
    SDL_Delay(20);
  Uint32 now = SDL_GetTicks();
  SP.stop = 1;
  for (int i = 0; i < nw; i++)
    pthread_join(w[i], NULL);
  double secs = fmax(0.5, ((double)((now - SP.t0) < END_MS ? (now - SP.t0) : END_MS) - WARM_MS) / 1000),
         mbps = floor(SP.bytes * 8 / secs / 1e5 + 0.5) / 10;
  fprintf(stderr, "[best] speed: %.1f Mbps (%lld bytes in %.1f s)%s\n", mbps, SP.bytes, secs,
          speedDropped ? ", cancelled" : "");
  pthread_mutex_lock(&mailMu);
  mail.speedOk = SP.bytes > 0 && mbps > 0;
  mail.mbps = mbps;
  mail.speedReady = 1;
  pthread_mutex_unlock(&mailMu);
  return NULL;
}
double best_speed_live(void) { /* the speed so far, once the first second has passed */
  if (!speedBusy)
    return 0;
  Uint32 el = SDL_GetTicks() - SP.t0;
  if (el < WARM_MS + 400)
    return 0;
  if (el > END_MS)
    el = END_MS;
  pthread_mutex_lock(&SP.mu);
  long long by = SP.bytes;
  pthread_mutex_unlock(&SP.mu);
  return by * 8.0 / ((el - WARM_MS) / 1000.0) / 1e6;
}
double best_net_mbps(void) {
  return atof(store_get("netMbps", "0"));
}
int best_speed_busy(void) {
  return speedBusy;
}
double best_speed_since(void) {
  return speedBusy ? app_now() - speedAt : -1;
}
void best_speed_run(void (*cb)(int, double, void *), void *ud) {
  if (speedBusy)
    return;
  speedBusy = 1;
  speedAt = app_now();
  speedCb = cb;
  speedUd = ud;
  speedDropped = 0;
  SP.stop = 0;
  SP.bytes = 0;
  SP.t0 = SDL_GetTicks();
  pthread_t t;
  if (pthread_create(&t, NULL, speed_boss, NULL)) {
    speedBusy = 0;
    if (cb)
      cb(0, 0, ud);
    return;
  }
  pthread_detach(t);
}
void best_speed_cancel(void) {
  if (!speedBusy)
    return;
  speedDropped = 1;
  SP.stop = 1;
}
static void speed_landed(int ok, double mbps) {
  speedBusy = 0;
  if (speedDropped)
    return;
  if (ok) {
    char b[32];
    snprintf(b, sizeof b, "%.1f", mbps);
    size_t n = strlen(b);
    if (n > 2 && !strcmp(b + n - 2, ".0"))
      b[n - 2] = 0;
    store_set("netMbps", b);
    snprintf(b, sizeof b, "%.0f", (double)time(NULL) * 1000);
    store_set("netAt", b);
  }
  if (speedCb)
    speedCb(ok, mbps, speedUd);
}

/* ---- choosing for Play ------------------------------------------------------------------------------- */
/* The player's title art comes up at once and stays while the addons answer. All answered: chosen at once; some
   still answering: up to 12 s for them (most answer in 1-3 s, debrid aggregators give their own sources in
   7-15 s), then the best of what came, or, with nothing usable yet, up to 30 s. One quiet line says what it
   waits for.
   Settings > Playback > Automatic pick > "First in the addon's list" (autoBestMode "first") ranks nothing: the pick is
   the first playable stream of the first addon, in the account's addon order (the order of the streams list), that
   has one, and within that addon the order it returned (the addon's own sorting and filtering stand, the language
   ordering of the list is not applied). Playable means only that the stream can work at all: it has an address
   (not an "open on another device" link), it is not an addon's rate-limit notice, it is not P2P on a build without
   the engine and it did not just fail. Cams,
   uncached files, thin swarms, a picture above the panel and a line too slow are NOT reasons to pass a stream
   over: the addon put it there. Here the pick is made as soon as every addon before the first one with a playable
   stream has answered; the addons after it are not waited for. An earlier addon that is still out holds the
   pick back until it answers or the 12 s run out, then the first playable stream of what came wins.
   Ranked mode only: sooner than that, but only for a pick that could hardly be bettered (best_pick_is_ideal: the
   panel's own resolution, direct, carried by the measured line, sound and wanted language fine) once
   BEST_EARLY_GRACE seconds have passed since a stream first became usable, so the other quick addons are still
   heard. A pick short of that, or any doubt (caps only guessed, line never measured, runtime not known), waits
   exactly as above: the 12 s and 30 s limits do not move. */
#define BEST_EARLY_GRACE 1.5 /* s from the first usable answer to the earliest early pick */
static unsigned long long skipped[24];
static int nSkipped;
static unsigned long long url_hash(const char *u) {
  unsigned long long h = 1469598103934665603ull;
  for (; *u; u++) {
    h ^= (unsigned char)*u;
    h *= 1099511628211ull;
  }
  return h;
}
void best_skip(const char *url) {
  if (url && *url)
    skipped[nSkipped++ % 24] = url_hash(url);
}
void best_unskip(const char *url) {
  unsigned long long h = url_hash(url);
  for (int i = 0; i < 24; i++)
    if (skipped[i] == h)
      skipped[i] = 0;
}
int best_was_skipped(const Stream *s) {
  unsigned long long h = url_hash(s->url);
  for (int i = 0; i < nSkipped && i < 24; i++)
    if (skipped[i] == h)
      return 1;
  return 0;
}
static struct {
  unsigned tok, request;
  int on, done, fin, wait, said3, t12, t30, dur, durKnown, first, hasUse, tGrace;
  int waitingCaps, waitAll;
  double t0, useAt; /* useAt: when a stream was first usable (hasUse) */
  char type[16], vid[80];
  BestLangs langs;
  unsigned langVersion;
  BestOrder ord; /* the ranking order of this choice, fixed when it starts (the setting may change meanwhile) */
  int hasLang; /* a rated stream names the wanted language (tier 0, or 1 with a second language) */
  int noLangList; /* autoBestNoLang "list": no stream in the wanted language is not played, the list is shown */
  int *place, placeCap; /* each stream of all: its addon's place in the account's addon order */
  Stream *all;
  BestFirst fs; /* "first" mode: the one candidate kept and the addons that have answered */
  int n, cap;
  int graceScanned, ranked, winner, skipRevision;
  TvCaps rankCaps;
  int rankNoAtmos;
  double rankMbps;
  BestRate rank;
  int (*prefer)(const Stream *s);
  int episodeRank;
  BestStatusCb status;
  BestDoneCb cb;
  void *ud;
} F;
static void flow_end(void) {
  sb_streams_cancel(F.request);
  F.request = 0;
  F.on = 0;
  free(F.all);
  free(F.place);
  F.all = NULL;
  F.place = NULL;
  F.n = F.cap = F.placeCap = 0;
}
static void say(void) {
  if (!F.on || F.fin || !F.status)
    return;
  int slow = F.wait > 0 && app_now() - F.t0 > 2.8;
  char t[256], n[16]; /* only when it takes a while: some addons are slow */
  size_t k = snprintf(t, sizeof t, "%s",
                      F.prefer ? T("Finding the closest source\xe2\x80\xa6") : T("Choosing the best stream"));
  if (F.n) {
    snprintf(n, sizeof n, "%d", F.n);
    k += snprintf(t + k, sizeof t - k, "  \xc2\xb7  %s", T1("{n} found", "n", n));
  }
  if (slow && k < sizeof t) {
    snprintf(n, sizeof n, "%d", F.wait);
    snprintf(t + k, sizeof t - k, "  \xc2\xb7  %s",
             F.wait == 1 ? T("waiting for 1 addon") : T1("waiting for {n} addons", "n", n));
  }
  F.status(t, F.ud);
}
/* "First in the addon's list": a stream that cannot work at all is not a candidate: an addon's rate-limit notice, a P2P
   stream on a build without the P2P engine, one that just failed (the stream's address is also checked by
   best_first_offer); ranked mode checks the same */
_Static_assert(ADDONS_MAX <= BEST_FIRST_ADDONS, "BestFirst must have a place for every addon");
static int first_usable_and_fresh(const Stream *s) {
  if (sb_stream_is_limit(s) || best_was_skipped(s))
    return 0;
  if (is_p2p(s))
    return F.ord.stype != 1 && !sb_debrid_only() && p2p_available();
  return 1;
}
/* An early pick (best_pick_is_ideal: the panel's resolution, the wanted language, a direct stream) can hardly be
   bettered only for the presets: the web app's score and the language preset. A custom order (the addon criterion
   included) always waits for every addon or the timeout */
static int order_allows_early(const BestOrder *o, int groupPref) {
  if (o->stype == 2)
    return 0; /* P2P preferred: a debrid stream is never ideal. */
  if (o->groups.n && groupPref < 0)
    return 0;
  for (int i = 0; groupPref == 0 && i < o->groups.n; i++)
    if (o->groups.entries[i].pref > 0)
      return 0; /* A later addon may offer a preferred group within the usual window. */
  if (o->picture || !o->n)
    return 1;
  BestOrder lang;
  best_order_parse("lang,res,quality,size,direct,addon", &lang);
  return o->n == lang.n && !memcmp(o->c, lang.c, sizeof(int) * (size_t)lang.n);
}
/* Only next-episode choices use this ordering. A named primary or fallback audio
   match outranks continuity. Within one language keep the pack, then the release.
   Unknown languages leave the usual ranking intact for otherwise equal files. */
static int episode_rank(const Stream *s, int tier) {
  if (!F.prefer)
    return 0;
  return (tier == 0 ? 8 : tier == 1 ? 4 : 0) + F.prefer(s);
}
static int wait_episode(double elapsed, int force) {
  if (!F.prefer || F.done || force || elapsed >= 12)
    return 0;
  int definitive = F.langs.pri[0] && best_lang_known(F.langs.pri) ? 11 : 3;
  return F.episodeRank != definitive;
}
static void decide(int force) {
  if (!F.on || F.fin || (F.waitingCaps && !F.t30))
    return;
  /* A final result or the existing 30 s watchdog releases every pick mode,
     including first-in-list and an exact match for the previous episode. */
  if (F.waitAll && !F.done && !F.t30)
    return;
  double now = app_now(), el = now - F.t0;
  BestRate r;
  const Stream *b;
  if (F.first) {
    if (wait_episode(el, force))
      return;
    int at = 0;
    b = best_first_ready(&F.fs, F.done || force || el >= 12 || F.prefer, &at);
    if (b && !sb_playback_allows(b))
      b = NULL;
    if (b) {
      memset(&r, 0, sizeof r);
      if (!best_rate(b, NULL, -1, F.dur, &r)) { /* (left out by the scoring: said by its addon's name) */
        memset(&r, 0, sizeof r);
        snprintf(r.sum, sizeof r.sum, "%s", b->addon);
      }
      r.s = b;
      fprintf(stderr, "[best] first in addon %d's list\n", at + 1);
    }
  } else {
    int channel = !strcmp(F.type, "tv");
    /* A cold original-language lookup may finish while providers are answering.
       Re-score all retained candidates together, without delaying playback. */
    if (!channel && F.langVersion != audiolang_version()) {
      BestLangs current;
      audiolang_langs(F.type, F.vid, &current);
      F.langVersion = audiolang_version();
      if (!best_langs_eq(&F.langs, &current)) {
        F.langs = current;
        F.ranked = F.graceScanned = 0;
      }
    }
    int early = !F.prefer && !F.done && !force && el < 12;
    double mbps = best_net_mbps();
    const TvCaps *c = best_caps();
    const BestOrder *savedOrd = curOrd;
    const BestLangs *saved = curLangs;
    curLangs = &F.langs;
    curOrd = &F.ord;
    if (early && !F.hasUse) {
      /* Start grace at the first usable reply, even if the speed measurement is still running. */
      for (; F.graceScanned < F.n; F.graceScanned++) {
        const Stream *s = &F.all[F.graceScanned];
        if (s->url[0] && first_usable_and_fresh(s) && rate(s, c ? c : &FALLBACK, mbps, F.dur, NULL, NULL)) {
          F.hasUse = 1;
          F.useAt = now;
          break;
        }
      }
    }
    if (early && (!F.hasUse || now - F.useAt < BEST_EARLY_GRACE || !c ||
                  (!channel && (!capsTrusted || !isfinite(mbps) || mbps <= 0)))) {
      curLangs = saved;
      curOrd = savedOrd;
      return;
    }
    FmtFactsInput setup = fmtfacts_setup(F.dur, F.langs.pri);
    setup.audioFallback = F.langs.fb;
    TvCaps panel = c ? *c : FALLBACK;
    panel.pass = setup.pass;
    c = &panel;
    if (F.ranked && (F.rankMbps != mbps || memcmp(&F.rankCaps, c, sizeof *c) ||
                     F.rankNoAtmos != setup.noAtmos || F.skipRevision != nSkipped))
      F.ranked = 0;
    if (!F.ranked) {
      F.rankCaps = *c;
      F.rankNoAtmos = setup.noAtmos;
      F.rankMbps = mbps;
      F.skipRevision = nSkipped;
      F.winner = -1;
      F.episodeRank = 0;
      F.hasLang = 0;
    }
    /* Reallocation can move the streams. The index survives and supplies the current pointer. */
    F.rank.s = F.winner >= 0 ? &F.all[F.winner] : NULL;
    for (; F.ranked < F.n; F.ranked++) {
      const Stream *s = &F.all[F.ranked];
      BestRate candidate;
      if (s->url[0] && first_usable_and_fresh(s) && rate(s, c, mbps, F.dur, &candidate, &setup)) {
        candidate.place = F.ranked < F.placeCap ? F.place[F.ranked] : 0;
        if (candidate.tier == 0 || candidate.tier == 1)
          F.hasLang = 1;
        int priority = episode_rank(s, candidate.tier);
        if (priority > F.episodeRank || (priority == F.episodeRank && better_by(&candidate, &F.rank, &F.ord))) {
          F.episodeRank = priority;
          F.rank = candidate;
          F.winner = F.ranked;
        }
      }
    }
    curLangs = saved;
    curOrd = savedOrd;
    if (wait_episode(el, force))
      return;
    r = F.rank;
    b = r.s;
    if (early) {
      if (b && F.ord.picture && F.ord.edition > 0 && !strcmp(F.type, "movie") && !(r.edition & F.ord.edition))
        return; /* give later addons a chance within the usual timeout */
      if (!order_allows_early(&F.ord, b ? r.groupPref : 0))
        return;
      if (channel) {
        /* Live channels have neither file size nor runtime. Require a playable HTTP
           reply and still wait when a requested language or custom rule is missing. */
        char label[2048];
        if (!b || is_p2p(b) || (strncmp(b->url, "http://", 7) && strncmp(b->url, "https://", 8)) ||
            r.mute || r.weak || !qok_of(&r, qmask_of(&F.ord)) ||
            (r.tier > 0 && (r.tier != 2 || F.noLangList || audio_named(b, &F.langs, label, sizeof label, NULL))))
          return;
      } else if (!F.durKnown || !ideal_ord(&r, c, mbps, &F.langs, &F.ord))
        return;
      fprintf(stderr, "[best] early pick after %.1f s, %d streams so far\n", el, F.n);
    }
  }
  if (!b) {
    if (!F.done && el < 30)
      return;
    F.fin = 1;
    BestDoneCb cb = F.cb;
    void *ud = F.ud;
    fprintf(stderr, "[best] nothing suits this TV (%d streams)\n", F.n);
    flow_end();
    if (cb)
      cb(NULL, NULL, ud);
    return;
  }
  /* No stream names the wanted language and the user would rather choose (autoBestNoLang "list"): nothing is played.
     Only here, on the final choice (an early pick has tier 0, so it never gets this far), and only when NO rated
     stream names it (F.hasLang), not when the winner just is not in it */
  if (!F.first && F.noLangList && F.langs.pri[0] && best_lang_known(F.langs.pri)) {
    if (!F.hasLang) {
      BestRate none;
      memset(&none, 0, sizeof none);
      const char *nm = subs_lang_name(F.langs.pri);
      snprintf(none.sum, sizeof none.sum, "%s",
               T1("No stream in {lang}. Pick one from the list", "lang", nm ? T(nm) : F.langs.pri));
      F.fin = 1;
      BestDoneCb cb = F.cb;
      void *ud = F.ud;
      fprintf(stderr, "[best] no stream in %s (%d streams): the list\n", F.langs.pri, F.n);
      flow_end();
      if (cb)
        cb(NULL, &none, ud);
      return;
    }
  }
  F.fin = 1;
  fprintf(stderr, "[best] kind=%s mode=%s waitAll=%d wait=%.0fms complete=%d seen=%d res=%d p2p=%d audioTier=%d "
                  "weak=%d groupPref=%d need=%.1fMbps knownSize=%d\n",
          !strcmp(F.type, "tv") ? "live" : !strcmp(F.type, "movie") ? "movie" :
          !strcmp(F.type, "series") ? "series" : "other",
          F.first ? "first" : "ranked", F.waitAll, el * 1000, F.done, F.n, r.res, b->p2p,
          F.first ? -1 : r.tier, r.weak, r.groupPref, r.need, r.sized);
  sb_streams_warm_clear();
  Stream pick = *b;
  if (!F.first)
    group_summary(&r, &F.ord);
  if (F.status)
    F.status(r.sum, F.ud);
  r.s = &pick;
  BestDoneCb cb = F.cb;
  void *ud = F.ud;
  flow_end();
  if (cb)
    cb(&pick, &r, ud);
}
static void on_part(StreamGroup *g, int gi, void *ud) {
  if (F.on && !F.fin && (unsigned)(uintptr_t)ud == F.tok) {
    g->n = best_hide_filter(g->items, g->n, NULL); /* a source in another audio language is never a candidate */
    if (F.first) {
      if (!F.prefer)
        best_first_offer(&F.fs, g->items, g->n, gi, first_usable_and_fresh);
      else {
        best_first_answered(&F.fs, gi);
        for (int i = 0; i < g->n; i++) {
          const Stream *s = &g->items[i];
          if (!s->url[0] || !first_usable_and_fresh(s))
            continue;
          int priority = episode_rank(s, best_lang_tier(s, &F.langs));
          if (!F.fs.have || priority > F.episodeRank || (priority == F.episodeRank && gi < F.fs.at)) {
            F.episodeRank = priority;
            F.fs.pick = *s;
            F.fs.at = gi;
            F.fs.have = 1;
          }
        }
      }
      if (g->n > 0 && g->n <= INT_MAX - F.n)
        F.n += g->n;
    } else if (g->n > 0 && g->n <= INT_MAX - F.n) {
      int need = F.n + g->n;
      if (need > F.cap) {
        /* the streams and their places grow together: both or neither (the capacities stay equal) */
        int cap = need <= INT_MAX / 2 ? need * 2 : need;
        Stream *all = (size_t)cap <= SIZE_MAX / sizeof *all ? realloc(F.all, (size_t)cap * sizeof *all) : NULL;
        if (all)
          F.all = all; /* (the old block is gone; its contents are kept, so the old capacity still holds) */
        int *pl = all ? realloc(F.place, (size_t)cap * sizeof *pl) : NULL;
        if (pl)
          F.place = pl;
        if (all && pl)
          F.cap = F.placeCap = cap;
      }
      if (need <= F.cap && need <= F.placeCap) {
        memcpy(F.all + F.n, g->items, (size_t)g->n * sizeof *g->items);
        for (int i = 0; i < g->n; i++)
          F.place[F.n + i] = gi; /* (the addon's place: ties between equal streams go to the earlier addon) */
        F.n = need;
      }
    }
    say();
    decide(0);
  }
  free(g->items); /* the part's streams belong to whoever receives them */
}
static void on_ans(int pending, int count, int idx, void *ud) {
  (void)count;
  if (!F.on || (unsigned)(uintptr_t)ud != F.tok)
    return;
  F.wait = pending;
  if (F.on && !F.fin)
    best_first_answered(&F.fs, idx); /* an addon with nothing to show also counts as answered */
  say();
  if (F.first)
    decide(0); /* an earlier addon that answered empty may free the pick of a later one */
}
static void on_done(int total, void *ud) {
  (void)total;
  if ((unsigned)(uintptr_t)ud != F.tok || !F.on)
    return;
  F.done = 1;
  decide(1);
}
unsigned best_choose(const char *type, const char *vid, int durMin, BestStatusCb status, BestDoneCb done, void *ud) {
  return best_choose_preferred(type, vid, durMin, status, done, ud, NULL);
}
unsigned best_choose_preferred(const char *type, const char *vid, int durMin, BestStatusCb status, BestDoneCb done,
                               void *ud, int (*prefer)(const Stream *s)) {
  static unsigned tokN;
  flow_end();
  memset(&F, 0, sizeof F);
  audiolang_langs(type, vid, &F.langs);
  F.langVersion = audiolang_version();
  F.first = best_first_on();
  F.waitAll = !strcmp(store_get("autoBestWaitAll", "false"), "true");
  best_order_load(&F.ord);
  if (type && !strcmp(type, "tv"))
    F.ord.groups.n = 0;
  F.noLangList = !strcmp(store_get("autoBestNoLang", "play"), "list");
  F.tok = ++tokN;
  F.on = 1;
  F.wait = -1;
  F.t0 = app_now();
  F.durKnown = durMin > 0;
  F.dur = F.durKnown ? durMin : type && !strcmp(type, "series") ? 45 : 110;
  F.prefer = prefer;
  F.status = status;
  F.cb = done;
  F.ud = ud;
  snprintf(F.type, sizeof F.type, "%s", type);
  snprintf(F.vid, sizeof F.vid, "%s", vid);
  unsigned tok = F.tok;
  say();
  /* Ask while the TV reports its capabilities, joining the detail listing when it is already underway. */
  F.waitingCaps = best_caps() == NULL;
  unsigned request = sb_streams_ex(F.type, F.vid, on_part, on_done, on_ans, (void *)(uintptr_t)tok);
  if (F.on && F.tok == tok)
    F.request = request;
  if (F.on && F.tok == tok && F.waitingCaps)
    best_caps_probe(NULL, NULL);
  return F.on && F.tok == tok ? tok : 0;
}
void best_choose_cancel(unsigned tok) {
  if (F.on && F.tok == tok)
    flow_end();
}

void best_tick(void) {
  static unsigned frame;
  if (frame == app_frame() && frame)
    return;
  frame = app_frame(); /* safe to call from more than one place */
#if SB_WEBOS
  sound_tick();
#endif
  int cr = 0, ccfg = -1, sr = 0, sok = 0;
  CapsConfidence confidence = CAPS_GUESSED;
  TvCaps c;
  double mb = 0;
  pthread_mutex_lock(&mailMu);
  if (mail.capsReady) {
    cr = 1;
    c = mail.caps;
    confidence = mail.confidence;
    ccfg = mail.dtsCfg;
    mail.capsReady = 0;
  }
  if (mail.speedReady) {
    sr = 1;
    sok = mail.speedOk;
    mb = mail.mbps;
    mail.speedReady = 0;
  }
  pthread_mutex_unlock(&mailMu);
  if (cr) {
    caps_landed(&c, confidence, ccfg);
    if (F.on && (F.waitingCaps || F.tGrace)) {
      F.waitingCaps = 0;
      decide(F.done || F.t30);
    }
  }
  if (sr) {
    speed_landed(sok, mb);
    if (sok && F.on && F.tGrace)
      decide(0); /* the line was measured after the grace ended: an ideal pick already in goes now */
  }
  if (F.on) {
    double el = app_now() - F.t0;
    if (!F.said3 && el >= 3) {
      F.said3 = 1;
      say();
    }
    if (F.on && F.hasUse && !F.tGrace && app_now() - F.useAt >= BEST_EARLY_GRACE) {
      F.tGrace = 1; /* the grace is over: an ideal pick that came meanwhile goes now, not at the next answer */
      decide(0);
    }
    if (F.on && !F.t12 && el >= 12.1) {
      F.t12 = 1;
      decide(0);
    }
    if (F.on && !F.t30 && el >= 30.1) {
      F.t30 = 1;
      decide(1);
    }
  }
}
#endif
