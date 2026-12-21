/* Smaller things that went wrong once. */

static void film(const char *vid) {
  fresh();
  Stream s = link_of("http://a.test/film");
  player_play(&s, "movie", vid, vid, 0);
}
static void near_the_end(void) { /* an episode at its credits, the Next episode card counting down */
  fresh();
  V.dur = 1200;
  Stream s = link_of("http://a.test/one");
  player_play(&s, "series", "tt1", "tt1:1:1", 0);
  frames(3);
  assert(P.live);
  P.next.has = 1;
  strcpy(P.next.vid, "tt1:1:2");
  P.outro.has = 1;
  P.outro.s = 950;
  P.outro.e = 1200;
  V.pos = 950;
  frames(.1);
  assert(P.prompt.k == 3 && P.prompt.autoN && P.mode == 3);
}
static void hunt_test(void) {
  /* a title with no logo art: its name stands in the middle of the loading screen */
  film("film:one");
  snprintf(P.name, sizeof P.name, "Far North");
  frames(4);
  assert(T_nameX == SB_W / 2);

  /* its details arrive after the player opened: the backdrop comes with them */
  film("film:two");
  frames(.1);
  assert(!P.bg[0] && !P.meta);
  cJSON *m = cJSON_Parse("{\"id\":\"film:two\",\"name\":\"Two\",\"background\":\"http://a.test/two.jpg\"}");
  on_meta(m, (void *)(uintptr_t)metaTok);
  cJSON_Delete(m);
  assert(!strcmp(P.bg, "http://a.test/two.jpg"));

  /* the saved place is past the end of another, shorter file: from the start, never "watched" and on to the next */
  for (int early = 0; early < 2; early++) {
    fresh();
    saved_at("film:one", 7000, 8000);
    V.dur = 5000;
    V.endsAtOnce = early; /* the TV may show nothing at all for it */
    Stream s = link_of("http://a.test/short.mkv");
    player_play(&s, "movie", "film:one", "film:one", 0);
    frames(25);
    assert(P.open && !P.failed && P.live && V.pos > 1 && V.pos < 60 && !T_watched);
  }

  /* a stream that ends with nothing shown: a failure, not a wait without end */
  fresh();
  V.endsAtOnce = 1;
  V.dur = 0;
  Stream s = link_of("http://a.test/empty");
  player_play(&s, "movie", "film:one", "film:one", 0);
  frames(30);
  assert(P.failed && P.canNext && !T_watched);

  /* what a phone sent with one film is not the next film's */
  static const char *const urls[] = { "http://phone.test/a" }, *const langs[] = { "eng" };
  fresh();
  setting("subsLang", "");
  player_next_subs(urls, langs, 1);
  s = link_of("http://a.test/cast");
  player_play_at(&s, "movie", "film:one", "film:one", 0);
  frames(3);
  assert(P.nExt == 1 && !strcmp(P.ext[0].url, urls[0]));
  player_next_subs(urls, langs, 1);
  s = link_of("");
  player_play_at(&s, "movie", "film:one", "film:one", 0); /* nothing to play */
  film("film:two");
  frames(3);
  assert(P.live && !P.nExt);
  /* the next episode does not start under a panel the viewer has opened: the count begins again once it is closed */
  for (int what = 0; what < 3; what++) {
    near_the_end();
    if (what == 0)
      open_tray(4);
    else if (what == 1)
      dly_open();
    else
      T_overlay = 1;
    frames(20);
    assert(!strcmp(P.vid, "tt1:1:1") && P.live);
    if (what < 2) {
      assert(P.mode == (what ? 4 : 2));
      while (P.mode == 2 || P.mode == 4)
        press(K_BACK);
    }
    T_overlay = 0;
    frames(5);
    assert(!strcmp(P.vid, "tt1:1:1") && P.prompt.k == 3);
    frames(7);
    assert(!strcmp(P.vid, "tt1:1:2"));
  }

  /* the card still up once the controls have gone: Back is "Watch credits", as it says; only the next one leaves */
  near_the_end();
  press(K_UP);
  assert(P.mode == 1);
  press(K_BACK); /* stops the countdown */
  press(K_BACK); /* the controls go */
  assert(P.mode == 0 && P.prompt.k == 3 && !P.closing);
  press(K_BACK);
  assert(!P.prompt.k && P.open && !P.closing);
  press(K_BACK);
  assert(P.closing || !P.open);
  /* a long line isn't covered by the card: it moves aside, and back once the card has gone */
  near_the_end();
  Cue *c = calloc(1, sizeof *c);
  *c = (Cue){ 0, 5000, strdup("Line of forty letters or a little more, all of it") };
  P.cues = c;
  P.ncues = 1;
  strcpy(P.curSub, "ext:fixture");
  frames(2);
  assert(PG.card && T_lineW > 700 && T_lineX + T_lineW / 2 < PG.prX[0] && T_lineX - T_lineW / 2 > 0);
  press(K_BACK);
  press(K_BACK);
  frames(2);
  assert(!P.prompt.k && T_lineX == SB_W / 2);
  puts("smaller fixes passed");
}
