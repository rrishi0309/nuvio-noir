/* What a list row shows of a stream (best_stream_tags): the tags, the size, the seeds, the languages and the tidied
   release name, read from the three kinds of text addons send. tests/best/tags.sh builds and runs it. */
#include "core/best.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *T(const char *en) {
  return en;
}
const char *T1(const char *en, const char *k, const char *v) {
  (void)k;
  (void)v;
  return en;
}
const TvCaps *best_caps(void) {
  return NULL;
}
double best_net_mbps(void) {
  return 0;
}

static int fails;
static void eq(const char *what, const char *got, const char *want) {
  if (strcmp(got, want)) {
    printf("FAIL %s: \"%s\", wanted \"%s\"\n", what, got, want);
    fails++;
  }
}
static void num(const char *what, double got, double want) {
  if (got < want - 0.5 || got > want + 0.5) {
    printf("FAIL %s: %.1f, wanted %.1f\n", what, got, want);
    fails++;
  }
}
static Stream mk(const char *name, const char *title, const char *file, double bytes) {
  Stream s;
  memset(&s, 0, sizeof s);
  snprintf(s.addon, sizeof s.addon, "A");
  snprintf(s.name, sizeof s.name, "%s", name);
  snprintf(s.title, sizeof s.title, "%s", title);
  snprintf(s.filename, sizeof s.filename, "%s", file);
  s.size = bytes;
  return s;
}

static void decorative_labels(void) {
  static const struct {
    const char *name, *title, *file, *res, *hdr, *audio, *codec, *lang, *code;
  } cases[] = {
    { "[RD+] AIOStreams\n²¹⁶⁰ᵖ", "ᴅᴏʟʙʏ ᴠɪꜱɪᴏɴ · ᴅᴅᴘ ᴀᴛᴍᴏꜱ 5.1 · ᴇɴɢʟɪꜱʜ · ʜᴇᴠᴄ",
      "Example.2026.WEB-DL.mkv", "4K", "DV", "EAC3 Atmos 5.1", "HEVC", "EN", "eng" },
    { "[AD+] Torrentio\n𝟏𝟎𝟖𝟎𝐩", "Example.2026.BluRay.𝐃𝐨𝐥𝐛𝐲 𝑽𝒊𝒔𝒊𝒐𝒏.ＤＴＳ-ＨＤ ＭＡ.ＡＶＣ\n🌐 Ⓢⓟⓐⓝⓘⓢⓗ",
      "", "1080p", "DV", "DTS-HD MA", "AVC", "ES", "spa" },
    { "[PM+] Comet\n🅷🅳🆁₁₀⁺", "Example.𝟸𝟷𝟼𝟶𝚙.WEB-DL.🅰️🆅①.ᵃᵃᶜ\n✓ ꜰʀᴇɴᴄʜ",
      "", "4K", "HDR10+", "AAC", "AV1", "FR", "fre" },
  };
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
    Stream s = mk(cases[i].name, cases[i].title, cases[i].file, 0);
    BestLangs langs = { "", "", "" };
    snprintf(langs.pri, sizeof langs.pri, "%s", cases[i].code);
    StreamTags t;
    best_stream_tags(&s, &langs, "Example", &t);
    eq("styled resolution", t.res, cases[i].res);
    eq("styled HDR", t.hdr, cases[i].hdr);
    eq("styled audio", t.audio, cases[i].audio);
    eq("styled codec", t.codec, cases[i].codec);
    eq("styled language", t.langs, cases[i].lang);
    const char *const other[] = { "jpn" }, *const named[] = { cases[i].code };
    if (best_lang_tier(&s, &langs) != 0 || best_audio_hidden(&s, named, 1) || !best_audio_hidden(&s, other, 1)) {
      printf("FAIL styled language ranking and filter for %s\n", cases[i].code);
      fails++;
    }
    eq("original name", s.name, cases[i].name);
    eq("original title", s.title, cases[i].title);
    if (i == 0) {
      char raw[500];
      best_raw_text(&s, raw, sizeof raw);
      if (!strstr(raw, cases[i].title)) {
        printf("FAIL source details lost the original styling\n");
        fails++;
      }
    }
  }
  char out[48];
  best_hdr_of("ᴅᴏʟʙʏ ᴠɪꜱɪᴏɴ", out, sizeof out);
  eq("standalone HDR reader", out, "DV");
  best_audio_of("ＤＤＰ ᴀᴛᴍᴏꜱ", out, sizeof out);
  eq("standalone audio reader", out, "EAC3 Atmos");
  best_audio_of("Release.DDPA5.1.mkv", out, sizeof out);
  eq("DDPA release shorthand", out, "EAC3 Atmos 5.1");
  best_audio_of("DV 8.1 / TrueHD 7.1 / DD+ Atmos 5.1", out, sizeof out);
  eq("Atmos belongs to its own DD+ track", out, "TrueHD 7.1");
  best_audio_of("DDP5.1 | Atmos | English", out, sizeof out);
  eq("separate addon badges", out, "EAC3 Atmos 5.1");
  best_audio_of("TrueHD 7.1 + Atmos / DD+ 5.1", out, sizeof out);
  eq("plus-separated label", out, "TrueHD Atmos 7.1");
  best_dolby_companion("DD+ 5.1 | TrueHD Atmos", out, sizeof out);
  eq("keep lossless Atmos separate", out, "EAC3 5.1");
  best_dolby_companion("DD+ 5.1 | Atmos TrueHD 7.1", out, sizeof out);
  eq("modifier starts a new track", out, "EAC3 5.1");
  best_audio_of("DD+ 5.1 | Atmos TrueHD 7.1", out, sizeof out);
  eq("leading modifier on the lossless track", out, "TrueHD Atmos 7.1");
  best_audio_of("DDP5.1 (no Atmos)", out, sizeof out);
  eq("negated Atmos", out, "EAC3 5.1");
  best_audio_of("[E-AC-3 5.1] [JOC]", out, sizeof out);
  eq("bracketed JOC", out, "EAC3 Atmos 5.1");
  best_audio_of("DD+ 5.1 | Atmosphere", out, sizeof out);
  eq("ignore partial words", out, "EAC3 5.1");
  best_audio_of("Atmos DDP5.1", out, sizeof out);
  eq("Atmos before the codec", out, "EAC3 Atmos 5.1");
  best_audio_of("🔊 Atmos | DD+ 🎚️ 5.1", out, sizeof out);
  eq("AIOStreams audio tags", out, "EAC3 Atmos 5.1");
  best_audio_of("DD+ / Atmos", out, sizeof out);
  eq("slash-separated tags", out, "EAC3 Atmos");
  best_audio_of("[DD+ 5.1] [Atmos AAC]", out, sizeof out);
  eq("tag next to different codec", out, "EAC3 5.1");
  best_audio_of("[DD+ 5.1] [Atmos TrueHD 7.1]", out, sizeof out);
  eq("bracketed leading modifier", out, "TrueHD Atmos 7.1");
  best_audio_of("TrueHD 7.1 + Atmos AAC", out, sizeof out);
  eq("leading modifier cannot cross codecs", out, "TrueHD 7.1");
  best_audio_of("TrueHD 7.1 | E-AC-3 5.1 Atmos", out, sizeof out);
  eq("hyphenated companion stays separate", out, "TrueHD 7.1");
  best_dolby_companion("Atmos | DD+ | TrueHD", out, sizeof out);
  eq("unordered Dolby tags", out, "EAC3");
  best_audio_of("TrueHD Atmos DD+ 5.1", out, sizeof out);
  eq("Atmos before the next track", out, "TrueHD Atmos");
  best_dolby_companion("TrueHD Atmos DD+ 5.1", out, sizeof out);
  eq("no inherited Atmos", out, "EAC3 5.1");
  Stream item = { .filename = "Film.2160p.WEB-DL.DDP5.1.mkv", .title = "E-AC-3 JOC" };
  StreamFormat fmt;
  best_stream_format(&item, &fmt);
  eq("matching addon supplies missing JOC", fmt.audio, "EAC3 Atmos 5.1");
  strcpy(item.title, "TrueHD 7.1 Atmos");
  best_stream_format(&item, &fmt);
  eq("conflicting addon codec", fmt.audio, "EAC3 5.1");
  assert(fmt.fileAtmos);
  strcpy(item.title, "Dolby Atmos");
  best_stream_format(&item, &fmt);
  eq("unidentified Atmos track", fmt.audio, "EAC3 5.1");
  assert(fmt.fileAtmos);
  strcpy(item.title, "DDP7.1 Atmos");
  best_stream_format(&item, &fmt);
  eq("conflicting channel layout", fmt.audio, "EAC3 5.1");
  strcpy(item.filename, "Film.2160p.AAC.mkv");
  strcpy(item.title, "Dolby Atmos");
  best_stream_format(&item, &fmt);
  eq("known default track alongside unidentified Atmos", fmt.audio, "AAC");
  assert(fmt.fileAtmos);
  strcpy(item.title, "[TrueHD 7.1] [DD+ 5.1] [Atmos]");
  best_stream_format(&item, &fmt);
  eq("ambiguous badge cannot change the default track", fmt.audio, "AAC");
  assert(fmt.fileAtmos);
  assert(best_dv_profile("DV\nDolby.Vision P7 BDRemux") == 7);
  assert(best_dv_profile("DV DVP8.1 DDP5.1") == 81);
  assert(best_dv_profile("DV 5.1") == 0);
}

static void cross_addon_releases(void) {
  Stream a = { .addon = "Comet", .name = "4K", .url = "https://comet.test/a",
               .filename = "Fixture.2026.2160p.WEB-DL.DV.DDP5.1.Atmos-SAMPLE.mkv", .size = 18e9 };
  Stream b = { .addon = "StremThru", .name = "⚡ [TB⚡]\n4K", .url = "https://stremthru.test/a",
               .title = "🎬 Fixture 2026 2160p WEB-DL DV DDP5.1 Atmos-SAMPLE\n📦 18.0 GB" };
  Stream remux = { .addon = "StremThru", .name = "⚡ [TB⚡]\n4K", .url = "https://stremthru.test/b",
                   .filename = "Fixture.2026.2160p.BDRemux.DV.P7.TrueHD.Atmos-SAMPLE.mkv" };
  Stream distinct = a;
  snprintf(distinct.addon, sizeof distinct.addon, "StremThru");
  snprintf(distinct.url, sizeof distinct.url, "https://stremthru.test/c");
  snprintf(distinct.filename, sizeof distinct.filename, "Fixture.2026.2160p.WEB-DL.DV.DDP5.1.Atmos-OTHER.mkv");
  Stream generic = a, generic2 = b;
  snprintf(generic.filename, sizeof generic.filename, "video.mkv");
  snprintf(generic2.title, sizeof generic2.title, "4K WEB-DL");
  snprintf(generic2.url, sizeof generic2.url, "https://stremthru.test/unknown");
  const Stream *rows[] = { &a, &b, &remux, &distinct, &generic, &generic2 };
  unsigned char duplicate[sizeof rows / sizeof *rows];
  best_stream_duplicates(rows, (int)sizeof duplicate, duplicate);
  assert(!duplicate[0] && !duplicate[1]); /* formatted title and rounded size are insufficient */
  snprintf(b.filename, sizeof b.filename, "%s", a.filename);
  b.size = a.size;
  best_stream_duplicates(rows, (int)sizeof duplicate, duplicate);
  assert(duplicate[0] && !duplicate[1] && !duplicate[2] && !duplicate[3] && !duplicate[4] && !duplicate[5]);

  b.size = 19e9;
  best_stream_duplicates(rows, (int)sizeof duplicate, duplicate);
  assert(!duplicate[0] && !duplicate[1]); /* conflicting authoritative byte sizes */
  b.size = a.size;
  snprintf(b.filename, sizeof b.filename, "Fixture.2026.2160p.WEB-DL.DV.DDP5.1.Atmos-SAMPLE.mp4");
  best_stream_duplicates(rows, (int)sizeof duplicate, duplicate);
  assert(!duplicate[0] && !duplicate[1]); /* containers can change playback */
  snprintf(b.filename, sizeof b.filename, "Fixture.2026.2160p.WEB-DL.DV.DDP5.1.Atmos-SAMPLE.mkv");
  snprintf(a.hash, sizeof a.hash, "0011223344556677");
  snprintf(b.hash, sizeof b.hash, "0011223344556678");
  best_stream_duplicates(rows, (int)sizeof duplicate, duplicate);
  assert(!duplicate[0] && !duplicate[1]);
  snprintf(b.hash, sizeof b.hash, "%s", a.hash);
  snprintf(b.filename, sizeof b.filename, "video.mkv");
  a.debridVerified = 1;
  a.cache = STREAM_CACHE_READY;
  best_stream_duplicates(rows, (int)sizeof duplicate, duplicate);
  assert(!duplicate[0] && duplicate[1]); /* byte size + video hash with an explicitly cached representative */
  snprintf(b.audioTrack, sizeof b.audioTrack, "EAC3 5.1");
  best_stream_duplicates(rows, (int)sizeof duplicate, duplicate);
  assert(!duplicate[0] && !duplicate[1]); /* preserve different track evidence */
  b.audioTrack[0] = 0;
  snprintf(a.releaseFile, sizeof a.releaseFile, "0123456789abcdef0123456789abcdef01234567/0");
  snprintf(b.releaseFile, sizeof b.releaseFile, "0123456789abcdef0123456789abcdef01234567/1");
  best_stream_duplicates(rows, (int)sizeof duplicate, duplicate);
  assert(!duplicate[0] && !duplicate[1]); /* same pack, different member */
  snprintf(b.releaseFile, sizeof b.releaseFile, "%s", a.releaseFile);
  a.addonKey = b.addonKey = 1;
  best_stream_duplicates(rows, (int)sizeof duplicate, duplicate);
  assert(!duplicate[0] && !duplicate[1]); /* only cross-addon rows */
}

int main(void) {
  decorative_labels();
  cross_addon_releases();
  StreamTags t;
  /* Torrentio: the quality in the name, the size and seeds in the second line, flags last */
  Stream a =
      mk("[AD+] Torrentio\n4k DV | HDR10+",
         "Clayface.2026.2160p.WEB-DL.DV.HDR10+.DDP.Atmos.5.1.H265-BTM\n\xf0\x9f\x91\xa4 5 \xf0\x9f\x92\xbe 22.1 GB "
         "\xe2\x9a\x99\xef\xb8\x8f EXT\n\xf0\x9f\x87\xac\xf0\x9f\x87\xa7 / \xf0\x9f\x87\xaa\xf0\x9f\x87\xb8",
         "Clayface.2026.2160p.WEB-DL.DV.HDR10+.DDP.Atmos.5.1.H265-BTM.mkv", 0);
  BestLangs es = { "spa", "eng", "" };
  best_stream_tags(&a, &es, "Clayface", &t);
  eq("res", t.res, "4K");
  eq("hdr", t.hdr, "DV \xc2\xb7 HDR10+");
  eq("audio", t.audio, "EAC3 Atmos 5.1");
  eq("source", t.source, "WEB");
  eq("codec", t.codec, "HEVC");
  eq("langs", t.langs, "ES \xc2\xb7 EN");
  eq("release", t.release, "2026 2160p WEB-DL DV HDR10+ DDP Atmos 5.1 H265-BTM");
  num("size", t.sizeMB, 22100);
  num("seeds", t.seeds, 5);
  /* SELection: symbols before each line, the size in bytes, the languages as capitals */
  Stream b =
      mk("   4K \xe2\x9a\xa1\n  \xe3\x80\x88"
         "Web-dl\xe3\x80\x89 ",
         "\xe2\x9c\x8e  Clayface (2026) \n\xe2\x96\xa3  HEVC \xe2\x9c\xa6 HDR10  \xe2\x99\xac  DD+  \xe2\x99\xaf 5.1\n"
         "\xe2\x97\x88 12.5 GB \xc2\xb7 15.3 Mbps\n\xe2\x9c\x93 EN \xc2\xb7 SUB (ES)",
         "Clayface.2026.2160p.AMZN.WEB-DL.DDP5.1.HDR.H.265-CHORTLE.mkv", 12458756441.0);
  best_stream_tags(&b, NULL, "Clayface", &t);
  eq("b res", t.res, "4K");
  eq("b hdr", t.hdr, "HDR10");
  eq("b langs", t.langs, "EN");
  eq("b release", t.release, "2026 2160p AMZN WEB-DL DDP5.1 HDR H 265-CHORTLE");
  num("b size", t.sizeMB, 12459);
  /* MediaFusion: the tags written as words, no file extension, a name with a symbol in the middle */
  Stream c = mk(
      "MediaFusion | ElfHosted \xf0\x9f\xa7\xb2 AD \xe2\x9a\xa1\xef\xb8\x8f 1080p",
      "\xf0\x9f\x93\xba BluRay \n\xf0\x9f\x93\xa6 9.01 GB \n\xf0\x9f\x8c\x90 Spanish\n\xf0\x9f\x94\x97 RSS Feed: BFTW",
      "Clayface (2026) [Bluray 1080p][Esp]", 9670665360.0);
  best_stream_tags(&c, &es, "Clayface", &t);
  eq("c res", t.res, "1080p");
  eq("c source", t.source, "Blu-ray");
  eq("c langs", t.langs, "ES");
  eq("c release", t.release, "2026 [Bluray 1080p][Esp]");
  num("c size", t.sizeMB, 9671);
  /* nothing to read: the empty tags, the release from the name */
  Stream d = mk("Some stream", "", "", 0);
  best_stream_tags(&d, NULL, NULL, &t);
  eq("d res", t.res, "");
  eq("d release", t.release, "Some stream");
  num("d size", t.sizeMB, 0);
  num("d seeds", t.seeds, -1);
  /* a field cut inside an emoji (1, 2, 3 bytes of 4; 1, 2 of the 3-byte ones): the tidied name stops at the terminator
     and never reads what follows it */
  static const char *const CUT[] = { "\xf0", "\xf0\x9f", "\xf0\x9f\x8e", "\xe2", "\xe2\x9a", "\xef", "\xef\xb8" };
  for (size_t i = 0; i < sizeof CUT / sizeof CUT[0]; i++) {
    Stream e = mk("", "", "", 0);
    size_t n = strlen(CUT[i]);
    memcpy(e.filename, CUT[i], n); /* then the terminator, then what would follow it */
    memcpy(e.filename + n + 1, "LLEAKED", 8);
    best_stream_tags(&e, NULL, NULL, &t);
    if (strstr(t.release, "LEAK") || strstr(t.res, "LEAK")) {
      printf("FAIL cut %zu: read past the terminator: \"%s\"\n", i, t.release);
      fails++;
    }
  }
  /* the raw text for the details: a thousand bytes of one-letter lines (a 6-byte separator for every letter) fits any cap */
  {
    Stream r = mk("", "", "", 0);
    for (int i = 0; i < 255; i++)
      strcat(r.title, "a\n");
    for (int i = 0; i < 127; i++)
      strcat(r.name, "b\n");
    for (size_t cap = 1; cap <= 1400; cap += cap < 40 ? 1 : 97) {
      char *buf = malloc(cap); /* exact size: ASan catches a byte past it */
      memset(buf, 'X', cap);
      best_raw_text(&r, buf, cap);
      if (memchr(buf, 0, cap) == NULL) {
        printf("FAIL raw cap %zu: no terminator\n", cap);
        fails++;
      }
      free(buf);
    }
    char big[1400];
    best_raw_text(&r, big, sizeof big);
    if (strncmp(big, "b  \xc2\xb7  b", 8) || strlen(big) >= sizeof big) {
      printf("FAIL raw: \"%.20s\" (%zu)\n", big, strlen(big));
      fails++;
    }
    Stream w = mk("A\xe2\x80\x8b" "B", "one two\nthree", "f", 0);
    best_raw_text(&w, big, sizeof big);
    eq("raw joiners and lines", big, "AB  \xc2\xb7  one two  \xc2\xb7  three  \xc2\xb7  f");
  }
  printf(fails ? "%d FAILED\n" : "tags: all passed\n", fails);
  return fails != 0;
}
