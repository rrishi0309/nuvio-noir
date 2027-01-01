/* which blocks a compressed picture is kept as (ui/img.c: enc_run). Header only, so the test needs nothing else */
#ifndef SB_ETCKIND_H
#define SB_ETCKIND_H
/* 1: RGB (half a byte a pixel), 2: RGBA (a byte a pixel, ETC2 only: caps & 1) */
static inline int etc_kind(int alpha, float corner, int caps) {
  /* corners left to the shader cost a big card five pieces and a change of program in every frame, and a Mali-G52 TV
     had more late frames that way while Home opens. Baked, the picture draws in one piece */
  return alpha || (corner > 0 && (caps & 1)) ? 2 : 1;
}
#endif
