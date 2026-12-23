/* libsbdts: a file whose only sound the TV can't decode (DTS, TrueHD) as MPEG-TS the TV's own player takes, made as
   it is asked for. The video is copied packet for packet (Matroska's length-prefixed H.264 / HEVC turned into start
   codes); one audio track is decoded (DTS: the core only, never the lossless extension; TrueHD: its 5.1 downmix) and
   encoded as AC3, 5.1 at 640 kb/s (2.0 at 256 kb/s from a stereo source).

   - Segments come from the keyframe index (Matroska's Cues): keyframes grouped to about 2 s or more. A segment that
     follows the one made last continues the same reading, encoders and muxer; any other starts over with a seek.
   - Timestamps: the video keeps the file's own. Matroska stores presentation times only, and MPEG-TS needs decode
     times too: with no video decoder to learn the reorder depth, the n-th packet in decode order takes the n-th
     smallest presentation time seen over a window of LOOK packets, LOOK frames earlier (always at or before its own).
     The audio runs on its own clock from the first decoded frame kept (1536 samples a frame), so encoded frames
     never drift or overlap; a jump in the source of more than 250 ms starts that clock again.
   - Memory: packets waiting for the other stream are capped (QMAX, about 8 MiB); past the cap the stream that is
     there is written without waiting. The reading itself is the app's (its ring of 4 MiB).
   - Each segment ends with the muxer flushed, so a segment is complete when its response ends.
   - Dolby Vision (SBD_DV81): a profile 7 picture (a base layer, an enhancement layer and the RPU in each frame) goes
     out as single-layer profile 8.1, which TVs with Dolby Vision take from a stream: the enhancement layer's NAL units
     are left out, each RPU is rewritten by libdovi (sbdovi_to81, tools/dovi), the base layer is copied as it is. The
     stream table says so: the video's entry in the PMT gets the DOVI registration and the Dolby Vision video stream
     descriptor (the TS writer has neither), written into each PMT as it goes out. A profile 8 or 5 picture can
     carry its existing RPUs. For 8.1, a startup probe checks the base-layer SPS and finds a valid profile 8 RPU
     before declaring Dolby Vision. Incompatible RPUs are removed. Failed profile 7 rewrites are counted.
   - SBD_COPYAUDIO: the audio track goes out as the file has it (AC3, E-AC3, AAC, DTS...): no decoder, no encoder. */
#include "core/sbdts.h"
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <libswresample/swresample.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/opt.h>
#include <libavutil/channel_layout.h>
#include <libavutil/avstring.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/pixdesc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#define API __attribute__((visibility("default")))
#define QMAX (8u << 20)
#define IOBUF (64 << 10)
#define LOOK 4
#define EPS 0.0015
#define PMT_PID 0x1000 /* the TS writer's first PMT */

extern int avpriv_eac3_joc_complexity(const uint8_t *buf, size_t size); /* ffmpeg-mov-dolby.patch */
extern int avpriv_sb_hevc_sps(const uint8_t *buf, int size, AVCodecParameters *colour); /* ffmpeg-hevc-ps-order.patch */
extern ptrdiff_t sbdovi_to81(const uint8_t *src, size_t len, uint8_t *dst,
                             size_t cap); /* tools/dovi: one RPU for 8.1, its size or -1 */
extern int sbdovi_profile(const uint8_t *src, size_t len); /* tools/dovi: validated RPU payload */

typedef struct QE {
  AVPacket *p;
  double t;
  int seg, has;
  struct QE *next;
} QE; /* t: decode time (s); has: decode time known */
typedef struct {
  QE *h, *t;
  size_t bytes;
  int n;
} Q;

struct SbdSrc {
  sbd_read rd;
  void *ud;
  long long size, pos, matroskaStart;
  volatile int *stop;
  double readWait;
  long long readCnt, budget; /* budget: reads allowed (0 = any) */
  AVFormatContext *ic;
  AVIOContext *io;
  int vi, ai;
  AVRational vtb, atb;
  AVBSFContext *bsf;
  AVCodecContext *dec, *enc;
  SwrContext *swr;
  int swrChecked;
  AVAudioFifo *fifo;
  AVFrame *fr, *ef, *cv;
  AVPacket *pk;
  int outRate, dialnorm;
  double *seg;
  int nseg;
  sbd_info info;
  /* the run */
  int next, curVSeg, runSeg;
  double segEnd;
  AVFormatContext *oc;
  unsigned char *obuf;
  sbd_write w;
  void *wud;
  int werr;
  Q vq, aq, probe;
  int64_t pend[LOOK + 2];
  int npend;
  int64_t lastDts;
  int64_t fd;
  int vEof, aEof, needKey;
  double keyAt;
  int64_t grid;
  int gridOn;
  double audioFrom;
  size_t peak;
  sbd_stats *st;
  int mp4, muxed, prime, wroteV, wroteA;
  const char *mp4Tag;
  unsigned char *init[3];
  size_t initLen[3];
  sbd_write audioWrite;
  void *audioUd;
  int fragmentTrack, fragmentTracks;
  int copyA, dv81, dvCheck, dvDrop, nls, probeReady;
  uint8_t desc[16];
  int descLen; /* desc: the video's PMT descriptors (Dolby Vision), descLen 0 none */
  uint8_t *nal;
  size_t nalCap;
  uint8_t tsb[188 * 2];
  int tsc;
  uint8_t *wb;
  int wbCap;
};

static double cpu_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
static double wall_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
static void say(char *err, int n, const char *what, int code) {
  char e[96] = "";
  if (code)
    av_strerror(code, e, sizeof e);
  snprintf(err, n, "%s%s%s", what, code ? ": " : "", e);
}

/* ---- reading: through the app ---- */
static int io_read(void *o, uint8_t *buf, int n) {
  SbdSrc *s = o;
  if (s->stop && *s->stop)
    return AVERROR_EXIT;
  if (s->budget && s->readCnt > s->budget)
    return AVERROR_EXIT;
  double t0 = wall_now();
  int r = s->rd(s->ud, s->pos, buf, n);
  s->readWait += wall_now() - t0;
  if (r > 0) {
    s->pos += r;
    s->readCnt += r;
    return r;
  }
  return r == 0 ? AVERROR_EOF : (s->stop && *s->stop) ? AVERROR_EXIT : AVERROR(EIO);
}
static int64_t io_seek(void *o, int64_t off, int whence) {
  SbdSrc *s = o;
  whence &= ~AVSEEK_FORCE;
  if (whence == AVSEEK_SIZE)
    return s->size > 0 ? s->size : AVERROR(ENOSYS);
  int64_t p = whence == SEEK_SET                  ? off
              : whence == SEEK_CUR                ? s->pos + off
              : whence == SEEK_END && s->size > 0 ? s->size + off
                                                  : -1;
  if (p < 0)
    return AVERROR(EINVAL);
  s->pos = p;
  return p;
}
static int interrupted(void *o) {
  SbdSrc *s = o;
  return (s->stop && *s->stop) || (s->budget && s->readCnt > s->budget);
}

/* ---- queues ---- */
static int q_push(SbdSrc *s, Q *q, AVPacket *p, double t, int seg, int has) {
  QE *e = av_mallocz(sizeof *e);
  if (!e) {
    av_packet_free(&p);
    return -1;
  }
  e->p = p;
  e->t = t;
  e->seg = seg;
  e->has = has;
  if (q->t)
    q->t->next = e;
  else
    q->h = e;
  q->t = e;
  q->bytes += p->size;
  q->n++;
  size_t tot = s->vq.bytes + s->aq.bytes;
  if (tot > s->peak)
    s->peak = tot;
  return 0;
}
static AVPacket *q_pop(Q *q) {
  QE *e = q->h;
  if (!e)
    return NULL;
  q->h = e->next;
  if (!q->h)
    q->t = NULL;
  q->bytes -= e->p->size;
  q->n--;
  AVPacket *p = e->p;
  av_free(e);
  return p;
}
static void q_clear(Q *q) {
  AVPacket *p;
  while ((p = q_pop(q)))
    av_packet_free(&p);
}

/* ---- Dolby Vision 7 -> 8.1: one frame in start-code form ----
   Every NAL unit of the base layer is copied; type 63 (the enhancement layer, as profile 7 interleaves it in one track)
   and anything with a nonzero layer id are left out; type 62 (the RPU) is rewritten. 1 done (*out, *on: the frame, its
   size; 0 when nothing is left), 0 not start-code data (the frame goes as it is) */
static const uint8_t *next_sc(const uint8_t *p, const uint8_t *e, int *len) {
  for (; e - p >= 3; p++) {
    if (p[0] || p[1])
      continue;
    if (p[2] == 1) {
      *len = 3;
      return p;
    }
    if (e - p >= 4 && !p[2] && p[3] == 1) {
      *len = 4;
      return p;
    }
  }
  *len = 0;
  return e;
}

static int rpu_is_81(const uint8_t *u, const uint8_t *end) {
  if (end - u < 2 || end - u > 65538 || (u[0] & 0x81) || (u[1] & 0xf8) || !(u[1] & 7))
    return 0;
  const uint8_t *payload = u + 2;
  while (end > payload && !end[-1])
    end--;
  return sbdovi_profile(payload, (size_t)(end - payload)) == 8;
}

/* Compact an Annex B buffer in place when out is set, or measure it without writing. */
static int hevc_filter_rpus(const uint8_t *b, int n, uint8_t *out, int dropAll) {
  if (n <= 0)
    return n;
  const uint8_t *e = b + n;
  int sl;
  const uint8_t *p = next_sc(b, e, &sl), *start = b;
  int kept = 0;
  while (p < e) {
    const uint8_t *u = p + sl;
    int nl;
    const uint8_t *q = next_sc(u, e, &nl);
    if (u < q && ((u[0] >> 1) & 63) == 62 && (dropAll || !rpu_is_81(u, q))) {
      if (out && p > start)
        memmove(out + kept, start, (size_t)(p - start));
      kept += (int)(p - start);
      start = q;
    }
    p = q;
    sl = nl;
  }
  if (out && e > start)
    memmove(out + kept, start, (size_t)(e - start));
  return kept + (int)(e - start);
}

typedef struct {
  int sps, depth, picture, rpu;
  AVCodecParameters colour;
} DvProbe;

static int known_transfer(int trc) {
  return trc > AVCOL_TRC_RESERVED0 && trc < AVCOL_TRC_NB &&
         trc != AVCOL_TRC_UNSPECIFIED && trc != AVCOL_TRC_RESERVED;
}

static void set_hevc_colour(AVCodecParameters *par, const AVCodecParameters *colour) {
  par->color_trc = colour->color_trc;
  par->color_space = colour->color_space;
  par->color_primaries = colour->color_primaries;
  par->color_range = colour->color_range;
}

static void dv_scan(DvProbe *probe, const uint8_t *p, int size, int nls) {
  if (size <= 0)
    return;
  const uint8_t *e = p + size;
  int sl = nls;
  if (!nls)
    p = next_sc(p, e, &sl);
  while (p < e) {
    if (e - p < sl)
      return;
    const uint8_t *u = p + sl;
    if (nls) {
      uint32_t n = 0;
      for (int i = 0; i < nls; i++)
        n = (n << 8) | p[i];
      if (n < 2 || n > (size_t)(e - u))
        return;
      p = u + n;
    } else
      p = next_sc(u, e, &sl);
    if (p - u < 2 || (u[0] & 0x81) || (u[1] & 0xf8) || !(u[1] & 7))
      continue;
    int type = (u[0] >> 1) & 63;
    if (type < 32)
      probe->picture = 1;
    if (type == 33 && !probe->picture) {
      AVCodecParameters colour = {0};
      int depth = avpriv_sb_hevc_sps(u, (int)(p - u), &colour);
      if (!probe->sps)
        probe->colour = colour;
      else {
        if (probe->colour.color_trc != colour.color_trc)
          probe->colour.color_trc = AVCOL_TRC_UNSPECIFIED;
        if (probe->colour.color_primaries != colour.color_primaries)
          probe->colour.color_primaries = AVCOL_PRI_UNSPECIFIED;
        if (probe->colour.color_space != colour.color_space)
          probe->colour.color_space = AVCOL_SPC_UNSPECIFIED;
        if (probe->colour.color_range != colour.color_range)
          probe->colour.color_range = AVCOL_RANGE_UNSPECIFIED;
      }
      if (!probe->sps)
        probe->depth = depth;
      else if (probe->depth != depth)
        probe->depth = 0;
      probe->sps++;
    } else if (type == 62 && !probe->rpu)
      probe->rpu = rpu_is_81(u, p);
  }
}

static int dv_probe(SbdSrc *s, int checkJoc) {
  AVCodecParameters *par = s->bsf->par_out;
  DvProbe header = {0}, stream = {0};
  dv_scan(&header, par->extradata, par->extradata_size, 0);
  int r = 0, video = 0, audio = 0, badBase = 0;
  s->readCnt = 0;
  /* Bound the startup check at packet boundaries so the demuxer can continue from here. */
  for (int n = 0; n < 256 && s->readCnt < (8 << 20) && s->probe.bytes < (8 << 20); n++) {
    int needVideo = !badBase && !(stream.picture && stream.rpu) && video < 32;
    int needAudio = checkJoc && audio < 12 && !s->info.joc && s->readCnt < (4 << 20);
    if (!needVideo && !needAudio)
      break;
    r = av_read_frame(s->ic, s->pk);
    if (r < 0)
      break;
    if (s->pk->stream_index == s->vi && needVideo) {
      dv_scan(&stream, s->pk->data, s->pk->size, s->nls);
      video++;
      const DvProbe *base = stream.sps ? &stream : &header;
      int trc = base->colour.color_trc;
      badBase = stream.picture && ((base->depth && base->depth < 10) ||
                                   (known_transfer(trc) && trc != AVCOL_TRC_SMPTE2084));
    } else if (s->pk->stream_index == s->ai && needAudio) {
      s->info.joc = avpriv_eac3_joc_complexity(s->pk->data, (size_t)s->pk->size);
      audio++;
    }
    AVPacket *saved = av_packet_alloc();
    if (!saved)
      return AVERROR(ENOMEM);
    av_packet_move_ref(saved, s->pk);
    if (q_push(s, &s->probe, saved, 0, 0, 0) < 0)
      return AVERROR(ENOMEM);
  }
  if (s->stop && *s->stop)
    return AVERROR_EXIT;
  if (r < 0 && r != AVERROR_EOF)
    return r;
  s->dvDrop |= badBase || !stream.rpu;
  if (s->dvDrop) {
    s->info.dvOut = 0;
    s->descLen = 0;
    av_packet_side_data_remove(par->coded_side_data, &par->nb_coded_side_data, AV_PKT_DATA_DOVI_CONF);
    const DvProbe *base = stream.sps ? &stream : &header;
    if (base->depth && known_transfer(base->colour.color_trc))
      set_hevc_colour(par, &base->colour);
  }
  if (par->extradata_size) {
    int n = hevc_filter_rpus(par->extradata, par->extradata_size, par->extradata, s->dvDrop);
    memset(par->extradata + n, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    par->extradata_size = n;
  }
  return 0;
}

static int dv_frame(SbdSrc *s, const uint8_t *b, int n, int *on) {
  const uint8_t *e = b + n;
  int sl;
  const uint8_t *p = next_sc(b, e, &sl);
  if (!sl)
    return 0;
  size_t need = (size_t)n + 4096;
  if (need > s->nalCap) {
    uint8_t *nb = av_realloc(s->nal, need);
    if (!nb)
      return 0;
    s->nal = nb;
    s->nalCap = need;
  }
  size_t o = 0;
  while (p < e) {
    const uint8_t *u = p + sl;
    int nl;
    const uint8_t *q = next_sc(u, e, &nl);
    size_t ul = (size_t)(q - u);
    if (ul >= 2) {
      int type = (u[0] >> 1) & 63, layer = ((u[0] & 1) << 5) | (u[1] >> 3);
      if (type == 63 || layer)
        s->st->elDropped++;
      else if (type == 62) {
        if (s->nalCap - o < 4)
          break;
        memcpy(s->nal + o, "\0\0\0\1", 4);
        ptrdiff_t k = sbdovi_to81(u, ul, s->nal + o + 4, s->nalCap - o - 4);
        if (k > 0) {
          o += 4 + (size_t)k;
          s->st->rpuOk++;
        } else
          s->st->rpuBad++; /* (the frame goes without it) */
      } else {
        if (s->nalCap - o < ul + 4)
          break;
        memcpy(s->nal + o, "\0\0\0\1", 4);
        memcpy(s->nal + o + 4, u, ul);
        o += 4 + ul;
      }
    }
    p = q;
    sl = nl;
  }
  *on = (int)o;
  return 1;
}
/* the descriptors for the video's entry: the DOVI registration, then the Dolby Vision video stream descriptor (version
   1.0, profile, level, RPU / enhancement layer / base layer present, the base layer's compatibility) */
static void dv_desc(SbdSrc *s, int profile, int level, int compat) {
  uint8_t *d = s->desc;
  int k = 0;
  unsigned v = (unsigned)(profile & 0x7f) << 9 | (unsigned)(level & 0x3f) << 3 | 1u << 2 | 0u << 1 | 1u;
  d[k++] = 0x05;
  d[k++] = 4;
  d[k++] = 'D';
  d[k++] = 'O';
  d[k++] = 'V';
  d[k++] = 'I';
  d[k++] = 0xB0;
  d[k++] = 5;
  d[k++] = 1;
  d[k++] = 0;
  d[k++] = (uint8_t)(v >> 8);
  d[k++] = (uint8_t)v;
  d[k++] = (uint8_t)((compat & 15) << 4);
  s->descLen = k;
}
static uint32_t crc32_mpeg(const uint8_t *p, int n) {
  uint32_t c = 0xFFFFFFFFu;
  while (n--) {
    c ^= (uint32_t)*p++ << 24;
    for (int i = 0; i < 8; i++)
      c = c & 0x80000000u ? c << 1 ^ 0x04C11DB7u : c << 1;
  }
  return c;
}
/* one TS packet: a PMT that starts in it gets the descriptors in the HEVC entry (its length, the section's and the
   CRC again); a PMT already carrying them, or one with no room, is left as it is */
static void pmt_fix(SbdSrc *s, uint8_t *t) {
  if (t[0] != 0x47 || !(t[1] & 0x40) || (((t[1] & 0x1f) << 8) | t[2]) != PMT_PID || (t[3] & 0x30) != 0x10)
    return;
  uint8_t *sec = t + 5 + t[4];
  if (sec + 12 > t + 188 || sec[0] != 0x02)
    return;
  int sl = ((sec[1] & 0x0f) << 8) | sec[2], end = 3 + sl;
  if (sec + end + s->descLen > t + 188 || sl < 13)
    return;
  int pil = ((sec[10] & 0x0f) << 8) | sec[11], at = 12 + pil;
  while (at + 5 <= end - 4) {
    int type = sec[at], eil = ((sec[at + 3] & 0x0f) << 8) | sec[at + 4], de = at + 5 + eil;
    if (de > end - 4)
      return;
    if (type == 0x24) {
      for (int i = at + 5; i + 1 < de; i += 2 + sec[i + 1])
        if (sec[i] == 0xB0)
          return; /* (done already) */
      memmove(sec + de + s->descLen, sec + de, (size_t)(end - de));
      memcpy(sec + de, s->desc, (size_t)s->descLen);
      eil += s->descLen;
      sec[at + 3] = (uint8_t)(0xf0 | eil >> 8);
      sec[at + 4] = (uint8_t)eil;
      sl += s->descLen;
      end += s->descLen;
      sec[1] = (uint8_t)((sec[1] & 0xf0) | sl >> 8);
      sec[2] = (uint8_t)sl;
      uint32_t c = crc32_mpeg(sec, end - 4);
      sec[end - 4] = (uint8_t)(c >> 24);
      sec[end - 3] = (uint8_t)(c >> 16);
      sec[end - 2] = (uint8_t)(c >> 8);
      sec[end - 1] = (uint8_t)c;
      return;
    }
    at = de;
  }
}

/* ---- video decode times ---- */
static void dts_assign(SbdSrc *s, int final) {
  while (s->npend > (final ? 0 : LOOK)) {
    QE *e = s->vq.h;
    while (e && e->has)
      e = e->next;
    if (!e) {
      s->npend = 0;
      return;
    }
    int mi = 0;
    for (int i = 1; i < s->npend; i++)
      if (s->pend[i] < s->pend[mi])
        mi = i;
    int64_t d = s->pend[mi] - LOOK * s->fd;
    s->pend[mi] = s->pend[--s->npend];
    if (e->p->pts != AV_NOPTS_VALUE && d > e->p->pts)
      d = e->p->pts;
    if (s->lastDts != AV_NOPTS_VALUE && d <= s->lastDts)
      d = s->lastDts + 1;
    s->lastDts = d;
    e->p->dts = d;
    e->t = d * av_q2d(s->vtb);
    e->has = 1;
  }
}
static int seg_at(SbdSrc *s, double t) {
  int a = 0, z = s->nseg - 1;
  while (a < z) {
    int m = (a + z + 1) / 2;
    if (s->seg[m] <= t + EPS)
      a = m;
    else
      z = m - 1;
  }
  return a;
}
static void video_out(SbdSrc *s, AVPacket *p) {
  if (p->pts == AV_NOPTS_VALUE)
    p->pts = p->dts;
  if (p->pts == AV_NOPTS_VALUE) {
    av_packet_free(&p);
    return;
  }
  if (s->dv81) {
    int on = 0; /* profile 7 -> 8.1: the frame rewritten into a packet of its own */
    if (dv_frame(s, p->data, p->size, &on)) {
      if (!on) {
        av_packet_free(&p);
        return;
      }
      if (on > p->size) {
        if (av_grow_packet(p, on - p->size) < 0) {
          av_packet_free(&p);
          return;
        }
      } else
        av_shrink_packet(p, on);
      if (av_packet_make_writable(p) < 0) {
        av_packet_free(&p);
        return;
      }
      memcpy(p->data, s->nal, (size_t)on);
    }
  }
  double t = p->pts * av_q2d(s->vtb);
  if (!s->prime && s->runSeg >= 0 && (p->flags & AV_PKT_FLAG_KEY))
    while (s->curVSeg + 1 < s->nseg && t >= s->seg[s->curVSeg + 1] - EPS)
      s->curVSeg++; /* a keyframe opening the next segment */
  p->dts = AV_NOPTS_VALUE;
  if (s->npend < LOOK + 2)
    s->pend[s->npend++] = p->pts;
  q_push(s, &s->vq, p, t, s->runSeg >= 0 ? s->curVSeg : 0, 0);
  s->st->vpkts++;
  dts_assign(s, 0);
}
static void video_filtered(SbdSrc *s, AVPacket *p) {
  if (s->dvCheck) {
    int n = hevc_filter_rpus(p->data, p->size, NULL, s->dvDrop);
    if (!n || (n < p->size && av_packet_make_writable(p) < 0)) {
      av_packet_free(&p);
      return;
    }
    if (n < p->size) {
      hevc_filter_rpus(p->data, p->size, p->data, s->dvDrop);
      av_shrink_packet(p, n);
    }
  }
  video_out(s, p);
}
/* HEVC from Matroska / MP4 (length-prefixed NAL units) to start codes, done here and not by FFmpeg 7.1's
   hevc_mp4toannexb: that one puts the file header's parameter sets right before a keyframe's first slice, after the
   frame's own. Where the two differ (Dolby Vision hybrid remuxes: Interstellar, Captain Marvel) the header's stale PPS
   is the one in force and every keyframe decodes as garbage (on the TV: a broken picture in a box at the top left).
   Here the header's sets go first, and only into a keyframe that carries none of its own. 0 done, -1 not this form */
static int hevc_annexb(SbdSrc *s, AVPacket *pk) {
  const uint8_t *b = pk->data;
  int n = pk->size, L = s->nls, o = 0, ps = 0, irap = 0;
  size_t need = 0;
  while (o < n) {
    if (o + L > n)
      return -1;
    uint32_t l = 0;
    for (int i = 0; i < L; i++)
      l = l << 8 | b[o + i];
    o += L;
    if (!l || l > (uint32_t)(n - o))
      return -1;
    int t = (b[o] >> 1) & 63;
    if (t >= 32 && t <= 34)
      ps = 1;
    if (t >= 16 && t <= 23)
      irap = 1;
    if (!s->dvDrop || t != 62)
      need += 4 + l;
    o += (int)l;
  }
  const AVCodecParameters *par = s->bsf->par_out;
  int ex = irap && !ps ? par->extradata_size : 0;
  if (!need && !ex) {
    av_packet_unref(pk);
    return 0;
  }
  AVPacket *out = av_packet_alloc();
  if (!out || av_new_packet(out, (int)need + ex) < 0 || av_packet_copy_props(out, pk) < 0) {
    av_packet_free(&out);
    return -1;
  }
  uint8_t *d = out->data;
  if (ex) {
    memcpy(d, par->extradata, (size_t)ex);
    d += ex;
  }
  for (o = 0; o < n;) {
    uint32_t l = 0;
    for (int i = 0; i < L; i++)
      l = l << 8 | b[o + i];
    o += L;
    if (s->dvCheck && ((b[o] >> 1) & 63) == 62 && (s->dvDrop || !rpu_is_81(b + o, b + o + l))) {
      o += (int)l;
      continue;
    }
    memcpy(d, "\0\0\0\1", 4);
    memcpy(d + 4, b + o, l);
    d += 4 + l;
    o += (int)l;
  }
  if (d == out->data) {
    av_packet_unref(pk);
    av_packet_free(&out);
    return 0;
  }
  if (d - out->data < out->size)
    av_shrink_packet(out, (int)(d - out->data));
  av_packet_unref(pk);
  video_out(s, out);
  return 0;
}
static int video_in(SbdSrc *s, AVPacket *pk) {
  double t = (pk->pts != AV_NOPTS_VALUE ? pk->pts : pk->dts) * av_q2d(s->vtb);
  if (s->needKey) {
    if (!(pk->flags & AV_PKT_FLAG_KEY) || t < s->keyAt - EPS) {
      av_packet_unref(pk);
      return 0;
    }
    s->needKey = 0;
    if (s->audioFrom < -1e8)
      s->audioFrom = t;
  }
  if (s->nls && hevc_annexb(s, pk) == 0)
    return 0;
  int r = av_bsf_send_packet(s->bsf, pk);
  if (r < 0) {
    av_packet_unref(pk);
    return 0;
  }
  for (;;) {
    AVPacket *o = av_packet_alloc();
    if (!o)
      return AVERROR(ENOMEM);
    r = av_bsf_receive_packet(s->bsf, o);
    if (r < 0) {
      av_packet_free(&o);
      break;
    }
    video_filtered(s, o);
  }
  return 0;
}

/* ---- audio ---- */
static int encode_frame(SbdSrc *s, AVFrame *f) {
  int r = avcodec_send_frame(s->enc, f);
  if (r < 0 && r != AVERROR_EOF)
    return r;
  for (;;) {
    AVPacket *o = av_packet_alloc();
    if (!o)
      return AVERROR(ENOMEM);
    r = avcodec_receive_packet(s->enc, o);
    if (r < 0) {
      av_packet_free(&o);
      break;
    }
    double t = o->pts / (double)s->outRate;
    o->dts = o->pts;
    int sg = !s->prime && s->runSeg >= 0 ? seg_at(s, t) : 0;
    if (sg < s->runSeg)
      sg = s->runSeg;
    q_push(s, &s->aq, o, t, sg, 1);
    s->st->apkts++;
  }
  return 0;
}
static int drain_fifo(SbdSrc *s, int final) {
  int fs = s->enc->frame_size;
  while (av_audio_fifo_size(s->fifo) >= fs || (final && av_audio_fifo_size(s->fifo) > 0)) {
    AVFrame *f = s->ef;
    av_frame_unref(f);
    f->nb_samples = fs;
    f->format = s->enc->sample_fmt;
    f->sample_rate = s->outRate;
    av_channel_layout_copy(&f->ch_layout, &s->enc->ch_layout);
    if (av_frame_get_buffer(f, 0) < 0)
      return AVERROR(ENOMEM);
    int got = av_audio_fifo_read(s->fifo, (void **)f->data, fs);
    if (got < fs)
      av_samples_set_silence(f->data, got, fs - got, f->ch_layout.nb_channels, f->format); /* the last one padded */
    f->pts = s->grid;
    s->grid += fs;
    int r = encode_frame(s, f);
    if (r < 0)
      return r;
  }
  return 0;
}
static int frame_in(SbdSrc *s, AVFrame *fr) {
  int64_t ts = fr->best_effort_timestamp != AV_NOPTS_VALUE ? fr->best_effort_timestamp : fr->pts;
  if (ts == AV_NOPTS_VALUE)
    return 0;
  double t = ts * av_q2d(s->atb), d = fr->nb_samples / (double)(fr->sample_rate > 0 ? fr->sample_rate : 48000);
  if (s->audioFrom < -1e8 || t + d <= s->audioFrom + EPS)
    return 0; /* before the picture starts (one stream from a moment: known once its keyframe came) */
  int64_t at = llrint(t * s->outRate);
  if (!s->gridOn || llabs(at - (s->grid + av_audio_fifo_size(s->fifo))) >
                        s->outRate / 4) { /* the first frame kept (or a jump in the source): the clock from here */
    if (s->gridOn) {
      av_audio_fifo_reset(s->fifo);
    }
    s->grid = at;
    s->gridOn = 1;
  }
  if (!s->swrChecked) {
    s->swrChecked = 1;
    if (fr->format != s->enc->sample_fmt || fr->sample_rate != s->outRate ||
        av_channel_layout_compare(&fr->ch_layout, &s->enc->ch_layout)) {
      if (swr_alloc_set_opts2(&s->swr, &s->enc->ch_layout, s->enc->sample_fmt, s->outRate, &fr->ch_layout, fr->format,
                              fr->sample_rate, 0, NULL) < 0 ||
          swr_init(s->swr) < 0)
        return AVERROR(EINVAL);
    }
  }
  if (!s->swr)
    return av_audio_fifo_write(s->fifo, (void **)fr->extended_data, fr->nb_samples) < 0 ? AVERROR(ENOMEM)
                                                                                        : drain_fifo(s, 0);
  int out = swr_get_out_samples(s->swr, fr->nb_samples);
  AVFrame *c = s->cv;
  av_frame_unref(c);
  c->nb_samples = out;
  c->format = s->enc->sample_fmt;
  c->sample_rate = s->outRate;
  av_channel_layout_copy(&c->ch_layout, &s->enc->ch_layout);
  if (av_frame_get_buffer(c, 0) < 0)
    return AVERROR(ENOMEM);
  int got = swr_convert(s->swr, c->data, out, (const uint8_t **)fr->extended_data, fr->nb_samples);
  if (got < 0)
    return got;
  if (av_audio_fifo_write(s->fifo, (void **)c->data, got) < 0)
    return AVERROR(ENOMEM);
  return drain_fifo(s, 0);
}
static int audio_copy(SbdSrc *s, AVPacket *pk) { /* SBD_COPYAUDIO: the packet as the file has it, on the file's clock */
  if (pk->pts == AV_NOPTS_VALUE)
    pk->pts = pk->dts;
  if (pk->pts == AV_NOPTS_VALUE) {
    av_packet_unref(pk);
    return 0;
  }
  double t = pk->pts * av_q2d(s->atb), d = pk->duration > 0 ? pk->duration * av_q2d(s->atb) : 0;
  if (s->audioFrom < -1e8 || t + d <= s->audioFrom + EPS || (s->mp4 && s->runSeg > 0 && t < s->audioFrom - EPS)) {
    av_packet_unref(pk);
    return 0;
  } /* before the picture starts */
  AVPacket *o = av_packet_alloc();
  if (!o) {
    av_packet_unref(pk);
    return AVERROR(ENOMEM);
  }
  av_packet_move_ref(o, pk);
  o->dts = o->pts;
  int sg = !s->prime && s->runSeg >= 0 ? seg_at(s, t) : 0;
  if (sg < s->runSeg)
    sg = s->runSeg;
  q_push(s, &s->aq, o, t, sg, 1);
  s->st->apkts++;
  return 0;
}
static int audio_in(SbdSrc *s, AVPacket *pk) {
  if (s->copyA)
    return audio_copy(s, pk);
  int r = avcodec_send_packet(s->dec, pk);
  av_packet_unref(pk);
  if (r < 0 && r != AVERROR(EAGAIN) && r != AVERROR_EOF)
    return 0; /* a damaged frame: skipped */
  for (;;) {
    r = avcodec_receive_frame(s->dec, s->fr);
    if (r < 0)
      break;
    int e = frame_in(s, s->fr);
    av_frame_unref(s->fr);
    if (e < 0)
      return e;
  }
  return 0;
}

/* ---- writing ---- */
static int out_pass(SbdSrc *s, const uint8_t *b, int n) {
  if (!n)
    return 0;
  int r = s->w(s->wud, b, n);
  if (r < 0) {
    s->werr = 1;
    return AVERROR(EPIPE);
  }
  s->st->bytes += n;
  return n;
}
static int out_write(void *o, const uint8_t *b, int n) {
  SbdSrc *s = o;
  if (s->werr)
    return AVERROR(EPIPE);
  if (!s->descLen) {
    int r = out_pass(s, b, n);
    return r < 0 ? r : n;
  }
  /* with the Dolby Vision descriptors: whole TS packets, each PMT mended on its way (a packet cut between two writes
     waits for its end) */
  if (s->wbCap < n + 188) {
    uint8_t *nb = av_realloc(s->wb, (size_t)n + 188);
    if (!nb)
      return AVERROR(ENOMEM);
    s->wb = nb;
    s->wbCap = n + 188;
  }
  int k = 0;
  memcpy(s->wb, s->tsb, (size_t)s->tsc);
  k = s->tsc;
  memcpy(s->wb + k, b, (size_t)n);
  k += n;
  int whole = k / 188 * 188;
  for (int i = 0; i < whole; i += 188)
    pmt_fix(s, s->wb + i);
  s->tsc = k - whole;
  memcpy(s->tsb, s->wb + whole, (size_t)s->tsc);
  int r = out_pass(s, s->wb, whole);
  return r < 0 ? r : n;
}
/* Find a box among immediate children. */
static const uint8_t *mp4_child(const uint8_t *b, size_t n, uint32_t tag) {
  while (n >= 8) {
    uint32_t len = AV_RB32(b);
    if (AV_RB32(b + 4) == tag && len >= 8)
      return b;
    if (len < 8 || len > n)
      break;
    n -= len;
    b += len;
  }
  return NULL;
}
/* MOV labels ftyp/moov as HEADER, including when a new muxer is opened for a seek. */
static int mp4_write(void *o, const uint8_t *b, int n, enum AVIODataMarkerType type, int64_t time) {
  (void)time;
  SbdSrc *s = o;
  if (type == AVIO_DATA_MARKER_HEADER) {
    if (!s->prime)
      return n;
    if (s->initLen[0] + n > (256 << 10))
      return AVERROR(ENOMEM);
    unsigned char *p = av_realloc(s->init[0], s->initLen[0] + n);
    if (!p)
      return AVERROR(ENOMEM);
    s->init[0] = p;
    memcpy(p + s->initLen[0], b, (size_t)n);
    s->initLen[0] += n;
    return n;
  }
  if (s->prime || !n)
    return n;
  if (!s->audioWrite)
    return out_pass(s, b, n);
  int start = type == AVIO_DATA_MARKER_SYNC_POINT || type == AVIO_DATA_MARKER_BOUNDARY_POINT;
  if (start) {
    s->fragmentTrack = type == AVIO_DATA_MARKER_SYNC_POINT ? 1 : 2;
    s->fragmentTracks |= s->fragmentTrack;
  }
  sbd_write write = s->fragmentTrack == 1 ? s->w : s->fragmentTrack == 2 ? s->audioWrite : NULL;
  void *ud = s->fragmentTrack == 1 ? s->wud : s->audioUd;
  if (!write)
    return AVERROR_INVALIDDATA;
  int len = n;
  if (start) {
    /* Each HLS rendition numbers its fragments independently. mfhd is the first child of moof. */
    uint8_t h[24];
    if (n < (int)sizeof h || AV_RB32(b + 4) != MKBETAG('m', 'o', 'o', 'f') ||
        AV_RB32(b + 12) != MKBETAG('m', 'f', 'h', 'd'))
      return AVERROR_INVALIDDATA;
    memcpy(h, b, sizeof h);
    AV_WB32(h + 20, s->runSeg + 1);
    if (write(ud, h, sizeof h) < 0) {
      s->werr = 1;
      return AVERROR(EPIPE);
    }
    b += sizeof h;
    n -= sizeof h;
  }
  if (n && write(ud, b, n) < 0) {
    s->werr = 1;
    return AVERROR(EPIPE);
  }
  s->st->bytes += len;
  return len;
}
static void mux_close(SbdSrc *s) {
  s->tsc = 0;
  if (!s->oc)
    return;
  if (s->oc->pb) {
    avio_flush(s->oc->pb);
    av_freep(&s->oc->pb->buffer);
    avio_context_free(&s->oc->pb);
  }
  avformat_free_context(s->oc);
  s->oc = NULL;
}
static int mux_open(SbdSrc *s, char *err, int errn) {
  const char *format = s->mp4 ? "mp4" : "mpegts";
  int r;
  if ((r = avformat_alloc_output_context2(&s->oc, NULL, format, NULL)) < 0) {
    say(err, errn, format, r);
    return -1;
  }
  unsigned char *b = av_malloc(32 * 1024);
  if (!b)
    return -1;
  s->oc->pb = avio_alloc_context(b, 32 * 1024, 1, s, NULL, out_write, NULL);
  if (!s->oc->pb) {
    av_free(b);
    return -1;
  }
  AVStream *v = avformat_new_stream(s->oc, NULL), *a = avformat_new_stream(s->oc, NULL);
  if (!v || !a)
    return -1;
  if (avcodec_parameters_copy(v->codecpar, s->bsf->par_out) < 0)
    return -1;
  v->codecpar->codec_tag = 0;
  v->time_base = (AVRational){ 1, 90000 };
  if ((s->copyA ? avcodec_parameters_copy(a->codecpar, s->ic->streams[s->ai]->codecpar)
                : avcodec_parameters_from_context(a->codecpar, s->enc)) < 0)
    return -1;
  a->codecpar->codec_tag = 0;
  a->time_base = (AVRational){ 1, 90000 };
  {
    const AVDictionaryEntry *l = av_dict_get(s->ic->streams[s->ai]->metadata, "language", NULL, 0);
    if (l)
      av_dict_set(&a->metadata, "language", l->value, 0);
  }
  s->oc->avoid_negative_ts = AVFMT_AVOID_NEG_TS_DISABLED;
  AVDictionary *o = NULL;
  if (s->mp4) {
    s->oc->pb->write_data_type = mp4_write;
    s->oc->strict_std_compliance = FF_COMPLIANCE_UNOFFICIAL; /* MOV writes the Dolby configuration box at this level. */
    /* Keep the keyframe's parameter sets even in the tag trials: its PPS can differ from the header. */
    v->codecpar->codec_tag = AV_RL32(s->mp4Tag);
    if (s->dv81) {
      AVPacketSideData *sd = (AVPacketSideData *)av_packet_side_data_get(
          v->codecpar->coded_side_data, v->codecpar->nb_coded_side_data, AV_PKT_DATA_DOVI_CONF);
      AVDOVIDecoderConfigurationRecord *dv = sd ? (void *)sd->data : NULL;
      if (!dv)
        return -1;
      dv->dv_profile = 8;
      dv->el_present_flag = 0;
      dv->dv_bl_signal_compatibility_id = 1;
      int n = 0;
      if (dv_frame(s, v->codecpar->extradata, v->codecpar->extradata_size, &n) && n > 0) {
        uint8_t *extra = av_mallocz(n + AV_INPUT_BUFFER_PADDING_SIZE);
        if (!extra)
          return -1;
        memcpy(extra, s->nal, (size_t)n);
        av_free(v->codecpar->extradata);
        v->codecpar->extradata = extra;
        v->codecpar->extradata_size = n;
      }
    }
    s->oc->output_ts_offset = av_rescale_q(LOOK * s->fd, s->vtb, AV_TIME_BASE_Q);
    av_dict_set(&o, "movflags",
                s->muxed ? "+cmaf+delay_moov+frag_custom+frag_discont+skip_sidx"
                         : "+cmaf+delay_moov+frag_custom+frag_discont+skip_sidx+separate_moof",
                0);
    av_dict_set(&o, "use_editlist", "0", 0);
    /* A seek uses the init already published by mp4_prepare, even when one track has no packets here. */
    if (!s->prime)
      av_dict_set(&o, "sb_media_only", "1", 0);
    av_dict_set_int(&o, "fragment_index", (int64_t)s->runSeg * (s->muxed ? 1 : 2) + 1, 0);
  } else {
    /* Keep the same offset even when the TS muxer opens again after a seek. */
    s->oc->output_ts_offset = 10 * AV_TIME_BASE;
    av_dict_set(&o, "mpegts_flags", "+resend_headers", 0);
  }
  r = avformat_write_header(s->oc, &o);
  av_dict_free(&o);
  if (r < 0) {
    say(err, errn, s->mp4 ? "MP4 header" : "MPEG-TS header", r);
    return -1;
  }
  return 0;
}
static int write_pkt(SbdSrc *s, AVPacket *p, int video) {
  AVStream *os = s->oc->streams[video ? 0 : 1];
  AVRational tb = video ? s->vtb : s->copyA ? s->atb : (AVRational){ 1, s->outRate };
  av_packet_rescale_ts(p, tb, os->time_base);
  p->stream_index = os->index;
  p->pos = -1;
  if (video) {
    double t = p->pts * av_q2d(os->time_base);
    if (s->st->first < 0)
      s->st->first = t;
    if (t > s->st->last)
      s->st->last = t;
  }
  int r = av_write_frame(s->oc, p);
  av_packet_free(&p);
  if (r >= 0) {
    if (video)
      s->wroteV++;
    else
      s->wroteA++;
  }
  return r;
}

/* ---- opening ---- */
static int enc_open(SbdSrc *s, char *err,
                    int errn) { /* AC3 (its float encoder: planar float in), 5.1 at 640 kb/s or 2.0 at 256 */
  avcodec_free_context(&s->enc);
  const AVCodec *ec = avcodec_find_encoder(AV_CODEC_ID_AC3);
  if (!ec || !(s->enc = avcodec_alloc_context3(ec))) {
    snprintf(err, errn, "no AC3 encoder");
    return -1;
  }
  s->enc->sample_rate = s->outRate;
  s->enc->sample_fmt = AV_SAMPLE_FMT_FLTP;
  s->enc->time_base = (AVRational){ 1, s->outRate };
  AVChannelLayout five = AV_CHANNEL_LAYOUT_5POINT1, two = AV_CHANNEL_LAYOUT_STEREO;
  av_channel_layout_copy(&s->enc->ch_layout, s->info.outCh >= 6 ? &five : &two);
  s->enc->bit_rate = s->info.outCh >= 6 ? 640000 : 256000;
  if (s->dialnorm && av_opt_set_int(s->enc->priv_data, "dialnorm", s->dialnorm, 0) < 0) {
    snprintf(err, errn, "cannot preserve dialogue level");
    return -1;
  }
  int r = avcodec_open2(s->enc, ec, NULL);
  if (r < 0) {
    say(err, errn, "AC3 encoder", r);
    return -1;
  }
  return 0;
}
static void src_free(SbdSrc *s) {
  mux_close(s);
  q_clear(&s->probe);
  q_clear(&s->vq);
  q_clear(&s->aq);
  av_bsf_free(&s->bsf);
  avcodec_free_context(&s->dec);
  avcodec_free_context(&s->enc);
  swr_free(&s->swr);
  if (s->fifo)
    av_audio_fifo_free(s->fifo);
  av_frame_free(&s->fr);
  av_frame_free(&s->ef);
  av_frame_free(&s->cv);
  av_packet_free(&s->pk);
  av_freep(&s->nal);
  av_freep(&s->wb);
  for (int i = 0; i < 3; i++)
    av_freep(&s->init[i]);
  if (s->ic)
    avformat_close_input(&s->ic);
  if (s->io) {
    av_freep(&s->io->buffer);
    avio_context_free(&s->io);
  }
  free(s->seg);
  free(s);
}
static int cmp_d(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}
static int sbd_run(SbdSrc *, int, double, sbd_write, void *, volatile int *, sbd_stats *, char *, int);
static int seek_input(SbdSrc *, double, char *, int);
/* RFC 6381 HEVC string from a configuration record. */
static int hevc_codec(const uint8_t *h, size_t size, const char *tag, char *out, size_t cap) {
  if (size < 23 || h[0] != 1)
    return 0;
  uint32_t compatibility = 0;
  for (int i = 0; i < 32; i++)
    compatibility |= (uint32_t)((h[2 + i / 8] >> (7 - i % 8)) & 1) << i;
  char space[2] = { "\0ABC"[h[1] >> 6], 0 };
  size_t n =
      (size_t)snprintf(out, cap, "%s.%s%d.%X.%c%d", tag, space, h[1] & 31, compatibility, h[1] & 32 ? 'H' : 'L', h[12]);
  int last = 11;
  while (last >= 6 && !h[last])
    last--;
  for (int i = 6; i <= last && n < cap; i++)
    n += (size_t)snprintf(out + n, cap - n, ".%02X", h[i]);
  return n < cap;
}
static const unsigned char *init_box(const SbdSrc *s, const char *tag, size_t *n) {
  for (size_t i = 4; i + 4 <= s->initLen[0]; i++)
    if (!memcmp(s->init[0] + i, tag, 4)) {
      uint32_t len = AV_RB32(s->init[0] + i - 4);
      if (len >= 8 && len <= s->initLen[0] - i + 4) {
        *n = len - 8;
        return s->init[0] + i + 4;
      }
    }
  return NULL;
}
static int mp4_init_track(SbdSrc *s, int track) {
  /* Keep the same track ID and time bases in init and fragments. The other trak/trex can be omitted. */
  const uint8_t *b = s->init[0];
  size_t n = s->initLen[0];
  const uint8_t *moov = mp4_child(b, n, MKBETAG('m', 'o', 'o', 'v'));
  if (!moov || AV_RB32(moov) > n - (size_t)(moov - b))
    return -1;
  uint8_t *out = av_malloc(n);
  if (!out)
    return -1;
  size_t at = (size_t)(moov - b), pos = at + 8;
  memcpy(out, b, pos);
  const uint8_t *e = moov + AV_RB32(moov);
  int trak = 0, kept = 0, trex = 0;
  for (const uint8_t *p = moov + 8; e - p >= 8;) {
    uint32_t len = AV_RB32(p), tag = AV_RB32(p + 4);
    if (len < 8 || len > (size_t)(e - p))
      break;
    if (tag == MKBETAG('m', 'v', 'e', 'x')) {
      size_t mx = pos;
      memcpy(out + pos, p, 8);
      pos += 8;
      for (const uint8_t *q = p + 8; p + len - q >= 8;) {
        uint32_t k = AV_RB32(q);
        if (k < 8 || k > (size_t)(p + len - q))
          break;
        int isTrex = AV_RB32(q + 4) == MKBETAG('t', 'r', 'e', 'x');
        if (!isTrex || (k >= 16 && AV_RB32(q + 12) == (unsigned)track)) {
          memcpy(out + pos, q, k);
          pos += k;
          trex += isTrex;
        }
        q += k;
      }
      AV_WB32(out + mx, pos - mx);
    } else if (tag != MKBETAG('t', 'r', 'a', 'k') || ++trak == track) {
      memcpy(out + pos, p, len);
      pos += len;
      kept += tag == MKBETAG('t', 'r', 'a', 'k');
    }
    p += len;
  }
  if (kept != 1 || trex != 1) {
    av_free(out);
    return -1;
  }
  AV_WB32(out + at, pos - at);
  s->init[track] = out;
  s->initLen[track] = pos;
  return 0;
}
static int mp4_prepare(SbdSrc *s, volatile int *stop, char *err, int errn) {
  s->prime = 1;
  int r = sbd_run(s, 0, 0, NULL, NULL, stop, NULL, err, errn);
  q_clear(&s->probe);
  s->probeReady = 0;
  mux_close(s);
  s->next = -1;
  s->prime = 0;
  if (r < 0)
    return -1;
  if (!s->wroteV || !s->wroteA) {
    snprintf(err, errn, "MP4 needs video and audio packets");
    return -1;
  }
  size_t n, hvcLen = 0, decLen = 0;
  const unsigned char *dec3 = init_box(s, "dec3", &decLen), *hvcc = init_box(s, "hvcC", &hvcLen);
  if (!init_box(s, "moov", &n) || !hvcc || hvcLen < 23 || !init_box(s, s->mp4Tag, &n) ||
      (s->info.dvOut && !init_box(s, s->info.dvOut > 7 ? "dvvC" : "dvcC", &n)) ||
      (!strcmp(s->info.audioCodec, "ec-3") && (!init_box(s, "ec-3", &n) || decLen < 5))) {
    snprintf(err, errn, "incomplete MP4 initialization");
    return -1;
  }
  if (decLen >= 5) {
    /* Skip the independent substream entries to the byte-aligned extension. */
    size_t off = 2;
    int sub = (dec3[1] & 7) + 1;
    for (int i = 0; i < sub && off + 3 <= decLen; i++)
      off += (dec3[off + 2] & 0x1e) ? 4 : 3;
    if (off + 2 <= decLen && (dec3[off] & 1))
      s->info.joc = dec3[off + 1];
  }
  if (s->info.supplementalCodec[0] &&
      !hevc_codec(hvcc, hvcLen, s->mp4Tag, s->info.videoCodec, sizeof s->info.videoCodec)) {
    snprintf(err, errn, "unsupported MP4 base-layer configuration");
    return -1;
  }
  if (!s->muxed && (mp4_init_track(s, 1) < 0 || mp4_init_track(s, 2) < 0)) {
    snprintf(err, errn, "MP4 track initialization");
    return -1;
  }
  return 0;
}
static SbdSrc *sbd_open(sbd_read rd, void *ud, long long size, int audioOrd, int flags, double segTarget,
                        volatile int *stop, char *err, int errn) {
  SbdSrc *s = calloc(1, sizeof *s);
  if (!s) {
    snprintf(err, errn, "out of memory");
    return NULL;
  }
  s->rd = rd;
  s->ud = ud;
  s->size = size;
  s->stop = stop;
  s->next = -1;
  s->vi = s->ai = -1;
  av_log_set_level(getenv("SB_DTS_AVLOG") ? AV_LOG_WARNING
                                          : AV_LOG_FATAL); /* (SB_DTS_AVLOG=1: the library's own warnings) */
  int r;
  unsigned char *b = av_malloc(IOBUF);
  s->io = b ? avio_alloc_context(b, IOBUF, 0, s, io_read, NULL, io_seek) : NULL;
  s->ic = avformat_alloc_context();
  if (!s->io || !s->ic) {
    av_free(b);
    snprintf(err, errn, "out of memory");
    goto fail;
  }
  s->ic->pb = s->io;
  s->ic->flags |= AVFMT_FLAG_CUSTOM_IO;
  s->ic->interrupt_callback.callback = interrupted;
  s->ic->interrupt_callback.opaque = s;
  if ((r = avformat_open_input(&s->ic, NULL, NULL, NULL)) < 0) {
    say(err, errn, "not a file this reads", r);
    goto fail;
  } /* (no stream-info pass: the container's head describes every track) */
  /* FFmpeg's Matroska header reader stops just after the first Cluster ID. Save its position before reading Cues. */
  if (strstr(s->ic->iformat->name, "matroska"))
    s->matroskaStart = avio_tell(s->io) - 4;
  unsigned na = 0;
  for (unsigned i = 0; i < s->ic->nb_streams; i++) {
    AVCodecParameters *p = s->ic->streams[i]->codecpar;
    if (p->codec_type == AVMEDIA_TYPE_VIDEO && s->vi < 0 &&
        (p->codec_id == AV_CODEC_ID_H264 || p->codec_id == AV_CODEC_ID_HEVC))
      s->vi = (int)i;
    if (p->codec_type == AVMEDIA_TYPE_AUDIO) {
      int conv = p->codec_id == AV_CODEC_ID_DTS || p->codec_id == AV_CODEC_ID_TRUEHD || p->codec_id == AV_CODEC_ID_MLP;
      if (s->ai < 0 && ((audioOrd >= 0 && (int)na == audioOrd) || (audioOrd < 0 && (conv || (flags & SBD_COPYAUDIO)))))
        s->ai = (int)i;
      na++;
    }
  }
  if (s->vi < 0) {
    snprintf(err, errn, "no H.264 / HEVC picture");
    goto fail;
  }
  if (s->ai < 0) {
    snprintf(err, errn, "no such audio track");
    goto fail;
  }
  s->info.audioTracks = na;
  for (unsigned i = 0; i < s->ic->nb_streams; i++)
    if ((int)i != s->vi && (int)i != s->ai)
      s->ic->streams[i]->discard = AVDISCARD_ALL; /* other tracks are not even queued */
  AVStream *V = s->ic->streams[s->vi], *A = s->ic->streams[s->ai];
  s->vtb = V->time_base;
  s->atb = A->time_base;
  AVRational fr = V->avg_frame_rate.num ? V->avg_frame_rate
                  : V->r_frame_rate.num ? V->r_frame_rate
                                        : (AVRational){ 24, 1 };
  s->info.fps = av_q2d(fr);
  s->fd = av_rescale_q(1, av_inv_q(fr), s->vtb);
  if (s->fd < 1)
    s->fd = 1;
  /* the video: start codes for MPEG-TS */
  const AVBitStreamFilter *bf =
      av_bsf_get_by_name(V->codecpar->codec_id == AV_CODEC_ID_HEVC ? "hevc_mp4toannexb" : "h264_mp4toannexb");
  if (!bf || av_bsf_alloc(bf, &s->bsf) < 0) {
    snprintf(err, errn, "no bitstream filter");
    goto fail;
  }
  avcodec_parameters_copy(s->bsf->par_in, V->codecpar);
  s->bsf->time_base_in = s->vtb;
  if ((r = av_bsf_init(s->bsf)) < 0) {
    say(err, errn, "bitstream filter", r);
    goto fail;
  }
  {
    const AVCodecParameters *c = V->codecpar; /* HEVC in hvcC form: its packets go through hevc_annexb (the filter keeps
                                                 the header's sets in start-code form) */
    if (c->codec_id == AV_CODEC_ID_HEVC && c->extradata_size >= 23 && AV_RB24(c->extradata) != 1 &&
        AV_RB32(c->extradata) != 1 && s->bsf->par_out->extradata_size)
      s->nls = (c->extradata[21] & 3) + 1;
  }
  s->mp4 = !!(flags & SBD_FMP4);
  s->muxed = s->mp4 && (flags & SBD_MUXED);
  if (s->mp4 && (!(flags & SBD_COPYAUDIO) || V->codecpar->codec_id != AV_CODEC_ID_HEVC || (flags & SBD_NOINDEX))) {
    snprintf(err, errn, "fMP4 needs indexed HEVC with copied audio");
    goto fail;
  }
  /* the picture's Dolby Vision, from the container (Matroska's BlockAdditionMapping, MP4's dvcC / dvvC) */
  {
    const AVPacketSideData *sd =
        av_packet_side_data_get(V->codecpar->coded_side_data, V->codecpar->nb_coded_side_data, AV_PKT_DATA_DOVI_CONF);
    const AVDOVIDecoderConfigurationRecord *dv = sd && sd->size >= sizeof *dv ? (const void *)sd->data : NULL;
    if (dv && V->codecpar->codec_id == AV_CODEC_ID_HEVC && dv->bl_present_flag) {
      s->dvCheck = dv->dv_profile == 8 && dv->dv_bl_signal_compatibility_id == 1 && !dv->el_present_flag;
      s->dvDrop = s->dvCheck && !dv->rpu_present_flag;
    }
    if (dv && V->codecpar->codec_id == AV_CODEC_ID_HEVC && dv->bl_present_flag &&
        (dv->rpu_present_flag || s->dvCheck)) {
      s->info.dvIn = dv->dv_profile;
      if (dv->dv_profile == 7 && (flags & SBD_DV81)) {
        s->dv81 = 1;
        s->info.dvOut = 8;
        dv_desc(s, 8, dv->dv_level, 1);
      } /* 8.1: an HDR10 base */
      else if ((dv->dv_profile == 8 || dv->dv_profile == 5) && !dv->el_present_flag && dv->rpu_present_flag) {
        s->info.dvOut = dv->dv_profile;
        dv_desc(s, dv->dv_profile, dv->dv_level, dv->dv_bl_signal_compatibility_id);
      }
    }
  }
  if ((flags & SBD_DV81) && !s->dv81) {
    snprintf(err, errn, "not a Dolby Vision profile 7 picture");
    goto fail;
  }
  if ((flags & SBD_AUTOAUDIO) && !s->mp4) {
    enum AVCodecID ac = A->codecpar->codec_id;
    int convert = ac == AV_CODEC_ID_FLAC || ac == AV_CODEC_ID_ALAC || ac == AV_CODEC_ID_OPUS ||
                  ac == AV_CODEC_ID_VORBIS || (ac == AV_CODEC_ID_DTS && (flags & SBD_CONVERT_DTS)) ||
                  ((ac == AV_CODEC_ID_TRUEHD || ac == AV_CODEC_ID_MLP) && (flags & SBD_CONVERT_TRUEHD));
    if (convert)
      flags &= ~SBD_COPYAUDIO;
    else
      flags |= SBD_COPYAUDIO;
  }
  if (flags & SBD_COPYAUDIO) { /* the track as it is: one the TS writer can carry */
    enum AVCodecID c = A->codecpar->codec_id;
    if (c != AV_CODEC_ID_AC3 && c != AV_CODEC_ID_EAC3 && c != AV_CODEC_ID_AAC && c != AV_CODEC_ID_DTS &&
        c != AV_CODEC_ID_TRUEHD && c != AV_CODEC_ID_MP3 && c != AV_CODEC_ID_MP2) {
      snprintf(err, errn, "%s can't go in the stream as it is", avcodec_get_name(c));
      goto fail;
    }
    s->info.copiedAudio = s->copyA = 1;
    s->info.outCh = A->codecpar->ch_layout.nb_channels;
    s->outRate = A->codecpar->sample_rate > 0 ? A->codecpar->sample_rate : 48000;
    s->pk = av_packet_alloc();
    if (!s->pk) {
      snprintf(err, errn, "out of memory");
      goto fail;
    }
    goto index;
  }
  /* the sound: decoded, then AC3 */
  const AVCodec *dc = avcodec_find_decoder(A->codecpar->codec_id);
  if (!dc) {
    snprintf(err, errn, "no decoder for this sound");
    goto fail;
  }
  s->dec = avcodec_alloc_context3(dc);
  if (!s->dec || avcodec_parameters_to_context(s->dec, A->codecpar) < 0) {
    snprintf(err, errn, "cannot initialize the sound decoder");
    goto fail;
  }
  s->dec->pkt_timebase = s->atb;
  AVDictionary *o = NULL;
  int truehd = A->codecpar->codec_id == AV_CODEC_ID_TRUEHD || A->codecpar->codec_id == AV_CODEC_ID_MLP;
  int six = A->codecpar->ch_layout.nb_channels >= 6 || truehd ||
            (A->codecpar->codec_id == AV_CODEC_ID_DTS && !A->codecpar->ch_layout.nb_channels);
  if (A->codecpar->codec_id == AV_CODEC_ID_DTS)
    av_dict_set(&o, "core_only", "1",
                0); /* the extension's lossless layers cost most of the CPU and AC3 can't carry them */
  else if (truehd)
    av_dict_set(&o, "downmix", "5.1(side)", 0); /* TrueHD: its own 5.1 presentation, not the 7.1 / objects one */
  if ((r = avcodec_open2(s->dec, dc, &o)) < 0) {
    av_dict_free(&o);
    say(err, errn, "sound decoder", r);
    goto fail;
  }
  av_dict_free(&o);
  int ir = A->codecpar->sample_rate;
  s->outRate = ir == 48000 || ir == 44100 || ir == 32000 ? ir : 48000;
  s->info.outCh = six ? 6 : 2;
  if (enc_open(s, err, errn) < 0)
    goto fail;
  s->fifo = av_audio_fifo_alloc(s->enc->sample_fmt, s->enc->ch_layout.nb_channels, s->enc->frame_size * 4);
  s->fr = av_frame_alloc();
  s->ef = av_frame_alloc();
  s->cv = av_frame_alloc();
  s->pk = av_packet_alloc();
  if (!s->fifo || !s->fr || !s->ef || !s->cv || !s->pk) {
    snprintf(err, errn, "out of memory");
    goto fail;
  }
index:
  /* the keyframe index: Matroska reads its Cues on the first seek */
  /* MOV often exposes duration only on the track until a full stream-info scan.
     Its sample table already has all we need, including the keyframes. */
  s->info.dur = s->ic->duration > 0 ? s->ic->duration / (double)AV_TIME_BASE
                                    : V->duration > 0 ? V->duration * av_q2d(s->vtb) : 0;
  /* (Cues at the end are reached through the SeekHead; with none, Matroska's seek would read the whole file looking for
     keyframes: 12 MiB of reads at most, then the file counts as having no index; not tried at all when the caller has
     read the head already and found no Cues) */
  s->readCnt = 0;
  s->budget = 12 << 20;
  int over = 1, indexSeek = -1;
  int64_t indexStart = V->start_time != AV_NOPTS_VALUE ? V->start_time : 0;
  if (!(flags & SBD_NOINDEX)) {
    indexSeek = av_seek_frame(s->ic, s->vi, indexStart, AVSEEK_FLAG_BACKWARD);
    over = s->readCnt > s->budget;
  }
  s->budget = 0;
  int ne = avformat_index_get_entries_count(V), nk = 0;
  double *kf = ne > 0 ? malloc(ne * sizeof *kf) : NULL;
  for (int i = 0; i < ne && kf; i++) {
    const AVIndexEntry *e = avformat_index_get_entry(V, i);
    if (e && (e->flags & AVINDEX_KEYFRAME))
      kf[nk++] = e->timestamp * av_q2d(s->vtb);
  }
  if (nk)
    qsort(kf, nk, sizeof *kf, cmp_d);
  int indexed =
      !over && nk >= 2 && kf[0] < 10 && s->info.dur > 0 && kf[nk - 1] >= s->info.dur - fmax(30, s->info.dur * 0.05);
  s->seg = malloc(((size_t)nk + 1) * sizeof *s->seg);
  if (!s->seg) {
    free(kf);
    snprintf(err, errn, "out of memory");
    goto fail;
  }
  s->nseg = 0;
  if (indexed) {
    for (int i = 0; i < nk; i++)
      if (!s->nseg || kf[i] - s->seg[s->nseg - 1] >= segTarget - EPS)
        s->seg[s->nseg++] = kf[i];
  } else {
    s->seg[0] = 0;
    s->nseg = 1;
    indexed = 0;
  }
  free(kf);
  s->info.indexed = indexed;
  if (s->dvCheck) {
    int atStart = indexed && indexSeek >= 0 && s->seg[0] == indexStart * av_q2d(s->vtb);
    if (!(flags & SBD_NOINDEX) && !atStart && seek_input(s, s->seg[0], err, errn) < 0)
      goto fail;
    r = dv_probe(s, !s->mp4 && s->copyA && A->codecpar->codec_id == AV_CODEC_ID_EAC3);
    if (r < 0) {
      say(err, errn, "Dolby Vision probe", r);
      goto fail;
    }
    s->probeReady = 1;
  }
  if (s->mp4) {
    int compat = s->desc[12] >> 4, level = (s->desc[11] >> 3) | ((s->desc[10] & 1) << 5);
    if ((flags & SBD_SUPPLEMENTAL) && !s->dvDrop) {
      if (s->info.dvOut != 8 || compat != 1) {
        snprintf(err, errn, "supplemental signalling needs a Dolby Vision 8.1 picture");
        goto fail;
      }
      s->mp4Tag = "hvc1";
      snprintf(s->info.supplementalCodec, sizeof s->info.supplementalCodec, "dvh1.08.%02d/db1p", level);
    } else if (s->info.dvOut) {
      s->mp4Tag = flags & SBD_DVH1 ? "dvh1" : "dvhe";
      snprintf(s->info.videoCodec, sizeof s->info.videoCodec, "%s.%02d.%02d", s->mp4Tag, s->info.dvOut, level);
    } else if ((!s->dvDrop && ((flags & SBD_DVH1) || s->info.dvIn)) ||
               !hevc_codec(V->codecpar->extradata, V->codecpar->extradata_size, "hev1", s->info.videoCodec,
                           sizeof s->info.videoCodec)) {
      snprintf(err, errn, "unsupported fMP4 video configuration");
      goto fail;
    } else
      s->mp4Tag = "hev1";
    AVCodecParameters *par = s->bsf->par_out;
    if (!s->info.dvIn && !known_transfer(par->color_trc)) {
      DvProbe header = {0};
      dv_scan(&header, par->extradata, par->extradata_size, 0);
      if (known_transfer(header.colour.color_trc))
        set_hevc_colour(par, &header.colour);
    }
    const char *range = s->info.dvOut                           ? compat == 4   ? "HLG"
                                                                  : compat == 2 ? "SDR"
                                                                                : "PQ"
                        : par->color_trc == AVCOL_TRC_SMPTE2084    ? "PQ"
                        : par->color_trc == AVCOL_TRC_ARIB_STD_B67 ? "HLG"
                                                                 : "SDR";
    snprintf(s->info.videoRange, sizeof s->info.videoRange, "%s", range);
    enum AVCodecID ac = A->codecpar->codec_id;
    const char *codec = ac == AV_CODEC_ID_EAC3 ? "ec-3" : ac == AV_CODEC_ID_AC3 ? "ac-3" : NULL;
    if (ac == AV_CODEC_ID_AAC && A->codecpar->extradata_size >= 2) {
      int obj = A->codecpar->extradata[0] >> 3;
      codec = obj == 2 ? "mp4a.40.2" : obj == 5 ? "mp4a.40.5" : obj == 29 ? "mp4a.40.29" : NULL;
    }
    if (!codec) {
      snprintf(err, errn, "%s can't go in the fMP4 stream as it is", avcodec_get_name(ac));
      goto fail;
    }
    snprintf(s->info.audioCodec, sizeof s->info.audioCodec, "%s", codec);
  }
  s->info.nseg = s->nseg;
  s->info.width = V->codecpar->width;
  s->info.height = V->codecpar->height;
  const AVDictionaryEntry *lang = av_dict_get(A->metadata, "language", NULL, 0);
  if (lang && lang->value[0] && strlen(lang->value) < sizeof s->info.language &&
      !lang->value[strspn(lang->value, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")])
    snprintf(s->info.language, sizeof s->info.language, "%s", lang->value);
  else
    snprintf(s->info.language, sizeof s->info.language, "und");
  s->info.inCh = A->codecpar->ch_layout.nb_channels;
  s->info.outKbps = s->enc ? (int)(s->enc->bit_rate / 1000) : (int)(A->codecpar->bit_rate / 1000);
  snprintf(s->info.vcodec, sizeof s->info.vcodec, "%s", avcodec_get_name(V->codecpar->codec_id));
  snprintf(s->info.acodec, sizeof s->info.acodec, "%s", avcodec_get_name(A->codecpar->codec_id));
  {
    char pic[40] = "";
    if (s->dv81)
      snprintf(pic, sizeof pic, "Dolby Vision 7 as 8.1, ");
    else if (s->info.dvOut)
      snprintf(pic, sizeof pic, "Dolby Vision %d, ", s->info.dvOut);
    if (s->copyA)
      snprintf(s->info.path, sizeof s->info.path, "%s%s %d ch copied", pic, avcodec_get_name(A->codecpar->codec_id),
               s->info.outCh);
    else
      snprintf(s->info.path, sizeof s->info.path, "%s%s decoded, AC3 %s %d kb/s", pic,
               A->codecpar->codec_id == AV_CODEC_ID_DTS ? "DTS core" : avcodec_get_name(A->codecpar->codec_id),
               s->info.outCh >= 6 ? "5.1" : "2.0",
               s->info.outKbps);
  }
  double bits = s->info.dur > 0 && size > 0 ? 12.0 * size / s->info.dur : 40000000;
  s->info.bandwidth = (int)fmin(2147483647, fmax(1, bits));
  if (s->mp4) {
    if (!indexed || !s->nseg) {
      snprintf(err, errn, "fMP4 needs a keyframe index");
      goto fail;
    }
    if (mp4_prepare(s, stop, err, errn) < 0)
      goto fail;
  } else if (!s->dvCheck && (s->info.dvOut || !s->copyA) && A->codecpar->codec_id == AV_CODEC_ID_EAC3) {
    /* An automatic DD+ conversion must leave JOC on Direct. The first run
       seeks back and reopens the AC3 encoder with the source dialogue level. */
    s->readCnt = 0;
    s->budget = 4 << 20;
    for (int n = 0; n < 12 && !s->info.joc && av_read_frame(s->ic, s->pk) >= 0;) {
      if (s->pk->stream_index == s->ai) {
        n++;
        const uint8_t *p = s->pk->data;
        if (!s->copyA && !s->dialnorm && s->pk->size >= 7 && AV_RB16(p) == 0x0b77 &&
            !(p[2] >> 3) && (p[5] >> 3) > 10 && (p[5] >> 3) <= 16) {
          /* Independent E-AC-3 substream 0. The five bits following bsid
             give dialogue normalization in negative dB (0 means -31). */
          int level = (AV_RB16(p + 5) >> 6) & 31;
          s->dialnorm = level ? -level : -31;
        }
        s->info.joc = avpriv_eac3_joc_complexity(s->pk->data, (size_t)s->pk->size);
      }
      av_packet_unref(s->pk);
    }
    s->budget = 0;
    if (!s->copyA && (!s->dialnorm || s->info.joc)) {
      snprintf(err, errn, "keep the original DD+ track");
      goto fail;
    }
  }
  return s;
fail:
  src_free(s);
  return NULL;
}
static const sbd_info *sbd_info_of(SbdSrc *s) {
  return &s->info;
}
static double sbd_seg_start(SbdSrc *s, int i) {
  return i <= 0 || i >= s->nseg ? (i <= 0 ? 0 : s->info.dur) : s->seg[i];
}
static double sbd_seg_dur(SbdSrc *s, int i) {
  if (i < 0 || i >= s->nseg)
    return 0;
  double e = i + 1 < s->nseg ? s->seg[i + 1] : s->info.dur;
  return e > s->seg[i] ? e - (i ? s->seg[i] : 0) : 0.1;
}

/* ---- a run ---- */
/* no index: the Cluster nearest a byte position read straight from the file (its ID, then its Timestamp), corrected
   from the time found there a few times; the demuxer is then pointed at it as a one-entry index, which its own seek
   resets to properly (a byte seek would leave it parsing from the middle of an element). 0 found, -1 not */
static int find_cluster(SbdSrc *s, long long from, long long *pos, double *t) {
  enum { N = 1 << 20 };
  unsigned char *b = av_malloc(N);
  if (!b)
    return -1;
  int got = 0, r = -1;
  while (got < N) {
    int k = s->rd(s->ud, from + got, b + got, N - got);
    if (k <= 0)
      break;
    got += k;
  }
  for (int i = 0; i + 12 < got && r < 0; i++) {
    if (b[i] != 0x1F || b[i + 1] != 0x43 || b[i + 2] != 0xB6 || b[i + 3] != 0x75)
      continue;
    int o = i + 4, l = 1;
    unsigned m = 0x80;
    while (l <= 8 && !(b[o] & m)) {
      l++;
      m >>= 1;
    }
    if (l > 8)
      continue;
    o += l; /* the Cluster's size */
    if (b[o] == 0xBF && b[o + 1] == 0x84)
      o += 6; /* a CRC-32 first */
    if (o + 2 >= got || b[o] != 0xE7)
      continue;
    int n = b[o + 1] & 0x7F;
    if (!(b[o + 1] & 0x80) || n < 1 || n > 8 || o + 2 + n > got)
      continue;
    unsigned long long v = 0;
    for (int j = 0; j < n; j++)
      v = v << 8 | b[o + 2 + j];
    *pos = from + i;
    *t = v * av_q2d(s->vtb);
    r = 0;
  }
  av_free(b);
  return r;
}
static int locate(SbdSrc *s, double at) {
  long long size = s->size > 0 ? s->size : avio_size(s->io), pos = 0, cp = 0;
  double dur = s->info.dur > 0 ? s->info.dur : 1, ct = 0;
  if (at > 1 && size > 0) {
    long long guess = (long long)(at / dur * size);
    for (int tries = 0; tries < 6; tries++) {
      if (find_cluster(s, guess, &cp, &ct) < 0) {
        guess -= 1 << 20;
        if (guess < 0)
          break;
        continue;
      }
      pos = cp;
      if ((ct <= at && at - ct < 6) || tries == 5)
        break; /* a little before the moment: its keyframes follow */
      long long np = guess + (long long)((at - ct - 2) / dur * size);
      if (np < 0)
        np = 0;
      if (np > size - (2 << 20))
        np = size - (2 << 20);
      if (llabs(np - guess) < (256 << 10)) {
        if (ct > at && guess > (1 << 20))
          np = guess - (1 << 20);
        else
          break;
      }
      guess = np;
    }
  }
  if (!pos) {
    if (!s->dvCheck || s->matroskaStart <= 0)
      return av_seek_frame(s->ic, s->vi, 0, AVSEEK_FLAG_BYTE) < 0 ? -1 : 0;
    /* A byte seek leaves Matroska's cluster reader and keyframe gate at the old position. A start
       entry at zero lets the demuxer's timestamp seek reset both, including after it loaded late Cues. */
    pos = s->matroskaStart;
  }
  AVStream *V = s->ic->streams[s->vi];
  int64_t ts = (int64_t)llround(ct / av_q2d(s->vtb));
  if (av_add_index_entry(V, pos, ts, 0, 0, AVINDEX_KEYFRAME) < 0)
    return -1;
  return av_seek_frame(s->ic, s->vi, ts, AVSEEK_FLAG_BACKWARD) < 0 ? -1 : 0;
}
static int seek_input(SbdSrc *s, double at, char *err, int errn) {
  int r;
  AVStream *V = s->ic->streams[s->vi];
  int64_t ts = (int64_t)llround(at / av_q2d(s->vtb));
  if (V->start_time != AV_NOPTS_VALUE && ts < V->start_time)
    ts = V->start_time;
  /* Only Matroska has Clusters to search. MOV rejects byte seeks even at zero.
     Short MP4 files with a single keyframe also take the continuous path. */
  if (!s->info.indexed && strstr(s->ic->iformat->name, "matroska")) {
    if (locate(s, at) < 0) {
      snprintf(err, errn, "can't find %.0f s in the file", at);
      return -1;
    }
  } else if ((r = av_seek_frame(s->ic, s->vi, ts, AVSEEK_FLAG_BACKWARD)) < 0 && at > 0) {
    say(err, errn, "seek", r);
    return -1;
  }
  return 0;
}
static int fresh(SbdSrc *s, double at, char *err, int errn) {
  mux_close(s);
  q_clear(&s->vq);
  q_clear(&s->aq);
  s->npend = 0;
  s->lastDts = AV_NOPTS_VALUE;
  av_bsf_flush(s->bsf);
  if (s->dec)
    avcodec_flush_buffers(s->dec);
  if (s->fifo)
    av_audio_fifo_reset(s->fifo);
  s->gridOn = 0;
  if (!s->copyA && enc_open(s, err, errn) < 0)
    return -1;
  s->vEof = s->aEof = 0;
  s->needKey = 1;
  /* The probe queue can stand in for the same seek only on the first run. A retry needs a fresh seek. */
  int replay = s->probeReady && at == s->seg[0];
  s->probeReady = 0;
  /* AVIO keeps the previous read error even after a successful seek. */
  if (s->io->error < 0) {
    s->io->error = 0;
    s->io->eof_reached = 0;
  }
  if (!replay) {
    q_clear(&s->probe);
    if (seek_input(s, at, err, errn) < 0)
      return -1;
  }
  return mux_open(s, err, errn);
}
static int read_one(SbdSrc *s, char *err, int errn) {
  int r = 0;
  AVPacket *saved = q_pop(&s->probe);
  if (saved) {
    av_packet_move_ref(s->pk, saved);
    av_packet_free(&saved);
  } else
    r = av_read_frame(s->ic, s->pk);
  /* A failed input read sets both AVIO's error and its EOF flag. The demuxer
     may still return a buffered packet, so check the input before using it. */
  if (s->io->error < 0) {
    r = s->io->error;
    av_packet_unref(s->pk);
    if (r == AVERROR_EXIT || (s->stop && *s->stop))
      return -2;
    say(err, errn, "read", r);
    return -1;
  }
  if (r == AVERROR_EXIT)
    return -2;
  if (r < 0) { /* at the end, everything left goes out */
    if (r != AVERROR_EOF && !s->io->eof_reached) {
      say(err, errn, "read", r);
      return -1;
    }
    av_bsf_send_packet(s->bsf, NULL);
    for (;;) {
      AVPacket *o = av_packet_alloc();
      if (!o || av_bsf_receive_packet(s->bsf, o) < 0) {
        av_packet_free(&o);
        break;
      }
      video_filtered(s, o);
    }
    dts_assign(s, 1);
    s->vEof = 1;
    if (!s->copyA) {
      avcodec_send_packet(s->dec, NULL);
      for (;;) {
        if (avcodec_receive_frame(s->dec, s->fr) < 0)
          break;
        frame_in(s, s->fr);
        av_frame_unref(s->fr);
      }
      drain_fifo(s, 1);
      encode_frame(s, NULL);
    }
    s->aEof = 1;
    return 0;
  }
  if (s->pk->stream_index == s->vi)
    return video_in(s, s->pk);
  if (s->pk->stream_index == s->ai)
    return audio_in(s, s->pk);
  av_packet_unref(s->pk);
  return 0;
}
static int sbd_run(SbdSrc *s, int seg, double from, sbd_write w, void *ud, volatile int *stop, sbd_stats *st, char *err,
                   int errn) {
  sbd_stats dummy;
  if (!st)
    st = &dummy;
  memset(st, 0, sizeof *st);
  st->first = -1;
  s->st = st;
  s->stop = stop;
  s->w = w;
  s->wud = ud;
  s->werr = 0;
  s->readWait = 0;
  s->peak = 0;
  s->wroteV = s->wroteA = s->fragmentTrack = s->fragmentTracks = 0;
  double c0 = cpu_now(), w0 = wall_now();
  int r = 0;
  if (seg >= s->nseg || (s->mp4 && seg < 0)) {
    snprintf(err, errn, "no segment %d", seg);
    return -1;
  }
  int cont = seg >= 0 && seg == s->next && s->oc;
  if (!cont) {
    st->fresh = 1;
    s->runSeg = seg;
    s->curVSeg = seg >= 0 ? seg : 0;
    double at = seg >= 0 ? s->seg[seg] : from;
    s->keyAt = seg >= 0 ? s->seg[seg] : -1e9;
    s->audioFrom = seg >= 0 ? s->seg[seg] : -1e9;
    if (fresh(s, at, err, errn) < 0) {
      s->next = -1;
      mux_close(s);
      return -1;
    }
  } else {
    s->runSeg = seg;
    if (!s->mp4)
      av_opt_set(s->oc->priv_data, "mpegts_flags", "+resend_headers", 0);
  }
  for (;;) {
    if (stop && *stop) {
      r = -2;
      break;
    }
    if (s->werr) {
      r = -2;
      break;
    }
    if (s->prime && s->wroteV && s->wroteA >= 6)
      break;
    int cs = s->runSeg >= 0 ? seg : 0;
    QE *vh = s->vq.h, *ah = s->aq.h;
    int vDone = (vh && vh->seg > cs) || (!vh && s->vEof), aDone = (ah && ah->seg > cs) || (!ah && s->aEof);
    int over = s->vq.bytes + s->aq.bytes > QMAX; /* the other stream is not coming: what is there goes out */
    int vOk = vh && vh->seg == cs && vh->has, aOk = ah && ah->seg == cs;
    if (s->prime && vOk && s->wroteV) {
      /* Init needs only enough packets to describe each track, even when the first audio starts much later. */
      AVPacket *p = q_pop(&s->vq);
      av_packet_free(&p);
      continue;
    }
    if (s->prime && aOk && s->wroteA >= 6) {
      AVPacket *p = q_pop(&s->aq);
      av_packet_free(&p);
      continue;
    }
    if (vOk && (aOk ? vh->t <= ah->t : (aDone || over))) {
      if ((r = write_pkt(s, q_pop(&s->vq), 1)) < 0)
        break;
      continue;
    }
    if (aOk && (vOk ? ah->t < vh->t : (vDone || over))) {
      if ((r = write_pkt(s, q_pop(&s->aq), 0)) < 0)
        break;
      continue;
    }
    if (vDone && aDone) {
      r = 0;
      break;
    }
    if (s->vEof && s->aEof) {
      r = 0;
      break;
    }
    if ((r = read_one(s, err, errn)) < 0)
      break;
  }
  if (r >= 0 || r == AVERROR(EPIPE)) { /* the prime emits init, later MOV runs emit only the requested fragment */
    r = av_write_frame(s->oc, NULL);
    avio_flush(s->oc->pb);
    if (s->oc->pb->error < 0)
      r = s->oc->pb->error;
    else if (r >= 0)
      r = 0;
  }
  if (r == AVERROR(EPIPE) || s->werr)
    r = -2;
  else if (r < -2) {
    say(err, errn, "write", r);
    r = -1;
  }
  s->next = r == 0 && seg >= 0 && seg + 1 < s->nseg ? seg + 1 : -1;
  if (r != 0)
    mux_close(s); /* stopped half-way: the next run starts over */
  st->cpu = cpu_now() - c0;
  st->wall = wall_now() - w0;
  st->readWait = s->readWait;
  st->peakQueue = s->peak;
  return r;
}
static const unsigned char *sbd_init(SbdSrc *s, int track, size_t *n) {
  *n = s->initLen[track];
  return s->init[track];
}
static int empty_audio_fragment(SbdSrc *s, int seg, sbd_write write, void *ud, sbd_stats *st) {
  /* MOV omits an empty track. A split HLS rendition still needs its own fragment on the same timeline. */
  uint8_t b[] = {
    0, 0, 0, 84, 'm', 'o', 'o', 'f',
    0, 0, 0, 16, 'm', 'f', 'h', 'd', 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 60, 't', 'r', 'a', 'f',
    0, 0, 0, 16, 't', 'f', 'h', 'd', 0, 3, 0, 0, 0, 0, 0, 2, /* empty, default base is moof, audio track 2 */
    0, 0, 0, 20, 't', 'f', 'd', 't', 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 16, 't', 'r', 'u', 'n', 0, 0, 0, 0, 0, 0, 0, 0, /* zero samples */
    0, 0, 0, 8, 'm', 'd', 'a', 't',
  };
  int64_t us = llround(s->seg[seg] * AV_TIME_BASE) + s->oc->output_ts_offset;
  int64_t dts = av_rescale_q(us, AV_TIME_BASE_Q, s->oc->streams[1]->time_base);
  AV_WB32(b + 20, seg + 1);
  AV_WB64(b + 60, dts > 0 ? dts : 0);
  if (write(ud, b, sizeof b) < 0)
    return -2;
  if (st)
    st->bytes += sizeof b;
  return 0;
}
static int sbd_split(SbdSrc *s, int seg, sbd_write video, void *vud, sbd_write audio, void *aud, volatile int *stop,
                     sbd_stats *st, char *err, int errn) {
  s->audioWrite = audio;
  s->audioUd = aud;
  int r = sbd_run(s, seg, 0, video, vud, stop, st, err, errn);
  s->audioWrite = NULL;
  s->audioUd = NULL;
  if (r || s->fragmentTracks == 3)
    return r;
  if (!(s->fragmentTracks & 1)) {
    snprintf(err, errn, "an MP4 segment has no video fragment");
    return -1;
  }
  return empty_audio_fragment(s, seg, audio, aud, st);
}
static void sbd_close(SbdSrc *s) {
  if (s)
    src_free(s);
}
static int sbd_api_v(void) {
  return SBD_API_VERSION;
}
static const char *sbd_version(void) {
  static char v[64];
  snprintf(v, sizeof v, "FFmpeg %s", av_version_info());
  return v;
}
static const sbd_api API_ = { sbd_api_v,   sbd_version, sbd_open,  sbd_info_of, sbd_seg_start,
                              sbd_seg_dur, sbd_run,     sbd_close, sbd_init,    sbd_split };
API const sbd_api *sbd_get(void) {
  return &API_;
}
