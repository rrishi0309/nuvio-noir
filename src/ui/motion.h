/* Reduce Motion (docs/design/SPEC.md section 1.5): one switch, the "reduceMotion" setting ("true" / "false", off by
   default). While it is on every move becomes a short fade (M_FADE_RM), focus is the ring alone (no lift, no glare),
   there is no dwell growth and no card preview, and the hero cuts instead of crossfading. The pause drift stays. */
#ifndef SB_MOTION_H
#define SB_MOTION_H
int   ui_reduce_motion(void);         /* 1 while it is on (development: SB_REDUCE_MOTION=1 forces it) */
float ui_motion_zoom(float zoom);     /* a focus lift's zoom as it should be drawn: 0 under Reduce Motion */
float ui_motion_dur(float dur);       /* a move's duration as it should run: the short fade under Reduce Motion */
#endif
