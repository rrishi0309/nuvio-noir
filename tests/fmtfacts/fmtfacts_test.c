#include "core/fmtfacts.h"
#include "core/addons.h"
#include "screens/source_label.h"
#include "core/soundpath.h"
#include "core/streamid.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

const char *T(const char *en) {
  return en;
}
const char *T1(const char *en, const char *key, const char *value) {
  (void)key;
  (void)value;
  return en;
}
const TvCaps *best_caps(void) {
  return NULL;
}
double best_net_mbps(void) {
  return 0;
}
cJSON *sb_addons(void) {
  return NULL;
}
int sb_addon_on(const cJSON *addon) {
  (void)addon;
  return 1;
}
static int dts = -1, dv81 = -1, dv5 = -1, flac = -1, dv81Fmp4 = -1, dv5Fmp4 = -1, dv81Atmos = -1;
static int learned(const char *what) {
  return !strcmp(what, "dts")             ? dts
         : !strcmp(what, "dv81Hls")       ? dv81
         : !strcmp(what, "dv5Hls")        ? dv5
         : !strcmp(what, "flac")          ? flac
         : !strcmp(what, "dv81Fmp4")      ? dv81Fmp4
         : !strcmp(what, "dv5Fmp4")       ? dv5Fmp4
         : !strcmp(what, "dv81Fmp4Atmos") ? dv81Atmos
                                          : -1;
}
static const TvCaps c6 = { .maxRes = 2160, .dv = 1, .hdr = 1, .av1 = 1 };
static FmtFactsInput in = {
  .caps = &c6, .dtsUnavailable = 1, .learned = learned, .durMin = 100, .mbps = 80, .audioLang = "eng"
};

static FmtFacts facts(const char *label, const char *file) {
  Stream s = { .url = "https://example.com/stream", .addon = "Example" };
  snprintf(s.name, sizeof s.name, "%s", label);
  snprintf(s.filename, sizeof s.filename, "%s", file);
  FmtFacts f;
  fmtfacts(&s, &in, &f);
  return f;
}
static void chip(FmtChip c, FmtChipState state, const char *word) {
  if (c.state != state || strcmp(c.text, word))
    fprintf(stderr, "Expected %d [%s], got %d [%s]\n", state, word, c.state, c.text);
  assert(c.state == state && !strcmp(c.text, word));
}
static Stream hinted_audio(const char *hints) {
  Stream s = { .url = "https://fixture.invalid/audio.mkv" };
  cJSON *entry = cJSON_Parse(hints);
  assert(entry);
  addon_stream_labels(entry, &s);
  cJSON_Delete(entry);
  return s;
}
static void check_source_audio(const Stream *s, const FmtFactsInput *setup,
                               const char *audio, int atmos, int fileAtmos) {
  FmtFacts facts;
  fmtfacts(s, setup, &facts);
  assert(!strcmp(facts.labelAudio, audio));
  assert(facts.highlight.atmos == atmos && facts.highlight.fileAtmos == fileAtmos);
  char badges[128];
  fmtfacts_source_badges(&facts, badges, sizeof badges);
  assert((strstr(badges, "Atmos") != NULL) == atmos);
  StreamFormat fmt;
  best_stream_format(s, &fmt);
  FmtSource filters = fmtfacts_source_formats(s, &fmt, setup);
  assert(filters.atmos == atmos && filters.fileAtmos == fileAtmos);
}
static void preferred_audio(void) {
  Stream fr = hinted_audio("{\"title\":\"1080p English French\",\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"DD+\",\"atmos\":true,\"language\":\"fra\",\"default\":true},"
      "{\"codec\":\"AC3\",\"lang\":\"en-US\"}]}}");
  Stream en = hinted_audio("{\"title\":\"1080p English French\",\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"AC3\",\"lang\":\"fre\",\"default\":true},"
      "{\"codec\":\"A_EAC3\",\"profile\":\"JOC\",\"language\":\"English\"}]}}");
  Stream plain = hinted_audio("{\"title\":\"1080p English\",\"behaviorHints\":{"
      "\"audio\":{\"codec\":\"AC3\",\"language\":\"eng\"}}}");
  FmtFactsInput setup = in;
  check_source_audio(&fr, &setup, "AC-3", 0, 1);
  check_source_audio(&en, &setup, "DD+ Atmos", 1, 1);
  const Stream *rank[] = { &plain, &fr, &en };
  BestLangs langs = { .pri = "eng" };
  assert(best_pick_for_setup(rank, 2, &setup, &langs) == &plain);
  assert(best_pick_for_setup(rank, 3, &setup, &langs) == &en);
  setup.audioLang = "fr-CA";
  check_source_audio(&fr, &setup, "DD+ Atmos", 1, 1);
  check_source_audio(&en, &setup, "AC-3", 0, 1);
  setup.audioLang = "";
  check_source_audio(&fr, &setup, "DD+ Atmos", 1, 1);
  check_source_audio(&en, &setup, "AC-3", 0, 1);
  setup.audioLang = "jpn"; /* absent among a fully tagged list, use the default */
  check_source_audio(&fr, &setup, "DD+ Atmos", 1, 1);
  setup.audioFallback = "en";
  check_source_audio(&fr, &setup, "AC-3", 0, 1);
  setup.audioFallback = NULL;
  setup.audioLang = NULL; /* setup without an explicit audio preference uses English */
  check_source_audio(&fr, &setup, "AC-3", 0, 1);

  Stream uncertain = hinted_audio("{\"filename\":\"Film.DDP.Atmos.mkv\",\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"DD+\",\"atmos\":true,\"language\":\"French\",\"default\":true},"
      "{\"language\":\"eng\"},"
      "{\"codec\":\"DD+\",\"atmos\":true,\"language\":\"eng\",\"name\":\"Commentary\"}]}}");
  check_source_audio(&uncertain, &setup, "", 0, 1);
  uncertain = hinted_audio("{\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"DD+\",\"atmos\":true,\"language\":\"fra\",\"selected\":true},"
      "{\"codec\":\"AC3\",\"language\":\"English / French\"}]}}");
  check_source_audio(&uncertain, &setup, "", 0, 1);
  uncertain = hinted_audio("{\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"AC3\",\"lang\":\"eng\",\"default\":true},"
      "{\"codec\":\"DD+\",\"atmos\":true},"
      "{\"codec\":\"DD+\",\"atmos\":true,\"lang\":\"eng\",\"name\":\"Director commentary\"}]}}");
  check_source_audio(&uncertain, &setup, "AC-3", 0, 1);
  Stream same = hinted_audio("{\"behaviorHints\":{\"audioTracks\":["
      "{\"codec\":\"AC3\",\"lang\":\"eng\",\"default\":true},"
      "{\"codec\":\"DD+\",\"atmos\":true,\"lang\":\"en\",\"channels\":2},"
      "{\"codec\":\"DD+\",\"atmos\":true,\"lang\":\"en\",\"channels\":6}]}}");
  check_source_audio(&same, &setup, "DD+ Atmos 5.1", 1, 1);

  /* A refresh for the same link can change only the audio language facts. */
  Stream changed = fr;
  strcpy(changed.audioHints.tracks[0].lang, "eng");
  strcpy(changed.audioHints.tracks[1].lang, "fra");
  assert(sb_stream_refresh(&fr, &changed));
  check_source_audio(&fr, &setup, "DD+ Atmos", 1, 1);
  assert(!sb_stream_refresh(&fr, &changed));
}
static FmtNowFacts playing(const char *label, const FmtNow *now) {
  Stream s = { .url = "https://example.com/stream", .addon = "Example" };
  snprintf(s.name, sizeof s.name, "%s", label);
  FmtNowFacts f;
  fmtfacts_now(&s, &in, now, &f);
  return f;
}
static void addon_formats(void) {
  FmtFacts dv = facts("dvhe.08.06", "example.mp4");
  assert(!strcmp(dv.labelRange, "DV 8 L6"));
  dv = facts("Dolby Vision Profile 8, Compatibility ID 1, Level 6", "example.mp4");
  assert(!strcmp(dv.labelRange, "DV 8 L6 CID1"));
  char named[128];
  fmtfacts_source_badges(&dv, named, sizeof named);
  assert(strstr(named, "DV 8 L6 CID1"));
  dv = facts("DV P8.4 L09 CID4", "example.mkv");
  assert(!strcmp(dv.labelRange, "DV 8.4 L9 CID4"));
  dv = facts("dvh1.05.06 CID0", "example.mp4");
  assert(!strcmp(dv.labelRange, "DV 5 L6 CID0"));
  dv = facts("DV 8 Level 5.1 CID99", "example.mkv");
  assert(!strcmp(dv.labelRange, "DV 8"));
  dv = facts("HEVC L5.1 CID1", "example.mp4");
  assert(!*dv.labelRange);
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, -1, "HDR10", NULL);
  dv = facts("dvhe.08.06 CID1", "example.mp4");
  chip(dv.range, FMT_FALLBACK, "DV > HDR10");
  fmtfacts_badges(&dv, named, sizeof named);
  assert(!strstr(named, "CID") && !strstr(named, "L6"));
  fmtfacts_set_playback(&in, FMT_ROUTE_AUTO, -1, NULL, NULL);
  Stream web = { .addon = "Comet", .name = "⚡ [TB⚡] Comet\n4K",
                 .labelTitle = "HDR10+ DV",
                 .filename = "Fixture.2026.2160p.WEB-DL.DDP5.1.Atmos.DV.HEVC-TEST.mkv",
                 .url = "https://comet.test/web" };
  /* A long formatter banner must leave room for the video's filename and title. */
  memset(web.title, 'x', 470);
  snprintf(web.title + 470, sizeof web.title - 470, "\n💾 18.4 GB\n🌐 English");
  size_t k = strlen(web.name);
  web.name[k++] = '\n';
  memset(web.name + k, 'x', 200);
  Stream remux = { .addon = "StremThru", .name = "[RD+] StremThru\n4K DV",
                   .title = "🎬 Fixture\n💾 48 GB\n🌐 English",
                   .filename = "Fixture.2026.2160p.DV.P7.BDRemux.TrueHD.Atmos.7.1-TEST.mkv",
                   .url = "https://stremthru.test/remux" };
  FmtFactsInput setup = { .caps = &c6, .durMin = 100, .mbps = 500 };
  StreamTags tags;
  best_stream_tags(&web, NULL, NULL, &tags);
  assert(!strcmp(tags.res, "4K") && !strcmp(tags.hdr, "DV · HDR10+") && !strcmp(tags.audio, "EAC3 Atmos 5.1"));
  assert(!strcmp(tags.codec, "HEVC") && !strcmp(tags.source, "WEB") && tags.sizeMB > 18000);
  FmtFacts f;
  char badge[128];
  fmtfacts(&web, &setup, &f);
  fmtfacts_source_badges(&f, badge, sizeof badge);
  assert(!strcmp(badge, "DV · HDR10+ · DD+ Atmos 5.1 · 4K"));
  assert(f.instant && !strcmp(f.service, "TB+") && !f.needsDownload);
  fmtfacts_badges(&f, badge, sizeof badge);
  assert(!strcmp(badge, "File · DV · HDR10+ · DD+ Atmos 5.1 · 4K"));
  SourceLabel row;
  setup.title = "Fixture";
  source_label(&row, &web, &setup, 0);
  assert(!strcmp(row.name, "WEB-DL · HEVC · TEST"));
  assert(strstr(row.caption, "Comet") && strstr(row.caption, "EN"));
  Stream special = web;
  snprintf(special.filename, sizeof special.filename, "Fixture.2026.Extended.2160p.WEB-DL.DDP5.1.DV-TEST.mkv");
  source_label(&row, &special, &setup, 0);
  assert(strstr(row.name, "Extended"));
  FmtFacts observed = f;
  observed.observed = 1;
  fmtfacts_badges(&observed, badge, sizeof badge);
  assert(!strcmp(badge, "4K"));
  setup.noAtmos = 1;
  fmtfacts(&web, &setup, &f);
  fmtfacts_source_badges(&f, badge, sizeof badge);
  assert(!strstr(badge, "Atmos") && strstr(badge, "DD+ 5.1") && !f.highlight.atmos);
  setup.noAtmos = 0;
  best_stream_tags(&remux, NULL, NULL, &tags);
  assert(!strcmp(tags.source, "REMUX") && !strcmp(tags.audio, "TrueHD Atmos 7.1"));
  fmtfacts(&remux, &setup, &f);
  assert(!strcmp(f.labelRange, "DV 7") && !f.atmosHere);
  const Stream *picks[] = { &remux, &web };
  assert(best_pick(picks, 2, 100, &c6, 500, NULL) == &web);
  assert(best_pick_for_setup(picks, 2, &setup, NULL) == &web);
  TvCaps receiver = c6;
  receiver.pass = SOUND_PASS_TRUEHD;
  setup.caps = &receiver;
  setup.pass = receiver.pass;
  assert(best_pick(picks, 2, 100, &receiver, 500, NULL) == &web);
  assert(best_pick_for_setup(picks, 2, &setup, NULL) == &web);
  snprintf(web.title, sizeof web.title, "🎬 Fixture\n[TB⬇️]\n💾 18.4 GB\n🌐 English");
  fmtfacts(&web, &setup, &f);
  assert(f.needsDownload && !f.instant && !f.service[0]);
  assert(best_pick(picks, 2, 100, &receiver, 500, NULL) == &remux);
  web.cache = STREAM_CACHE_READY; /* explicit metadata takes precedence over contradictory formatter text */
  fmtfacts(&web, &setup, &f);
  assert(!f.needsDownload && f.instant);
  assert(best_pick(picks, 2, 100, &receiver, 500, NULL) == &web);
}
/* SPEC 5.5: the player's strip claims only what the TV reported or the app decided */
static void strip_tests(void) {
  FmtNow now = { .codec = "EAC3",
                 .channels = 6,
                 .atmosNamed = 1,
                 .toReceiver = 0,
                 .width = 3840,
                 .height = 2160,
                 .fps = 23.976,
                 .bytes = 18.4e9,
                 .seconds = 6000 };
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, 1, "DolbyVision", NULL);
  FmtNowFacts f = playing("DV 8.1 DDP5.1 Atmos", &now);
  chip(f.picture.chip, FMT_EXACT, "Dolby Vision");
  assert(f.picture.ink == FMT_INK_DV);
  chip(f.sound.chip, FMT_EXACT, "DD+ Atmos 5.1 · TV decodes");
  assert(f.sound.ink == FMT_INK_ATMOS);
  chip(f.frame.chip, FMT_EXACT, "4K · 23.976");
  assert(!strcmp(f.rate, "25 Mb/s") && !f.dvNote[0]);
  /* a DV file the TV shows as HDR10; no Atmos flag from the TV */
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, -1, "HDR10", NULL);
  f = playing("DV 8.1 DDP5.1 Atmos", &now);
  chip(f.picture.chip, FMT_FALLBACK, "DV > HDR10");
  chip(f.sound.chip, FMT_UNKNOWN, "DD+ Atmos ? · TV decodes");
  fmtfacts_set_playback(&in, FMT_ROUTE_LOCAL, 0, "DolbyVision", NULL);
  f = playing("DV DDP5.1 Atmos", &now);
  chip(f.sound.chip, FMT_FALLBACK, "DD+ Atmos > DD+ 5.1 · TV decodes");
  /* the profile only as the app's decision, in the Info sheet */
  now.dvFile = 7;
  now.dvSent = 81;
  f = playing("DV P7", &now);
  chip(f.picture.chip, FMT_EXACT, "Dolby Vision");
  assert(!strcmp(f.dvNote, "Profile 8.1, converted from 7"));
  now.dvFile = 81;
  now.dvSent = 0;
  f = playing("DV", &now);
  assert(!strcmp(f.dvNote, "Profile 8.1"));
  now.dvFile = 0;
  /* before the TV says: the label as unknown; HDR10+ named as what the C6 shows */
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, -1, NULL, NULL);
  now.codec = "";
  now.toReceiver = -1;
  now.width = 0;
  f = playing("DV HDR10 TrueHD Atmos 7.1", &now);
  chip(f.picture.chip, FMT_UNKNOWN, "DV ?");
  chip(f.sound.chip, FMT_UNKNOWN, "TrueHD Atmos 7.1 ?");
  assert(!f.frame.chip.text[0]);
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, -1, "HDR10", NULL);
  chip(playing("HDR10+", &now).picture.chip, FMT_FALLBACK, "HDR10+ > HDR10");
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, -1, "none", NULL);
  chip(playing("1080p", &now).picture.chip, FMT_EXACT, "SDR");
  chip(playing("DV HDR10", &now).picture.chip, FMT_FALLBACK, "DV > SDR");
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, -1, "unknown", NULL);
  chip(playing("DV", &now).picture.chip, FMT_UNKNOWN, "DV ?");
  assert(!strcmp(fmtfacts_tv_range("DV"), "Dolby Vision"));
  assert(!strcmp(fmtfacts_tv_range("Dolby_Vision"), "Dolby Vision"));
  assert(!strcmp(fmtfacts_tv_range("HDR10+"), "HDR10+"));
  assert(!strcmp(fmtfacts_tv_range("HLG"), "HLG"));
  assert(!*fmtfacts_tv_range(NULL));
  /* converted here: what the TV gets, from the converter, after the arrow */
  fmtfacts_set_playback(&in, FMT_ROUTE_LOCAL, -1, "HDR10", "AC3 5.1");
  now.convertedFrom = "TrueHD Atmos";
  now.toReceiver = 0;
  chip(playing("TrueHD Atmos 7.1", &now).sound.chip, FMT_FALLBACK, "TrueHD Atmos > DD 5.1 · TV decodes");
  now.convertedFrom = NULL;
  chip(playing("DTS-HD MA 7.1", &now).sound.chip, FMT_FALLBACK, "DTS-HD MA 7.1 > DD 5.1 · TV decodes");
  /* "Passthrough" only on the eARC route */
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, 1, NULL, NULL);
  now.codec = "A_TRUEHD";
  now.channels = 8;
  now.toReceiver = 1;
  unsigned pass = in.pass;
  in.pass = SOUND_PASS_TRUEHD;
  chip(playing("TrueHD Atmos", &now).sound.chip, FMT_EXACT, "TrueHD Atmos · Passthrough");
  in.pass = 0;
  now.codec = "ac3";
  chip(playing("DD 5.1", &now).sound.chip, FMT_EXACT, "DD 7.1");
  in.pass = pass;
  /* the audio tray's words for each track */
  FmtChip c;
  assert(fmtfacts_track("EAC3", 6, 1, 0, &c) == FMT_INK_ATMOS);
  chip(c, FMT_EXACT, "DD+ Atmos 5.1");
  assert(fmtfacts_track("EAC3", 6, -1, 0, &c) == FMT_INK_AUDIO);
  chip(c, FMT_EXACT, "DD+ 5.1");
  fmtfacts_track("EAC3", 6, -1, 1, &c);
  chip(c, FMT_UNKNOWN, "DD+ Atmos ?");
  fmtfacts_track("ec-3", 8, 0, 1, &c);
  chip(c, FMT_FALLBACK, "DD+ Atmos > DD+ 7.1");
  fmtfacts_track("aac", 2, -1, 0, &c);
  chip(c, FMT_EXACT, "AAC 2.0");
  fmtfacts_track("", 2, -1, 1, &c);
  assert(!c.text[0]); /* no codec reported: no words (the channels alone say nothing) */
  fmtfacts_track("", 0, -1, 0, &c);
  assert(!c.text[0]);
  fmtfacts_set_playback(&in, FMT_ROUTE_AUTO, -1, NULL, NULL);
}

int main(void) {
  addon_formats();
  SoundPath path = { .out = SOUND_OUT_EARC,
                     .digital = SOUND_DIGITAL_PASS,
                     .link = SOUND_LINK_EARC,
                     .formatsKnown = 1,
                     .formats = SOUND_PASS_TRUEHD };
  for (int mode = SOUND_SPEAKERS; mode <= SOUND_RECEIVER; mode++) {
    in.pass = sound_path_caps(&path, mode);
    chip(facts("4K DV 8.1 E-AC-3 JOC 5.1", "example.mp4").audio, FMT_EXACT, "DD+ Atmos 5.1");
    chip(facts("DV 5 DDP5.1 Atmos", "example.mkv").audio, FMT_UNKNOWN, "DD+ Atmos ?");
    chip(facts("DV 8.1 E-AC-3 JOC 5.1", "example.mkv").audio, FMT_UNKNOWN, "DD+ Atmos ?");
    fmtfacts_set_playback(&in, FMT_ROUTE_LOCAL, 1, NULL, NULL);
    chip(facts("DV 8.1 DD+ Atmos 5.1", "").audio, FMT_EXACT, "DD+ Atmos 5.1");
    fmtfacts_set_playback(&in, FMT_ROUTE_LOCAL, 0, NULL, NULL);
    chip(facts("DV 8.1 DD+ Atmos 5.1", "example.mkv").audio, FMT_FALLBACK, "DD+ Atmos > DD+ 5.1");
    fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, 1, "HDR10", NULL);
    FmtFacts runtime = facts("DV 8.1 DD+ Atmos 5.1", "example.mkv");
    chip(runtime.range, FMT_FALLBACK, "DV > HDR10");
    chip(runtime.audio, FMT_EXACT, "DD+ Atmos 5.1");
    fmtfacts_set_playback(&in, FMT_ROUTE_AUTO, -1, NULL, NULL);
    const int pass = mode == SOUND_RECEIVER;
    chip(facts("TrueHD Atmos 7.1", "").audio, pass ? FMT_EXACT : FMT_FALLBACK,
         pass ? "TrueHD Atmos" : "TrueHD Atmos > DD 5.1");
    chip(facts("TrueHD Atmos 7.1 / DDP5.1", "").audio, pass ? FMT_EXACT : FMT_FALLBACK,
         pass ? "TrueHD Atmos" : "TrueHD Atmos > DD+ 5.1");
    chip(facts("TrueHD Atmos 7.1 / AC-3 5.1", "").audio, pass ? FMT_EXACT : FMT_FALLBACK,
         pass ? "TrueHD Atmos" : "TrueHD Atmos > DD 5.1");
    chip(facts("DTS-HD MA", "").audio, FMT_FALLBACK, "DTS-HD MA > DD 5.1");
    chip(facts("DTS:X", "").audio, FMT_FALLBACK, "DTS:X > DD 5.1");
    chip(facts("DTS 2.0", "").audio, FMT_FALLBACK, "DTS > DD 2.0");
    chip(facts("DD+ 5.1", "").audio, FMT_EXACT, "DD+ 5.1");
    chip(facts("AC-3", "").audio, FMT_EXACT, "AC-3");
    chip(facts("AAC", "").audio, FMT_EXACT, "AAC");
    chip(facts("FLAC", "").audio, FMT_UNKNOWN, "FLAC ?");
    chip(facts("Opus", "").audio, FMT_UNKNOWN, "Opus ?");
    chip(facts("LPCM", "").audio, FMT_UNKNOWN, "LPCM ?");
    chip(facts("DV 5", "example.mp4").range, FMT_EXACT, "DV 5");
    chip(facts("DV 8.1", "example.mp4").range, FMT_EXACT, "DV 8.1");
    chip(facts("DV 8.4", "example.mp4").range, FMT_EXACT, "DV 8.4");
    chip(facts("DV 5", "example.mkv").range, FMT_UNKNOWN, "DV ?");
    chip(facts("DV 8.1", "example.mkv").range, FMT_UNKNOWN, "DV ?");
    chip(facts("DV", "example.mkv").range, FMT_UNKNOWN, "DV ?");
    chip(facts("DV P7", "example.mkv").range, FMT_UNKNOWN, "DV 7 ?");
    dv5 = 1;
    dv81 = 1;
    chip(facts("DV 5", "example.mkv").range, FMT_EXACT, "DV 5");
    chip(facts("DV 8.1", "example.mkv").range, FMT_UNKNOWN, "DV ?");
    chip(facts("DV P7", "example.mkv").range, FMT_FALLBACK, "DV 7 > 8.1");
    assert(facts("DV P7", "example.mkv").highlight.dv);
    dv5 = 0;
    dv81 = 0;
    dv5Fmp4 = 0;
    dv81Fmp4 = 0;
    chip(facts("DV 5", "example.mkv").range, FMT_UNKNOWN, "DV ?");
    chip(facts("DV 8.1", "example.mkv").range, FMT_UNKNOWN, "DV ?");
    chip(facts("DV P7", "example.mkv").range, FMT_FALLBACK, "DV 7 > HDR10");
    assert(!facts("DV P7", "example.mkv").highlight.dv);
    in.forceDvRestream = 1;
    chip(facts("DV 8.1 DD+ 5.1", "example.mkv").range, FMT_FALLBACK, "DV > HDR10");
    chip(facts("DV 8.4 DD+ 5.1", "example.mkv").range, FMT_UNKNOWN, "DV ?");
    in.forceDvRestream = 0;
    dv81Fmp4 = 1;
    chip(facts("DV 8.1 DTS 5.1", "example.mkv").range, FMT_FALLBACK, "DV > HDR10");
    dv81 = 1;
    chip(facts("DV 8.1 DTS 5.1", "example.mkv").range, FMT_EXACT, "DV 8.1");
    in.baseOnly81 = 1;
    chip(facts("DV 8.1 DTS 5.1", "example.mkv").range, FMT_FALLBACK, "DV > HDR10");
    chip(facts("DV 8.1 DD+ 5.1", "example.mp4").range, FMT_EXACT, "DV 8.1");
    in.baseOnly81 = 0;
    dv81 = 0;
    dv81Atmos = 1;
    chip(facts("DVP7 DDP5.1 Atmos", "example.mkv").audio, FMT_EXACT, "DD+ Atmos 5.1");
    dv81Atmos = 0;
    chip(facts("DVP7 DDP5.1 Atmos", "example.mkv").audio, FMT_FALLBACK, "DD+ Atmos > DD+ 5.1");
    assert(!facts("DVP7 DDP5.1 Atmos", "example.mkv").highlight.atmos);
    in.nativeDvMkv = 1;
    chip(facts("DVP5 DDP5.1 Atmos", "example.mkv").range, FMT_EXACT, "DV 5");
    chip(facts("DV 8.1 DDP5.1 Atmos", "example.mkv").audio, FMT_EXACT, "DD+ Atmos 5.1");
    fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, -1, "DolbyVision", NULL);
    chip(facts("DV 8.1 DDP5.1 Atmos", "example.mkv").audio, FMT_UNKNOWN, "DD+ Atmos ?");
    fmtfacts_set_playback(&in, FMT_ROUTE_AUTO, -1, NULL, NULL);
    in.nativeDvMkv = 0;
    dv5 = dv81 = dv5Fmp4 = dv81Fmp4 = dv81Atmos = -1;
    chip(facts("HDR10+", "").range, FMT_FALLBACK, "HDR10+ > HDR10");
    chip(facts("HDR10", "").range, FMT_EXACT, "HDR10");
    chip(facts("HLG", "").range, FMT_EXACT, "HLG");
    chip(facts("AV1", "").video, FMT_EXACT, "AV1");
    assert(!facts("AV1", "").out);
    assert(facts("Hi10P", "").out);
  }
  dts = 1;
  chip(facts("DTS", "").audio, FMT_FALLBACK, "DTS > DD 5.1");
  in.pass = 0;
  chip(facts("DTS", "").audio, FMT_EXACT, "DTS");
  dts = -1;
  in.pass = SOUND_PASS_TRUEHD | SOUND_PASS_DTS;
  chip(facts("DTS", "").audio, FMT_EXACT, "DTS");
  chip(facts("DTS-HD MA", "").audio, FMT_FALLBACK, "DTS-HD MA > DD 5.1");
  in.pass |= SOUND_PASS_DTSHD;
  chip(facts("DTS-HD MA", "").audio, FMT_EXACT, "DTS-HD MA");
  flac = 1;
  chip(facts("FLAC", "").audio, FMT_EXACT, "FLAC");
  fmtfacts_set_playback(&in, FMT_ROUTE_LOCAL, 0, NULL, "E-AC3 2.0");
  chip(facts("TrueHD Atmos", "").audio, FMT_FALLBACK, "TrueHD Atmos > DD+ 2.0");
  fmtfacts_set_playback(&in, FMT_ROUTE_AUTO, -1, NULL, NULL);
  FmtFacts f = facts("[RD+] 2160p DV 8.1 DD+ Atmos 5.1 18.4 GB English", "example.mp4");
  chip(f.res, FMT_EXACT, "4K");
  assert(!strcmp(f.addon, "Example") && !strcmp(f.release, "example"));
  assert(!strcmp(f.size, "18.4 GB") && !strcmp(f.bitrate, "25 Mb/s") && !strcmp(f.service, "RD+") && f.instant);
  assert(!strcmp(f.why, "Dolby Vision here · Atmos here · Plays direct"));
  in.outputUnknown = 1;
  f = facts("Dolby Atmos", "example.mkv");
  assert(f.highlight.fileAtmos && !f.highlight.atmos && !f.atmosHere);
  f = facts("Atmos | DD+ | TrueHD", "example.mkv");
  assert(f.highlight.fileAtmos && !f.highlight.atmos && !f.atmosHere);
  f = facts("DDP5.1 Atmos", "example.mp4");
  assert(f.highlight.fileAtmos && f.highlight.atmos && !f.atmosHere && !strstr(f.why, "Atmos here"));
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, 1, NULL, NULL);
  f = facts("DDP5.1 Atmos", "example.mp4");
  assert(f.highlight.atmos && f.atmosHere);
  f = facts("DDP5.1", "example.mp4");
  assert(f.highlight.fileAtmos && f.highlight.atmos && f.atmosHere);
  f = facts("2160p WEB", "example.mp4");
  assert(f.highlight.fileAtmos && f.highlight.atmos && f.atmosHere);
  chip(f.audio, FMT_EXACT, "Dolby Atmos");
  FmtChip reported;
  assert(fmtfacts_track("", 0, 1, 0, &reported) == FMT_INK_ATMOS);
  chip(reported, FMT_EXACT, "Dolby Atmos");
  fmtfacts_set_playback(&in, FMT_ROUTE_DIRECT, 0, NULL, NULL);
  f = facts("DDP5.1 Atmos", "example.mp4");
  assert(f.highlight.fileAtmos && !f.highlight.atmos && !f.atmosHere);
  fmtfacts_set_playback(&in, FMT_ROUTE_AUTO, -1, NULL, NULL);
  in.outputUnknown = 0;
  f = facts("[RD+] 2160p HDR10+ AAC English 18.4 GB", "example.mkv");
  assert(!f.mayBuffer && !strcmp(f.why, "Plays direct · Instant · Fits the measured line"));
  in.mbps = 40;
  f = facts("[RD+] 2160p HDR10+ AAC English 18.4 GB", "example.mkv");
  assert(f.mayBuffer && !strcmp(f.why, "Plays direct · Instant · Preferred audio language"));
  assert(!facts("2160p HDR10 AAC", "example.mkv").mayBuffer);
  in.mbps = 0;
  assert(!facts("2160p HDR10 AAC 100 GB", "example.mkv").mayBuffer);
  in.mbps = 80;
  f = facts("DV EAC3 Atmos 5.1", "example.mkv");
  assert(!f.why[0]);
  assert(facts("[RD download] 4K AAC", "").needsDownload);
  assert(facts("4K CAM", "").out);
  TvCaps old = { .maxRes = 2160 };
  in.caps = &old;
  assert(facts("AV1", "").out);
  chip(facts("HDR10", "").range, FMT_UNKNOWN, "HDR10 ?");
  in.caps = NULL;
  chip(facts("AV1", "").video, FMT_UNKNOWN, "AV1 ?");
  in.caps = &c6;
  char badges[220];
  f = facts("4K DV 8.1 E-AC-3 JOC", "example.mp4");
  fmtfacts_badges(&f, badges, sizeof badges);
  assert(!strcmp(badges, "Dolby Vision · DD+ Atmos · 4K"));
  in.noAtmos = 1;
  f = facts("DV 8.1 E-AC-3 JOC", "example.mp4");
  fmtfacts_badges(&f, badges, sizeof badges);
  assert(!strstr(badges, "Atmos"));
  in.noAtmos = 0;
  in.pass = 0;
  f = facts("HDR10+ DTS 5.1", "example.mkv");
  fmtfacts_badges(&f, badges, sizeof badges);
  assert(!strcmp(badges, "HDR10+ → HDR10 · DTS → DD 5.1"));
  in.noConverter = 1;
  f = facts("DTS 5.1", "example.mkv");
  assert(f.audio.state == FMT_UNKNOWN);
  f = facts("TrueHD Atmos 7.1", "example.mkv");
  assert(f.out && !f.highlight.atmos && !f.highlight.losesAtmos);
  f = facts("TrueHD Atmos 7.1 / DD+ Atmos 5.1", "example.mkv");
  assert(!f.out && f.highlight.atmos && !f.highlight.losesAtmos);
  in.noConverter = 0;
  Stream live = { .name = "TrueHD Atmos", .url = "https://example.test/live.m3u8?test=1" };
  fmtfacts(&live, &in, &f);
  assert(f.out && !f.highlight.atmos && !f.highlight.losesAtmos);
  f = facts("DV Opus", "example.mkv");
  fmtfacts_badges(&f, badges, sizeof badges);
  assert(!strcmp(badges, "File · Dolby Vision"));
  Stream multi = { .name = "2160p TrueHD Atmos / DD+ Atmos 9 GB", .url = "http://fixture.invalid/multi.mkv" };
  Stream plain = { .name = "2160p DD+ 12 GB", .url = "http://fixture.invalid/plain.mkv" };
  const Stream *soundtracks[] = { &plain, &multi };
  assert(best_pick_for_setup(soundtracks, 2, &in, NULL) == &multi);
  in.noAtmos = 1;
  assert(best_pick_for_setup(soundtracks, 2, &in, NULL) == &plain);
  in.noAtmos = 0;
  Stream sharp = { .name = "2160p HDR10 AAC", .url = "http://fixture.invalid/4k" };
  Stream dolby = { .name = "1080p DV 8.1 EAC3 JOC", .url = "http://fixture.invalid/dolby.mp4" };
  Stream trhd = { .name = "1080p DV 8.1 TrueHD Atmos", .url = "http://fixture.invalid/truehd.mp4" };
  const Stream *list[] = { &sharp, &dolby, &trhd };
  assert(best_pick_for_setup(list, 3, &in, NULL) == &sharp);
  strcpy(sharp.filename, "Movie.IMAX.2160p.mkv");
  assert(best_pick_for_setup(list, 3, &in, NULL) == &sharp);
  BestOrder order = { .picture = 1, .edition = EDITION_DIRECTOR };
  best_set_order(&order);
  assert(best_pick_for_setup(list, 3, &in, NULL) == &sharp);
  strcpy(sharp.filename, "Film (2024) - Director's Cut.mkv");
  assert(best_pick_for_setup(list, 3, &in, NULL) == &sharp);
  best_set_order(NULL);
  sharp.filename[0] = 0;
  dolby.cache = STREAM_CACHE_PENDING;
  assert(best_pick_for_setup(list, 3, &in, NULL) == &sharp);
  in.pass = SOUND_PASS_TRUEHD;
  assert(best_pick_for_setup(list, 3, &in, NULL) == &sharp);
  assert(best_pick_for_setup(list + 1, 2, &in, NULL) == &trhd);
  dolby.cache = STREAM_CACHE_READY;
  dolby.size = 4e9;
  sharp.size = 36e9;
  assert(best_pick_for_setup(list, 2, &in, NULL) == &dolby); /* 4K exceeds the measured line */
  in.mbps = 300;
  strcpy(dolby.name, "2160p DV 8.1 DD+ Atmos English");
  strcpy(sharp.name, "2160p HDR10 DD+ Portuguese");
  BestLangs portuguese = { .pri = "por" };
  best_order_for("lang", "", &order);
  best_set_order(&order);
  assert(best_pick_for_setup(list, 2, &in, &portuguese) == &sharp);
  best_order_for("custom", "size", &order);
  best_set_order(&order);
  assert(best_pick_for_setup(list, 2, &in, NULL) == &sharp);
  best_set_order(NULL);
  in.mbps = 80;
  in.keepDv7 = 1;
  chip(facts("DV 7 TrueHD Atmos", "fixture.mkv").range, FMT_FALLBACK, "DV 7 > HDR10");
  in.keepDv7 = 0;
  in.pass = 0;
  TvCaps withoutAv1 = c6;
  withoutAv1.av1 = 0;
  in.caps = &withoutAv1;
  Stream unsupported = { .name = "2160p AV1 HDR10 AAC", .url = "http://fixture.invalid/av1.mp4" };
  Stream usable = { .name = "1080p AAC", .url = "http://fixture.invalid/usable.mp4" };
  const Stream *mixed[] = { &unsupported, &usable };
  assert(best_pick_for_setup(mixed, 2, &in, NULL) == &usable);
  assert(!best_pick_for_setup(mixed, 1, &in, NULL));
  in.caps = &c6;
  preferred_audio();
  strip_tests();
  puts("Format facts passed");
}
