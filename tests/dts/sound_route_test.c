/* Simulate main-thread settings and receiver callbacks without a TV or worker. */
#include "../../src/core/best.c"
#include <assert.h>

static unsigned resets;
void video_audio_output_changed(void) { resets++; }
const char *store_get(const char *key, const char *fallback) {
  (void)key;
  return fallback;
}
cJSON *store_node(const char *key) { (void)key; return NULL; }
const char *plat_device_name(void) { return "LG webOS 11.2"; }
int hls_conv_available(void) { return 1; }

static void check_ddp(int candidate) {
  Stream source = { .filename = "Example.DDP5.1.Atmos.mkv", .url = "https://fixture.invalid/test.mkv" };
  StreamFormat fmt;
  best_stream_format(&source, &fmt);
  FmtFactsInput setup = fmtfacts_setup(100, "eng");
  FmtSource f = fmtfacts_source_formats(&source, &fmt, &setup);
  assert(f.fileAtmos && f.atmos == candidate);
  assert(!setup.pass);
}
int main(void) {
  const SoundPath *path = best_sound_path();
  check_ddp(1); /* Auto, before the TV replies. */
  on_sound("{\"settings\":{\"soundOutput\":\"synthetic_wireless_speakers\","
           "\"digitalSoundOutput\":\"auto\",\"eArcSupport\":\"on\"}}", NULL);
  assert(resets == 1 && path->out == SOUND_OUT_LOCAL);
  check_ddp(1); /* An unfamiliar output name says nothing about DD+. */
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
  check_ddp(1);
  on_sound("{\"digitalSoundOutput\":\"pcm\"}", NULL);
  check_ddp(0);
  on_sound("{\"soundOutput\":\"dolbyAtmosFlexConnect\"}", NULL);
  check_ddp(1);
  on_sound("{\"soundOutput\":\"optical\"}", NULL);
  check_ddp(0);
  on_sound("{\"soundOutput\":\"bluetooth\"}", NULL);
  check_ddp(0);
  puts("sound settings, report invalidation and stale receiver replies passed");
}
