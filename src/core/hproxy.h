/* Streams that need their own request headers (an addon's behaviorHints.proxyHeaders): the TV's media pipeline is
   given a local address instead, and a small proxy on 127.0.0.1 (this device only) fetches the real one with those
   headers on every request (ranges included), its response headers replaced where the addon says so. The subtitle
   reader, the size and hash reads go through the same address, so every request for that stream carries them. */
#ifndef SB_HPROXY_H
#define SB_HPROXY_H
#include <stddef.h>
/* the local address for url with reqHdrs / respHdrs ("Name: value" lines); 0 when the proxy cannot start (then url) */
int hproxy_url(const char *url, const char *reqHdrs, const char *respHdrs, char *out, size_t cap);

/* LG muted browsing only. Failure must leave the artwork up, never play the original with sound. */
int hproxy_muted_preview(const char *url, char *out, size_t cap);
void hproxy_stop_preview(void);

/* A file whose only sound the TV can't decode, or whose picture is Dolby Vision profile 7, converted on this device
   (libsbdts: video copied, a profile 7 picture as 8.1, the sound as Dolby Digital or as it is) and served as local HLS:
   /h/<id>/index.m3u8 and /h/<id>/<n>.ts, or, for a file without a keyframe index, one stream
   /h/<id>/all.ts?t=<seconds>. One conversion at a time; calls for the main thread (the work is on threads) */
typedef struct {
  int indexed, continuous; /* a keyframe index, and whether served as one stream (no index or HC_CONTINUOUS) */
  int outCh, dvIn, dvOut, joc, copiedAudio, audioTracks, inCh;
  double dur;
  char vcodec[16], acodec[16], path[96];
} HlsConvInfo;
typedef struct {
  unsigned playlists, inits, video, audio, cuts;
  char packError[160];
  /* Converter input estimates, not the TV playback buffer. Zero when unavailable. */
  double netMbps, needMbps, aheadSec, targetSec;
  int parallel, ringMiB;
  unsigned readStalls; /* demuxer waits of at least 250 ms */
  int inputError, inputHttp; /* outstanding range failure, cleared by a successful read */
} HlsConvStats;
enum {
  HC_NOINDEX = 1,
  HC_DV81 = 2,
  HC_COPYAUDIO = 4,
  HC_CONTINUOUS = 8,
  HC_FMP4 = 16,
  HC_DVH1 = 32,
  HC_MUXED = 64,
  HC_SUPPLEMENTAL = 128,
  HC_AUTOAUDIO = 256,
  HC_CONVERT_DTS = 512,
  HC_CONVERT_TRUEHD = 1024,
  HC_KEEP_DV81 = 2048 /* allow the converter's validated 8.1 signal through the TS proxy */
}; /* the file is known to have no Cues; profile 7 as 8.1; the audio track as it is; one stream all.ts?t= even with an
      index (#81: the remux for MKVs LG's player cannot seek in; no HLS, so no HEVC-in-HLS question) */
#if SB_HAS_DTS
int hls_conv_available(void); /* the converter library is installed */
void hls_conv_start(const char *url, int audioOrd,
                    int flags); /* audioOrd among the file's audio tracks (-1 the first DTS / TrueHD) */
int hls_conv_poll(char *url, size_t cap, char *why, size_t whyCap,
                  HlsConvInfo *info); /* 0 opening, 1 ready (url to load), -1 failed (why) */
void hls_conv_stop(void);
int hls_conv_pack_failure(char *why, size_t cap);
HlsConvStats hls_conv_stats(void);
#else
static inline int hls_conv_available(void) {
  return 0;
}
static inline void hls_conv_start(const char *url, int audioOrd, int flags) {
  (void)url;
  (void)audioOrd;
  (void)flags;
}
static inline int hls_conv_poll(char *url, size_t cap, char *why, size_t whyCap, HlsConvInfo *info) {
  (void)url;
  (void)cap;
  (void)why;
  (void)whyCap;
  (void)info;
  return -1;
}
static inline void hls_conv_stop(void) {}
static inline int hls_conv_pack_failure(char *why, size_t cap) {
  (void)why;
  (void)cap;
  return 0;
}
static inline HlsConvStats hls_conv_stats(void) {
  return (HlsConvStats){ 0 };
}
#endif
#endif
