#ifndef SB_TVPROBE_H
#define SB_TVPROBE_H
#include <SDL2/SDL.h>

/* Startup saves the window. Call refresh on the video thread: it samples the existing context there, then
   hands OS and Luna I/O to a worker. Overlapping requests share the in-flight sample. */
void tvprobe_start(SDL_Window *window);
void tvprobe_refresh(void);
/* A caller-owned copy of the last completed report, even during refresh. With a revision pointer, only
   copy on change. A caller with no report yet starts with revision 0. Safe on the phone server thread. */
char *tvprobe_read(unsigned *revision, int *busy);
typedef struct {
  char release[64], model[96];
} TvProbeIdentity;
void tvprobe_identity(TvProbeIdentity *out);
#endif
