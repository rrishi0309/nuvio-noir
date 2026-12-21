/* Settings as a viewer uses it: what counts as changed, Reset this section, and the arrows, over an in-memory store. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/screens/settings.c"
#pragma GCC diagnostic pop
#include <assert.h>

/* what the screen needs and these checks do not look at: every one answers 0 */
long stub_zero(void) {
  return 0;
}
#define STR(x) #x
#define SYM(p, n) SYM_(p, n)
#define SYM_(p, n) STR(p##n)
#define X(n) __asm__(".globl " SYM(__USER_LABEL_PREFIX__, n) "\n.set " SYM(__USER_LABEL_PREFIX__, n) ", " SYM(__USER_LABEL_PREFIX__, stub_zero));
#define STUBS \
  X(SDL_StartTextInput) X(SDL_StopTextInput) X(acc_a) X(accent_apply) X(accent_preview) X(acct_begin_add) \
  X(acct_is_nuvio) X(acct_other_kept) X(acct_restore_kept) X(acct_switch) X(anime_addon_set) X(app_anime_on) \
  X(app_back) X(app_catalogue_on) X(app_go) X(app_ptr_pressing) X(app_refresh_boards) X(app_rtl) X(app_scroll_hold) \
  X(best_caps_probe) X(best_speed_busy) X(best_speed_cancel) X(best_speed_live) X(best_speed_run) \
  X(best_speed_since) X(best_tick) X(board_anime_changed) X(board_anime_off) X(board_col_gen) X(board_disc_type) \
  X(board_disc_type_set) X(board_home_options) X(board_invalidate) X(board_invalidate_all) X(board_live_options) \
  X(board_sample) X(diag_left) X(diagcard_show) X(form_touch) X(gfx_circle) X(gfx_clip_pop) X(gfx_clip_push) \
  X(gfx_glow_round) X(gfx_image) X(gfx_layer_begin) X(gfx_layer_end) X(gfx_layout_h) X(gfx_layout_w) \
  X(gfx_offset_pop) X(gfx_offset_push) X(gfx_opacity_pop) X(gfx_opacity_push) X(gfx_rect) X(gfx_ring) X(gfx_rrect) \
  X(gfx_rrect_h) X(gfx_rrect_v) X(gfx_scale_pop) X(gfx_scale_push) X(gfx_shadow) X(guide_enabled) X(guide_settings) \
  X(hit_act) X(hit_add) X(hit_shield) X(httpd_url) X(i18n_init) X(i18n_lang_code) X(i18n_lang_count) X(i18n_rtl) \
  X(i18n_track_chosen) X(icon_draw) X(icon_draw_rot) X(img_cover_uv) X(img_failed) X(img_get) X(img_get_shaped) \
  X(key_hint) X(lglass_rim) X(lglass_switch) X(logcard_show) X(nudge_tick) X(nudge_x) X(nudge_y) \
  X(nv_addons_force_next) X(nv_configured) X(nv_has_tmdb_key) X(nv_use_tmdb_key) X(osk_close) X(osk_draw) \
  X(osk_height) X(osk_key) X(osk_open) X(osk_tick) X(partyapp_active) X(partyapp_enabled) X(partyapp_join) \
  X(partyapp_leave) X(partyapp_result) X(partyapp_stop) X(ph_box) X(ph_picture) X(phone_bottom) X(phone_content_top) \
  X(phone_tab_gone) X(plat_asset_dir) X(plat_text_input) X(prof_color_set) X(prof_count) X(prof_current) X(prof_get) \
  X(prof_pin_set) X(prof_remove) X(profiles_ask_pin) X(profiles_at_start) X(profiles_gate_start) X(profiles_is_open) \
  X(profiles_open) X(profiles_open_add) X(profiles_open_rename) X(profiles_open_set_pin) X(qrcard_show) \
  X(qrcard_show_tmdb) X(qrcard_show_trakt) X(recs_lang_count) X(recs_refresh) X(recs_region_count) \
  X(recs_set_no_anime) X(revpanel_comment_lines) X(revpanel_draw_comment) X(revpanel_draw_score) X(revpanel_sample) \
  X(revpanel_sample_dist) X(sb_addon_key) X(sb_addon_on) X(sb_addons_account) X(sb_bg_mid) X(sb_logout) \
  X(sb_pull_library) X(sb_signed_in) X(sb_sync_addons) X(scroller_limits) X(scroller_set) X(scroller_tick) \
  X(streams_addon_health) X(sync_after_switch) X(text_draw) X(text_draw_wrapped) X(text_gc) X(text_set_rtl) \
  X(tmdb_builtin) X(tmdb_has_key) X(tmdb_key_check_state) X(tmdb_key_clear) X(tmdb_key_from_nuvio) X(toast) \
  X(topnav_focus) X(topnav_leave) X(topnav_relayout) X(touch_pressed) X(touch_region) X(trakt_builtin) \
  X(trakt_has_key) X(trakt_key_clear) X(tvreport_show) X(update_avail) X(update_check) X(update_current) \
  X(update_install) X(update_note) X(update_note_count) X(update_serial) X(update_state) X(usb_drive) X(usb_serial) \
  X(usb_unreachable) X(version_footer) X(welcome_show_guide) X(welcome_show_whatsnew) X(best_reset_dolby_lessons)
STUBS

/* ---- the store: one profile's settings ---- */
static cJSON *saved;
static unsigned scope = 1;
unsigned store_scope_serial(void) { return scope; }
cJSON *store_node(const char *k) { return cJSON_GetObjectItemCaseSensitive(saved, k); }
const char *store_get(const char *k, const char *def) {
  const cJSON *v = store_node(k);
  return cJSON_IsString(v) ? v->valuestring : def;
}
void store_set(const char *k, const char *v) {
  char *copy = strdup(v); /* (v may be the stored string itself) */
  cJSON_DeleteItemFromObjectCaseSensitive(saved, k);
  cJSON_AddStringToObject(saved, k, copy);
  free(copy);
}
int store_set_node(const char *k, cJSON *v) {
  cJSON_DeleteItemFromObjectCaseSensitive(saved, k);
  cJSON_AddItemToObject(saved, k, v);
  return 1;
}
void store_remove(const char *k) { cJSON_DeleteItemFromObjectCaseSensitive(saved, k); }

/* ---- the app around it ---- */
Scr SCR;
TopNav topNav;
unsigned anim_moves;
uint32_t ACC, ACC2, ACC3, ACC_FG;
static double now = 100;
double app_now(void) { return now; }
float app_dt(void) { return .016f; }
int app_mirror_key(int k) { return k; }
const char *T(const char *en) { return en; }
const char *T1(const char *en, const char *k, const char *v) {
  static char out[8][512];
  static int at;
  char *b = out[at++ & 7], hole[32];
  snprintf(hole, sizeof hole, "{%s}", k);
  const char *p = strstr(en, hole);
  if (p)
    snprintf(b, 512, "%.*s%s%s", (int)(p - en), en, v, p + strlen(hole));
  else
    snprintf(b, 512, "%s", en);
  return b;
}
const char *T2(const char *en, const char *k1, const char *v1, const char *k2, const char *v2) {
  char one[512];
  snprintf(one, sizeof one, "%s", T1(en, k1, v1));
  return T1(one, k2, v2);
}
unsigned i18n_gen(void) { return 1; }
const char *i18n_lang(void) { return "en"; }
const char *i18n_tv_lang(void) { return "fr"; }
const char *i18n_lang_name(const char *c) { return c; }
const char *i18n_track_default(const char *k) { return "fre"; }
int text_line_height(int px) { return px; }
float text_width(const char *s, int px, int w, float t) { return strlen(s) * px / 2.f; }
int text_wrap_count(const char *s, float w, int n, int px, int wt, float t) { return 1; }
void nudge_start(Nudge *n, int k) {}
const char *sb_user_email(void) { return "viewer"; }
const char *prof_name(void) { return "Main"; }
const char *update_msg(void) { return ""; }
const char *partyapp_unavailable(void) { return ""; }
void recs_status(char *out, size_t cap) { snprintf(out, cap, "On"); }
const char *recs_region_code(int i) { return ""; }
const char *recs_region_name(const char *c) { return c; }
const char *recs_lang_code(int i) { return ""; }
const char *recs_lang_name(const char *c) { return c; }
void recs_lang_key(int slot, char *out, size_t cap) { snprintf(out, cap, "recsLang%d", slot + 1); }
void recs_langs_tidy(int slot, const char *v) {}
NvSyncStatus nv_sync_status(void) { return (NvSyncStatus){ 0 }; }
int saver_allowed(void) { return 1; }
int sb_live_available(void) { return 1; }
int seek_preview_available(void) { return 1; }
int audiolang_force(void) { return !strcmp(store_get("forceOrigAudio", AUDIO_ORIGINAL_DEFAULT), "true"); }
const char *play_key_name(int i) {
  static const char *const keys[] = { "keyRed", "keyGreen", "keyYellow", "keyBlue" };
  return keys[i];
}
const char *play_key_default(int i) {
  static const char *const does[] = { "replay", "captions", "save", "sleep" };
  return does[i];
}
int best_on(void) { return !strcmp(store_get("autoBest", "false"), "true"); }
const TvCaps *best_caps(void) {
  static const TvCaps tv = { .maxRes = 2160, .hdr = 1, .dv = 1 };
  return &tv;
}
/* (core/bgtrailer.c: one choice seen from two rows) */
const char *bgt_default_on(void) { return "true"; }
const char *bgt_preference(void) {
  const char *m = store_get("bgPreview", "");
  if (!strcmp(store_get("bgTrailer", "true"), "false") || !strcmp(m, "off"))
    return "off";
  return !strcmp(m, "title") || !strcmp(m, "trailer") ? m : "imdb";
}
void bgt_set_preference(const char *k, const char *v) {
  store_set(k, v);
  if (!strcmp(k, "bgPreview"))
    store_set("bgTrailer", !strcmp(v, "off") ? "false" : "true");
  else if (!strcmp(v, "true") && !strcmp(store_get("bgPreview", ""), "off"))
    store_set("bgPreview", "imdb");
}
static ConfirmCb asked;
void confirm_show(const char *title, const char *body, const char *yes, const char *no, ConfirmCb cb, void *ud) {
  asked = cb;
}

/* ---- helpers ---- */
static void fresh(void) {
  cJSON_Delete(saved);
  saved = cJSON_CreateObject();
  asked = NULL;
  enter(NULL);
  layout();
}
static void open_section(const Setting *rows) {
  S.cat = cat_of(rows);
  assert(S.cat >= 0);
  S.idx = 0;
  S.zone = 1;
  show_cat(S.cat, 1);
  layout();
}
static int row_at(const char *k) {
  for (int i = 0; i < cats[S.cat].n; i++)
    if (!strcmp(cats[S.cat].opts[i].k, k))
      return i;
  return -1;
}
static int can_reset(void) { return row_at("__resetSection") >= 0; }
static int all_changed(void) {
  int n = 0;
  for (int i = 0; i < ncat; i++)
    if (has_reset(cats[i].opts))
      n += section_changed(&cats[i]);
  return n;
}
static void press_reset(void) {
  S.idx = row_at("__resetSection");
  assert(S.idx == cats[S.cat].n - 1);
  key(K_OK);
  assert(asked);
  asked(1, NULL);
  layout();
}

static void test_a_fresh_profile_has_nothing_to_reset(void) {
  fresh();
  for (int i = 0; i < ncat; i++) {
    int n;
    const Setting *rows = section_rows(&cats[i], &n);
    if (!has_reset(cats[i].opts))
      continue;
    for (int j = 0; j < n; j++)
      if (row_changed(&rows[j])) {
        fprintf(stderr, "%s starts as %s, not %s\n", rows[j].k, cur_val(&rows[j]), default_val(&rows[j]));
        assert(0);
      }
    assert(!cats[i].resets);
  }
}
/* every setting: another value marks it, brings the row, and Reset takes exactly that back */
static void test_every_setting_comes_back(void) {
  fresh();
  int tried = 0;
  for (int i = 0; i < ncat; i++) {
    if (!has_reset(cats[i].opts))
      continue;
    int n;
    Setting *rows = section_rows(&cats[i], &n);
    for (int j = 0; j < n; j++) {
      Setting *o = &rows[j];
      if (!o->k[0] || o->action || o->info || o->off || o->nopts < 2)
        continue;
      const char *was = cur_val(o), *next = NULL;
      for (int v = 0; v < o->nopts && !next; v++)
        if (strcmp(o->opts[v].v, was) && strcmp(o->opts[v].v, "title") && !subs_lang_match(o->opts[v].v, was))
          next = o->opts[v].v;
      assert(next);
      char key_[160];
      snprintf(key_, sizeof key_, "%s", o->k);
      open_section(cats[i].opts);
      if (!strcmp(o->k, "autoBest"))
        store_set("autoBest", "true"); /* (switched on by the speed test) */
      else
        set_val(o, next, 0);
      S.dirty = 1;
      layout();
      if (!can_reset() || section_changed(&cats[i]) != 1) {
        fprintf(stderr, "%s: %d changed\n", key_, section_changed(&cats[i]));
        assert(0);
      }
      int total = all_changed();
      press_reset();
      if (section_changed(&cats[i]) || can_reset() || all_changed() >= total) {
        fprintf(stderr, "%s stays changed\n", key_);
        assert(0);
      }
      assert(S.idx < cats[S.cat].n);
      rows = section_rows(&cats[i], &n);
      tried++;
    }
  }
  assert(tried > 45);
}
static void test_hidden_and_listed_settings(void) {
  fresh();
  /* a language list, an order and a row another setting hides */
  open_section(prefS);
  toggle_filter_language(&prefBase[PB_ONLY], "ita");
  S.dirty = 1;
  layout();
  press_reset();
  assert(!strcmp(store_get("streamOnly", ""), "all") && !cJSON_GetArraySize(store_node("streamOnlyLangs")));
  store_set("autoBest", "true");
  store_set("autoBestRank", "custom");
  store_set("autoBestOrder", "size,res,lang,quality,direct,addon");
  store_set("autoBestMode", "first"); /* hides the ranking */
  play_layout();
  open_section(autoS);
  assert(section_changed(&cats[S.cat]) == 3 && row_at("autoBestOrder") < 0);
  press_reset();
  assert(!best_on() && !rank_custom() && !strcmp(store_get("autoBestMode", ""), "best"));
}
static void test_another_profile_is_not_reset(void) {
  fresh();
  store_set("seekStep", "30");
  open_section(playS);
  S.idx = row_at("__resetSection");
  key(K_OK);
  scope++; /* the profile changed with the question up */
  asked(1, NULL);
  assert(!strcmp(store_get("seekStep", ""), "30"));
  key(K_OK);
  asked(0, NULL); /* Cancel */
  assert(!strcmp(store_get("seekStep", ""), "30"));
}
static void test_arrows(void) {
  fresh();
  open_section(prefS);
  S.idx = row_at("defaultAudioTrack");
  key(K_LEFT); /* a list is not flicked through: Left goes back, as Back does */
  assert(S.zone == 0);
  S.zone = 1;
  key(K_RIGHT);
  assert(S.zone == 2);
  key(K_BACK);
  assert(S.zone == 1 && !strcmp(cats[S.cat].opts[S.idx].k, "defaultAudioTrack"));
  /* the focus stays on its row when rows above it go */
  open_section(playS);
  S.idx = row_at("keyBlue");
  bgt_set_preference("bgTrailer", "false"); /* takes the volume row away */
  play_layout();
  layout();
  assert(!strcmp(cats[S.cat].opts[S.idx].k, "keyBlue"));
  /* ... and on the reset row, when a value elsewhere changes the count */
  S.idx = row_at("__resetSection");
  store_set("seekStep", "5");
  play_layout();
  layout();
  assert(!strcmp(cats[S.cat].opts[S.idx].k, "__resetSection"));
}
static void test_audio_words(void) {
  fresh();
  rank_refresh();
  store_set("forceOrigAudio", "true");
  play_layout();
  assert(!strncmp(prefBase[PB_LANG].ds, "Your second choice", 18));
  store_set("forceOrigAudio", "false");
  play_layout();
  assert(!strncmp(prefBase[PB_LANG].ds, "The language films", 18));
}
int main(void) {
  test_a_fresh_profile_has_nothing_to_reset();
  test_every_setting_comes_back();
  test_hidden_and_listed_settings();
  test_another_profile_is_not_reset();
  test_arrows();
  test_audio_words();
  cJSON_Delete(saved);
  free(languageChoices);
  puts("settings OK");
  return 0;
}
