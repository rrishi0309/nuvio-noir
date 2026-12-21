/* Exercise the actual webOS startup handoff with a gated Luna reply and synthetic SDL locale. */
#include <assert.h>
#include <dlfcn.h>
#include "core/i18n.h"
#include "core/recs.h"
#include "core/store.h"
static void *fixture_symbol(void *, const char *);
#define dlsym fixture_symbol
#include "../../src/platform/webos/plat_webos.c"
#undef dlsym

static pthread_t mainThread;
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static const char *answer, *fallback = "en";
static int calls, reads;
static Uint32 ticks;
static int ime;
int webos_ime_active(void) { return ime; }
SDL_Window *SDL_GetKeyboardFocus(void) { return NULL; }
Uint32 SDL_GetWindowFlags(SDL_Window *w) { (void)w; return 0; }
static void keyboard_focus(void) {
  SDL_KeyboardEvent key = {0};
  key.keysym.scancode = SDL_SCANCODE_AC_SEARCH;
  assert(plat_map_key(&key) == K_SEARCH);
  key.keysym.scancode = SDL_SCANCODE_UNKNOWN;
  key.keysym.sym = SDLK_FIND;
  assert(plat_map_key(&key) == K_SEARCH);
  SDL_Event event = { .type = SDL_WINDOWEVENT };
  event.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
  foregroundSub = fgUs = ime = 1;
  assert(plat_lifecycle(&event) == 0);
  event.window.event = SDL_WINDOWEVENT_HIDDEN;
  assert(plat_lifecycle(&event) == -1);
  event.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
  assert(plat_lifecycle(&event) == 1);
  event.type = SDL_APP_DIDENTERBACKGROUND;
  assert(plat_lifecycle(&event) == -1);
  event.type = SDL_APP_DIDENTERFOREGROUND;
  assert(plat_lifecycle(&event) == 1);
  ime = 0;
  event.type = SDL_WINDOWEVENT;
  event.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
  assert(plat_lifecycle(&event) == -1);
  event.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
  assert(plat_lifecycle(&event) == 1);
  puts("webOS keyboard and foreground handoff passed");
}
static cJSON *prefs;
static void on_main(void) {
  assert(pthread_equal(pthread_self(), mainThread));
}
const char *store_get(const char *k, const char *d) {
  on_main();
  cJSON *v = cJSON_GetObjectItemCaseSensitive(prefs, k);
  return v ? v->valuestring : d;
}
void store_set(const char *k, const char *v) {
  on_main();
  cJSON_DeleteItemFromObjectCaseSensitive(prefs, k);
  assert(cJSON_AddStringToObject(prefs, k, v));
}
Uint32 SDL_GetTicks(void) { return ticks; }
int SDL_PushEvent(SDL_Event *e) { (void)e; return 1; }
void SDL_free(void *p) { free(p); }
static SDL_Locale *preferred(void) {
  on_main();
  reads++;
  SDL_Locale *l = calloc(2, sizeof *l);
  l->language = fallback;
  return l;
}
static void *fixture_symbol(void *handle, const char *name) {
  (void)handle;
  assert(!strcmp(name, "SDL_GetPreferredLocales"));
  return (void *)preferred;
}
unsigned long plat_luna_subscribe(const char *uri, const char *payload, PlatLunaCb cb, void *ud) {
  (void)uri; (void)payload; (void)cb; (void)ud;
  on_main();
  return 1;
}
char *plat_luna_call(const char *uri, const char *payload, int timeoutMs) {
  assert(!pthread_equal(pthread_self(), mainThread));
  assert(strstr(uri, "getSystemSettings") && strstr(payload, "localeInfo") && timeoutMs == 1500);
  pthread_mutex_lock(&gate);
  calls++;
  pthread_mutex_unlock(&gate);
  return answer ? strdup(answer) : NULL;
}
static void release_reply(void) {
  pthread_mutex_unlock(&gate);
  pthread_mutex_lock(&locMu);
  while (!locDone)
    pthread_cond_wait(&locCv, &locMu);
  pthread_mutex_unlock(&locMu);
  assert(calls == 1);
}
#define REPLY(locale) "{\"settings\":{\"localeInfo\":{\"locales\":{\"UI\":\"" locale "\"}}}}"
#define CASE(x) (!strcmp(argv[2], x))
int main(int argc, char **argv) {
  assert(argc == 3);
  if (CASE("keyboard")) {
    keyboard_focus();
    return 0;
  }
  alarm(5); /* a synchronous settings request would deadlock on the test gate */
  mainThread = pthread_self();
  prefs = cJSON_CreateObject();
  answer = REPLY("ar-SA");
  if (CASE("early"))
    answer = REPLY("pt-BR");
  if (CASE("late")) {
    fallback = "pt_BR";
    answer = REPLY("pt-PT");
  }
  if (CASE("same"))
    answer = REPLY("en-GB");
  if (CASE("invalid"))
    answer = "{\"returnValue\":false}";
  if (CASE("absent")) {
    answer = NULL;
    fallback = "POSIX";
    store_set("tvUiLocale", "pt_BR");
  }
  if (CASE("unsupported"))
    fallback = "xx";
  int migrate = CASE("migrate-pt") || CASE("migrate-br") || CASE("migrate-timeout");
  if (migrate) {
    fallback = CASE("migrate-br") ? "pt_PT" : "pt_BR";
    answer = CASE("migrate-timeout") ? NULL : CASE("migrate-pt") ? REPLY("pt-PT") : REPLY("pt-BR");
    store_set("subsLang", "por");
  }
  if (CASE("saved")) {
    store_set("subsLang", "eng");
    store_set("defaultAudioTrack", "");
  }
  pthread_mutex_lock(&gate);
  plat_post_window(NULL);
  assert(locStarted);
  if (CASE("early"))
    release_reply();
  /* One millisecond of the initial budget remains. The worker is held until after the fallback. */
  ticks = LOC_WAIT_MS - 1;
  assert(i18n_init(argv[1], CASE("manual") ? "pt-BR" : "auto"));
  if (CASE("early")) {
    assert(!reads && !plat_take_locale_change() && !strcmp(T("Home"), "Brasil"));
  } else {
    assert(reads == 1 && !plat_take_locale_change());
    const char *first = plat_ui_locale();
    assert(plat_locale_pending());
    if (CASE("same"))
      assert(!strcmp(recs_region(), "US"));
    if (migrate)
      assert(!store_get("subsPtBrMigrated", NULL) && !strcmp(store_get("subsLang", ""), "por"));
    if (CASE("switch")) {
      assert(i18n_init(argv[1], "en"));
      i18n_track_chosen("subsLang"); /* explicitly chose the provisional value */
      store_set("defaultAudioTrack", "ita");
    }
    if (CASE("late"))
      assert(!strcmp(T("Home"), "Brasil") && !strcmp(store_get("subsLang", ""), "pob"));
    unsigned gen = i18n_gen();
    release_reply();
    assert(plat_ui_locale() == first); /* a region lookup must not swallow the main-thread update */
    int changed = plat_take_locale_change();
    assert(changed && !plat_locale_pending());
    assert(!plat_take_locale_change() && reads == 1);
    if (changed && i18n_refresh_tv_lang())
      assert(i18n_init(argv[1], "auto"));
    if (migrate) {
      assert(!strcmp(store_get("subsLang", ""), CASE("migrate-pt") ? "por" : "pob"));
      assert(!strcmp(store_get("subsPtBrMigrated", ""), "1"));
    } else if (CASE("late")) {
      assert(!strcmp(T("Home"), "Inicio") && !strcmp(i18n_lang(), "pt"));
      assert(!strcmp(store_get("subsLang", ""), "por") && !strcmp(store_get("defaultAudioTrack", ""), "por"));
    } else if (CASE("manual")) {
      assert(gen == i18n_gen() && !i18n_rtl() && !strcmp(i18n_lang(), "pt-BR"));
      assert(!strcmp(i18n_tv_lang(), "ar") && !strcmp(store_get("subsLang", ""), "pob"));
      assert(!strcmp(store_get("defaultAudioTrack", ""), "ara"));
    } else if (CASE("switch")) {
      assert(gen == i18n_gen() && !strcmp(i18n_lang(), "en"));
      assert(!strcmp(store_get("subsLang", ""), "eng") && !strcmp(store_get("defaultAudioTrack", ""), "ita"));
    } else if (CASE("saved") || CASE("unsupported")) {
      assert(gen + 1 == i18n_gen() && i18n_rtl() && !strcmp(T("Home"), "Arabic"));
      assert(!strcmp(store_get("subsLang", ""), CASE("saved") ? "eng" : "ara"));
      assert(!strcmp(store_get("defaultAudioTrack", "-"), CASE("saved") ? "" : "ara"));
    } else {
      assert(gen == i18n_gen() && !strcmp(i18n_lang(), CASE("absent") ? "pt-BR" : "en"));
      if (CASE("same")) {
        assert(!strcmp(store_get("tvUiLocale", ""), "en-GB"));
        assert(!strcmp(recs_region(), "GB"));
        store_set("recsRegion", "CA");
        assert(!strcmp(recs_region(), "CA"));
      }
    }
  }
  /* Settings marks a language as changed against the same defaults a first start writes. */
  if (!migrate && !CASE("saved") && !CASE("switch"))
    for (int i = 0; i < 2; i++) {
      const char *k = i ? "subsLang" : "defaultAudioTrack";
      assert(!strcmp(i18n_track_default(k), store_get(k, "eng")));
    }
  cJSON_Delete(prefs);
  printf("Locale %s passed\n", argv[2]);
  return 0;
}
