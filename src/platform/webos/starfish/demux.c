/* Built only by tools/build-starfish.sh against its pinned FFmpeg. The private
   parsers let us check the actual SPS and DD+ addbsi without decoding a film. */
#include "demux.h"
#include <libavcodec/ac3_parser_internal.h>
#include <libavcodec/bsf.h>
#include <libavcodec/h264_parse.h>
#include <libavcodec/hevc/parse.h>
#include <libavformat/avformat.h>
#include <libavutil/intreadwrite.h>
#include <math.h>
#include <string.h>

struct SfInput {
  SfRead read;
  SfCancel cancel;
  void *opaque;
  int64_t pos, size, cra;
  AVFormatContext *fmt;
  AVIOContext *io;
  AVBSFContext *bsf;
  AVPacket *pkt;
  int vi, ai, nalBytes, aacIndex, needKey;
  uint8_t adts[8192];
  SfFormat info;
};

static int read_bytes(void *opaque, uint8_t *buf, int len) {
  SfInput *s = opaque;
  if (s->size >= 0 && s->pos == s->size)
    return AVERROR_EOF;
  int n = s->read(s->opaque, s->pos, buf, len, &s->size);
  if (n <= 0 || n > len || s->size < n || s->pos > s->size - n)
    return AVERROR_EXIT;
  s->pos += n;
  return n;
}
static int64_t seek_bytes(void *opaque, int64_t pos, int how) {
  SfInput *s = opaque;
  how &= ~AVSEEK_FORCE;
  if (how == AVSEEK_SIZE)
    return s->size;
  if (how != SEEK_SET || pos < 0 || pos > s->size)
    return AVERROR(EINVAL);
  return s->pos = pos;
}

static int sdr(int prim, int trc, int space) {
  return (prim == AVCOL_PRI_UNSPECIFIED || prim == AVCOL_PRI_BT709 || prim == AVCOL_PRI_SMPTE170M ||
          prim == AVCOL_PRI_BT470BG) &&
         (trc == AVCOL_TRC_UNSPECIFIED || trc == AVCOL_TRC_BT709 || trc == AVCOL_TRC_SMPTE170M ||
          trc == AVCOL_TRC_IEC61966_2_1) &&
         (space == AVCOL_SPC_UNSPECIFIED || space == AVCOL_SPC_BT709 || space == AVCOL_SPC_SMPTE170M ||
          space == AVCOL_SPC_BT470BG);
}
static int safe_vui(const H2645VUI *v) {
  return !v->colour_description_present_flag || sdr(v->colour_primaries, v->transfer_characteristics, v->matrix_coeffs);
}
static int video_config(SfInput *s, const AVCodecParameters *p) {
  const uint8_t *d = p->extradata;
  int n = p->extradata_size, lengthPrefixed = 0, have = 0;
  if (!d || n < 7 || n > 65536 || d[0] != 1 || p->width <= 0 || p->height <= 0 ||
      !sdr(p->color_primaries, p->color_trc, p->color_space))
    return 0;
  AVCodecContext *ctx = avcodec_alloc_context3(NULL);
  if (!ctx)
    return 0;
  int ok = 0;
  if (p->codec_id == AV_CODEC_ID_HEVC) {
    s->info.hevc = 1;
    HEVCParamSets ps = { 0 };
    HEVCSEI sei = { 0 };
    ok = n >= 23 && p->width <= 3840 && p->height <= 2160 &&
         ff_hevc_decode_extradata(d, n, &ps, &sei, &lengthPrefixed, &s->nalBytes, AV_EF_EXPLODE, 0, ctx) >= 0 &&
         !sei.common.mastering_display.present && !sei.common.content_light.present &&
         !sei.common.alternative_transfer.present && !sei.common.itut_t35.hdr_plus && !sei.common.itut_t35.hdr_vivid &&
         !sei.common.itut_t35.hdr_smpte2094_app5;
    for (int i = 0; ok && i < HEVC_MAX_SPS_COUNT; i++) {
      const HEVCSPS *v = ps.sps_list[i];
      if (v) {
        have++;
        ok = v->pix_fmt == AV_PIX_FMT_YUV420P && v->bit_depth == 8 && v->bit_depth_chroma == 8 && v->width <= 3840 &&
             v->height <= 2176 && !v->multilayer_extension && safe_vui(&v->vui.common);
      }
    }
    ff_hevc_reset_sei(&sei);
    ff_hevc_ps_uninit(&ps);
  } else if (p->codec_id == AV_CODEC_ID_H264) {
    H264ParamSets ps = { 0 };
    ok = p->width <= 1920 && p->height <= 1088 &&
         ff_h264_decode_extradata(d, n, &ps, &lengthPrefixed, &s->nalBytes, AV_EF_EXPLODE, ctx) >= 0;
    for (int i = 0; ok && i < MAX_SPS_COUNT; i++) {
      const SPS *v = ps.sps_list[i];
      if (v) {
        have++;
        ok = v->chroma_format_idc == 1 && v->bit_depth_luma == 8 && v->bit_depth_chroma == 8 && v->mb_width <= 120 &&
             v->mb_height <= 68 && safe_vui(&v->vui);
      }
    }
    ff_h264_ps_uninit(&ps);
  }
  avcodec_free_context(&ctx);
  return ok && have && lengthPrefixed && s->nalBytes >= 1 && s->nalBytes <= 4;
}

/* Most Matroska files have parameter sets solely in CodecPrivate. Decline
   in-band changes, extra layers, Dolby RPU and unrecognised SEI, including
   registered T.35 payloads (potential HDR10+). No NAL is stripped. */
static int safe_sei(const uint8_t *p, int n) {
  if (n < 1 || n > 65536)
    return 0;
  int pos = 0;
  while (pos < n && p[pos] != 0x80) {
    int type = p[pos++], size = 0;
    if (type != 0 && type != 1 && type != 5 && type != 6 && type != 129 && type != 132)
      return 0;
    do {
      if (pos == n)
        return 0;
      size += p[pos++];
    } while (p[pos - 1] == 255);
    for (int zeros = 0; size > 0 && pos < n;) {
      int b = p[pos++];
      if (b == 3 && zeros >= 2) {
        zeros = 0;
        continue;
      }
      zeros = b == 0 ? zeros + 1 : 0;
      size--;
    }
    if (size)
      return 0;
  }
  return pos == n - 1;
}
static int safe_video(SfInput *s, const uint8_t *p, int n, int *vcl) {
  int h = s->info.hevc, header = h ? 2 : 1;
  for (int count = 0; n > 0; count++) {
    if (n < s->nalBytes || count >= 4096)
      return 0;
    unsigned len = 0;
    for (int j = 0; j < s->nalBytes; j++)
      len = (len << 8) | *p++;
    n -= s->nalBytes;
    if (len < (unsigned)header || len > (unsigned)n || (*p & 0x80))
      return 0;
    int type = h ? (*p >> 1) & 63 : *p & 31;
    if (h && type < 32 && *vcl < 0)
      *vcl = type;
    if (h ? (type > 40 || (*p & 1) || (p[1] & 0xf8) || (type >= 32 && type <= 34))
          : (type >= 13 || type == 7 || type == 8))
      return 0;
    if ((h ? type == 39 || type == 40 : type == 6) && !safe_sei(p + header, (int)len - header))
      return 0;
    p += len;
    n -= (int)len;
  }
  return 1;
}
static int safe_audio(SfInput *s, const uint8_t *p, int n) {
  if (s->info.audio == SF_AAC)
    return n <= 8191 - 7;
  AC3HeaderInfo header = { 0 }, *hdr = &header;
  if (n < 7 || n > 4096)
    return 0;
  int bits = avpriv_ac3_parse_header(&hdr, p, n);
  return bits > 0 && bits <= 8 * n && hdr->frame_size == n && hdr->channels == s->info.channels &&
         hdr->sample_rate == s->info.sampleRate && (hdr->bitstream_id > 10) == (s->info.audio == SF_EAC3) &&
         !hdr->substreamid && hdr->frame_type != EAC3_FRAME_TYPE_DEPENDENT && !hdr->eac3_extension_type_a;
}
static int configure(SfInput *s) {
  AVStream *video = NULL, *audio = NULL;
  for (unsigned i = 0; i < s->fmt->nb_streams; i++) {
    AVStream *st = s->fmt->streams[i];
    AVCodecParameters *p = st->codecpar;
    if (p->codec_type == AVMEDIA_TYPE_SUBTITLE || p->codec_type == AVMEDIA_TYPE_ATTACHMENT ||
        (st->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
      st->discard = AVDISCARD_ALL; /* Noir's own subtitle reader */
      continue;
    }
    if (p->nb_coded_side_data || av_dict_get(st->metadata, "enc_key_id", NULL, 0))
      return 0;
    const AVDictionaryEntry *label = av_dict_get(st->metadata, "title", NULL, 0);
    if (label && (strcasestr(label->value, "atmos") || strcasestr(label->value, "joc") ||
                  strcasestr(label->value, "dolby vision") || strcasestr(label->value, "hdr")))
      return 0;
    if (p->codec_type == AVMEDIA_TYPE_VIDEO && !video)
      video = st;
    else if (p->codec_type == AVMEDIA_TYPE_AUDIO && !audio)
      audio = st;
    else
      return 0;
  }
  if (!audio || !video || !video_config(s, video->codecpar))
    return 0;
  SfFormat *f = &s->info;
  s->vi = video->index;
  s->ai = audio->index;
  f->width = video->codecpar->width;
  f->height = video->codecpar->height;
  AVRational fps = av_guess_frame_rate(s->fmt, video, NULL);
  if (fps.num <= 0 || fps.den <= 0 || av_q2d(fps) < 1 || av_q2d(fps) > 60.01)
    return 0;
  f->fpsNum = fps.num;
  f->fpsDen = fps.den;
  f->duration = s->fmt->duration / (double)AV_TIME_BASE;
  if (f->duration <= 0 || f->duration > 7 * 86400)
    return 0;
  const AVCodecParameters *a = audio->codecpar;
  f->channels = a->ch_layout.nb_channels;
  f->sampleRate = a->sample_rate;
  const AVDictionaryEntry *lang = av_dict_get(audio->metadata, "language", NULL, 0);
  if (lang && strspn(lang->value, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-") == strlen(lang->value))
    snprintf(f->language, sizeof f->language, "%s", lang->value);
  if (f->channels < 1 || f->channels > 6 ||
      (f->sampleRate != 48000 && f->sampleRate != 44100 && f->sampleRate != 32000))
    return 0;
  if (a->codec_id == AV_CODEC_ID_AAC) {
    const uint8_t *d = a->extradata;
    if (!d || a->extradata_size < 2 || d[0] >> 3 != 2 || (d[1] & 7) || ((d[1] >> 3) & 15) != f->channels)
      return 0;
    s->aacIndex = (d[0] & 7) * 2 + (d[1] >> 7);
    if (s->aacIndex != (f->sampleRate == 48000 ? 3 : f->sampleRate == 44100 ? 4 : 5))
      return 0;
    f->audio = SF_AAC;
  } else if (a->codec_id == AV_CODEC_ID_AC3)
    f->audio = SF_AC3;
  else if (a->codec_id == AV_CODEC_ID_EAC3 && a->profile != AV_PROFILE_EAC3_DDP_ATMOS)
    f->audio = SF_EAC3;
  else
    return 0;
  const AVBitStreamFilter *filter = av_bsf_get_by_name(f->hevc ? "hevc_mp4toannexb" : "h264_mp4toannexb");
  if (!filter || av_bsf_alloc(filter, &s->bsf) < 0 || avcodec_parameters_copy(s->bsf->par_in, video->codecpar) < 0)
    return 0;
  s->bsf->time_base_in = video->time_base;
  return av_bsf_init(s->bsf) == 0;
}

static int seek_input(SfInput *s, double sec) {
  if (!isfinite(sec) || sec < 0 || sec >= s->info.duration)
    return 0;
  AVRational tb = s->fmt->streams[s->vi]->time_base;
  int64_t ts = av_rescale_q((int64_t)(sec * AV_TIME_BASE), AV_TIME_BASE_Q, tb);
  av_bsf_flush(s->bsf);
  s->needKey = 1;
  s->cra = -1;
  return av_seek_frame(s->fmt, s->vi, ts, AVSEEK_FLAG_BACKWARD) >= 0;
}
static int next_packet(SfInput *s, SfPacket *out) {
  AVPacket *p = s->pkt;
  for (int i = 0; i < 512 && !s->cancel(s->opaque); i++) {
    av_packet_unref(p);
    int rc = av_read_frame(s->fmt, p);
    if (rc < 0)
      return rc == AVERROR_EOF && !s->io->error ? 0 : -1;
    int video = p->stream_index == s->vi;
    if (!video && p->stream_index != s->ai)
      continue;
    if (p->pts == AV_NOPTS_VALUE || p->size <= 0 || p->size > (4 << 20) || (p->flags & AV_PKT_FLAG_CORRUPT))
      return -1;
    for (int k = 0; k < p->side_data_elems; k++)
      if (p->side_data[k].type != AV_PKT_DATA_SKIP_SAMPLES)
        return -1;
    int64_t pts = av_rescale_q(p->pts, s->fmt->streams[p->stream_index]->time_base, (AVRational){ 1, 1000000000 });
    if (pts < -100000000 || pts > (s->info.duration + 1) * 1e9)
      return -1;
    if (s->needKey && (!video || !(p->flags & AV_PKT_FLAG_KEY)))
      continue;
    if (video) {
      int vcl = -1;
      if (!safe_video(s, p->data, p->size, &vcl))
        return -1;
      /* At random access only, a CRA's leading RASL pictures depend on the
         previous GOP. They precede this segment in presentation order. */
      if (s->needKey && vcl == 21)
        s->cra = pts;
      else if (s->cra >= 0 && (vcl == 8 || vcl == 9) && pts < s->cra)
        continue;
      else if (vcl >= 0)
        s->cra = -1;
    }
    s->needKey = 0;
    if (p->flags & AV_PKT_FLAG_DISCARD)
      return -1;
    if (video) {
      if (av_bsf_send_packet(s->bsf, p) < 0 || av_bsf_receive_packet(s->bsf, p) < 0 || p->size <= 0 ||
          p->size > (4 << 20))
        return -1;
    } else if (!safe_audio(s, p->data, p->size))
      return -1;
    *out = (SfPacket){ p->data, p->size, video, pts < 0 ? 0 : pts };
    if (!video && s->info.audio == SF_AAC) {
      /* MPEG-4 AAC-LC, one raw data block, no CRC. */
      int len = p->size + 7, ch = s->info.channels;
      uint8_t header[] = {
        0xff, 0xf1, 0x40 | (s->aacIndex << 2) | (ch >> 2), ((ch & 3) << 6) | (len >> 11), len >> 3, (len << 5) | 31,
        0xfc
      };
      memcpy(s->adts, header, 7);
      memcpy(s->adts + 7, p->data, p->size);
      out->data = s->adts;
      out->bytes = len;
    }
    return 1;
  }
  return -1;
}
static void close_input(SfInput *s) {
  av_packet_free(&s->pkt);
  av_bsf_free(&s->bsf);
  avformat_close_input(&s->fmt);
  if (s->io)
    av_freep(&s->io->buffer);
  avio_context_free(&s->io);
  av_free(s);
}
static SfInput *open_input(SfRead read, SfCancel cancel, void *opaque, SfFormat *info) {
  av_max_alloc(8 << 20);
  av_log_set_level(AV_LOG_QUIET);
  SfInput *s = av_mallocz(sizeof *s);
  if (!s)
    return NULL;
  s->read = read;
  s->cancel = cancel;
  s->opaque = opaque;
  s->size = s->cra = -1;
  s->pkt = av_packet_alloc();
  s->fmt = avformat_alloc_context();
  int len = 128 << 10;
  uint8_t *buf = av_malloc(len);
  if (!buf || !(s->io = avio_alloc_context(buf, len, 0, s, read_bytes, NULL, seek_bytes))) {
    av_free(buf);
    goto fail;
  }
  if (!s->fmt || !s->pkt)
    goto fail;
  s->fmt->pb = s->io;
  s->fmt->interrupt_callback = (AVIOInterruptCB){ cancel, opaque };
  s->fmt->flags |= AVFMT_FLAG_CUSTOM_IO | AVFMT_FLAG_NOPARSE | AVFMT_FLAG_NOFILLIN;
  s->fmt->max_streams = 64;
  s->fmt->max_index_size = 2 << 20;
  s->fmt->format_probesize = len;
  if (avformat_open_input(&s->fmt, NULL, NULL, NULL) < 0 || !configure(s))
    goto fail;
  /* Verify the actual packets before reserving a decoder, including on resume.
     Continue checking every syncframe and every NAL during playback. */
  int sound = 0, picture = 0;
  for (int i = 0; i < 192 && (!picture || sound < 4); i++) {
    SfPacket p;
    if (next_packet(s, &p) != 1)
      goto fail;
    if (p.video)
      picture++;
    else
      sound++;
  }
  if (!sound || !picture || !seek_input(s, 0))
    goto fail;
  *info = s->info;
  return s;
fail:
  close_input(s);
  return NULL;
}
__attribute__((visibility("default"))) const SfDemux *sf_demux_v1(void) {
  static const SfDemux api = { open_input, seek_input, next_packet, close_input };
  return &api;
}
