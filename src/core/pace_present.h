#ifndef SB_PACE_PRESENT_H
#define SB_PACE_PRESENT_H

#ifdef SB_PRESENT_TEST
enum { PACE_PRESENT_BINS = 513 };
typedef struct {
  unsigned hist[PACE_PRESENT_BINS];
  unsigned count;
} PaceHistogram;
void pace_hist_add(PaceHistogram *hist, double ms);
double pace_hist_pct(const PaceHistogram *hist, unsigned pct);
unsigned pace_missed(double interval, double period);
#endif

typedef enum {
  PACE_BOOT, PACE_HOME_ACTIVE, PACE_HOME_IDLE, PACE_UI, PACE_PREVIEW, PACE_PLAYER, PACE_RESUME
} PaceScene;
typedef enum { PACE_SOFTWARE, PACE_SWAP, PACE_CALIBRATING } PaceClock;

/* Debug telemetry, main thread only. All reported timestamps are relative intervals in ms. */
void pace_present_init(void);
void pace_present_begin(PaceScene scene, PaceClock clock, double period);
void pace_present_end(double swapEnd, double draw, double swap, double wait);
void pace_present_gap(void);

#endif
