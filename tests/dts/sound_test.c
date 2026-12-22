#include "core/soundpath.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

int main(void) {
  SoundPath p = { 0 };
  assert(sound_path_atmos(&p) == -1);
  assert(sound_path_notification(&p, "{\"returnValue\":true,\"subscribed\":true}") == -1);
  assert(sound_path_notification(&p, "{\"returnValue\":false,\"soundOutput\":\"external_earc\"}") == -1);
  assert(!sound_path_caps(&p, SOUND_AUTO));
  assert(sound_path_caps(&p, SOUND_RECEIVER) == SOUND_PASS_TRUEHD);
  assert(
      sound_path_notification(
          &p,
          "{\"settings\":{\"soundOutput\":\"external_arc\",\"soundOutputDigital\":\"passThrough\",\"eArcSupport\":true}}") ==
      1);
  assert(!sound_path_caps(&p, SOUND_AUTO));
  assert(!strcmp(p.rawOutput, "external_arc") && !strcmp(p.rawDigital, "passThrough") &&
         !strcmp(p.rawEarc, "true"));
  assert(!sound_path_caps(&p, SOUND_SPEAKERS));

  sound_path_receiver(
      &p,
      "{\"returnValue\":true,\"arcActivation\":\"eARC\",\"advancedEarcCapability\":[{\"audioCodingType\":\"MAT2PCM\"},{\"audioCodingType\":\"DTSHD_MA\"}]}");
  unsigned caps = sound_path_caps(&p, SOUND_AUTO);
  assert(caps == (SOUND_PASS_TRUEHD | SOUND_PASS_DTS | SOUND_PASS_DTSHD));
  assert(sound_path_atmos(&p) == 1);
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
  assert(!p.formatsKnown && !sound_path_caps(&p, SOUND_AUTO));
  assert(sound_path_caps(&p, SOUND_RECEIVER) == SOUND_PASS_TRUEHD);
  sound_path_receiver(&p, "{\"arcActivation\":\"ARC\",\"earcCapability\":[\"MAT2PCM\",\"DTSHD_MA\"]}");
  assert(sound_path_caps(&p, SOUND_AUTO) == SOUND_PASS_DTS);
  assert(sound_path_atmos(&p) == 1);
  sound_path_receiver(&p, "{\"arcActivation\":\"None\"}");
  assert(sound_path_atmos(&p) == 0);
  assert(!sound_path_caps(&p, SOUND_AUTO));
  assert(sound_path_settings(&p, NULL, "pcm", 0));
  assert(sound_path_atmos(&p) == 0);
  assert(!sound_path_caps(&p, SOUND_RECEIVER));

  const struct {
    const char *output, *label;
    int atmos;
  } local[] = {
    { "tv_speaker", "TV speakers", 1 },
    { "bt_soundbar", "Bluetooth", 0 },
    { "optical", "Optical", 0 },
    { "tv_speaker_optical", "TV speakers + optical", 0 },
    { "dolbyAtmosFlexConnect", "LG FlexConnect", 1 },
    { "tv_external_speaker", "TV speakers + optical", -1 },
    { "tv_speaker_headphone", "TV speakers + headphones", -1 },
    { "tv_speaker_bluetooth", "TV speakers + Bluetooth", -1 },
    { "headphone", "Headphones", -1 },
    { "lineout", "Line out", -1 },
    { "external_speaker", "External speakers", -1 },
    { "unknown_new_route", "Sound output unknown", -1 }
  };
  for (unsigned i = 0; i < sizeof local / sizeof *local; i++) {
    assert(sound_path_settings(&p, local[i].output, "passThrough", 1));
    assert(!sound_path_settings(&p, local[i].output, NULL, 0));
    assert(!strcmp(p.rawOutput, local[i].output));
    assert(!strcmp(sound_output_label(&p), local[i].label));
    assert(sound_path_atmos(&p) == local[i].atmos);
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
  assert(!sound_path_caps(&p, SOUND_AUTO));
  sound_path_receiver(&p, "{\"arcActivation\":\"eARC\",\"earcCapability\":[\"TrueHD\"]}");
  assert(sound_path_caps(&p, SOUND_AUTO) == SOUND_PASS_TRUEHD);
  assert(sound_path_settings(&p, "earc", NULL, 0));
  assert(!p.formatsKnown && !p.formats && !sound_path_caps(&p, SOUND_AUTO));
  assert(sound_path_settings(&p, "tv_speaker", NULL, 0));
  assert(!sound_path_caps(&p, SOUND_AUTO));
  assert(!strcmp(sound_output_label(&p), "TV speakers"));
  assert(sound_path_notification(&p, "{\"soundOutput\":\"\"}") < 0);
  assert(!strcmp(p.rawOutput, "tv_speaker"));
  assert(!strcmp(sound_reported_output(&p), "tv_speaker"));
  assert(sound_path_settings(&p, "dolbyAtmosFlexConnect", NULL, 0));
  assert(!strcmp(sound_reported_output(&p), "dolbyAtmosFlexConnect"));
  assert(sound_path_notification(&p, NULL) < 0);
  assert(sound_path_notification(&p, "{\"soundOutput\":\"opaque\\nURL\",\"digitalSoundOutput\":\"secret\"}") == 1);
  assert(!strcmp(sound_output_label(&p), "Sound output unknown"));
  assert(!strcmp(sound_reported_output(&p), "Sound output unknown"));
  assert(!strcmp(sound_digital_label(&p), "unreported"));
  char longName[96];
  memset(longName, 'x', sizeof longName - 1);
  longName[sizeof longName - 1] = 0;
  assert(sound_path_settings(&p, longName, NULL, 0));
  assert(!sound_path_settings(&p, longName, NULL, 0));
  longName[sizeof longName - 2] = 'y';
  assert(sound_path_settings(&p, longName, NULL, 0));
  puts("sound path and conversion decisions passed");
}
