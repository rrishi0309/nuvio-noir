/* Screen fixtures exercise the real layout and hit targets without a GL context.
   Stub only the rendering primitives shared by the glass controls. */
#ifndef SB_TEST_GLASS_STUBS_H
#define SB_TEST_GLASS_STUBS_H
#include "ui/glass.h"

uint32_t ACC, ACC2, ACC_FG;
void gfx_rrect_v(float x, float y, float w, float h, float r, uint32_t top, uint32_t bottom) {}
void gfx_rrect_h(float x, float y, float w, float h, float r, uint32_t left, uint32_t right) {}
void gfx_ring(float x, float y, float w, float h, float r, float thick, uint32_t color) {}
void gfx_ring_out(float x, float y, float w, float h, float r, float thick, uint32_t color) {}
void gfx_shadow(float x, float y, float w, float h, float r, float blur, uint32_t color) {}
void gfx_shadow_under(float x, float y, float w, float h, float r, float blur, uint32_t color, float bx, float by,
                      float bw, float bh, float br) {}
float gfx_opacity_now(void) { return 1.0f; }
void sglass_draw(const SGlass *g, float x, float y, float w, float h, float r) {}
void lglass_rim(float x, float y, float w, float h, float r, float a0, float a1, int topLeft) {}
void lglass_accent(float x, float y, float w, float h, float r, float a) {}
#endif
