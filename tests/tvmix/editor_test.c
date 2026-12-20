#include "../../src/screens/tvmix.c"
#include <assert.h>

Screen *app_overlay;
uint32_t ACC, ACC_FG;
static int rtl, party, launches, writes;
static unsigned scope = 1;
static double now;
static cJSON *library, *config, *meta;
static void (*requested)(cJSON *, void *);
static void *request_data;

unsigned store_scope_serial(void) { return scope; }
int partyapp_active(void) { return party; }
int app_rtl(void) { return rtl; }
double app_now(void) { return now; }
cJSON *lib_all(void) { return library; }
cJSON *lib_get(const char *id) { return cJSON_GetObjectItemCaseSensitive(library, id); }
cJSON *store_node(const char *k) {
  assert(!strcmp(k, TVMIX_KEY));
  return config;
}
int store_set_node(const char *k, cJSON *value) {
  assert(!strcmp(k, TVMIX_KEY));
  cJSON_Delete(config);
  config = value;
  writes++;
  return 1;
}
int plat_random(void *buf, int n) {
  memset(buf, 0, (size_t)n);
  return 1;
}
void sb_meta(const char *type, const char *id, void (*cb)(cJSON *, void *), void *ud) {
  assert(!strcmp(type, "series") && !strcmp(id, "one"));
  requested = cb;
  request_data = ud;
}
int player_tvmix(const TvMixQueue *queue) {
  assert(queue->count == 1);
  assert(!strcmp(queue->titles[queue->entries[0].title].id, "one"));
  assert(!strcmp(queue->entries[0].video.vid, "one:1"));
  launches++;
  return 1;
}
const char *T(const char *s) { return s; }
const char *T1(const char *s, const char *key, const char *value) { return s; }
void toast(const char *msg, int ms, const char *key) {}
void gfx_rect(float x, float y, float w, float h, uint32_t color) {}
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t color) {}
void gfx_ring(float x, float y, float w, float h, float r, float thick, uint32_t color) {}
void gfx_xform_point(float *x, float *y) {}
int form_touch(void) { return 0; }
int gfx_clip_get(float *x, float *y, float *w, float *h) { return 0; }
int text_line_height(int px) { return px; }
float text_draw(const char *s, float x, float y, int px, int weight, uint32_t color, float tracking, float max_w,
                int align) { return 0; }

static void click(float x, float y, int field) {
  const Hit *h = hit_at(x, y);
  assert(h && h->a == field && h->focus && h->act);
  h->focus(h->a, h->b);
  h->act(h->a, h->b);
}

int main(void) {
  library = cJSON_Parse("{\"one\":{\"_id\":\"one\",\"type\":\"series\",\"name\":\"One\"},"
                        "\"two\":{\"_id\":\"two\",\"type\":\"anime\",\"name\":\"Two\"},"
                        "\"hidden\":{\"_id\":\"hidden\",\"type\":\"series\",\"removed\":true},"
                        "\"movie\":{\"_id\":\"movie\",\"type\":\"movie\"}}");
  meta = cJSON_Parse("{\"videos\":[{\"id\":\"one:1\"}]}");
  assert(library && meta);
  tvmix_show();
  assert(app_overlay == &editor && M.count == 2);
  editor.key(K_DOWN);
  editor.key(K_OK);
  assert(M.focus == FIRST_TITLE && M.nselected == 1 && M.selected[0].mode == TVMIX_SEQUENTIAL);
  assert(writes == 1);
  editor.key(K_BACK);
  assert(!app_overlay);
  tvmix_show();
  assert(M.nselected == 1 && M.selected[0].mode == TVMIX_SEQUENTIAL);

  rtl = 1;
  hit_begin();
  editor.draw();
  assert(hit_at(5, 5)->shield);
  click(SB_W / 2 + 445, (SB_H - 866) / 2 + 140, PLAY);
  assert(M.building);
  editor.tick(0);
  assert(requested && !launches);
  scope++;
  requested(meta, request_data);
  assert(!M.pools[0].count); /* a late reply cannot start playback or change profiles */
  editor.tick(0);
  assert(!app_overlay && !launches);

  tvmix_show();
  editor.key(K_OK);
  editor.tick(0);
  editor.key(K_BACK);
  assert(!app_overlay);
  tvmix_show();
  requested(meta, request_data);
  assert(!M.pools[0].count); /* a cancelled request cannot populate the reopened editor */
  party = 1;
  editor.key(K_OK);
  assert(!M.building);
  party = 0;
  editor.key(K_OK);
  editor.tick(0);
  now = 21; /* unavailable metadata must finish the load */
  editor.tick(0);
  assert(!M.building && M.message && !launches);
  editor.key(K_OK);
  editor.tick(0);
  requested(meta, request_data);
  editor.tick(0);
  assert(!app_overlay && launches == 1);

  cJSON_Delete(meta);
  cJSON_Delete(config);
  cJSON_Delete(library);
  puts("TV Mix editor: remote, mirrored pointer, persistence, cancellation and missing metadata passed");
  return 0;
}
