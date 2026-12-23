/* The receiver's current audio formats, separate from the TV model's own decoders. */
#ifndef SB_SOUNDPATH_H
#define SB_SOUNDPATH_H
#include <stdint.h>
enum { SOUND_AUTO, SOUND_SPEAKERS, SOUND_RECEIVER };
enum { SOUND_OUT_UNKNOWN, SOUND_OUT_LOCAL, SOUND_OUT_ARC, SOUND_OUT_EARC };
enum { SOUND_DIGITAL_UNKNOWN, SOUND_DIGITAL_PCM, SOUND_DIGITAL_AUTO, SOUND_DIGITAL_PASS };
enum { SOUND_LINK_UNKNOWN, SOUND_LINK_INACTIVE, SOUND_LINK_ARC, SOUND_LINK_EARC };
enum { SOUND_PASS_TRUEHD = 1, SOUND_PASS_DTS = 2, SOUND_PASS_DTSHD = 4 };
enum { SOUND_OTHER, SOUND_DTS, SOUND_DTSHD, SOUND_TRUEHD, SOUND_EAC3, SOUND_AC3 };
enum { SOUND_DIRECT, SOUND_COPY, SOUND_CONVERT };
typedef struct {
  int out, digital, earc, link, formatsKnown;
  unsigned formats, revision;
  uint64_t outputId; /* includes any suffix beyond rawOutput, never logged */
  char rawOutput[48], rawDigital[32], rawEarc[16];
} SoundPath;
/* An omitted value in a settings notification leaves the previous value in place. earc: 1 on, -1 off, 0 omitted. */
int sound_path_settings(SoundPath *p, const char *out, const char *digital, int earc);
int sound_path_notification(SoundPath *p, const char *payload); /* -1 when no sound settings were returned */
void sound_path_receiver(SoundPath *p, const char *payload);
/* Only fixed labels are suitable for diagnostics. Several local routes can share an LG output name. */
const char *sound_output_label(const SoundPath *p);
const char *sound_reported_output(const SoundPath *p);
const char *sound_digital_label(const SoundPath *p);
const char *sound_earc_label(const SoundPath *p);
/* DD+ Atmos candidate: 1 possible, 0 ruled out, -1 unknown. TrueHD requires separate passthrough evidence. */
int sound_path_atmos(const SoundPath *p);
unsigned sound_path_caps(const SoundPath *p, int mode);
int sound_codec(const char *codec);
const char *sound_codec_label(const char *codec); /* fixed diagnostic label, NULL for unknown or missing */
int sound_atmos_label(const char *text, int allowJoc); /* addon text for one audio track */
int sound_codec_passes(int codec, unsigned caps);
int sound_codec_bad(int codec, unsigned caps, int dtsMode, int dtsUnavailable, int forceDts);
typedef enum { SOUND_IMMERSIVE_UNKNOWN, SOUND_IMMERSIVE_NONE, SOUND_IMMERSIVE_ATMOS } SoundImmersive;
SoundImmersive sound_immersive(const char *reported);
int sound_atmos_priority(int codec, int atmos, unsigned caps, int preferDolby); /* compare playable tracks */
int sound_track_action(const char *codec, int bad); /* audio decision if changing the picture, given a Matroska codec */
#endif
