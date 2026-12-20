#pragma once
#include <time.h>
#include <stddef.h>

/* The wall clock and the estimated end of playback use the same time format. */
void sb_fmt_clock(const struct tm *local, int ampm, char *out, size_t cap);

/* An episode's release time: "YYYY-MM-DD", or "YYYY-MM-DD" + 'T' or ' ' + "HH:MM[:SS[.fff]]" + "Z" or a "+HH", "+HH:MM"
   or "+HHMM" offset (or the minus forms). A date alone, or a time without an offset, is UTC. 0 for anything else. */
int sb_parse_release(const char *r, time_t *out);

/* A scheduled programme needs a valid clock time as well as a date. */
int sb_parse_programme_time(const char *r, time_t *out);
