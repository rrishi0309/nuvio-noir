#ifndef SB_IMG_POLICY_H
#define SB_IMG_POLICY_H

#define IMG_MIB (1024L * 1024)
#define IMG_PENDING_HIGH (12 * IMG_MIB)
#define IMG_PENDING_LOW (6 * IMG_MIB)

static inline int img_policy_pressure(int availMb, int rssMb, int totalMb) {
  if ((availMb >= 0 && availMb < 35) || (totalMb > 0 && rssMb > totalMb * 40L / 100))
    return 2;
  if ((availMb >= 0 && availMb < 60) || (totalMb > 0 && rssMb > totalMb * 30L / 100))
    return 1;
  return 0;
}

/* The working-set cap is soft: art used by the current draw stays valid for that frame. */
static inline long img_policy_budget(long normal, int pressure, int film) {
  if (pressure >= 2)
    return normal < 4 * IMG_MIB ? normal : 4 * IMG_MIB;
  if (film)
    return normal < 12 * IMG_MIB ? normal : 12 * IMG_MIB;
  return pressure ? normal / 2 : normal;
}
static inline int img_policy_backlog(int paused, long bytes) {
  return bytes >= (paused ? IMG_PENDING_LOW : IMG_PENDING_HIGH);
}
static inline int img_policy_stale(int upgrade, unsigned age, int speculative, int near, int constrained) {
  if (upgrade)
    return age > 2;
  return (age > 90 && !near) || (speculative && constrained && (age > 2 || !near));
}
/* A picture that failed and is still asked for: the seconds until its next try (1.5, 3, 6, 12, 24), -1 for no more. One
   the network did not bring goes on every half minute: a TV can wake long before its network does. */
static inline double img_policy_retry(int fails, int unanswered) {
  if (fails <= 0)
    return -1;
  return fails < 6 ? 1.5 * (1 << (fails - 1)) : unanswered ? 30 : -1;
}
#endif
