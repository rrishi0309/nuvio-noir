#include "screens/splash.h"
#include "screens/board.h"
#include "core/app.h"
#include "core/form.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "platform/plat.h"
#include "screens/login.h"
#include "screens/welcome.h"
#include "screens/phone.h"
#include "stb_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Optical Refraction splash: Frame 0 pixel-matches assets/splash/webos-splash.png so webOS hands off
   with zero flash or jump; precomputed Nano Banana 3 art layers animate cheaply in GLES2 (transforms,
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
#define CREDIT "Built by Rishi Ramesh"

/* Legacy wordmark vertical alignment constants (kept for login.c's splash_wordmark_draw). */
#define O_R 0.356f
#define O_MID 0.354f

/* Frame-0 geometry constants (mirrored verbatim in tools/brand/render.py for webos-splash.png). */
#define MARK_Y_FRAC (430.0f / 1080.0f)
#define MARK_SIZE 356.0f
#define CAUSTIC_W 1280.0f
#define CAUSTIC_H 720.0f
#define FRAME0_CAUSTIC_A 0.14f
#define FRAME0_MARK_A 0.92f
#define BG_FALLBACK RGB(7, 8, 13)

/* Deterministic optical dust / bokeh motes (zero per-frame allocations, single additive batch). */
typedef struct {
  float x, y;     /* base offset from (cx, my) in 1080p layout units */
  float r;        /* radius in layout units */
  float vy;       /* upward drift speed (units/sec) */
  float vx;       /* gentle horizontal sway amplitude */
  float phase;    /* twinkle / sway phase */
  float peak;     /* peak opacity */
  int icy;        /* 1 = icy white-blue, 0 = electric cobalt */
} Mote;

static const Mote MOTES[] = {
  { -318.0f,  102.0f,  6.5f, 26.0f, 12.0f, 0.4f, 0.56f, 1 },
  { -238.0f,  -78.0f, 11.5f, 19.0f,  9.0f, 1.3f, 0.34f, 0 },
  { -176.0f,  148.0f,  5.0f, 32.0f, 14.0f, 2.2f, 0.62f, 1 },
  { -144.0f, -152.0f,  9.5f, 22.0f,  8.0f, 0.9f, 0.40f, 0 },
  {  -82.0f,  176.0f,  5.5f, 28.0f, 10.0f, 3.1f, 0.50f, 1 },
  {  -38.0f, -198.0f, 12.0f, 17.0f, 11.0f, 1.8f, 0.32f, 0 },
  {   28.0f,  158.0f,  4.8f, 34.0f, 13.0f, 4.0f, 0.58f, 1 },
  {   94.0f, -162.0f,  9.0f, 23.0f,  9.0f, 2.6f, 0.42f, 0 },
  {  152.0f,  118.0f, 11.0f, 21.0f, 12.0f, 0.7f, 0.36f, 0 },
  {  208.0f,  -92.0f,  6.0f, 29.0f, 10.0f, 3.5f, 0.58f, 1 },
  {  272.0f,   72.0f, 10.0f, 24.0f, 15.0f, 1.5f, 0.38f, 0 },
  {  332.0f,  -38.0f,  5.2f, 31.0f,  8.0f, 4.7f, 0.54f, 1 },
  { -370.0f,  -22.0f,  8.5f, 20.0f, 11.0f, 2.9f, 0.30f, 0 },
  {  378.0f,  134.0f,  7.5f, 25.0f,  9.0f, 0.2f, 0.34f, 0 },
  { -114.0f,   28.0f,  4.5f, 36.0f,  7.0f, 5.1f, 0.66f, 1 },
  {  120.0f,  -18.0f,  4.5f, 35.0f,  7.0f, 3.9f, 0.64f, 1 },
  {  -26.0f,   78.0f,  6.5f, 27.0f,  6.0f, 1.1f, 0.42f, 0 },
  {   56.0f,  -68.0f,  5.0f, 30.0f,  8.0f, 4.4f, 0.58f, 1 },
};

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

  /* ---- timing envelopes (all choreography completes cleanly inside MIN_UP = 0.9 s) ---- */
  float awake = ease_apply(EASE_OUT, clampf(t / 0.52f, 0.0f, 1.0f));
  float wordK = ease_apply(EASE_SNAP, clampf((t - 0.24f) / 0.44f, 0.0f, 1.0f));
  float ruleK = ease_apply(EASE_OUT, clampf((t - 0.36f) / 0.38f, 0.0f, 1.0f));
  float credK = ease_apply(EASE_OUT, clampf((t - 0.44f) / 0.40f, 0.0f, 1.0f));
  float moteK = ease_apply(EASE_OUT, clampf((t - 0.06f) / 0.46f, 0.0f, 1.0f));

  /* Exit envelopes: text dissolves first, crystal dollies forward and melts, dark veil opens to live Home. */
  float exitEase = ease_apply(EASE_CSS_IO, clampf(x, 0.0f, 1.0f));
  float bgFade = x <= 0.0f ? 1.0f : 1.0f - ease_apply(EASE_CSS_IO, clampf((x - 0.08f) / 0.92f, 0.0f, 1.0f));
  float bgZoom = 1.0f + 0.06f * exitEase;
  float textFade = x <= 0.0f ? 1.0f : 1.0f - ease_apply(EASE_OUT, clampf(x / 0.36f, 0.0f, 1.0f));
  float markFade = x <= 0.0f ? 1.0f : 1.0f - ease_apply(EASE_IN_OUT, clampf(x / 0.62f, 0.0f, 1.0f));
  float lightFade = x <= 0.0f ? 1.0f : 1.0f - ease_apply(EASE_OUT, clampf(x / 0.78f, 0.0f, 1.0f));

  /* ---- Layer 1: Obsidian cinema chamber backdrop ---- */
  draw_cover_bg(bgFade, bgZoom);

  /* ---- Layer 2: Additive refractive caustics & cobalt optical bloom behind the crystal N ---- */
  float breathe = sinf(t * 2.1f);
  float cScale1 = (1.0f + 0.09f * awake + 0.015f * breathe) * (1.0f + 0.38f * exitEase);
  float cAlpha1 = (FRAME0_CAUSTIC_A + 0.34f * awake + 0.045f * breathe) * lightFade;
  float cScale2 = (1.18f + 0.07f * awake - 0.02f * cosf(t * 1.6f)) * (1.0f + 0.48f * exitEase);
  float cAlpha2 = (0.17f * awake) * lightFade;
  /* Keeps Frame 0 (awake == 0) pixel-matched to webos-splash.png, lifting slightly as the wordmark appears below. */
  float cyCaust = my - 14.0f * sc * awake;

  blend_additive(1);
  if (texCaustics) {
    if (cAlpha1 > 0.002f) {
      float cw = CAUSTIC_W * sc * cScale1;
      float ch = CAUSTIC_H * sc * cScale1;
      gfx_image(texCaustics, cx - cw * 0.5f, cyCaust - ch * 0.5f, cw, ch, 0,
                col_alpha(WHITE_A(255), clampf(cAlpha1, 0.0f, 1.0f)), 0, 0, 1, 1);
    }
    if (cAlpha2 > 0.002f) {
      float cw = CAUSTIC_W * sc * cScale2;
      float ch = CAUSTIC_H * sc * cScale2;
      float dx = 28.0f * sc * sinf(t * 1.15f);
      float dy = 14.0f * sc * cosf(t * 0.9f);
      /* Horizontal UV flip gives natural optical interference without a second texture. */
      gfx_image(texCaustics, cx - cw * 0.5f + dx, cyCaust - ch * 0.5f + dy, cw, ch, 0,
                col_alpha(RGB(145, 195, 255), clampf(cAlpha2, 0.0f, 1.0f)), 1, 0, 0, 1);
    }
  }

  /* Soft deep-cobalt optical core aura cradling the crystal N. */
  {
    float haloA = (0.30f * awake + 0.08f * sinf(t * 2.6f) * awake) * lightFade;
    if (haloA > 0.002f) {
      float hr = 320.0f * sc * (1.0f + 0.25f * exitEase);
      gfx_alpha_tex(gfx_radial_tex(), cx - hr, my - hr, hr * 2.0f, hr * 2.0f,
                    col_alpha(RGB(44, 102, 255), clampf(haloA, 0.0f, 1.0f)));
    }
  }

  /* Floating optical dust / bokeh motes (18 quads, 1 additive batch). */
  if (moteK > 0.002f && lightFade > 0.002f) {
    GLuint rad = gfx_radial_tex();
    int nm = (int)(sizeof MOTES / sizeof MOTES[0]);
    for (int i = 0; i < nm; i++) {
      const Mote *m = &MOTES[i];
      float tw = 0.55f + 0.45f * sinf(t * 3.1f + m->phase);
      float a = m->peak * tw * moteK * lightFade;
      if (a <= 0.004f)
        continue;
      float drift = fmodf(t * m->vy, 240.0f);
      float px = cx + (m->x + m->vx * sinf(t * 1.3f + m->phase)) * sc * (1.0f + 0.35f * exitEase);
      float py = my + (m->y - drift) * sc * (1.0f + 0.22f * exitEase);
      float r = m->r * sc * (0.85f + 0.25f * tw);
      uint32_t c = m->icy ? RGB(224, 240, 255) : RGB(86, 144, 255);
      gfx_alpha_tex(rad, px - r, py - r, r * 2.0f, r * 2.0f, col_alpha(c, a));
    }
  }
  blend_additive(0);

  /* ---- Layer 3: Sculpted obsidian-sapphire optical crystal N ---- */
  float markScale = (1.0f + 0.04f * awake) * (1.0f + 0.32f * exitEase);
  float markAlpha = (FRAME0_MARK_A + (1.0f - FRAME0_MARK_A) * awake) * markFade;
  if (markAlpha > 0.002f) {
    float ms = MARK_SIZE * sc * markScale;
    if (texMark) {
      gfx_image(texMark, cx - ms * 0.5f, my - ms * 0.5f, ms, ms, 0,
                col_alpha(WHITE_A(255), clampf(markAlpha, 0.0f, 1.0f)), 0, 0, 1, 1);
    } else {
      /* Fallback if assets are absent (e.g. stripped test environment). */
      gfx_circle(cx, my, ms * 0.32f, col_alpha(RGB(74, 114, 251), markAlpha));
    }
  }

  /* ---- Layer 4: Anamorphic optical light sweep & bevel glint over the glass N ---- */
  blend_additive(1);
  if (texSweep && lightFade > 0.002f) {
    /* Primary ignition sweep across the diagonal cobalt crystal prism (t = 0.05..0.60 s). */
    float swP = clampf((t - 0.05f) / 0.55f, 0.0f, 1.0f);
    if (swP > 0.0f && swP < 1.0f) {
      float sp = ease_apply(EASE_IN_OUT, swP);
      float env = sinf(swP * 3.14159265f);
      float env2 = env * env;
      float swS = 540.0f * sc * (0.94f + 0.14f * env);
      float sx = cx + lerpf(-165.0f, 175.0f, sp) * sc;
      float sy = my + lerpf(108.0f, -112.0f, sp) * sc;
      gfx_image(texSweep, sx - swS * 0.5f, sy - swS * 0.5f, swS, swS, 0,
                col_alpha(WHITE_A(255), clampf(0.95f * env2 * lightFade, 0.0f, 1.0f)), 0, 0, 1, 1);
    }

    /* Resting / exit specular glint kissing the upper prism bevel (keeps hold alive if Home loads slowly). */
    float holdCycle = t > 0.55f ? fmodf(t - 0.55f, 1.65f) : -1.0f;
    float glintA = 0.0f;
    float glintPos = 0.5f;
    if (x > 0.0f) {
      /* Brief luminous prism pulse as the camera glides through the crystal into Home. */
      float exPulse = sinf(clampf(x / 0.65f, 0.0f, 1.0f) * 3.14159265f);
      glintA = 0.58f * exPulse * lightFade;
      glintPos = 0.5f + 0.25f * exitEase;
    } else if (holdCycle >= 0.0f && holdCycle < 0.85f) {
      float u = holdCycle / 0.85f;
      glintA = 0.28f * sinf(u * 3.14159265f);
      glintPos = u;
    }
    if (glintA > 0.004f) {
      float gs = 340.0f * sc * (1.0f + 0.35f * exitEase);
      float gx = cx + lerpf(-72.0f, 92.0f, glintPos) * sc;
      float gy = my + lerpf(44.0f, -68.0f, glintPos) * sc;
      gfx_image(texSweep, gx - gs * 0.5f, gy - gs * 0.5f, gs, gs, 0,
                col_alpha(RGB(190, 224, 255), clampf(glintA, 0.0f, 1.0f)), 0, 0, 1, 1);
    }
  }

  /* ---- Layer 5: "Nuvio Noir" wordmark, glowing prism hairline, & "Built by Rishi Ramesh" ---- */
  float baseWordY = my + MARK_SIZE * 0.5f * sc + 42.0f * sc;
  int wordPx = fit_font_px(WORDMARK, (int)(76.0f * sc + 0.5f), 700, 2.4f * sc, SB_W * 0.80f, 28);
  int credPx = fit_font_px(CREDIT, (int)(25.0f * sc + 0.5f), 500, 3.0f * sc, SB_W * 0.82f, 14);
  float wordLH = (float)text_line_height(wordPx);
  float exitDrop = 16.0f * sc * ease_apply(EASE_IN_OUT, clampf(x / 0.36f, 0.0f, 1.0f));

  /* Subtle horizontal cobalt ambient shelf glow behind the wordmark. */
  if (wordK * textFade > 0.004f) {
    float gw = 640.0f * sc;
    float gh = 130.0f * sc;
    float gy = baseWordY + wordLH * 0.5f + exitDrop;
    gfx_alpha_tex(gfx_radial_tex(), cx - gw * 0.5f, gy - gh * 0.5f, gw, gh,
                  col_alpha(RGB(56, 114, 255), 0.20f * wordK * textFade));
  }

  /* Expanding icy-cobalt hairline rule between wordmark and signature credit. */
  float ruleY = baseWordY + wordLH + 22.0f * sc + exitDrop;
  if (ruleK * textFade > 0.004f) {
    draw_prism_rule(cx, ruleY, 118.0f * sc * ruleK, 1.0f * sc > 0.75f ? 1.0f * sc : 0.75f, 0.78f * ruleK * textFade);
  }
  blend_additive(0);

  if (wordK * textFade > 0.004f) {
    float wy = baseWordY + 18.0f * sc * (1.0f - wordK) + exitDrop;
    text_draw(WORDMARK, cx, wy, wordPx, 700, col_alpha(RGB(246, 249, 255), wordK * textFade), 2.4f * sc, 0,
              ALIGN_CENTER);
  }

  if (credK * textFade > 0.004f) {
    float cyText = ruleY + 24.0f * sc + 12.0f * sc * (1.0f - credK);
    text_draw(CREDIT, cx, cyText, credPx, 500, col_alpha(RGB(196, 212, 240), 0.88f * credK * textFade), 3.0f * sc, 0,
              ALIGN_CENTER);
  }
}
