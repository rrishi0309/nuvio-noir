/* Shared by Streams and the player's Sources tray. Only the detail view
   renders the original multiline addon payload. */
#ifndef SB_SOURCE_LABEL_H
#define SB_SOURCE_LABEL_H
#include "core/fmtfacts.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef struct {
  char name[256], badges[220], caption[176];
  char size[24], bitrate[24], resolution[16];
  unsigned edition;
  int dv, atmos; /* advertised formats, not confirmation of the active playback route */
} SourceLabel;

/* Compact only a technical filename with a distinct trailing release
   group. Preserve edition names, episode numbers and unfamiliar words. */
static inline int source_compact(const FmtFacts *f, char *out, size_t cap) {
  const char *end = strrchr(f->release, '-');
  if (!end || !*f->source || !*f->labelAudio || f->res.state != FMT_EXACT)
    return 0;
  const char *group = end + 1;
  size_t len = strlen(group);
  if (len < 3 || len > 24 || strspn(group, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") != len)
    return 0;
  static const char *const terms[] = {
    "2160p", "1080p", "720p", "4K", "UHD", "WEB-DL", "WEBRip", "BluRay", "BDRemux", "Remux",
    "HEVC", "H265", "x265", "AVC", "H264", "x264", "AV1", "DV", "DoVi", "P5", "P7", "P8",
    "HDR10+", "HDR10", "HDR", "DDP5.1", "DDP7.1", "EAC3", "TrueHD", "Atmos", "5.1", "7.1", "AAC2.0"
  };
  const char *s = f->release;
  int web = 0, resolution = 0;
  while (s < end) {
    size_t n = (size_t)(end - s), stop = strcspn(s, " ");
    if (stop < n)
      n = stop;
    if (s == f->release && n == 4 && (s[0] == '1' || s[0] == '2') && strspn(s, "0123456789") == 4) {
      s += n + 1;
      continue;
    }
    size_t i = 0;
    while (i < sizeof terms / sizeof *terms && (strlen(terms[i]) != n || strncasecmp(terms[i], s, n)))
      i++;
    if (i == sizeof terms / sizeof *terms)
      return 0;
    resolution |= !strcasecmp(terms[i], "4K") || (n > 1 && terms[i][n - 1] == 'p' &&
                                                   strspn(terms[i], "0123456789") == n - 1);
    web |= !strcmp(terms[i], "WEB-DL");
    s += n + 1;
  }
  if (!resolution)
    return 0;
  snprintf(out, cap, "%s%s%s · %s", web ? "WEB-DL" : f->source, *f->codec ? " · " : "", f->codec, group);
  return 1;
}

static inline void source_label(SourceLabel *row, const Stream *s, const FmtFactsInput *in, int prediction) {
  FmtFacts f;
  fmtfacts(s, in, &f);
  if (prediction)
    fmtfacts_badges(&f, row->badges, sizeof row->badges);
  else
    fmtfacts_source_badges(&f, row->badges, sizeof row->badges);
  const char *name = *f.release ? f.release : *f.addon ? f.addon : s->name;
  if (!source_compact(&f, row->name, sizeof row->name))
    snprintf(row->name, sizeof row->name, "%.*s", (int)strcspn(name, "\r\n"), name);
  snprintf(row->size, sizeof row->size, "%s", f.size);
  snprintf(row->bitrate, sizeof row->bitrate, "%s", f.bitrate);
  snprintf(row->resolution, sizeof row->resolution, "%.15s", f.res.state == FMT_EXACT ? f.res.text : "");
  row->dv = !strncmp(f.labelRange, "DV", 2) || strstr(f.labelRange, "Dolby Vision") != NULL;
  row->atmos = strstr(f.labelAudio, "Atmos") != NULL;
  row->edition = best_edition(s);
  const char *addon = strcmp(row->name, f.addon) ? f.addon : "";
  snprintf(row->caption, sizeof row->caption, "%s%s%s%s%s", addon, *addon && *f.size ? " · " : "", f.size,
           (*addon || *f.size) && *f.languages ? " · " : "", f.languages);
}
#endif
