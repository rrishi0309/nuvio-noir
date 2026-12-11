#include "core/soundpath.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

int main(void) {
  SoundPath p = { 0 };
  assert(sound_path_notification(&p, "{\"returnValue\":true,\"subscribed\":true}") == -1);
  assert(sound_path_notification(&p, "{\"returnValue\":false,\"soundOutput\":\"external_earc\"}") == -1);
  assert(!sound_path_caps(&p, SOUND_AUTO));
  assert(sound_path_caps(&p, SOUND_RECEIVER) == SOUND_PASS_TRUEHD);
  assert(
      sound_path_notification(
          &p,
          "{\"settings\":{\"soundOutput\":\"external_arc\",\"soundOutputDigital\":\"passThrough\",\"eArcSupport\":true}}") ==
      1);
  assert(sound_path_caps(&p, SOUND_AUTO) == SOUND_PASS_TRUEHD);
  assert(!strcmp(p.rawOutput, "external_arc") && !strcmp(p.rawDigital, "passThrough") &&
         !strcmp(p.rawEarc, "true"));
  assert(!sound_path_caps(&p, SOUND_SPEAKERS));

  sound_path_receiver(
      &p,
      "{\"returnValue\":true,\"arcActivation\":\"eARC\",\"advancedEarcCapability\":[{\"audioCodingType\":\"MAT2PCM\"},{\"audioCodingType\":\"DTSHD_MA\"}]}");
  unsigned caps = sound_path_caps(&p, SOUND_AUTO);
  assert(caps == (SOUND_PASS_TRUEHD | SOUND_PASS_DTS | SOUND_PASS_DTSHD));
  assert(!sound_codec_bad(SOUND_TRUEHD, caps, 0, 1, 0));
  assert(sound_atmos_priority(SOUND_TRUEHD, 1, caps, 1) > sound_atmos_priority(SOUND_EAC3, 1, caps, 1));
  assert(!sound_codec_bad(SOUND_DTSHD, caps, 0, 1, 0));
  assert(sound_codec_bad(SOUND_DTSHD, caps, 1, 0, 0));
  assert(sound_codec_bad(SOUND_DTSHD, caps, 0, 0, 1));
  assert(sound_track_action("A_TRUEHD", 0) == SOUND_COPY);
  assert(sound_track_action("A_DTS", 0) == SOUND_COPY);
  assert(sound_track_action("A_EAC3", 1) == SOUND_COPY);
  assert(sound_track_action("A_TRUEHD", 1) == SOUND_CONVERT);
  assert(sound_track_action("A_DTS", 1) == SOUND_CONVERT);
  assert(sound_track_action("A_FLAC", 0) == SOUND_DIRECT);
  assert(sound_codec("E-AC-3 JOC") == SOUND_EAC3);
  assert(sound_codec("AC3 PLUS") == SOUND_EAC3);

  sound_path_receiver(&p, "{\"arcActivation\":\"eARC\",\"earcCapability\":[\"DD+\",\"DTS\"]}");
  caps = sound_path_caps(&p, SOUND_AUTO);
  assert(caps == SOUND_PASS_DTS);
  assert(sound_codec_bad(SOUND_TRUEHD, caps, 0, 0, 0));
  assert(sound_codec_bad(SOUND_DTSHD, caps, 0, 1, 0));
  assert(!sound_codec_bad(SOUND_EAC3, caps, 0, 1, 0));
  assert(sound_path_caps(&p, SOUND_RECEIVER) == (SOUND_PASS_DTS | SOUND_PASS_TRUEHD));

  assert(sound_path_notification(&p, "{\"settings\":{\"digitalSoundOutput\":\"auto\"}}") == 1);
  assert(!strcmp(p.rawOutput, "external_arc") && !strcmp(p.rawDigital, "auto") && !strcmp(p.rawEarc, "true"));
  sound_path_receiver(&p, "{\"arcActivation\":\"eARC\",\"earcCapability\":[\"DD+\"]}");
  assert(sound_path_caps(&p, SOUND_AUTO) == 0);
  sound_path_receiver(&p, "{\"arcActivation\":\"eARC\"}");
  assert(sound_path_caps(&p, SOUND_AUTO) == SOUND_PASS_TRUEHD);
  sound_path_receiver(&p, "{\"arcActivation\":\"ARC\",\"earcCapability\":[\"MAT2PCM\",\"DTSHD_MA\"]}");
  assert(sound_path_caps(&p, SOUND_AUTO) == SOUND_PASS_DTS);
  sound_path_receiver(&p, "{\"arcActivation\":\"None\"}");
  assert(!sound_path_caps(&p, SOUND_AUTO));
  assert(sound_path_settings(&p, NULL, "pcm", 0));
  assert(!sound_path_caps(&p, SOUND_RECEIVER));

  const char *local[] = { "tv_speaker",         "bt_soundbar",           "optical",
                          "tv_speaker_optical", "dolbyAtmosFlexConnect", "unknown_new_route" };
  for (unsigned i = 0; i < sizeof local / sizeof *local; i++) {
    sound_path_settings(&p, local[i], "passThrough", 1);
    assert(!sound_path_caps(&p, SOUND_RECEIVER));
    assert(sound_codec_bad(SOUND_TRUEHD, sound_path_caps(&p, SOUND_AUTO), 0, 0, 0));
    assert(!sound_codec_bad(SOUND_EAC3, 0, 0, 1, 0));
  }
  assert(sound_atmos_priority(SOUND_EAC3, 1, 0, 0) > sound_atmos_priority(SOUND_AC3, 0, 0, 0));
  assert(sound_atmos_priority(SOUND_EAC3, 1, 0, 1) > sound_atmos_priority(SOUND_TRUEHD, 1, 0, 1));
  assert(sound_path_settings(&p, "external_arc", "passThrough", -1));
  assert(!sound_path_caps(&p, SOUND_AUTO));
  assert(sound_path_settings(&p, "external_earc", "passThrough", 1));
  assert(!sound_path_settings(&p, NULL, NULL, 0));
  sound_path_receiver(&p, "{\"returnValue\":false}");
  assert(sound_path_caps(&p, SOUND_AUTO) == SOUND_PASS_TRUEHD);
  assert(sound_path_settings(&p, "tv_speaker", NULL, 0));
  assert(!sound_path_caps(&p, SOUND_AUTO));
  puts("sound path and conversion decisions passed");
}
