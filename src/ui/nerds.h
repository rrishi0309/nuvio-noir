/* Stats for nerds: the corner panel of memory, storage and frame numbers (Settings > About) */
#ifndef SB_NERDS_H
#define SB_NERDS_H
int  nerds_on(void);
void nerds_frame(float cpuMs, int calls, int quads); /* once a frame, from the loop */
void nerds_draw(void);                                /* over everything, when on */
/* key / value rows, shared with the player's Info sheet: the key dim in a column lw wide, its value after it, cut to
   the width; lh apart. Returns their height */
float nerds_rows(const char (*kv)[2][120], int n, float x, float y, float w, float lw, int px, float lh, float a);
#endif
