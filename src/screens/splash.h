/* The start screen: obsidian-sapphire optical crystal N, refractive caustics, light sweep,
   "Nuvio Noir" wordmark and "Built by Rishi Ramesh" credit, handing off seamlessly from the
   webOS system splash and dissolving smoothly into live Home underneath. Also exposes paths
   for the cohesive dark-cinema artwork under assets/art/. */
#ifndef SB_SPLASH_H
#define SB_SPLASH_H
#include <stddef.h>
#include <stdint.h>

void splash_start(int waitForHome,
                  double signedInAt); /* signedInAt: right after signing in (when its loading began), 0 at a start */
void splash_tick(float dt);
void splash_draw(void);
int splash_up(void); /* the start screen is showing (or leaving) */
int splash_covers(void); /* a phone's start screen is all that is seen: what is under it need not be painted */
int splash_signed_in(void); /* ... as the loading right after signing in */
/* the name as drawn on first screens (sign-in, etc.), its left edge at x and top reference at y, px the font
   size; returns its width. */
float splash_wordmark_draw(float x, float y, int px, uint32_t color);
float splash_wordmark_width(int px);

/* Cohesive dark-cinema artwork bundled under assets/art/.
   Screen layouts are owned by each screen module; callers query the path or file:// URI
   (for img_get() / img_get_shaped()) through the helpers below. */
typedef enum {
  SB_ART_LOGIN_BACKDROP = 0, /* 1280x720 JPEG: sign-in / QR screen atmospheric backdrop */
  SB_ART_FALLBACK_BACKDROP,  /* 1280x720 JPEG: fallback hero backdrop for titles without fanart */
  SB_ART_EMPTY_RESULTS,      /* 480x360 RGBA PNG: Search "no results" empty-state illustration */
  SB_ART_EMPTY_LIST,         /* 480x360 RGBA PNG: My List empty-state illustration */
  SB_ART_EMPTY_OFFLINE,      /* 480x360 RGBA PNG: offline / no-connection empty-state illustration */
  SB_ART_N
} SbArtKind;

/* Relative asset path under plat_asset_dir() (e.g. "art/login-backdrop.jpg"), or NULL if invalid. */
const char *splash_art_relpath(SbArtKind kind);
/* Absolute filesystem path ("<assetDir>/art/..."). Returns buf on success, NULL if invalid/too small. */
const char *splash_art_path(SbArtKind kind, char *buf, size_t bufCap);
/* file:// URI ready for img_get() / img_get_shaped(). Returns buf on success, NULL if invalid/too small. */
const char *splash_art_uri(SbArtKind kind, char *buf, size_t bufCap);
#endif
