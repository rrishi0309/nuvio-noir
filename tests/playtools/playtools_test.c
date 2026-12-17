#include "core/playtools.h"
#include "core/store.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

Uint64 SDL_GetPerformanceCounter(void) { return 10; }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000; }
Uint32 SDL_GetTicks(void) { return 10; }
void plat_thread_background(int nice) { (void)nice; }
int main(int argc, char **argv) {
  assert(argc == 3);
  store_init(argv[1]);
  SceneList s, b;
  scenes_open(&s, "series", "tt123", "tt123:1:1");
  if (!strcmp(argv[2], "seed")) {
    assert(!s.n && !scenes_change(&s, -1, 0) && !scenes_change(&s, 86400, 0));
    assert(scenes_change(&s, 45, 0) && scenes_change(&s, 0, 0) && scenes_change(&s, 47, 0));
    assert(s.n == 2 && s.at[0] == 0 && s.at[1] == 45);
    scenes_open(&b, "series", "tt123", "tt123:1:2");
    assert(!b.n && scenes_change(&b, 15, 0));
    scenes_open(&b, "movie", "https://private.example/token", "movie");
    assert(scenes_change(&b, 42, 0));
    char *j = cJSON_PrintUnformatted(store_node("sceneMarks"));
    assert(j && !strstr(j, "private") && !strstr(j, "tt123"));
    cJSON_free(j);
    assert(store_flush());
    return 0;
  }
  assert(s.n == 2 && s.at[1] == 45);
  assert(!scenes_change(&s, 48, 1) && scenes_change(&s, 45, 1) && s.n == 1);
  for (int i = 15; i > 0; --i)
    assert(scenes_change(&s, i * 10, 0));
  assert(s.n == SCENE_MAX && s.at[0] == 10 && s.at[SCENE_MAX - 1] == SCENE_MAX * 10);
  const char *keys[] = { "sceneMarks" };
  store_scope_swap("one", "two", keys, 1);
  assert(!scenes_change(&s, 10, 1));
  scenes_open(&b, "series", "tt123", "tt123:1:1");
  assert(!b.n);
  scenes_open(&b, "tv", "channel", "channel");
  assert(!scenes_change(&b, 20, 0));
  for (int i = 0; i < 102; i++) {
    char id[20];
    snprintf(id, sizeof id, "title%d", i);
    scenes_open(&b, "movie", id, id);
    assert(scenes_change(&b, 60, 0));
  }
  assert(cJSON_GetArraySize(store_node("sceneMarks")) == 100);
  scenes_open(&b, "movie", "title1", "title1");
  assert(!b.n);
  assert(!strcmp(play_key_name(0), "remoteRed") && !strcmp(play_key_default(0), "replay"));
  assert(!strcmp(play_key_name(3), "remoteBlue") && !strcmp(play_key_default(3), "sleep"));
  SleepTimer t;
  sleep_set(&t, 15, 120);
  assert(!sleep_expired(&t, 1019.99) && sleep_expired(&t, 1020));
  sleep_set(&t, -1, 120);
  assert(t.minutes == -1 && !sleep_expired(&t, 9000));
  sleep_set(&t, 0, 220);
  assert(!t.minutes && !sleep_expired(&t, 9000));
  puts("Scene persistence, privacy, profile switch, limits, keys and timer passed");
  return 0;
}
