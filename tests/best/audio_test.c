/* Exercise the player's default Matroska track pick with the TV's audio capabilities. */
#include "../../src/screens/player.c"
#include <assert.h>

static unsigned passthrough;
unsigned best_audio_passthrough(void) {
  return passthrough;
}
int best_dts_mode(void) {
  return 1;
}
int best_learned(const char *what) {
  (void)what;
  return -1;
}
void audiolang_for(const char *type, const char *id, char pri[4], char fb[4]) {
  (void)type;
  (void)id;
  strcpy(pri, "eng");
  fb[0] = 0;
}

int main(void) {
  AudioTracks a = { .nFile = 2,
                    .map = { -1, -1, -1 },
                    .file = { { .codec = "A_TRUEHD", .lang = "eng", .channels = 8, .def = 1 },
                              { .codec = "A_AC3", .lang = "eng", .channels = 2, .name = "Commentary" } } };
  assert(audio_file_default(&a) == 0);
  a.file[1].channels = 6;
  assert(audio_file_default(&a) == 0);
  strcpy(a.file[1].name, "English (AD)");
  assert(audio_file_default(&a) == 0);
  strcpy(a.file[1].name, "English descriptive audio");
  assert(audio_file_default(&a) == 0);
  strcpy(a.file[1].name, "Director's track");
  assert(audio_file_default(&a) == 0);
  strcpy(a.file[1].name, "English");
  a.file[1].channels = 2;
  assert(audio_file_default(&a) == 0);
  a.file[1].channels = 6;
  assert(audio_file_default(&a) == 1);
  a.nFile = 3;
  a.file[1] = (MkvAudio){ .codec = "A_EAC3", .lang = "eng", .channels = 6, .name = "Atmos" };
  a.file[2] = (MkvAudio){ .codec = "A_AC3", .lang = "eng", .channels = 8 };
  assert(audio_file_default(&a) == 2);
  a.nFile = 2;
  assert(audio_file_default(&a) == 1);
  passthrough = SOUND_PASS_TRUEHD;
  assert(audio_file_default(&a) == 0);
  puts("player audio selection passed");
  return 0;
}
