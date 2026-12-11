/* Nuvio Noir's title page (homeStyle 4; docs/design/SPEC.md 3.2). #included once by detail.c, after its other drawing
   (it needs the page's own statics; a .c would be built twice by tools/build.sh). Under Noir detail.c hands it the
   drawing, the keys and where the next page grows from; the data (the details, the seasons and episodes, what each
   button does) stay detail.c's. What it has:
   - the picture: the backdrop's hero box (core/app.c BG_HERO), the one Home showed, so nothing bakes again;
   - the header at the 104 gutter, 840 wide: the title's art (max 640x200) standing on y 300, or its name; the kicker on
     324 (awards, or its place in a collection); the facts on 362 with the scores; the availability chips on 406 (warm
     sources: core/warm.c, in core/fmtfacts.c's words; "Checking sources..." while they're asked); three lines of the
     synopsis from 450; the credits on 584;
   - the actions on 640: Play (its resume bar in its foot), Sources (N), then round ones: Trailer, Library, Rate, More
     like this (a round one's name under it only while focused). The focused one is white;
   - "Will play:" on 744: the warm pick's facts in the chips' honest words, hidden until known.
   Play starts the warm pick (detail.c play_best) when "Play the best stream automatically" is on, Noir's default;
   held, or with it off, it opens Sources.
   A series' episodes (SPEC 3.2, second frame): the season's cards peek in at y 840 under the header; Down slides them up
   to 516 as the header folds to its art (max 360x100) and one line, the top bar goes up and away, and over the hero
   box comes black. Then the seasons as pills on 160 (the chosen one white, ringed while focused; CH+/- anywhere), the
   focused episode's banner on 248-468 (its still, "S2 · E5 title", running time · date · Will play, three lines of
   its story; it follows the focus after DWELL_BANNER), and the cards: 448x252, left-anchored as Home's rows scroll
   (ui/strip.h), watched ones checked, the one being watched with its progress, unwatched ones blurred by spoiler
   protection. OK plays an episode (the warm pick when its look-up ran: resting 1 s on one asks); held, its menu. */

#define DN_W 840.0f
#define DN_LOGO_W 640.0f
#define DN_LOGO_H 200.0f
#define DN_LOGO_FOOT 300.0f
#define DN_KICK_Y 324.0f
#define DN_META_Y 362.0f
#define DN_CHIPS_Y 406.0f
#define DN_CHIP_H 40.0f
#define DN_DESC_Y 450.0f
#define DN_DESC_N 3
#define DN_CRED_Y 584.0f
#define DN_ACT_Y 640.0f
#define DN_ACT_H 80.0f
#define DN_ACT_GAP 16.0f
#define DN_PLAY_MIN 320.0f
#define DN_WILL_Y 744.0f
#define DN_REV_Y 56.0f /* the reviews risen over the page: the actions wait at the top */
#define DE_LOGO_W 360.0f /* the episodes: the header folded */
#define DE_LOGO_H 100.0f
#define DE_HEAD_Y 36.0f
#define DE_PILL_Y 160.0f /* the seasons */
#define DE_PILL_H 64.0f
#define DE_PILL_PAD 28.0f
#define DE_BAN_Y 248.0f  /* the focused episode */
#define DE_BAN_W 392.0f
#define DE_BAN_H 220.0f
#define DE_CARD_Y 516.0f /* the cards */
#define DE_PEEK_Y 840.0f /* ... peeking in under the header */
#define DE_STEP (NX_STILL_W + NX_GAP)
#define DE_WARM 1.0      /* resting on an episode this long: its best source is looked up (its Will play, and OK plays it at once) */

enum { NA_PLAY, NA_SRC, NA_TRAILER, NA_LIB, NA_RATE, NA_SIMILAR, NA_KINDS };
typedef struct { char text[96]; NxInk ink; NkChip st; float w; } DnChip;
static struct {
  int act[NA_KINDS], nact, ai; double aiAt; float ax[NA_KINDS], aw[NA_KINDS], actEnd; /* the actions, laid out left to right from the gutter */
  int hold, swell; double holdAt; float hk;                                                  /* Play held: Sources */
  /* the words, made once: again when the details, the library, the marks, the language, Play's episode or the warm answer move */
  unsigned ver, lv, lg, tv, revV; int epKey, wKnown, wCount, wCheck; const Stream *wPick; char vid[SB_VID], pickUrl[SB_URL_MAX];
  char kick[200], meta[240], cred[320], play[64], src[48], will[320], scoreL[3][24], scoreV[3][16]; int nscore;
  int resume; float resPct, metaW, chipsW; DnChip chip[4]; int nchip;
  Tween chipsA, willA, hintA; char cert[32]; unsigned gen;
  double metaAt; int sawCheck; /* the look-up: when the details came (it starts then), whether it was seen asking */
  char nseas[32], fold[320];  /* "5 Seasons"; the folded header's line */
  /* the episodes: the page between its header (0) and them (1); the cards' and the seasons' scroll; a season just built
     (its cards rising in; its next one to watch focused when a key asked for it) */
  Tween pk, off, soff, banA; const cJSON **epsSeen; double epsAt; int seasonPick; float sW[MAXSEASON], sListW; unsigned sV, sLg;
  /* the banner: the episode it shows (season * 10000 + index), the focus and since when, its words made once */
  int focKey, banKey, banIdx, banWK; double focAt; const Stream *banWP; unsigned banV, banLg; char banTitle[320], banInfo[360], warmVid[SB_VID];
} DN;
static int dn_on(void) { return board_noir(); } /* Noir is Home's layout (screens/board.c) */
static int dn_series(void) { return is_series() && D.nseasons > 0; }
static int dn_rtl_x(float x, float w) { return (int)(app_rtl() ? SB_W - x - w : x); }
static void dn_on_cert(const Rating *r, void *ud) { if ((unsigned)(uintptr_t)ud != DN.gen || !r) return; snprintf(DN.cert, sizeof DN.cert, "%s", r->rating); DN.ver = 0; }
static void dn_enter(void) {
  unsigned g = DN.gen + 1; memset(&DN, 0, sizeof DN); DN.gen = g; DN.ai = 0; DN.aiAt = app_now(); DN.banKey = DN.focKey = -1;
  bg_set_mode(BG_HERO); /* (app_go set it already for a Noir title page; kept the same each frame) */
  if (!strncmp(D.p.it.id, "tt", 2)) rating_get(D.p.it.type, D.p.it.id, dn_on_cert, (void *)(uintptr_t)DN.gen); }

/* ---- the words ---- */
/* the episode's numbers, as the page lists them ("S2 E4"); none for an id it doesn't list */
static int dn_se(const char *vid, char *out, size_t cap) {
  out[0] = 0; for (int s = 0; s < D.nseasons; s++) for (int e = 0; e < D.seasons[s].neps; e++) { const cJSON *v = D.seasons[s].eps[e]; if (strcmp(js_str(v, "id", ""), vid)) continue;
      int se = (int)js_num(v, "season", -1), en = (int)js_num(v, "episode", js_num(v, "number", -1)); if (en <= 0) return 0;
      if (se > 0) snprintf(out, cap, "S%d E%d", se, en); else snprintf(out, cap, "E%d", en); return 1; }
  return 0; }
static void dn_facts(const Stream *s, FmtFacts *f) { FmtFactsInput in; fc_input(&in, best_dur(D.meta, D.p.it.type)); fmtfacts(s, &in, f); }
static void dn_words(void) {
  char vid[SB_VID]; if (!play_target(vid, sizeof vid)) vid[0] = 0;
  WarmInfo w; int known = vid[0] ? warm_info(D.p.it.type, vid, &w) : 0; if (!known) memset(&w, 0, sizeof w);
  const Reviews *rv = D.meta && !strncmp(ID(), "tt", 2) ? reviews_get(D.p.it.type, ID(), 0, 0) : NULL; unsigned revV = rv ? rv->ver + 1 : 0;
  int epKey = D.seasonIdx * 10000 + D.epIdx;
  if (DN.ver == D.ver && DN.lv == lib_version() && DN.lg == i18n_gen() && DN.tv == taste_version() && DN.epKey == epKey && DN.wKnown == known && DN.wPick == w.pick &&
      DN.wCount == w.count && DN.wCheck == w.checking && DN.revV == revV && !strcmp(DN.vid, vid)) return;
  DN.ver = D.ver; DN.lv = lib_version(); DN.lg = i18n_gen(); DN.tv = taste_version(); DN.epKey = epKey; DN.wKnown = known; DN.wPick = w.pick; DN.wCount = w.count; DN.wCheck = w.checking; DN.revV = revV;
  if (strcmp(DN.vid, vid)) DN.sawCheck = 0; snprintf(DN.vid, sizeof DN.vid, "%s", vid);
  /* the kicker: why it's notable, from what the page knows (its awards, its place in a collection); never a score */
  { const char *k = D.facts[0][0] ? D.facts[0] : D.facts[2][0] ? D.facts[2] : ""; nk_upper(k, DN.kick, sizeof DN.kick); }
  /* the facts: year, running time or seasons, two genres, the certificate; the scores after them */
  { char rt[32] = "", ss[32] = "", gen[96] = ""; const char *yr = js_str(D.meta, "releaseInfo", js_str(D.meta, "year", ""));
    if (is_series()) { int n = 0; for (int i = 0; i < D.nseasons; i++) if (D.seasons[i].n > 0) n++; char nb[8]; snprintf(nb, sizeof nb, "%d", n); if (n) snprintf(ss, sizeof ss, "%s", n == 1 ? T("1 Season") : T1("{n} Seasons", "n", nb)); snprintf(DN.nseas, sizeof DN.nseas, "%s", ss); }
    else { int mn = sb_runtime_min(js_str(D.meta, "runtime", "")); if (mn) sb_fmt_runtime(mn, rt, sizeof rt); }
    { int n = 0; const cJSON *g; cJSON_ArrayForEach(g, js_arr(D.meta, "genres")) { if (n >= 2 || !cJSON_IsString(g)) break; size_t l = strlen(gen); snprintf(gen + l, sizeof gen - l, "%s%s", n ? T(", ") : "", T(g->valuestring)); n++; } }
    const char *parts[5] = { yr, ss[0] ? ss : rt, gen, DN.cert, NULL }; size_t k = 0; DN.meta[0] = 0;
    for (int i = 0; parts[i]; i++) if (parts[i][0] && k < sizeof DN.meta) k += snprintf(DN.meta + k, sizeof DN.meta - k, "%s%s", k ? "  \xc2\xb7  " : "", parts[i]);
    DN.metaW = DN.meta[0] ? text_width(DN.meta, T_META.px, T_META.weight, 0) : 0;
    DN.nscore = 0; const char *ir = js_str(D.meta, "imdbRating", ""); char irb[16] = ""; { const cJSON *n = cJSON_GetObjectItemCaseSensitive(D.meta, "imdbRating"); if (cJSON_IsNumber(n) && n->valuedouble > 0) { snprintf(irb, sizeof irb, "%.1f", n->valuedouble); ir = irb; } }
    if (*ir) { snprintf(DN.scoreL[0], sizeof DN.scoreL[0], "IMDb"); snprintf(DN.scoreV[0], sizeof DN.scoreV[0], "%s", ir); DN.nscore = 1; }
    if (rv) for (int i = 0; i < rv->ntiles && DN.nscore < 3; i++) { const RevTile *t = &rv->tiles[i]; const char *lb = !strcmp(t->src, "Trakt") ? "Trakt" : !strcmp(t->src, "Rotten Tomatoes") ? "RT" : NULL; if (!lb) continue;
        snprintf(DN.scoreL[DN.nscore], sizeof DN.scoreL[0], "%s", lb); snprintf(DN.scoreV[DN.nscore], sizeof DN.scoreV[0], "%s", t->val); DN.nscore++; } }
  /* the credits: who's in it and who made it */
  { char cast[200] = "", by[120] = ""; int n = 0; const cJSON *c = cJSON_GetObjectItem(D.meta, "cast"), *e;
    if (cJSON_IsArray(c)) cJSON_ArrayForEach(e, c) { if (n >= 3 || !cJSON_IsString(e)) break; size_t l = strlen(cast); snprintf(cast + l, sizeof cast - l, "%s%s", n ? ", " : "", e->valuestring); n++; }
    if (!n) for (int i = 0; i < D.nppl && n < 3; i++) if (strcmp(D.ppl[i].role, T("Director")) && strcmp(D.ppl[i].role, T("Writer"))) { size_t l = strlen(cast); snprintf(cast + l, sizeof cast - l, "%s%s", n ? ", " : "", D.ppl[i].name); n++; }
    const cJSON *d = cJSON_GetObjectItem(D.meta, "director"); const char *dn = cJSON_IsArray(d) && cJSON_GetArraySize(d) > 0 && cJSON_IsString(cJSON_GetArrayItem(d, 0)) ? cJSON_GetArrayItem(d, 0)->valuestring : cJSON_IsString(d) ? d->valuestring : NULL;
    if (!dn) for (int i = 0; i < D.nppl; i++) if (!strcmp(D.ppl[i].role, T("Director"))) { dn = D.ppl[i].name; break; }
    if (dn && *dn) snprintf(by, sizeof by, "%s", T1("Directed by {n}", "n", dn));
    snprintf(DN.cred, sizeof DN.cred, "%s%s%s", n ? T1("Starring {n}", "n", cast) : "", n && by[0] ? "  \xc2\xb7  " : "", by); }
  /* Play: "Resume S2 E4", "Play S1 E1", "Resume" or "Play", its resume bar from the library */
  { char se[24] = ""; const cJSON *st = js_obj(lib_get(ID()), "state"); double off = js_num(st, "timeOffset", 0), dur = js_num(st, "duration", 0);
    int here = off > 60000 && (!is_series() || !strcmp(js_str(st, "video_id", ""), vid)); DN.resume = here; DN.resPct = here && dur > 0 ? (float)(off / dur) : 0;
    if (is_series() && vid[0]) dn_se(vid, se, sizeof se);
    snprintf(DN.play, sizeof DN.play, "%s%s%s", T(here ? "Resume" : "Play"), se[0] ? " " : "", se);
    /* the folded header: the series, its seasons, where the viewer is (the episode being watched, else the next unseen) */
    if (is_series()) { const char *nx = off > 0 ? js_str(st, "video_id", "") : ""; if (!*nx) nx = first_unwatched(); char ue[24] = "", up[48] = ""; if (nx && *nx) dn_se(nx, ue, sizeof ue);
      if (ue[0]) snprintf(up, sizeof up, "%s", T1("Up next {e}", "e", ue));
      snprintf(DN.fold, sizeof DN.fold, "%s%s%s%s%s", mname(), DN.nseas[0] ? "  \xc2\xb7  " : "", DN.nseas, up[0] ? "  \xc2\xb7  " : "", up); } }
  { char nb[16]; snprintf(nb, sizeof nb, "%d", w.count); if (known && !w.checking) snprintf(DN.src, sizeof DN.src, "%s (%s)", T("Sources"), nb); else snprintf(DN.src, sizeof DN.src, "%s", T("Sources")); }
  /* the actions shown: Play, Sources, then the round ones (Trailer only when one is known) */
  { int a0 = DN.ai < DN.nact ? DN.act[DN.ai] : NA_PLAY; DN.nact = 0; DN.act[DN.nact++] = NA_PLAY; DN.act[DN.nact++] = NA_SRC; if (trailer_available(D.meta, ID())) DN.act[DN.nact++] = NA_TRAILER;
    DN.act[DN.nact++] = NA_LIB; { char im[32]; if (SB_TASTE_MARKS && imdb_of(im, sizeof im)[0]) DN.act[DN.nact++] = NA_RATE; } DN.act[DN.nact++] = NA_SIMILAR;
    DN.ai = 0; for (int i = 0; i < DN.nact; i++) if (DN.act[i] == a0) DN.ai = i; /* (the same action keeps the focus) */
    float x = NX_GUTTER;
    for (int i = 0; i < DN.nact; i++) { int a = DN.act[i]; float w = a == NA_PLAY ? nk_pill_w(DN_ACT_H, DN_PLAY_MIN, "play", DN.play) : a == NA_SRC ? nk_pill_w(DN_ACT_H, 0, NULL, DN.src) : DN_ACT_H;
      DN.ax[i] = x; DN.aw[i] = w; x += w + DN_ACT_GAP; }
    DN.actEnd = x - DN_ACT_GAP; }
  /* the warm pick's chips and its Will play line, made once per pick */
  DN.nchip = 0; DN.will[0] = 0; DN.chipsW = 0;
  if (w.pick) { FmtFacts f; dn_facts(w.pick, &f); snprintf(DN.pickUrl, sizeof DN.pickUrl, "%s", w.pick->url);
    const FmtChip *cs[3] = { &f.res, &f.range, &f.audio };
    for (int i = 0; i < 3; i++) { if (!cs[i]->text[0] || !strcmp(cs[i]->text, "?")) continue; DnChip *c = &DN.chip[DN.nchip++]; fc_words(cs[i]->text, c->text, sizeof c->text);
      c->ink = i == 0 ? INK_NEUTRAL : i == 1 ? fc_range_ink(cs[i]) : fc_audio_ink(cs[i]); c->st = fc_state(cs[i]); }
    if (f.instant) { DnChip *c = &DN.chip[DN.nchip++]; snprintf(c->text, sizeof c->text, "%s", T("Instant")); c->ink = INK_INSTANT; c->st = NK_EXACT; }
    for (int i = 0; i < DN.nchip; i++) { DN.chip[i].w = nk_chip_w(DN.chip[i].text, DN_CHIP_H); DN.chipsW += DN.chip[i].w + (i ? SP_12 : 0); }
    char line[256]; fc_line(&f, line, sizeof line); if (line[0]) snprintf(DN.will, sizeof DN.will, "%s  %s", T("Will play:"), line); }
  else DN.pickUrl[0] = 0; }

/* ---- what the actions do ---- */
static void dn_sources(void) { char vid[SB_VID]; if (play_target(vid, sizeof vid)) detail_open_streams(vid); }
static void dn_act(int a) {
  if (a == NA_PLAY) { if (best_on()) play_best(); else dn_sources(); }
  else if (a == NA_SRC) dn_sources();
  else if (a == NA_TRAILER) btn_act(B_TRAILER);
  else if (a == NA_LIB) btn_act(B_LIB);
  else if (a == NA_SIMILAR) btn_act(B_SIMILAR);
  else if (a == NA_RATE) { char im[32]; if (!imdb_of(im, sizeof im)[0]) return; sound_play(SND_TOGGLE); taste_set_mark(im, D.p.it.type, taste_next_mark(taste_mark(im))); D.ver++; app_refresh_boards(); } }
static void dn_focus_act(int i, int b) { (void)b; ptr_off(); if (revpanel_page_k() > 0 && !revpanel_page_btns()) return; if (D.zone != 0 || DN.ai != i) { D.zone = 0; DN.ai = i; DN.aiAt = app_now(); paint(); } }
static void dn_press_act(int i, int b) { dn_focus_act(i, b); if (i < DN.nact) dn_act(DN.act[i]); }

/* ---- the episodes: what a card does ---- */
/* an episode played: where it was left (its own stream), the pick its look-up found, else the best one behind the art */
static void dn_play_vid(const char *vid) {
  const cJSON *st = js_obj(lib_get(ID()), "state"); Stream r; WarmInfo w;
  if (st && js_num(st, "timeOffset", 0) > 60000 && !strcmp(js_str(st, "video_id", ""), vid) && sb_resume_stream(ID(), vid, &r)) { app_play(&r, D.p.it.type, ID(), vid, 0); return; }
  if (warm_info(D.p.it.type, vid, &w) && w.pick && !w.checking) { r = *w.pick; player_mark_pick(r.url); app_play(&r, D.p.it.type, ID(), vid, 0); return; }
  play_best_vid(vid); }
static void dn_ep_focus(int i, int b) { (void)b; ptr_off(); if (D.zone != 2 || D.epIdx != i) { flush_season(); D.zone = 2; D.epIdx = i; paint(); } }
static void dn_season_focus(int i, int b) { (void)b; ptr_off(); if (D.zone != 1) { D.zone = 1; paint(); } (void)i; }
static void dn_season_act(int i, int b) { (void)b; ptr_off(); D.zone = 1; if (i != D.seasonIdx && i < D.nseasons) { D.sPending = 0; D.seasonIdx = i; DN.seasonPick = 1; build_eps(); } paint(); }
static int dn_eps_key(int k) {
  if (k == K_CH_UP || k == K_CH_DOWN) { int s = D.seasonIdx + (k == K_CH_UP ? 1 : -1); /* (CH+ the next season, CH- the one before) */
    if (s < 0 || s >= D.nseasons) nudge_start(&D.nudge, k == K_CH_UP ? K_RIGHT : K_LEFT); else { D.sPending = 0; D.seasonIdx = s; DN.seasonPick = 1; build_eps(); paint(); }
    return 1; }
  if (D.zone == 1) { /* the seasons: a move chooses (its cards after a beat, as Origin's), Down or OK goes to them */
    if (k == K_RIGHT || k == K_LEFT) { int s = D.seasonIdx + (k == K_RIGHT ? 1 : -1); if (s < 0 || s >= D.nseasons) nudge_start(&D.nudge, k); else { D.seasonIdx = s; DN.seasonPick = 1; queue_season(); } }
    else if (k == K_UP || k == K_BACK) { flush_season(); D.zone = 0; }
    else if (k == K_DOWN || k == K_OK) { flush_season(); if (D.neps) D.zone = 2; else nudge_start(&D.nudge, K_DOWN); }
    paint(); return 1; }
  if (k == K_RIGHT) { if (D.epIdx < D.neps - 1) D.epIdx++; else nudge_start(&D.nudge, k); }
  else if (k == K_LEFT) { if (D.epIdx > 0) D.epIdx--; else nudge_start(&D.nudge, k); }
  else if (k == K_UP) D.zone = 1;
  else if (k == K_BACK) D.zone = 0; /* (Back: the header, then the page before) */
  else if (k == K_DOWN) nudge_start(&D.nudge, k);
  else if (k == K_OK) { const Item *fi = focused(); if (fi) { Item it = *fi; open_ep(&it); } return 1; } /* (the app's press path takes OK first: see open_ep) */
  else if ((k == K_YELLOW || k == K_BLUE) && D.epIdx < D.neps) { const Item *fi = focused(); if (fi) { Item it = *fi; sound_play(SND_TOGGLE); lib_toggle_watched(&it, js_arr(D.meta, "videos")); app_refresh_boards(); detail_refresh_watched();
      toast(T(lib_is_marked_watched(&it) ? "Marked as watched" : "Marked as unwatched"), 1800, NULL); } return 1; } /* (Origin's: this episode watched, or not) */
  paint(); return 1; }

/* ---- keys ---- */
static int dn_key(int k) {
  if (D.zone == 1 || D.zone == 2) return dn_eps_key(k);
  if (D.zone != 0) { D.zone = 0; paint(); } /* (the faces' row is Origin's page only) */
  int a0 = DN.ai;
  if (k == K_RIGHT) { if (DN.ai < DN.nact - 1) DN.ai++; else nudge_btn(k); }
  else if (k == K_LEFT) { if (DN.ai > 0) DN.ai--; else nudge_btn(k); }
  else if (k == K_UP) { if (revpanel_page_k() > 0) return 1; topnav_focus(); return 1; }
  else if (k == K_DOWN) { if (dn_series()) { flush_season(); D.zone = D.neps ? 2 : 1; paint(); return 1; } /* (a series: its episodes) */
    char im[32]; if (!is_series() && imdb_of(im, sizeof im)[0]) { Item it = meta_item(); sound_focus(); D.pageZone = 0; revpanel_show_page(&it); } else nudge_btn(k); return 1; } /* (a film: its reviews rise, as Origin's) */
  else if (k == K_OK) { if (DN.ai < DN.nact && DN.act[DN.ai] == NA_PLAY && best_on()) { if (!DN.hold) { DN.hold = 1; DN.swell = 0; DN.holdAt = app_now(); } } /* a tap plays, a hold opens Sources */
    else if (DN.ai < DN.nact) dn_act(DN.act[DN.ai]); return 1; }
  else if (k == K_BACK) return 0;
  if (DN.ai != a0) { DN.aiAt = app_now(); sound_focus(); }
  return 1; }

/* ---- the episodes, each frame ---- */
static float dn_pill_l(int i) { float l = 0; for (int j = 0; j < i && j < D.nseasons; j++) l += DN.sW[j] + SP_12; return l; }
static void dn_ban_words(void) {
  int i = DN.banIdx; if (!D.eps || i < 0 || i >= D.neps || DN.banKey / 10000 != D.seasonIdx) { DN.banTitle[0] = DN.banInfo[0] = 0; DN.banV = 0; return; }
  const cJSON *v = D.eps[i]; const char *vid = js_str(v, "id", ""); WarmInfo w; int known = warm_info(D.p.it.type, vid, &w); if (!known || w.checking) w.pick = NULL;
  if (DN.banV == D.ver + 1 && DN.banLg == i18n_gen() && DN.banWP == w.pick && DN.banWK == DN.banKey) return;
  DN.banV = D.ver + 1; DN.banLg = i18n_gen(); DN.banWP = w.pick; DN.banWK = DN.banKey;
  int se = (int)js_num(v, "season", -1), en = (int)js_num(v, "episode", js_num(v, "number", i + 1)); const char *nm = js_str(v, "name", js_str(v, "title", ""));
  char sen[32]; if (se > 0) snprintf(sen, sizeof sen, "S%d \xc2\xb7 E%d", se, en); else snprintf(sen, sizeof sen, "E%d", en);
  snprintf(DN.banTitle, sizeof DN.banTitle, "%s%s%s", sen, *nm ? "  " : "", nm);
  char rt[32] = "", d[64] = "", wp[200] = ""; int mn = sb_runtime_min(js_str(v, "runtime", "")); if (mn) sb_fmt_runtime(mn, rt, sizeof rt); rel_date(v, d, sizeof d);
  if (w.pick) { FmtFacts f; dn_facts(w.pick, &f); char a[96], b[96], c[96]; fc_words(f.res.text, a, sizeof a); fc_words(f.range.text, b, sizeof b); fc_words(f.audio.text, c, sizeof c);
    snprintf(wp, sizeof wp, "%s %s%s%s%s", T("Will play:"), strcmp(a, "?") ? a : "", b[0] && strcmp(b, "?") ? " " : "", strcmp(b, "?") ? b : "", c[0] && strcmp(c, "?") ? "  \xc2\xb7  " : ""); if (strcmp(c, "?")) { size_t l = strlen(wp); snprintf(wp + l, sizeof wp - l, "%s", c); } }
  const char *parts[4] = { rt, d, wp, NULL }; size_t k = 0; DN.banInfo[0] = 0;
  for (int j = 0; parts[j]; j++) if (parts[j][0] && k < sizeof DN.banInfo) k += snprintf(DN.banInfo + k, sizeof DN.banInfo - k, "%s%s", k ? "  \xc2\xb7  " : "", parts[j]); }
static void dn_eps_tick(float dt) {
  int ev = D.zone == 1 || D.zone == 2; double now = app_now();
  tween_to(&DN.pk, ev ? 1 : 0, ui_motion_dur(M_PAGE), EASE_EMPH); tween_tick(&DN.pk, dt);
  if (D.eps != DN.epsSeen) { DN.epsSeen = D.eps; DN.epsAt = now; /* a season built: its next one to watch focused when a key chose it, the row placed at once, its cards rising in */
    if (DN.seasonPick) { DN.seasonPick = 0; for (int i = 0; i < D.neps; i++) if (!ep_watched(D.eps[i]) && !unreleased(D.eps[i])) { D.epIdx = i; break; } }
    tween_set(&DN.off, strip_anchor(D.epIdx, DE_STEP)); }
  tween_to(&DN.off, strip_anchor(D.epIdx, DE_STEP), ui_motion_dur(app_key_held() ? M_GLIDE_HELD : M_GLIDE), app_key_held() ? EASE_OUT : EASE_ROW); tween_tick(&DN.off, dt);
  /* the seasons' widths, made once; the strip scrolled just enough to keep the chosen one whole */
  if (DN.sV != D.ver || DN.sLg != i18n_gen()) { DN.sV = D.ver; DN.sLg = i18n_gen(); DN.sListW = 0; for (int i = 0; i < D.nseasons; i++) { DN.sW[i] = text_width(DC.sLbl[i], T_LABEL.px, T_LABEL.weight, 0) + 2 * DE_PILL_PAD; DN.sListW += DN.sW[i] + (i ? SP_12 : 0); } }
  { float full = SB_W - 2 * NX_GUTTER, l = dn_pill_l(D.seasonIdx), w = D.seasonIdx < D.nseasons ? DN.sW[D.seasonIdx] : 0; tween_to(&DN.soff, strip_target(DN.soff.to, l, w, DN.sListW, full), ui_motion_dur(M_GLIDE), EASE_ROW); tween_tick(&DN.soff, dt); }
  /* the banner follows the focus once it rests (at once while the episodes aren't up yet) */
  { int fk = D.seasonIdx * 10000 + D.epIdx; if (fk != DN.focKey) { DN.focKey = fk; DN.focAt = now; }
    if (DN.banKey != fk && (DN.banKey < 0 || DN.pk.v < 0.02f || now - DN.focAt >= DWELL_BANNER) && !D.sPending) { DN.banKey = fk; DN.banIdx = D.epIdx; tween_set(&DN.banA, DN.pk.v < 0.02f ? 1 : 0); DN.banV = 0; }
    tween_to(&DN.banA, 1, ui_motion_dur(M_TEXT), EASE_CSS_EASEOUT); tween_tick(&DN.banA, dt); dn_ban_words();
    /* resting on an aired one a moment: its best source asked for (its Will play; OK then plays without waiting) */
    if (D.zone == 2 && DN.banKey == fk && now - DN.focAt >= DE_WARM && best_on() && D.eps && D.epIdx < D.neps && !unreleased(D.eps[D.epIdx])) { const char *vid = js_str(D.eps[D.epIdx], "id", "");
      if (*vid && strcmp(DN.warmVid, vid)) { WarmInfo w; snprintf(DN.warmVid, sizeof DN.warmVid, "%s", vid); if (!warm_info(D.p.it.type, vid, &w)) { warm_cancel(); warm_start(D.p.it.type, vid, best_dur(D.meta, D.p.it.type)); } } } } }

/* ---- the frame ---- */
static void dn_tick(float dt) {
  bg_set_mode(BG_HERO); dn_words();
  if (D.meta && !DN.metaAt) DN.metaAt = app_now(); if (DN.wKnown && DN.wCheck) DN.sawCheck = 1;
  /* Play held: 0.2 s is still a tap, then the line runs round it over 0.6 s; full, Sources opens; let go early, it plays */
  if (DN.hold) { float k = clampf((float)((app_now() - DN.holdAt - 0.2) / 0.6), 0, 1); DN.hk = k;
    if (k > 0 && !DN.swell) { DN.swell = 1; sound_play(SND_HOLD); }
    if (D.zone != 0 || DN.ai >= DN.nact || DN.act[DN.ai] != NA_PLAY) { DN.hold = 0; DN.hk = 0; }
    else if (!app_ok_down()) { DN.hold = 0; DN.hk = 0; if (k < 0.35f) play_best(); }
    else if (k >= 1) { DN.hold = 0; DN.hk = 0; dn_sources(); } }
  tween_to(&DN.chipsA, DN.nchip ? 1 : 0, M_TEXT, EASE_CSS_EASEOUT); tween_tick(&DN.chipsA, dt);
  { int round = !topNav.active && DN.ai < DN.nact && DN.act[DN.ai] > NA_SRC; /* (a round button's name takes its line while focused) */
    tween_to(&DN.willA, DN.will[0] && !round ? 1 : 0, round ? 0.12f : M_TEXT, EASE_CSS_EASEOUT); tween_tick(&DN.willA, dt); }
  { int on = D.zone == 0 && revpanel_page_k() <= 0 && DN.ai < DN.nact && DN.act[DN.ai] == NA_PLAY && best_on() && !DN.hold && app_now() - DN.aiAt > 1.2 && !topNav.active;
    tween_to(&DN.hintA, on ? 1 : 0, on ? 0.4f : 0.2f, EASE_IN_OUT); tween_tick(&DN.hintA, dt); }
  if (dn_series()) dn_eps_tick(dt); }
/* the title's art standing on y 300 (max 640x200), or its name in two lines at most; its place kept empty 0.9 s for
   the art on its way. The art flies over from Home's hero box (the same key) */
static void dn_title(float x, int al) {
  char sk[80]; snprintf(sk, sizeof sk, "logo:%s", ID());
  if (D.logoUrl[0]) { float asp = 0; GLuint t = img_get(D.logoUrl, (int)DN_LOGO_W, (int)DN_LOGO_H, &asp);
    if (t && asp > 0) { if (!D.logoSeen) { D.logoSeen = 1; if (app_now() - D.openAt > 0.05) timer_start(&D.logoIn, 0.3f); }
      float w = DN_LOGO_W, h = w / asp; if (h > DN_LOGO_H) { h = DN_LOGO_H; w = h * asp; } float la = D.logoIn.on ? 1 - powf(1 - timer_x(&D.logoIn), 3) : 1; if (sx_arrived(sk)) la = 1;
      sx_image(sk, t, al == ALIGN_RIGHT ? x - w : x, DN_LOGO_FOOT - h, w, h, 0, WHITE_A((int)(255 * la)), 0, 0, 1, 1); return; }
    if (img_failed(D.logoUrl)) D.logoUrl[0] = 0; else if (app_now() - D.openAt < 0.9) return; }
  int n = text_wrap_count(DC.name, DN_W, 2, T_DISPLAY.px, T_DISPLAY.weight, T_DISPLAY.track); if (n < 1) n = 1;
  sx_text_wrapped(sk, DC.name, x, DN_LOGO_FOOT - n * T_DISPLAY.lh, DN_W, 2, T_DISPLAY.px, T_DISPLAY.weight, C_TEXT1, T_DISPLAY.track, al, T_DISPLAY.lh); }
/* the availability line: the warm pick's chips fading in, or "Checking sources..." over chips on their way */
static void dn_chips(float x, int rtl) {
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT; float y = DN_CHIPS_Y, ty = y + (DN_CHIP_H - text_line_height(T_CAPTION.px)) / 2;
  if (DN.nchip) { float a = DN.chipsA.v, cx = NX_GUTTER; for (int i = 0; i < DN.nchip; i++) { const DnChip *c = &DN.chip[i]; nk_chip((float)dn_rtl_x(cx, c->w), y + 6 * (1 - a), DN_CHIP_H, c->text, c->ink, c->st, a); cx += c->w + SP_12; } return; }
  /* asked and answered: nothing here plays, or nothing came (no add-on answering leaves no answer behind: seen asking,
     or nothing heard 4 s after the details, it's the same) */
  int none = DN.wKnown ? !DN.wCheck : DN.sawCheck || (DN.metaAt > 0 && app_now() - DN.metaAt > 4);
  if (!DN.vid[0] || !D.meta) return; /* (the details first: the look-up starts with them) */
  if (none) { text_draw(DN.wKnown && DN.wCount ? T("No source suits this TV") : T("No sources found"), x, ty, T_CAPTION.px, T_CAPTION.weight, C_TEXT3, 0, DN_W, al); return; }
  static const float PW[3] = { 64, 120, 168 }; float cx = NX_GUTTER; for (int i = 0; i < 3; i++) { ph_box((float)dn_rtl_x(cx, PW[i]), y, PW[i], DN_CHIP_H, RAD_CHIP); cx += PW[i] + SP_12; }
  text_draw(T("Checking sources\xe2\x80\xa6"), rtl ? SB_W - cx - SP_12 : cx + SP_12, ty, T_CAPTION.px, T_CAPTION.weight, C_TEXT3, 0, 0, al); }
/* the actions at y (640, or the top while the reviews are risen) */
static void dn_actions(float y, int lit) {
  float nx = nudge_x(&D.nudge), ny = nudge_y(&D.nudge);
  for (int i = 0; i < DN.nact; i++) { int a = DN.act[i], f = lit && i == DN.ai; float w = DN.aw[i], x = (float)dn_rtl_x(DN.ax[i], w), fx = f ? nx : 0, fy = f ? ny : 0;
    hit_add(x, y, w, DN_ACT_H, dn_focus_act, dn_press_act, i, 0);
    if (a == NA_PLAY) { nk_pill(x + fx, y + fy, DN_ACT_H, DN_PLAY_MIN, "play", DN.play, f, DN.resume ? fmaxf(DN.resPct, 0.02f) : 0, 1);
      if (f && DN.hk > 0) hold_trace_draw(x + fx, y + fy, w, DN_ACT_H, DN_ACT_H / 2, ease_apply(EASE_IN_OUT, DN.hk)); }
    else if (a == NA_SRC) nk_pill(x + fx, y + fy, DN_ACT_H, 0, NULL, DN.src, f, 0, 1);
    else { const char *ic = "similar", *nm = T(SB_TASTE_MORE ? "More like this" : "Similar"); int m;
      if (a == NA_TRAILER) { ic = "trailer"; nm = T("Trailer"); } else if (a == NA_LIB) { int on = lib_has(ID()); ic = on ? "check" : "plus"; nm = T(on ? "In Library" : "Library"); }
      else if (a == NA_RATE) { char im[32]; m = imdb_of(im, sizeof im)[0] ? taste_mark(im) : TASTE_NONE; ic = taste_mark_icon(m); nm = taste_mark_name(m); }
      nk_round(x + fx, y + fy, DN_ACT_H, ic, nm, f, 1); } }
  /* resting on Play with the best stream on: how to reach every source, after the row */
  if (DN.hintA.v > 0.002f) { int rtl = app_rtl(); float end = DN.actEnd + 28; gfx_opacity_push(DN.hintA.v); key_hint(rtl ? SB_W - end : end, y + DN_ACT_H / 2, K_OK, T("Hold for Sources"), C_TEXT3, rtl); gfx_opacity_pop(); } }
static void dn_head(void) {
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT; float x = rtl ? SB_W - NX_GUTTER : NX_GUTTER;
  float PK = revpanel_page_k(); int lit = !topNav.active && ((PK <= 0.001f && D.zone == 0) || revpanel_page_btns());
  if (PK > 0.001f) { gfx_opacity_push(1 - PK); gfx_offset_push(0, -220 * PK); } /* the reviews rising: the page goes up and away, its actions stay */
  dn_title(x, al);
  nk_kicker(DN.kick, x, DN_KICK_Y, DN_W, C_TEXT1, al);
  { float mw = DN.meta[0] ? text_draw(DN.meta, x, DN_META_Y, T_META.px, T_META.weight, C_TEXT2, 0, DN_W, al) : 0, sx = mw ? mw + SP_32 : 0; /* the scores after the facts, while they fit */
    for (int i = 0; i < DN.nscore; i++) { float lw = text_width(DN.scoreL[i], T_META.px, T_META.weight, 0), vw = text_width(DN.scoreV[i], T_META.px, 600 | TEXT_TNUM, 0); if (sx + lw + 8 + vw > DN_W) break;
      text_draw(DN.scoreL[i], rtl ? x - sx : x + sx, DN_META_Y, T_META.px, T_META.weight, C_TEXT3, 0, 0, al); text_draw(DN.scoreV[i], rtl ? x - sx - lw - 8 : x + sx + lw + 8, DN_META_Y, T_META.px, 600 | TEXT_TNUM, C_TEXT1, 0, 0, al); sx += lw + 8 + vw + SP_24; } }
  dn_chips(x, rtl);
  { const char *d = DC.desc; if (*d) text_draw_wrapped(d, x, DN_DESC_Y, DN_W, DN_DESC_N, T_BODY_L.px, T_BODY_L.weight, WHITE_A(219), T_BODY_L.track, al, T_BODY_L.lh); }
  if (DN.cred[0]) text_draw(DN.cred, x, DN_CRED_Y, T_CAPTION.px, T_CAPTION.weight, C_TEXT3, 0, DN_W, al);
  if (PK <= 0.001f) dn_actions(DN_ACT_Y, lit);
  if (DN.willA.v > 0.003f) { gfx_opacity_push(DN.willA.v); text_draw(DN.will, x, DN_WILL_Y, T_CAPTION.px, T_CAPTION.weight | TEXT_TNUM, C_TEXT2, 0, DN_W, al); gfx_opacity_pop(); }
  if (PK > 0.001f) { gfx_offset_pop(); gfx_opacity_pop(); gfx_rect(0, 0, SB_W, SB_H, BLACK_A((int)(150 * PK)));
    float y = DN_ACT_Y + (DN_REV_Y - DN_ACT_Y) * PK; dn_actions(y, lit); } }
/* ---- the episodes, drawn ---- */
/* the header folded: the title's art (the same picture, drawn smaller) and one line */
static void dn_fold(void) {
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT; float lw = 0;
  if (D.logoUrl[0]) { float asp = 0; GLuint t = img_get(D.logoUrl, (int)DN_LOGO_W, (int)DN_LOGO_H, &asp);
    if (t && asp > 0) { float w = DE_LOGO_W, h = w / asp; if (h > DE_LOGO_H) { h = DE_LOGO_H; w = h * asp; } gfx_image(t, (float)dn_rtl_x(NX_GUTTER, w), DE_HEAD_Y + (DE_LOGO_H - h) / 2, w, h, 0, WHITE_A(255), 0, 0, 1, 1); lw = w + SP_32; } }
  if (DN.fold[0]) text_draw(DN.fold, rtl ? SB_W - NX_GUTTER - lw : NX_GUTTER + lw, DE_HEAD_Y + (DE_LOGO_H - T_META.lh) / 2, T_META.px, T_META.weight, C_TEXT2, 0, SB_W - 2 * NX_GUTTER - lw, al); }
/* the seasons: pills on one line, scrolled as a strip when they run past the room */
static void dn_pills(void) {
  float y = DE_PILL_Y, th = text_line_height(T_LABEL.px), full = SB_W - 2 * NX_GUTTER, so = strip_drawn(DN.soff.v, DN.sListW, full);
  int fl = strip_more_before(so), fr = strip_more_after(so, full, DN.sListW); /* (an end with more beyond it fades) */
  for (int i = 0; i < D.nseasons; i++) { float w = DN.sW[i], l = dn_pill_l(i) - so; if (l + w < -NX_GUTTER || l > SB_W) continue; float x = (float)dn_rtl_x(NX_GUTTER + l, w); int sel = i == D.seasonIdx;
    float fa = strip_fade_at(NX_GUTTER + l + w / 2, NX_GUTTER, full, fl, fr); if (fa < 0.01f) continue;
    if (fa < 1) gfx_opacity_push(fa);
    hit_add(x, y, w, DE_PILL_H, dn_season_focus, dn_season_act, i, 0);
    gfx_rrect(x, y, w, DE_PILL_H, DE_PILL_H / 2, sel ? C_FOCUS : C_SURF2);
    text_draw(DC.sLbl[i], x + w / 2, y + (DE_PILL_H - th) / 2, T_LABEL.px, T_LABEL.weight, sel ? C_ON_FOCUS : C_TEXT2, 0, 0, ALIGN_CENTER);
    if (sel && D.zone == 1) nk_ring(x + nudge_x(&D.nudge), y, w, DE_PILL_H, DE_PILL_H / 2, 1);
    if (fa < 1) gfx_opacity_pop(); } }
/* one card: the still (its corners made once, at its size), what's on it, its words under it */
static void dn_card(int i, float x, float y, float a) {
  const EpRec *r = ep_rec(i); if (!r) return; int hid = ep_hidden(i), f = D.zone == 2 && i == D.epIdx; float W = NX_STILL_W, H = NX_STILL_H, R = RAD_STILL;
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT; unsigned long long key = nk_key(&DN, 1000 + i);
  hit_add(x, y, W, H + 64, dn_ep_focus, NULL, i, 0); /* (a click is OK: the app's press path) */
  if (a < 1) gfx_opacity_push(a);
  float fx = f ? nudge_x(&D.nudge) : 0; x += fx;
  nk_focus_begin(key, f, x, y, W, H, R);
  GLuint t = r->src[0] && !hid && !ph_hold() ? img_get_shaped(r->src, (int)W, (int)H, R, 1) : 0; int fb = !r->src[0] || img_shaped_failed(r->src, (int)W, (int)H, R, 1);
  if (hid && spoil_blurable(r->src)) { spoil_picture(r->src, x, y, W, H, R); spoil_mark(x + W / 2, y + H / 2, 56, 0, 0); } /* not watched yet: soft, the crossed eye on it */
  else if (t) ph_picture(t, x, y, W, H, R, WHITE_A(255));
  else if (fb || hid) { GLuint bt = DC.fb[0] ? img_get_shaped(DC.fb, (int)W, (int)H, R, 1) : 0; if (bt) gfx_image(bt, x, y, W, H, 0, WHITE_A(90), 0, 0, 1, 1); else ph_surface(x, y, W, H, R); } /* none of its own: the show's, dimmed */
  else ph_box(x, y, W, H, R);
  if (r->unrel && r->tag[0]) nk_chip(rtl ? x + W - 12 - nk_chip_w(r->tag, 32) : x + 12, y + 12, 32, r->tag, INK_NEUTRAL, NK_EXACT, 1);
  if (r->w) { float cx = rtl ? x + 12 + 18 : x + W - 12 - 18, cy = y + 12 + 18; gfx_circle(cx, cy, 18, C_FOCUS); icon_draw("check", cx - 12, cy - 12, 24, C_ON_FOCUS); } /* watched */
  else if (r->res && D.resPct > 0.01f && D.resPct < 0.97f) nk_progress(x + 12, y + H - 12 - 4, W - 24, 4, D.resPct, 0, 1); /* the one being watched */
  nk_focus_end(key, x, y, W, H, R, 1);
  float ty = y + H + 16, tx = rtl ? x + W : x; int sp2 = hid && spoil_mode() == 2;
  if (sp2) spoil_text(r->title, tx, ty, W, 1, T_META.px, 600, C_TEXT1, al, 0); else text_draw(r->title, tx, ty, T_META.px, 600, r->w ? C_TEXT2 : C_TEXT1, 0, W, al);
  if (r->info[0]) text_draw(r->info, tx, ty + T_META.lh + 2, T_CAPTION.px, T_CAPTION.weight | TEXT_TNUM, C_TEXT3, 0, W, al);
  if (a < 1) gfx_opacity_pop(); }
/* the row of cards at y: left-anchored, only the ones on screen (and one either side) drawn; a season just built rises in */
static void dn_row(float y) {
  int i0, i1; float off = DN.off.v, W = NX_STILL_W; strip_span(off, DE_STEP, W, NX_GUTTER, SB_W, D.neps, &i0, &i1); double since = app_now() - DN.epsAt;
  for (int i = i0; i <= i1; i++) { float k = ui_reduce_motion() ? 1 : clampf((float)((since - (i - i0) * M_STAGGER) / 0.24), 0, 1), e = ease_apply(EASE_CSS_EASEOUT, k);
    dn_card(i, (float)dn_rtl_x(NX_GUTTER + i * DE_STEP - off, W), y + 16 * (1 - e), e); } }
/* the focused episode, large: its still, its numbers and name, its facts and what will play, its story */
static void dn_banner(void) {
  int i = DN.banIdx; if (!D.eps || i < 0 || i >= D.neps || DN.banKey / 10000 != D.seasonIdx || DN.banA.v < 0.003f) return; const EpRec *r = ep_rec(i); if (!r) return;
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT, hid = ep_hidden(i); float x = (float)dn_rtl_x(NX_GUTTER, DE_BAN_W), y = DE_BAN_Y;
  gfx_opacity_push(DN.banA.v);
  GLuint t = r->src[0] && !hid && !ph_hold() ? img_get_shaped(r->src, (int)NX_STILL_W, (int)NX_STILL_H, RAD_STILL, 1) : 0; /* (the card's picture, drawn smaller: nothing made again) */
  if (hid && spoil_blurable(r->src)) spoil_picture(r->src, x, y, DE_BAN_W, DE_BAN_H, RAD_STILL);
  else if (t) ph_picture(t, x, y, DE_BAN_W, DE_BAN_H, RAD_STILL, WHITE_A(255)); else ph_surface(x, y, DE_BAN_W, DE_BAN_H, RAD_STILL);
  float tx = rtl ? SB_W - NX_GUTTER - DE_BAN_W - SP_32 : NX_GUTTER + DE_BAN_W + SP_32, mw = 1000; int sp2 = hid && spoil_mode() == 2;
  text_draw(DN.banTitle, tx, y + 2, T_META.px, 600, C_TEXT1, 0, mw, al);
  if (DN.banInfo[0]) text_draw(DN.banInfo, tx, y + 2 + T_META.lh + 6, T_CAPTION.px, T_CAPTION.weight | TEXT_TNUM, C_TEXT2, 0, mw, al);
  if (*r->ov) { float oy = y + 2 + T_META.lh + 6 + T_CAPTION.lh + 16; if (sp2) spoil_text(r->ov, tx, oy, mw, 3, T_BODY.px, T_BODY.weight, WHITE_A(219), al, T_BODY.lh); else text_draw_wrapped(r->ov, tx, oy, mw, 3, T_BODY.px, T_BODY.weight, WHITE_A(219), T_BODY.track, al, T_BODY.lh); }
  gfx_opacity_pop(); }
static void dn_draw(void) {
  dc_check(); dn_words();
  int series = dn_series(); float pk = series ? DN.pk.v : 0;
  if (pk > 0.001f) gfx_rect(0, 0, SB_W, SB_H, BLACK_A((int)(235 * pk))); /* the episodes: the hero box under black, the page their own */
  /* the header clears in the first half, the episodes' words come in the second: never two sets of words over each other */
  float ha = clampf(1 - pk / 0.45f, 0, 1), ea = clampf((pk - 0.4f) / 0.6f, 0, 1);
  if (ha > 0.001f) { if (ha < 1) { gfx_opacity_push(ha); gfx_offset_push(0, -96 * pk); } dn_head(); if (ha < 1) { gfx_offset_pop(); gfx_opacity_pop(); } }
  if (!series) return;
  if (ea > 0.001f) { gfx_opacity_push(ea); gfx_offset_push(0, 24 * (1 - ea)); dn_fold(); dn_pills(); dn_banner(); gfx_offset_pop(); gfx_opacity_pop(); }
  float ry = DE_PEEK_Y + (DE_CARD_Y - DE_PEEK_Y) * pk;
  if (ha > 0.001f) { int rtl = app_rtl(); gfx_opacity_push(ha); text_draw(T("Episodes"), rtl ? SB_W - NX_GUTTER : NX_GUTTER, ry - 44, T_ROW.px, T_ROW.weight, C_TEXT1, T_ROW.track, 0, rtl ? ALIGN_RIGHT : ALIGN_LEFT); gfx_opacity_pop(); }
  dn_row(ry); }
/* the title's art as this page chose it, for Sources over it (screens/streams_noir.inc): the same picture, not decoded again */
const char *detail_logo_url(const char *id) { return SCR == SCR_DETAIL && D.logoUrl[0] && id && !strcmp(ID(), id) ? D.logoUrl : NULL; }
/* Nuvio Noir's episodes: the top bar goes up and away (core/app.c topnav_draw) */
float detail_bar_away(void) { return SCR == SCR_DETAIL && dn_on() && dn_series() ? DN.pk.v : 0; }
/* where the next page grows out of: the focused action, season or episode */
static int dn_origin(float *x, float *y) {
  if (topNav.active) return 0;
  if (D.zone == 2 && D.epIdx < D.neps) { *x = dn_rtl_x(NX_GUTTER + D.epIdx * DE_STEP - DN.off.v, NX_STILL_W) + NX_STILL_W / 2; *y = DE_CARD_Y + NX_STILL_H / 2; return 1; }
  if (D.zone == 1 && D.seasonIdx < D.nseasons) { *x = dn_rtl_x(NX_GUTTER + dn_pill_l(D.seasonIdx) - DN.soff.v, DN.sW[D.seasonIdx]) + DN.sW[D.seasonIdx] / 2; *y = DE_PILL_Y + DE_PILL_H / 2; return 1; }
  if (D.zone != 0 || DN.ai >= DN.nact) return 0;
  *x = dn_rtl_x(DN.ax[DN.ai], DN.aw[DN.ai]) + DN.aw[DN.ai] / 2; *y = DN_ACT_Y + DN_ACT_H / 2; return 1; }
