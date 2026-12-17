/* Simulate main-thread settings and receiver callbacks without a TV or worker. */
#include "../../src/core/best.c"
#include <assert.h>

static unsigned resets;
void video_audio_output_changed(void) { resets++; }
const char *store_get(const char *key, const char *fallback) {
  assert(!strcmp(key, "soundSystem"));
  return fallback;
}
int main(void) {
  const SoundPath *path = best_sound_path();
  on_sound("{\"settings\":{\"soundOutput\":\"synthetic_wireless_speakers\","
           "\"digitalSoundOutput\":\"auto\",\"eArcSupport\":\"on\"}}", NULL);
  assert(resets == 1 && path->out == SOUND_OUT_LOCAL);
  on_sound("{\"settings\":{\"soundOutput\":\"tv_speaker\"}}", NULL);
  assert(resets == 2 && path->out == SOUND_OUT_LOCAL && path->digital == SOUND_DIGITAL_AUTO);
  on_sound("{\"soundOutput\":\"tv_speaker\"}", NULL);
  on_sound("{\"returnValue\":false,\"soundOutput\":\"external_earc\"}", NULL);
  assert(resets == 2 && path->revision == 2);

  SoundPath receiver = { 0 };
  sound_path_receiver(&receiver, "{\"arcActivation\":\"eARC\",\"earcCapability\":[\"TrueHD\"]}");
  on_sound("{\"soundOutput\":\"external_earc\"}", NULL);
  unsigned requested = path->revision;
  assert(resets == 3 && !best_audio_passthrough());
  on_sound("{\"soundOutput\":\"tv_speaker\"}", NULL);
  on_sound("{\"soundOutput\":\"external_earc\"}", NULL);
  sound_receiver_reply(&receiver, requested); /* old reply after a round trip */
  assert(resets == 5 && !path->formatsKnown && !best_audio_passthrough());
  sound_receiver_reply(&receiver, path->revision);
  assert(resets == 5 && best_audio_passthrough() == SOUND_PASS_TRUEHD);
  unsigned first = path->revision;
  sound_receiver_reply(&receiver, first);
  assert(resets == 5 && path->revision == first);
  sound_path_receiver(&receiver, "{\"arcActivation\":\"eARC\",\"earcCapability\":[\"AAC\",\"DD+\"]}");
  sound_receiver_reply(&receiver, first);
  assert(resets == 6 && !best_audio_passthrough());
  sound_path_receiver(&receiver, "{\"arcActivation\":\"ARC\"}");
  sound_receiver_reply(&receiver, path->revision);
  assert(resets == 7 && !strcmp(sound_output_label(path), "HDMI ARC"));
  puts("sound settings, report invalidation and stale receiver replies passed");
}
