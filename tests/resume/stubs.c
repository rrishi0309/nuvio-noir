/* What the page, the menu and the library reach for on the way: nothing to draw on, no network. Declared without their
   headers, so one line each. */
#define NOTHING(name) int name(void) { return 0; }
#define NOTHING_F(name) float name(void) { return 0; }
NOTHING(addon_base) NOTHING(addon_cache_hints) NOTHING(addon_serves) NOTHING(addon_url) NOTHING(anime_addons_merge)
NOTHING(anime_map_alid) NOTHING(app_anime_on) NOTHING(app_frame) NOTHING(app_rtl) NOTHING(app_scroll_hold)
NOTHING(audiolang_alias) NOTHING(audiolang_uses_alias) NOTHING(cache_file) NOTHING(cache_known) NOTHING(cache_write)
NOTHING(catalog_metrics_read) NOTHING(focus_pops) NOTHING(hold_trace_rect) NOTHING(i18n_gen) NOTHING(meta_prep)
NOTHING(net_addon_get) NOTHING(net_file) NOTHING(net_json) NOTHING(net_json_free) NOTHING(nv_profile_current)
NOTHING(nv_scope) NOTHING(revpanel_page_close) NOTHING(revpanel_show) NOTHING(sglass_bake) NOTHING(store_stream_scope)
NOTHING(streams_empty_note) NOTHING(text_wrap_count) NOTHING(trailer_available)
NOTHING_F(gfx_layout_h) NOTHING_F(gfx_layout_w) NOTHING_F(revpanel_page_k) NOTHING_F(text_line_height)
NOTHING_F(text_width)
NOTHING(bg_set) NOTHING(nudge_tick) NOTHING(pill_hide) NOTHING(pill_tick) NOTHING(pill_to) NOTHING(store_scope_serial)
unsigned anim_moves;
