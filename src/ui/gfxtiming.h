#ifndef SB_GFXTIMING_H
#define SB_GFXTIMING_H
#include <stddef.h>

/* Render thread, with the GL context current. The GPU sample brackets UI drawing only.
   Work includes event and image pumps, tick and submission, excluding swap and pacing. */
void gfx_timing_init(void);
void gfx_timing_begin(void);
void gfx_timing_end(void);
void gfx_timing_work(double ms, const char *scene);
void gfx_timing_report(char *out, size_t cap); /* once per [frame] window, at most 300 draws */
void gfx_timing_close(void);
#endif
