/* Format facts (core/fmtfacts.h) as Nuvio Noir's chips (ui/noirkit.h), shared by the title page and Sources
   (docs/design/SPEC.md 3.2, 3.3, 5): each chip's colour (Dolby Vision violet, HDR yellow, Atmos cyan, other sound pink,
   the rest neutral), its state (exact filled; fallback and unknown outlined), its words with noirkit's arrow, and the
   facts read the way this TV and its settings say. Header only: two screens' glue, no state. */
#ifndef SB_FMTCHIPS_H
#define SB_FMTCHIPS_H
#include "core/fmtfacts.h"
#include "core/best.h"
#include "core/store.h"
#include "core/i18n.h"
#include "ui/noirkit.h"
#include <stdio.h>
#include <string.h>

static inline NkChip fc_state(const FmtChip *c) { return c->state == FMT_EXACT ? NK_EXACT : c->state == FMT_FALLBACK ? NK_FALLBACK : NK_UNKNOWN; }
static inline NxInk fc_range_ink(const FmtChip *c) { return !strncmp(c->text, "DV", 2) ? INK_DV : strstr(c->text, "HDR") || strstr(c->text, "HLG") ? INK_HDR : INK_NEUTRAL; }
static inline NxInk fc_audio_ink(const FmtChip *c) { return strstr(c->text, "Atmos") ? INK_ATMOS : INK_AUDIO; }
/* fmtfacts' "TrueHD Atmos > DD 5.1" in noirkit's words ("TrueHD Atmos → DD 5.1") */
static inline void fc_words(const char *in, char *out, size_t cap) {
  size_t k = 0; for (const char *p = in; *p && k + 6 < cap; ) { if (!strncmp(p, " > ", 3)) { memcpy(out + k, " \xe2\x86\x92 ", 5); k += 5; p += 3; } else out[k++] = *p++; }
  out[k] = 0; }
/* what fmtfacts reads: this TV's answers, its sound path, what playback taught, the measured line, the audio language */
static inline void fc_input(FmtFactsInput *in, double durMin) {
  memset(in, 0, sizeof *in); in->caps = best_caps(); in->pass = best_audio_passthrough(); in->dtsMode = best_dts_mode(); in->dtsUnavailable = best_tv_lacks_dts();
  in->learned = best_learned; in->durMin = durMin; in->mbps = best_net_mbps(); in->audioLang = store_get("defaultAudioTrack", ""); in->route = FMT_ROUTE_AUTO; in->immersive = -1; }
/* the service in words: "RD+" read "RD instant", a swarm "412 seeds" */
static inline void fc_service(const FmtFacts *f, char *out, size_t cap) {
  out[0] = 0; if (!f->service[0]) return;
  if (f->instant) { size_t n = strlen(f->service); if (n > 1 && f->service[n - 1] == '+') snprintf(out, cap, "%.*s %s", (int)(n - 1), f->service, T("instant")); else snprintf(out, cap, "%s", T("Instant")); }
  else snprintf(out, cap, "%s", T1("{n} seeds", "n", f->service)); }
/* the pick's facts on one line ("4K · DV 8.1 · DD+ Atmos 5.1 · 18.4 GB · RD instant"), in the chips' honest words */
static inline void fc_line(const FmtFacts *f, char *out, size_t cap) {
  char w[3][96], sv[48]; fc_words(f->res.text, w[0], sizeof w[0]); fc_words(f->range.text, w[1], sizeof w[1]); fc_words(f->audio.text, w[2], sizeof w[2]); fc_service(f, sv, sizeof sv);
  const char *parts[6] = { w[0], w[1], w[2], f->size, sv, NULL }; size_t k = 0; out[0] = 0;
  for (int i = 0; parts[i]; i++) if (parts[i][0] && strcmp(parts[i], "?") && k < cap) k += snprintf(out + k, cap - k, "%s%s", k ? "  \xc2\xb7  " : "", parts[i]); }
#endif
