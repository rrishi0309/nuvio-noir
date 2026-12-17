/* Local playback shortcuts and scene positions. */
#ifndef SB_PLAYTOOLS_H
#define SB_PLAYTOOLS_H
#define SCENE_MAX 12
typedef struct {
  char key[17];
  unsigned scope;
  int n, at[SCENE_MAX];
} SceneList;
void scenes_open(SceneList *s, const char *type, const char *id, const char *vid);
int scenes_change(SceneList *s, int seconds, int remove);
int scenes_near(const SceneList *s, int seconds);

const char *play_key_name(int i);
const char *play_key_default(int i);

typedef struct {
  double deadline;
  int minutes; /* -1 for the end of this video */
} SleepTimer;
void sleep_set(SleepTimer *timer, int minutes, double now);
int sleep_expired(const SleepTimer *timer, double now);
#endif
