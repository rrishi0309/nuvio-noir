/* Nuvio Noir's design tokens (docs/design/SPEC.md section 2). Layout units on the 1920x1080 plane. */
#ifndef SB_TOKENS_H
#define SB_TOKENS_H
#include "ui/gfx.h"
#include "core/anim.h"
#include "ui/motion.h"

/* ---- colour ---- */
#define C_PAGE       RGB(0, 0, 0)          /* every page: OLED pixels off */
#define C_SURF1      RGB(11, 11, 13)       /* sheets' base, the Settings workspace, the drawer under its glass */
#define C_SURF2      RGB(22, 22, 26)       /* chips, placeholders, keyboard keys, the Your setup card */
#define C_SURF3      RGB(34, 34, 40)       /* a focused list row (Sources, Settings) */
#define C_LINE       WHITE_A(31)           /* hairlines, outline chips (12%) */
#define C_TEXT1      RGB(235, 235, 235)    /* body and titles */
#define C_TEXT2      RGB(179, 179, 179)    /* meta lines */
#define C_TEXT3      RGB(128, 128, 128)    /* release names, hints (5.3:1 on black) */
#define C_FOCUS      RGB(255, 255, 255)    /* the ring and focused fills only */
#define C_ON_FOCUS   RGB(17, 17, 17)       /* text on a white fill */
#define C_PANEL_VID  RGBA(10, 10, 12, 224) /* panels over live video (88%): never glass */
/* the accent is white by default; Origin's 18 accents and the per-title accent stay as options in Appearance */

/* format chips: text, fill, outline (section 5 says which state draws which) */
typedef struct { uint32_t text, fill, line; } NxInk;
#define INK_NEUTRAL ((NxInk){ C_TEXT1, C_SURF2, WHITE_A(61) })                                          /* resolution, size, Mb/s */
#define INK_DV      ((NxInk){ RGB(196, 181, 253), RGBA(139, 92, 246, 46), RGBA(167, 139, 250, 128) })  /* Dolby Vision */
#define INK_HDR     ((NxInk){ RGB(250, 204, 21), RGBA(250, 204, 21, 33), RGBA(250, 204, 21, 102) })    /* HDR10, HLG */
#define INK_ATMOS   ((NxInk){ RGB(34, 211, 238), RGBA(6, 182, 212, 41), RGBA(34, 211, 238, 122) })      /* any Atmos */
#define INK_AUDIO   ((NxInk){ RGB(244, 114, 182), RGBA(236, 72, 153, 26), RGBA(236, 72, 153, 87) })     /* other sound */
#define INK_INSTANT ((NxInk){ RGB(74, 222, 128), RGBA(0, 183, 79, 36), RGBA(0, 183, 79, 107) })         /* cached, healthy swarm */
#define INK_LANG    ((NxInk){ RGB(94, 234, 212), RGBA(20, 184, 166, 26), RGBA(20, 184, 166, 87) })      /* languages */
#define INK_WARN    ((NxInk){ RGB(252, 165, 165), RGBA(239, 68, 68, 41), RGBA(248, 113, 113, 115) })    /* won't play here, only */
#define CHIP_DIM    0.70f /* fallback and unknown chips: text at 70% */

/* ---- type: InterVariable (bundled); nothing under 18 px, 20+ for anything read at a glance ---- */
typedef struct { int px; float lh; int weight; float track; } NxType;
#define T_DISPLAY ((NxType){ 72, 80, 700, 0 })     /* Detail title with no logo */
#define T_HERO    ((NxType){ 52, 64, 700, 0 })     /* hero title with no logo */
#define T_H1      ((NxType){ 40, 48, 700, 0 })     /* screen titles */
#define T_ROW     ((NxType){ 28, 34, 600, 0.2f })  /* row titles */
#define T_BODY_L  ((NxType){ 26, 38, 400, 0.3f })  /* Detail synopsis */
#define T_BODY    ((NxType){ 25, 36, 400, 0.5f })  /* hero description */
#define T_META    ((NxType){ 24, 30, 500, 0 })     /* meta lines, list primary text */
#define T_LABEL   ((NxType){ 22, 28, 600, 0 })     /* buttons, chips; the kicker in capitals at +1.2 */
#define T_CAPTION ((NxType){ 20, 26, 500, 0 })     /* sub-labels, secondary list text */
#define T_TAG     ((NxType){ 18, 22, 600, 0.4f })  /* tags inside cards ("S2 E4") only */
/* numbers that change in place (times, sizes, Mb/s) use tabular figures: text.c gains tnum (slice A2) */

/* ---- spacing (4 px grid) and geometry ---- */
#define SP_4 4.0f
#define SP_8 8.0f
#define SP_12 12.0f
#define SP_16 16.0f
#define SP_24 24.0f
#define SP_32 32.0f
#define SP_48 48.0f
#define SP_64 64.0f
#define NX_GUTTER    104.0f   /* left and right on every page (Nuvio Modern's content start) */
#define NX_SAFE_TOP  32.0f
#define NX_SAFE_BOT  40.0f
#define NX_POSTER_W  224.0f   /* everywhere a poster appears */
#define NX_POSTER_H  336.0f
#define NX_WIDE_W    420.0f   /* Continue Watching, landscape catalogs */
#define NX_WIDE_H    236.0f
#define NX_DWELL_W   597.0f   /* a poster grown to 16:9 at its own height */
#define NX_STILL_W   448.0f   /* episode stills */
#define NX_STILL_H   252.0f
#define NX_GAP       24.0f    /* between cards, across and down */
#define NX_ROW_GAP   48.0f    /* a row's cards to the next row's title */
#define NX_HERO_X    538.0f   /* the hero box: 1382x640 at the top right */
#define NX_HERO_W    1382.0f
#define NX_HERO_H    640.0f
#define NX_ROWS_Y    518.0f   /* the focused row's title */

/* ---- radii ---- */
#define RAD_CARD  24.0f   /* posters, 16:9 cards */
#define RAD_STILL 20.0f   /* episode stills, list rows */
#define RAD_CHIP  12.0f
#define RAD_SHEET 32.0f   /* drawer, sheets, Settings workspace */
/* pills and buttons: height / 2; faces: circles */

/* ---- focus ---- */
#define NX_RING_W   4.0f   /* outside the shape, radius + 4 (gfx_ring_out) */
#define NX_LIFT     0.03f  /* lift_begin_z zoom (Origin's default is 0.06) */
#define NX_GLARE_A  26     /* one glare sweep at 10% */

/* ---- motion (seconds before ANIM_SPEED; curves from anim.h) ---- */
#define M_FOCUS      0.14f  /* EASE_SNAP: ring and lift landing */
#define M_GLIDE      0.28f  /* EASE_ROW: row scroll, ring glide (= GLIDE_DUR) */
#define M_GLIDE_HELD 0.13f  /* EASE_OUT: each step while a key is held */
#define M_EXPAND     0.22f  /* EASE_EMPH: poster to 16:9, neighbours making room */
#define M_TEXT       0.24f  /* EASE_CSS_EASEOUT: hero copy out and in */
#define M_SHEET_IN   0.32f  /* EASE_STD */
#define M_SHEET_OUT  0.22f  /* EASE_STD */
#define M_PAGE       0.36f  /* EASE_EMPH: shared-element page change (sx_begin) */
#define M_PLAY       0.22f  /* EASE_OUT: into and out of the player (sx_begin_quick) */
#define M_STAGGER    0.024f /* a list row rising in after the one before, 6 rows at most */
#define M_FADE_RM    0.12f  /* Reduce Motion: every move becomes this fade */
/* the backdrop crossfade stays Origin's (app.c: 0.3 s) */

/* ---- waits (wall clock, not scaled) ---- */
#define DWELL_HERO      0.30  /* focus rests: the hero follows (none while a key is held) */
#define DWELL_LOOKUP    0.60  /* the card's trailer looked up (no decoder) */
#define DWELL_EXPAND    1.20  /* a poster grows to 16:9 */
#define DWELL_LOAD      2.00  /* its trailer loads; shown once steady (btrailer's 1.0 s) */
#define DWELL_SOUND     4.00  /* "Preview sound: after a moment" fades in this long after it shows */
#define DWELL_BANNER    0.30  /* the episode banner follows focus */
#define IDLE_PILL       8.0   /* the nav pill hides */
#define IDLE_OSD        4.0   /* the player's OSD hides */
#define IDLE_PAUSE      8.0   /* paused, no key: the pause screen */
#define PAUSE_DRIFT_S   60.0  /* the pause screen moves 2 px this often */

int ui_reduce_motion(void); /* src/ui/motion.c: the "reduceMotion" setting */
#endif
