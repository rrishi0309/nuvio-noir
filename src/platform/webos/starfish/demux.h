#ifndef NOIR_STARFISH_DEMUX_H
#define NOIR_STARFISH_DEMUX_H
#include <stdint.h>

/* Private ABI of libstarfish. No FFmpeg types, filenames, URLs or network protocols cross it. */
enum { SF_AAC, SF_AC3, SF_EAC3 };
typedef struct {
  int hevc, width, height, fpsNum, fpsDen, audio, channels, sampleRate;
  char language[16];
  double duration;
} SfFormat;
typedef struct {
  const uint8_t *data; /* valid until next/seek/close */
  int bytes, video;
  int64_t ns;
} SfPacket;
typedef struct SfInput SfInput;
typedef int (*SfRead)(void *, int64_t at, uint8_t *dst, int bytes, int64_t *size);
typedef int (*SfCancel)(void *);
typedef struct {
  SfInput *(*open)(SfRead, SfCancel, void *, SfFormat *);
  int (*seek)(SfInput *, double seconds);
  int (*next)(SfInput *, SfPacket *); /* 1 packet, 0 EOF, -1 unsupported or error */
  void (*close)(SfInput *);
} SfDemux;
typedef const SfDemux *(*SfGetDemux)(void);
#endif
