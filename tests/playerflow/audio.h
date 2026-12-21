/* Which of the file's sound tracks plays when a film starts, on a TV that lists them as it likes. */

static void starts(const char *first, const char *then) { /* a file with a French, a Japanese and an English track */
  fresh();
  M.on = 1;
  strcpy(T_pri, first);
  strcpy(T_fb, then);
  file_audio(0, "A_AAC", "fra");
  file_audio(1, "A_AAC", "jpn");
  file_audio(2, "A_AAC", "eng");
  V.dur = 6000;
  Stream s = link_of("http://a.test/film.mkv");
  player_play(&s, "movie", "film:one", "film:one", 0);
}
static void audio_test(void) {
  /* all listed, in another order: the wanted one */
  starts("jpn", "eng");
  tv_audio(0, "AAC", "en");
  tv_audio(1, "AAC", "fr");
  tv_audio(2, "AAC", "ja");
  frames(8);
  assert(P.live && A.now == 2 && !A.copies && V.loads == 1);

  /* the TV leaves it out, and it isn't one that can be copied out: the next language, not the TV's own first one */
  starts("jpn", "eng");
  tv_audio(0, "AAC", "fr");
  tv_audio(1, "AAC", "en");
  file_audio(1, "A_FLAC", "jpn");
  A.nFile = 3;
  frames(8);
  assert(P.live && !A.copies && V.loads == 1);
  assert(A.now == 1);

  /* its list comes after the picture: nothing is missing yet, so the film isn't opened again for it */
  starts("jpn", "eng");
  frames(3);
  assert(P.live && !A.copies && V.loads == 1);
  tv_audio(0, "AAC", "fr");
  tv_audio(1, "AAC", "ja");
  tv_audio(2, "AAC", "en");
  frames(3);
  assert(A.now == 1 && !A.copies && V.loads == 1);
  /* a hidden one that can be copied: a stream is made with it, once; when that never opens, the film goes on where it
     was in the next language */
  for (int how = -1; how <= 1; how++) {
    starts("jpn", "eng");
    A.ready = how;
    tv_audio(0, "AAC", "fr");
    tv_audio(1, "AAC", "en");
    frames(60);
    assert(P.open && !P.failed && P.live && A.copies == 1 && V.st == VID_PLAYING && V.pos > 10);
    assert(how > 0 ? P.dts.conv == 2 && P.dts.convOrd == 1 : !P.dts.conv && A.now == 1 && V.loads == 2);
    assert(!T_savedAudio); /* nothing the viewer chose */
  }

  /* the viewer asks for one the TV hides: remembered only once it plays; else what played before comes back */
  for (int how = -1; how <= 1; how++) {
    starts("eng", "");
    A.ready = how;
    tv_audio(0, "AAC", "fr");
    tv_audio(1, "AAC", "en");
    frames(10);
    assert(A.now == 1 && !A.copies);
    player_cast_track("audio", "file:1", 0);
    frames(.1);
    assert(A.copies == 1 && !T_savedAudio);
    frames(60);
    assert(P.open && !P.failed && P.live && A.copies == 1 && V.st == VID_PLAYING && V.pos > 10);
    assert(how > 0 ? P.dts.conv == 2 && T_savedAudio == 1 : !P.dts.conv && A.now == 1 && !T_savedAudio);
  }
  /* and from such a stream to a listed one that can't be copied: converted, never "unavailable" */
  starts("fra", "");
  file_audio(2, "A_VORBIS", "eng");
  A.ready = 1;
  tv_audio(0, "AAC", "fr");
  tv_audio(1, "VORBIS", "en");
  frames(6);
  player_cast_track("audio", "file:1", 0);
  frames(6);
  assert(P.dts.conv == 2 && P.dts.convOrd == 1 && T_savedAudio == 1);
  player_cast_track("audio", "file:2", 0);
  frames(20);
  assert(P.live && V.st == VID_PLAYING && P.dts.conv == 2 && P.dts.convOrd == 2 && T_savedAudio == 2);
  puts("audio: the wanted language, or the next one the TV has");
}
