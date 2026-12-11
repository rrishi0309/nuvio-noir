#ifndef SB_TRACKORDER_H
#define SB_TRACKORDER_H

typedef struct {
  int role; /* main, alternate, commentary */
  int language; /* higher is preferred */
  int atmos;
  const char *label; /* tie-break by language name for subtitles */
} TrackOrder;

void track_order(const TrackOrder *keys, int *order, int n);
enum { TRACK_FORCED = 1, TRACK_SDH = 2 };
int track_subtitle_flags(const char *name);

#endif
