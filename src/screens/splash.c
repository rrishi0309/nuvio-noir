#include "screens/splash.h"
#include "screens/board.h"
#include "core/app.h"
#include "core/form.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include "platform/plat.h"
#include "screens/login.h"
#include "screens/welcome.h"
#include "screens/phone.h"
#include "stb_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Noir Fold splash: Frame 0 pixel-matches assets/splash/webos-splash.png so webOS hands off
   with zero flash or jump; precomputed cinema layers animate smoothly in GLES2 (transforms,
   alpha, additive blends) with zero per-frame allocations, and every texture is freed on exit. */

static int on, waitHome, gone, frames, calm;
static double t0, cap, signedAt, firstDraw, lastDraw, worstGap, worstAt, animStart;
static Timer1 out;
static float frozen = -1, frozenX = -1;

/* Transient splash textures: loaded lazily on first draw, freed immediately when the splash ends. */
static GLuint texBg, texCaustics, texMark, texSweep;
static int bgW, bgH, texTried;

#define MIN_UP 0.9 /* the entrance fits inside this, so the app starts no later than it did */
#define EXIT 0.55f /* smooth dolly-dissolve into live Home underneath */
#define WORDMARK "Nuvio Noir"
#define CREDIT "Built by Rishi"

/* Legacy wordmark vertical alignment constants (kept for login.c's splash_wordmark_draw). */
#define O_R 0.356f
#define O_MID 0.354f

/* Frame-0 geometry constants (mirrored verbatim in tools/brand/render.py for webos-splash.png). */
#define MARK_Y_FRAC (428.0f / 1080.0f)
#define MARK_SIZE 320.0f
#define AURA_W 1360.0f
#define AURA_H 765.0f
#define FRAME0_AURA_A 0.24f
#define FRAME0_MARK_A 0.96f
#define BG_FALLBACK RGB(7, 8, 13)

/* ---- bundled dark-cinema artwork API ------------------------------------------------------- */
static const char *const ART_REL[SB_ART_N] = {
  [SB_ART_LOGIN_BACKDROP] = "art/login-backdrop.jpg",
  [SB_ART_FALLBACK_BACKDROP] = "art/fallback-backdrop.jpg",
  [SB_ART_EMPTY_RESULTS] = "art/empty-results.png",
  [SB_ART_EMPTY_LIST] = "art/empty-list.png",
  [SB_ART_EMPTY_OFFLINE] = "art/empty-offline.png",
};

const char *splash_art_relpath(SbArtKind kind) {
  if ((unsigned)kind >= SB_ART_N)
    return NULL;
  return ART_REL[kind];
}

const char *splash_art_path(SbArtKind kind, char *buf, size_t bufCap) {
  const char *rel = splash_art_relpath(kind);
  const char *dir = plat_asset_dir();
  if (!rel || !dir || !buf || bufCap == 0)
    return NULL;
  int n = snprintf(buf, bufCap, "%s/%s", dir, rel);
  return (n > 0 && (size_t)n < bufCap) ? buf : NULL;
}

const char *splash_art_uri(SbArtKind kind, char *buf, size_t bufCap) {
  const char *rel = splash_art_relpath(kind);
  const char *dir = plat_asset_dir();
  if (!rel || !dir || !buf || bufCap == 0)
    return NULL;
  int n = snprintf(buf, bufCap, "file://%s/%s", dir, rel);
  return (n > 0 && (size_t)n < bufCap) ? buf : NULL;
}

/* ---- splash texture lifecycle -------------------------------------------------------------- */
static GLuint load_splash_tex(const char *rel, int reqCh, int *outW, int *outH) {
  char path[1200];
  const char *dir = plat_asset_dir();
  if (!dir || !*dir)
    return 0;
  int n = snprintf(path, sizeof path, "%s/%s", dir, rel);
  if (n <= 0 || (size_t)n >= sizeof path)
    return 0;
  int w = 0, h = 0, ch = 0;
  unsigned char *px = stbi_load(path, &w, &h, &ch, reqCh);
  if (!px || w <= 0 || h <= 0) {
    stbi_image_free(px);
    return 0;
  }
  GLuint tex = gfx_tex_create(px, w, h, reqCh, 1);
  stbi_image_free(px);
  if (outW)
    *outW = w;
  if (outH)
    *outH = h;
  return tex;
}

static void splash_load_textures(void) {
  if (texTried)
    return;
  texTried = 1;
  texBg = load_splash_tex("splash/backdrop.jpg", 3, &bgW, &bgH);
  texCaustics = load_splash_tex("splash/caustics.jpg", 3, NULL, NULL);
  texMark = load_splash_tex("splash/mark.png", 4, NULL, NULL);
  texSweep = load_splash_tex("splash/sweep.jpg", 3, NULL, NULL);
}

static void splash_unload_textures(void) {
  int freed = 0;
  if (texBg) {
    gfx_tex_free(texBg);
    texBg = 0;
    freed++;
  }
  if (texCaustics) {
    gfx_tex_free(texCaustics);
    texCaustics = 0;
    freed++;
  }
  if (texMark) {
    gfx_tex_free(texMark);
    texMark = 0;
    freed++;
  }
  if (texSweep) {
    gfx_tex_free(texSweep);
    texSweep = 0;
    freed++;
  }
  bgW = bgH = 0;
  texTried = 0;
  if (freed > 0)
    fprintf(stderr, "[start] freed %d splash textures\n", freed);
}

/* ---- lifecycle ----------------------------------------------------------------------------- */
void splash_start(int waitForHome, double signedInAt) {
  int justSignedIn = signedInAt > 0;
  signedAt = signedInAt;
  on = 1;
  gone = 0;
  calm = 0;
  frames = 0;
  animStart = 0;
  firstDraw = lastDraw = worstGap = worstAt = 0;
  waitHome = waitForHome;
  t0 = justSignedIn ? app_now() - 2 : app_now();
  cap = justSignedIn ? 9.0 : 2.5; /* the restart after signing in: already up, no second entrance */
  if (justSignedIn)
    splash_unload_textures();
  {
    const char *f = getenv("SB_SPLASH_T");
    frozen = f ? (float)atof(f) : -1;
    f = getenv("SB_SPLASH_X");
    frozenX = f ? (float)atof(f) : -1;
  } /* development: held at this moment, for pictures of it */
}

static void splash_end(void) {
  if (gone)
    return;
  gone = 1;
  timer_start(&out, signedAt > 0 ? 0.36f : EXIT);
  app_splash_done = 1;
  fprintf(
      stderr,
      "[start] ready in %.0f ms, first frame at %.0f ms, %d frames, worst gap %.0f ms at %.0f ms of the animation\n",
      (app_now() - t0) * 1000, (animStart - t0) * 1000, frames, worstGap * 1000, worstAt * 1000);
  if (waitHome)
    app_reveal_start();
  if (signedAt > 0)
    welcome_open_now(); /* right after signing in: the guide comes straight from the loading (Home revealed under it) */
}

int splash_up(void) {
  return on;
}

int splash_covers(void) {
  return on && !gone && frozenX < 0 && form_touch();
}

int splash_signed_in(void) {
  return on && signedAt > 0;
}

/* Home complete behind the start screen. The TV's Home shows a billboard and its first rows; a phone's is a hero and
   rows of its own, drawn by phone_home.c, which the TV's measure never sees: it would wait out the whole of `cap`. A
   phone's Home is complete when its page drew pictures and none was still to come, in four frames running (its rows
   come in stages, and the page is made again between them) */
static int home_in(void) {
  return form_touch() ? calm >= 4 : board_home_ready();
}

void splash_tick(float dt) {
  if (!on || frozen >= 0 || frozenX >= 0)
    return;
  if (gone) {
    if (timer_tick(&out, dt) >= 1 && !out.on) {
      on = 0;
      splash_unload_textures();
    }
    return;
  }
  double el = app_now() - t0;
  if (form_touch())
    calm = SCR == SCR_HOME && phone_pictures_in() ? calm + 1 : 0;
  if (signedAt <= 0 && el < cap && (!animStart || app_now() - animStart < MIN_UP))
    return; /* the animation plays out, counted from the frame it first appeared on */
  if (el < MIN_UP || (waitHome && el < cap && (!home_in() || (signedAt > 0 && !welcome_ready()))))
    return; /* (signed in: the guide's pictures in too) */
  splash_end();
}

/* ---- wordmark helpers (also used by login.c) ----------------------------------------------- */
float splash_wordmark_width(int px) {
  return text_width(WORDMARK, px, 700, 0);
}

float splash_wordmark_draw(float x, float y, int px, uint32_t c) {
  const SbLine *l = text_line(WORDMARK, px, 700, 0, 0);
  if (l)
    text_draw(WORDMARK, x, y + (O_R + O_MID) * px - l->baseline, px, 700, c, 0, 0, ALIGN_LEFT);
  return splash_wordmark_width(px);
}

/* ---- GL drawing helpers -------------------------------------------------------------------- */
static void blend_additive(int enable) {
  gfx_flush();
  if (enable)
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
  else
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

static void draw_cover_bg(float alpha, float zoom) {
  if (alpha <= 0.002f)
    return;
  float w = SB_W * zoom, h = SB_H * zoom;
  float x = (SB_W - w) * 0.5f, y = (SB_H - h) * 0.5f;
  if (!texBg) {
    gfx_rect(0, 0, SB_W, SB_H, col_alpha(BG_FALLBACK, alpha));
    return;
  }
  float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
  if (bgW > 0 && bgH > 0) {
    float ta = (float)bgW / (float)bgH, ba = SB_W / SB_H;
    if (ta > ba * 1.01f) {
      float keep = ba / ta;
      u0 = (1.0f - keep) * 0.5f;
      u1 = 1.0f - u0;
    } else if (ba > ta * 1.01f) {
      float keep = ta / ba;
      v0 = (1.0f - keep) * 0.5f;
      v1 = 1.0f - v0;
    }
  }
  gfx_image(texBg, x, y, w, h, 0, col_alpha(WHITE_A(255), alpha), u0, v0, u1, v1);
}

/* A soft horizontal glowing prism hairline tapering smoothly from bright center to transparent ends. */
static void draw_prism_rule(float cx, float y, float halfW, float halfH, float alpha) {
  if (halfW <= 1.0f || alpha <= 0.002f)
    return;
  uint32_t mid = col_alpha(RGB(190, 222, 255), alpha);
  uint32_t edge = col_alpha(RGB(68, 128, 255), 0.0f);
  float lx[4] = { cx - halfW, cx, cx, cx - halfW };
  float ly[4] = { y - halfH, y - halfH, y + halfH, y + halfH };
  uint32_t lc[4] = { edge, mid, mid, edge };
  gfx_quad_pts(lx, ly, lc);
  float rx[4] = { cx, cx + halfW, cx + halfW, cx };
  uint32_t rc[4] = { mid, edge, edge, mid };
  gfx_quad_pts(rx, ly, rc);
}

static int fit_font_px(const char *str, int basePx, int weight, float tracking, float maxW, int minPx) {
  int px = basePx;
  while (px > minPx && text_width(str, px, weight, tracking) > maxW)
    px -= px > 40 ? 2 : 1;
  return px;
}

void splash_draw(void) {
  if (!on)
    return;
  {
    double n = app_now();
    if (!gone)
      frames++;
    if (!firstDraw)
      firstDraw = n;
    if (!animStart && frames >= 2 && (n - lastDraw < 0.04 || n - firstDraw > 0.45)) {
      animStart = n;
    } /* the clock waits for smooth frames (Home is built on this thread over the first few, 150-400 ms on
         the TV): otherwise the opening would be lost in that */
    if (lastDraw > 0 && !gone && animStart && animStart != n && n - lastDraw > worstGap) {
      worstGap = n - lastDraw;
      worstAt = lastDraw - animStart;
    }
    lastDraw = n;
  } /* (for the [start] line: the animation's own frames) */

  float x = frozenX >= 0 ? frozenX : gone ? timer_x(&out) : 0.0f; /* 0..1 of the way out */
  if (signedAt > 0) {
    gfx_opacity_push(1.0f - ease_apply(EASE_CSS_EASE, x));
    gfx_rect(0, 0, SB_W, SB_H, PAGE);
    login_backdrop_draw();
    login_loading_draw(signedAt, 1);
    gfx_opacity_pop();
    return;
  } /* right after signing in: the same loading carries on, no mark */

  splash_load_textures();

  /* During frozen exit previews (SB_SPLASH_X without SB_SPLASH_T), start from the fully revealed hero state. */
  float t = frozen >= 0    ? frozen
            : frozenX >= 0 ? 0.90f
            : animStart > 0 ? (float)(app_now() - animStart)
                           : 0.0f;
  if (t < 0.0f)
    t = 0.0f;

  float sc = fminf(SB_W / 1920.0f, SB_H / 1080.0f);
  if (sc <= 0.01f)
    sc = 1.0f;
  float cx = SB_W * 0.5f;
  float my = SB_H * MARK_Y_FRAC;

  /* ---- timing envelopes (calm choreography completing cleanly inside MIN_UP = 0.9 s) ---- */
  float awake = ease_apply(EASE_OUT, clampf(t / 0.56f, 0.0f, 1.0f));
  float wordK = ease_apply(EASE_OUT, clampf((t - 0.20f) / 0.48f, 0.0f, 1.0f));
  float ruleK = ease_apply(EASE_OUT, clampf((t - 0.30f) / 0.40f, 0.0f, 1.0f));
  float credK = ease_apply(EASE_OUT, clampf((t - 0.38f) / 0.40f, 0.0f, 1.0f));

  /* Exit envelopes: typography dissolves first, emblem gently lifts and melts, obsidian veil opens to live Home. */
  float exitEase = ease_apply(EASE_CSS_IO, clampf(x, 0.0f, 1.0f));
  float bgFade = x <= 0.0f ? 1.0f : 1.0f - ease_apply(EASE_CSS_IO, clampf((x - 0.06f) / 0.94f, 0.0f, 1.0f));
  float bgZoom = 1.0f + 0.03f * exitEase;
  float textFade = x <= 0.0f ? 1.0f : 1.0f - ease_apply(EASE_OUT, clampf(x / 0.38f, 0.0f, 1.0f));
  float markFade = x <= 0.0f ? 1.0f : 1.0f - ease_apply(EASE_IN_OUT, clampf(x / 0.64f, 0.0f, 1.0f));
  float lightFade = x <= 0.0f ? 1.0f : 1.0f - ease_apply(EASE_OUT, clampf(x / 0.78f, 0.0f, 1.0f));

  /* ---- Layer 1: Obsidian cinema stage backdrop ---- */
  draw_cover_bg(bgFade, bgZoom);

  /* ---- Layer 2: Restrained sapphire-indigo optical aura cradling the N mark (zero strobing) ---- */
  float calmBreath = sinf(t * 0.95f) * awake;
  float aScale = (1.0f + 0.07f * awake + 0.012f * calmBreath) * (1.0f + 0.16f * exitEase);
  float aAlpha = (FRAME0_AURA_A + 0.22f * awake + 0.025f * calmBreath) * lightFade;
  /* Keeps Frame 0 (awake == 0) pixel-matched to webos-splash.png, rising slightly as typography settles below. */
  float cyAura = my - 8.0f * sc * awake;

  blend_additive(1);
  if (texCaustics && aAlpha > 0.002f) {
    float aw = AURA_W * sc * aScale;
    float ah = AURA_H * sc * aScale;
    gfx_image(texCaustics, cx - aw * 0.5f, cyAura - ah * 0.5f, aw, ah, 0,
              col_alpha(WHITE_A(255), clampf(aAlpha, 0.0f, 1.0f)), 0, 0, 1, 1);
  }

  /* Subtle ambient indigo cradle glow that warms gently after Frame 0. */
  {
    float haloA = (0.14f * awake + 0.018f * calmBreath) * lightFade;
    if (haloA > 0.002f) {
      float hr = 280.0f * sc * (1.0f + 0.14f * exitEase);
      gfx_alpha_tex(gfx_radial_tex(), cx - hr, my - hr, hr * 2.0f, hr * 2.0f,
                    col_alpha(RGB(78, 122, 245), clampf(haloA, 0.0f, 1.0f)));
    }
  }
  blend_additive(0);

  /* ---- Layer 3: Architectural brushed-silver & sapphire N mark ---- */
  float markScale = (1.0f + 0.02f * awake) * (1.0f + 0.09f * exitEase);
  float markAlpha = (FRAME0_MARK_A + (1.0f - FRAME0_MARK_A) * awake) * markFade;
  if (markAlpha > 0.002f) {
    float ms = MARK_SIZE * sc * markScale;
    if (texMark) {
      gfx_image(texMark, cx - ms * 0.5f, my - ms * 0.5f, ms, ms, 0,
                col_alpha(WHITE_A(255), clampf(markAlpha, 0.0f, 1.0f)), 0, 0, 1, 1);
    } else {
      /* Fallback if assets are absent (e.g. stripped test environment). */
      gfx_circle(cx, my, ms * 0.30f, col_alpha(RGB(104, 140, 245), markAlpha));
    }
  }

  /* ---- Layer 4: Single silky diagonal studio light sheen across the N fold (never repeats/strobes) ---- */
  blend_additive(1);
  if (texSweep && lightFade > 0.002f) {
    float swP = clampf((t - 0.08f) / 0.56f, 0.0f, 1.0f);
    if (swP > 0.0f && swP < 1.0f) {
      float sp = ease_apply(EASE_IN_OUT, swP);
      float env = sinf(swP * 3.14159265f);
      float env2 = env * env;
      float swS = 420.0f * sc * (0.96f + 0.08f * env);
      float sx = cx + lerpf(-124.0f, 128.0f, sp) * sc;
      float sy = my + lerpf(84.0f, -86.0f, sp) * sc;
      gfx_image(texSweep, sx - swS * 0.5f, sy - swS * 0.5f, swS, swS, 0,
                col_alpha(WHITE_A(255), clampf(0.38f * env2 * lightFade, 0.0f, 1.0f)), 0, 0, 1, 1);
    }
    if (x > 0.0f) {
      float exPulse = sinf(clampf(x / 0.65f, 0.0f, 1.0f) * 3.14159265f);
      float glintA = 0.18f * exPulse * lightFade;
      if (glintA > 0.004f) {
        float gs = 300.0f * sc * (1.0f + 0.14f * exitEase);
        float gx = cx + 22.0f * sc * exitEase;
        float gy = my - 18.0f * sc * exitEase;
        gfx_image(texSweep, gx - gs * 0.5f, gy - gs * 0.5f, gs, gs, 0,
                  col_alpha(RGB(205, 224, 255), clampf(glintA, 0.0f, 1.0f)), 0, 0, 1, 1);
      }
    }
  }

  /* ---- Layer 5: "Nuvio Noir" wordmark, refined silver-indigo hairline, & "Built by Rishi" ---- */
  float baseWordY = my + MARK_SIZE * 0.5f * sc + 30.0f * sc;
  int wordPx = fit_font_px(WORDMARK, (int)(68.0f * sc + 0.5f), 700, 1.8f * sc, SB_W * 0.80f, 28);
  int credPx = fit_font_px(CREDIT, (int)(23.0f * sc + 0.5f), 500, 2.8f * sc, SB_W * 0.82f, 14);
  float wordLH = (float)text_line_height(wordPx);
  float exitDrop = 10.0f * sc * ease_apply(EASE_IN_OUT, clampf(x / 0.38f, 0.0f, 1.0f));

  /* Quiet ambient shelf glow behind the wordmark. */
  if (wordK * textFade > 0.004f) {
    float gw = 560.0f * sc;
    float gh = 110.0f * sc;
    float gy = baseWordY + wordLH * 0.5f + exitDrop;
    gfx_alpha_tex(gfx_radial_tex(), cx - gw * 0.5f, gy - gh * 0.5f, gw, gh,
                  col_alpha(RGB(78, 122, 240), 0.12f * wordK * textFade));
  }

  /* Expanding whisper-thin luminous hairline between wordmark and signature credit. */
  float ruleY = baseWordY + wordLH + 20.0f * sc + exitDrop;
  if (ruleK * textFade > 0.004f) {
    draw_prism_rule(cx, ruleY, 92.0f * sc * ruleK, 0.85f * sc > 0.70f ? 0.85f * sc : 0.70f, 0.58f * ruleK * textFade);
  }
  blend_additive(0);

  if (wordK * textFade > 0.004f) {
    float wy = baseWordY + 12.0f * sc * (1.0f - wordK) + exitDrop;
    text_draw(WORDMARK, cx, wy, wordPx, 700, col_alpha(RGB(245, 248, 254), wordK * textFade), 1.8f * sc, 0,
              ALIGN_CENTER);
  }

  if (credK * textFade > 0.004f) {
    float cyText = ruleY + 22.0f * sc + 8.0f * sc * (1.0f - credK);
    text_draw(CREDIT, cx, cyText, credPx, 500, col_alpha(RGB(180, 196, 222), 0.85f * credK * textFade), 2.8f * sc, 0,
              ALIGN_CENTER);
    if (!form_touch())
      version_footer(96, SB_H - 64, credK * textFade);
  }
}
