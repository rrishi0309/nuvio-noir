/* Settings > Preferences: prefer the original language, then the configured fallback.
   Main thread only; nothing here blocks: an original language not known yet is asked for and the default stands
   in until it comes (audiolang_version() then bumps). */
#ifndef SB_AUDIOLANG_H
#define SB_AUDIOLANG_H
#include "core/best.h"

#define AUDIO_ORIGINAL_DEFAULT "true"
int audiolang_auto(void); /* "Auto audio track" is on */
int audiolang_force(void); /* "Prefer original language" is on */
/* pri: the language to hear first, fb: the next one ("" when none). pri "" when Auto audio track is off */
void audiolang_for(const char *type, const char *id, char pri[4], char fb[4]);
/* the same with the subtitle language, for the stream scoring */
void audiolang_langs(const char *type, const char *id, BestLangs *out);
/* the title's original language as a 3-letter code: "" while not known (asked for now), "-" when TMDB has none we
   read (or lookups can't run: no key) */
const char *audiolang_original(const char *type, const char *id);
/* Custom IDs need an IMDb title ID from the current profile's addon metadata. */
int audiolang_uses_alias(const char *id);
void audiolang_alias(const char *id, const char *imdb);
void audiolang_prefetch(const char *type, const char *id); /* only while Prefer original language is on */
int audiolang_pending(const char *type, const char *id); /* Never starts a lookup. */
unsigned audiolang_version(void); /* bumps when metadata, a lookup, alias or scope changes */
#endif
