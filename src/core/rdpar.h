/* Read-ahead policy adapted from Better Stremio 4f0f87ef16. */
#ifndef SB_RDPAR_H
#define SB_RDPAR_H
#include <math.h>

#define RP_MAX 4
#define RP_COOLDOWN 12
#define RP_MIB (1 << 20)

typedef struct {
  double mbps, before; /* smoothed useful throughput, and rate before trying one more range */
  int par, seconds, slow, fast, cooldown;
} ReadPolicy;

/* Leave room for the decoder, artwork and up to half a ring of in-flight range data.
   Unknown available memory gets the smallest tier. Never grow a live ring. */
static inline int rp_ring(int totalMB, int freeMB, double needMbps) {
  if (freeMB < 192 || totalMB < 1024)
    return 4 * RP_MIB;
  if (totalMB >= 2000 && freeMB >= 400 && needMbps >= 45)
    return 48 * RP_MIB;
  return 16 * RP_MIB;
}

static inline int rp_limit(int ring, int freeMB) {
  if (freeMB < 192 || ring <= 4 * RP_MIB)
    return 1;
  return freeMB < 320 ? 2 : RP_MAX;
}

static inline ReadPolicy rp_start(double needMbps, int limit) {
  return (ReadPolicy){ .par = needMbps >= 45 && limit > 1 ? 2 : 1, .seconds = 3 };
}

/* Ignore small fluctuations. Try another range only under sustained pressure near
   empty. Undo a trial that buys no speed and leave a weak host alone for a while. */
static inline void rp_sample(ReadPolicy *p, double mbps, double need, int low, int stalled, int limit) {
  if (!(mbps > 0 && need > 0) || !isfinite(mbps) || !isfinite(need))
    return;
  p->mbps = p->mbps ? (2 * p->mbps + mbps) / 3 : mbps;
  if (p->cooldown)
    p->cooldown--;
  if (stalled || p->mbps < need * 1.5)
    p->seconds = 6;
  if (p->before) {
    if (mbps < p->before * 1.1) {
      p->par--;
      p->cooldown = RP_COOLDOWN;
    }
    p->before = 0;
  }
  p->slow = low && p->mbps < need * 1.5 && !p->cooldown && p->par < limit ? p->slow + 1 : 0;
  p->fast = !stalled && p->mbps > need * 2.5 ? p->fast + 1 : 0;
  if (p->slow >= 2) {
    p->before = p->mbps;
    p->par++;
    p->slow = 0;
  } else if (p->fast >= 4) {
    p->seconds = 2;
    if (p->par > 1)
      p->par--;
    p->fast = 0;
  }
}

/* In bytes, reserving at least a quarter of the ring for backwards reads. */
static inline int rp_target(const ReadPolicy *p, double need, int ring, int freeMB) {
  int cap = ring - ring / 4;
  if (freeMB < 192)
    cap = RP_MIB;
  else if (freeMB < 320 && cap > 12 * RP_MIB)
    cap = 12 * RP_MIB;
  double bytes = need * 125000 * p->seconds;
  return bytes > cap ? cap : bytes >= RP_MIB ? (int)bytes : RP_MIB;
}
#endif
