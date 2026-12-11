#ifndef SB_SCREEN_ART_H
#define SB_SCREEN_ART_H

#include "screens/splash.h"
#include "ui/gfx.h"
#include "ui/img.h"

/* Only ask for a local illustration while its empty state is on screen.
   The normal texture cache owns it. The text and actions work without it. */
static inline void empty_art(SbArtKind kind, float cx, float top, float w) {
  char uri[1024];
  if (!splash_art_uri(kind, uri, sizeof uri))
    return;
  GLuint tex = img_get(uri, 480, 360, NULL);
  if (tex)
    gfx_image(tex, cx - w / 2, top, w, w * 0.75f, 0, WHITE_A(255), 0, 0, 1, 1);
}
#endif
