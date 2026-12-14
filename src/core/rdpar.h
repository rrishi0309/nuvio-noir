/* Heavy-file read-ahead policy adapted from Better Stremio 4f0f87ef16. */
#ifndef SB_RDPAR_H
#define SB_RDPAR_H

#define RP_MAX 4
#define RP_MARGIN 1.5

/* Grow by one only when throughput has little headroom and the demuxer had at most
   one round buffered at the start of the read. Keep open connections for the file. */
static inline int rp_next(int par, double bytes, double secs, double needMbps, double ahead, double round) {
  if (par < 1 || par >= RP_MAX || !(bytes > 0 && secs > 0 && needMbps > 0 && round > 0))
    return par;
  return ahead <= round && bytes * 8 / 1e6 / secs < needMbps * RP_MARGIN ? par + 1 : par;
}
#endif
