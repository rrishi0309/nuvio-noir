/* A live channel that drops while it is watched. */

static void channel(void) {
  fresh();
  player_choose_best("tv", "ch:one", "ch:one");
  assert(B.asked == 1);
  answer("http://a.test/one");
  frames(5);
  assert(P.live && P.pictured && V.loads == 1);
}
static void drop(void) { V.st = VID_ERROR; }
static int said(const char *s) { return strstr(status, s) != NULL; }

static void live_test(void) {
  /* an error in the middle: the same link again by itself, at the live edge */
  channel();
  frames(60);
  drop();
  frames(.5);
  assert(P.open && !P.failed && said("Reconnecting") && V.loads == 1);
  frames(4);
  assert(V.loads == 2 && !strcmp(V.url, "http://a.test/one") && !V.seeks && P.live && !P.failed && !*status);
  assert(B.asked == 1 && !B.nskipped);

  /* the stream ends: a channel has no end, so the player must not close */
  V.st = VID_ENDED;
  frames(6);
  assert(P.open && !P.closing && P.live && V.loads == 3);

  /* a stall is put up with for a while, then answered the same way */
  frames(60);
  V.st = VID_BUFFERING;
  frames(15);
  assert(V.loads == 3 && P.live);
  frames(12);
  assert(V.loads == 4 && P.live);
  frames(60);
  V.frozen = 1;
  frames(20);
  assert(V.loads == 4);
  frames(20);
  assert(V.loads == 5 && P.live);

  /* a dead link: a bounded number of tries, the recent other link, then the failure screen; OK opens it again */
  channel();
  strcpy(T_recent, "http://b.test/one");
  V.dead = 1;
  drop();
  frames(40);
  assert(V.loads == 1 + LV_TRIES + 1 && B.asked == 1 && P.failed && P.liveOver && said("OK: try again"));
  assert(!strcmp(P.st.url, "http://b.test/one") && P.open);
  int loads = V.loads;
  frames(300);
  assert(V.loads == loads); /* and nothing more by itself */
  V.dead = 0;
  T_recent[0] = 0;
  press(K_OK);
  assert(!P.failed && B.asked == 2 && said("Reconnecting"));
  assert(!best_was_skipped(&(Stream){ .url = "http://a.test/one" })); /* its only link is let back in */
  answer("http://a.test/one");
  frames(5);
  assert(P.live && !P.lv.state);

  /* no recent list: the add-ons are asked once, and a new link plays */
  channel();
  V.dead = 1;
  drop();
  frames(35);
  assert(B.asked == 2 && !P.failed && said("Reconnecting"));
  V.dead = 0;
  answer("http://a.test/one?token=new");
  assert(said("Reconnecting"));
  frames(5);
  assert(P.live && !strcmp(V.url, "http://a.test/one?token=new") && !P.lv.state);
  frames(60);
  assert(!P.lv.tries && !P.lv.other); /* it has played for a while: a full count again */

  /* the add-ons have nothing else, or never answer: the failure screen */
  for (int silent = 0; silent < 2; silent++) {
    channel();
    V.dead = 1;
    drop();
    frames(35);
    assert(B.asked == 2);
    if (!silent)
      answer(NULL);
    frames(silent ? 50 : 1);
    assert(P.failed && P.liveOver && P.st.url[0] && !bestTok);
    V.dead = 0;
    press(K_OK);
    answer(NULL); /* a channel no add-on knows: the link it had */
    frames(5);
    assert(P.live && !strcmp(V.url, "http://a.test/one"));
  }

  /* loads that never show anything are given up too */
  channel();
  V.mute = 1;
  drop();
  frames(100);
  assert(V.loads == 1 + LV_TRIES && B.asked == 2);

  /* Back leaves at once, with the controls up or not, waiting or loading */
  for (int phase = 0; phase < 3; phase++) {
    channel();
    if (phase == 2)
      press(K_UP);
    drop();
    frames(phase == 1 ? 1.5 : .2);
    assert(lv_active(&P.lv) && P.lv.state == (phase == 1 ? LV_OPEN : LV_WAIT));
    press(K_BACK);
    assert(P.closing);
    frames(2);
    assert(!P.open);
    loads = V.loads;
    frames(30);
    assert(V.loads == loads);
  }

  /* channel + changes channel at once and takes nothing along */
  channel();
  strcpy(T_zap, "ch:two");
  drop();
  frames(.2);
  press(K_CH_UP);
  assert(!strcmp(P.id, "ch:two") && !P.lv.state && B.asked == 2);
  answer("http://a.test/two");
  frames(10);
  assert(P.live && !strcmp(V.url, "http://a.test/two") && V.loads == 2);

  /* a pause while it reconnects stops it; Play goes on */
  for (int phase = 0; phase < 2; phase++) {
    channel();
    drop();
    frames(phase ? 1.5 : .2);
    press(K_PLAYPAUSE);
    loads = V.loads;
    frames(120);
    assert(V.loads == loads && P.lv.state == LV_HELD && said("Paused") && player_paused() == 0);
    press(phase ? K_OK : K_PLAY);
    frames(4);
    assert(V.loads == loads + 1 && P.live && !P.lv.state);
  }

  /* a pause while another link is looked for: the question is dropped, Play asks again */
  channel();
  V.dead = 1;
  drop();
  frames(35);
  press(K_PAUSE);
  assert(!B.done && B.cancelled == 1 && P.lv.state == LV_HELD);
  frames(60);
  V.dead = 0;
  press(K_PLAY);
  answer("http://a.test/one");
  frames(4);
  assert(P.live);

  /* paused on purpose, then Play: the picture goes on, or comes back when the server hung up meanwhile */
  channel();
  press(K_PAUSE);
  frames(300);
  assert(V.loads == 1 && paused());
  press(K_PLAY);
  frames(20);
  assert(V.loads == 1 && P.live);
  press(K_PAUSE);
  frames(30);
  drop();
  frames(300);
  assert(V.loads == 1 && paused() && !P.failed && P.live && P.pausedShown);
  press(K_PLAY);
  frames(4);
  assert(V.loads == 2 && P.live && !paused());
  press(K_OK); /* the same from the controls' own button */
  frames(1);
  if (!paused())
    press(K_OK);
  assert(paused());
  V.st = VID_ENDED;
  frames(5);
  assert(P.open && paused());
  assert(P.mode == 1 && !strcmp(P.btns[P.bIdx].id, "pp"));
  press(K_OK);
  frames(4);
  assert(V.loads == 3 && P.live);
  press(K_PAUSE);
  frames(5);
  V.frozen = 1;
  press(K_PLAY); /* Play on a connection that is gone without a word */
  frames(16);
  assert(V.loads == 4 && P.live);

  /* the app is left while it reconnects: nothing goes on behind another app, Play does on return */
  channel();
  drop();
  frames(.3);
  T_away = 1;
  assert(player_away());
  loads = V.loads;
  frames(60);
  assert(V.loads == loads);
  T_away = 0;
  frames(60);
  assert(V.loads == loads && P.lv.state == LV_HELD);
  press(K_OK);
  frames(4);
  assert(P.live && V.loads == loads + 1);

  /* another profile: gone, with the link it held */
  channel();
  V.dead = 1;
  drop();
  frames(35);
  assert(liveLink.url[0]);
  player_profile_locked();
  assert(!P.open && !liveLink.url[0] && !B.done && !liveBad[0]);

  /* the controls and the menus do not come back over the picture with it */
  channel();
  press(K_UP);
  open_tray(3);
  frames(1);
  drop();
  frames(5);
  assert(P.live && P.mode == 0 && !P.osd && P.tray.kind == 0);

  /* the viewer's own sound track survives a reconnect */
  channel();
  P.audioManual = 1;
  set_audio(2, -1);
  drop();
  A.now = 0;
  frames(5);
  assert(P.live && A.now == 2);

  /* a channel that ends before it shows anything is a failure with a next step, not an endless wait */
  fresh();
  player_choose_best("tv", "ch:one", "ch:one");
  V.mute = 1;
  answer("http://a.test/one");
  frames(1);
  V.st = VID_ENDED;
  frames(1);
  assert(P.failed && P.autoNextAt > 0);
  frames(3);
  assert(B.asked == 2);
  answer(NULL);
  assert(P.failed && P.liveOver && said("OK: try again")); /* and with no other link, OK is still good for something */

  /* a link picked by hand from the list behaves the same */
  fresh();
  Stream s = link_of("http://a.test/one");
  player_play(&s, "tv", "ch:one", "ch:one", 0);
  frames(5);
  drop();
  frames(5);
  assert(P.live && V.loads == 2);

  /* films, episodes, trailers and catch-up keep what they had */
  static const char *const types[] = { "movie", "series", "other", "tv" };
  for (int i = 0; i < 4; i++) {
    fresh();
    V.dur = 3600;
    s = link_of("http://a.test/film");
    player_play(&s, types[i], "tt1", i == 1 ? "tt1:1:2" : "tt1", 0);
    frames(30);
    assert(P.live);
    drop();
    frames(10);
    assert(P.failed && !P.liveOver && !P.lv.state && V.loads == 1);
  }
  fresh();
  V.dur = 3600;
  s = link_of("http://a.test/catchup");
  player_play(&s, "tv", "ch:one", "ch:one", 0);
  frames(5);
  V.pos = 3599;
  frames(5);
  assert(!P.open && V.loads == 1);
  puts("live channel: reconnect, other link, failure and retry, pause, Back, channel keys and app away passed");
}
