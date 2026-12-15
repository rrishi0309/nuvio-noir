#ifndef SB_SERIESPREFS_H
#define SB_SERIESPREFS_H

/* A copy for one playback. No pointers into the store or a provider's track list. */
enum { SERIES_MAIN, SERIES_DESCRIPTION, SERIES_COMMENTARY };
enum {
  SERIES_SUB_DEFAULT,
  SERIES_SUB_OFF,
  SERIES_SUB_EMBEDDED,
  SERIES_SUB_BUILTIN,
  SERIES_SUB_STREAM,
  SERIES_SUB_ADDON
};
enum { SERIES_SUB_COMMENTARY = 4 }; /* alongside TRACK_FORCED and TRACK_SDH */
typedef struct {
  char key[72], audio[4], sub[4];
  unsigned scope, provider;
  int role, kind, flags;
} SeriesPrefs;

void seriesprefs_load(SeriesPrefs *p, const char *type, const char *id, const char *vid);
/* Only call for an explicit pick. An unidentified language clears that part of an older choice. */
void seriesprefs_audio(SeriesPrefs *p, const char *lang, int role);
void seriesprefs_sub(SeriesPrefs *p, int kind, const char *lang, int flags, const char *provider);

/* Zero for no match. Wait for outstanding lists before accepting a partial match. */
enum { SERIES_SUB_EXACT = 10 };
int seriesprefs_sub_rank(const SeriesPrefs *p, int kind, const char *lang, int flags, const char *provider);

#endif
