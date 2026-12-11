/* Shared by Streams and the player's Sources tray. Only the detail view
   renders the original multiline addon payload. */
#ifndef SB_SOURCE_LABEL_H
#define SB_SOURCE_LABEL_H
#include "core/fmtfacts.h"
#include <stdio.h>
#include <string.h>

typedef struct {
  char name[256], badges[220], caption[160];
} SourceLabel;

static inline void source_label(SourceLabel *row, const Stream *s, const FmtFactsInput *in) {
  FmtFacts f;
  fmtfacts(s, in, &f);
  fmtfacts_badges(&f, row->badges, sizeof row->badges);
  const char *name = *f.release ? f.release : *f.addon ? f.addon : s->name;
  snprintf(row->name, sizeof row->name, "%.*s", (int)strcspn(name, "\r\n"), name);
  const char *addon = strcmp(row->name, f.addon) ? f.addon : "";
  snprintf(row->caption, sizeof row->caption, "%s%s%s", addon, *addon && *f.size ? " · " : "", f.size);
}
#endif
