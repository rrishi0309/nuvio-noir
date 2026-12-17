#ifndef SB_PGSSUBS_H
#define SB_PGSSUBS_H
#include "core/mkvsubs.h"
#if SB_WEBOS
/* Main thread only. Map the original composition to the video rectangle. */
int pgssubs_draw(MkvSession *mkv, int track, double time, float x, float y, float w, float h, float opacity);
void pgssubs_clear(void);
#endif
#endif
