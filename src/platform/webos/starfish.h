#ifndef NOIR_STARFISH_H
#define NOIR_STARFISH_H

#define STARFISH_PLAYBACK_DEFAULT "true"

/* The film screen marks only a first, direct load. Consumed by the next load,
   even if the setting is off, the source is unsupported or the load fails. */
void video_starfish_candidate(void);
int video_starfish_active(void);
/* On the UI thread, once when the native replacement is actually submitted. */
int video_starfish_take_fallback(double *at);
void video_starfish_frames(int *presented, int *dropped); /* -1 where the firmware supplies no count */
#endif
