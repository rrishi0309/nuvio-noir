/* The viewer picks another subtitle while one is on: what works stays on screen, and stays the current one, until the
   newer one has lines. */

#define SUBS_URL "http://s.test/"
static void watching(int reader) { /* a film with four downloaded subtitles listed, none on */
  fresh();
  setting("subsLang", ""); /* nothing by itself */
  V.dur = 6000;
  M.on = reader;
  Stream s = link_of("http://a.test/film");
  player_play(&s, "movie", "tt1", "tt1", 0);
  frames(3);
  assert(P.live && !strcmp(P.curSub, "off"));
  SubEntry *l = calloc(4, sizeof *l);
  for (int i = 0; i < 4; i++) {
    snprintf(l[i].url, sizeof l[i].url, SUBS_URL "%c", 'a' + i);
    strcpy(l[i].lang, i == 3 ? "fra" : "eng");
    strcpy(l[i].name, i == 3 ? "French" : "English");
    l[i].n = i + 1;
  }
  P.subReq = ++subtitleRequest;
  on_subs(l, 4, 1, (void *)(uintptr_t)P.subReq);
  assert(P.nExt == 4 && !strcmp(P.curSub, "off"));
  nSubReqs = T_toasts = 0;
}
static void pick(const char *id) {
  player_cast_track("sub", id, 0);
  frames(.1);
}
static int shows(const char *url, const char *line) { /* it is the current one, and its lines are on */
  return !strcmp(P.curSub, url) && P.ncues && !strcmp(P.cues[0].t, line) && !SL.wait;
}
static void with_a(int reader) {
  watching(reader);
  pick("ext1:0");
  assert(nSubReqs == 1);
  sub_answer(0, 200, 5, "A");
  assert(shows("ext:" SUBS_URL "a", "A") && !T_toasts);
}
static const SubEntry *entry(int i) { return &P.ext[i]; }

static void subs_test(void) {
  /* no file there: the first one stays, with one line to say so */
  with_a(0);
  pick("ext1:1");
  assert(nSubReqs == 2 && shows("ext:" SUBS_URL "a", "A"));
  sub_answer(1, 404, 0, "");
  frames(3);
  assert(nSubReqs == 2 && shows("ext:" SUBS_URL "a", "A") && T_toasts == 1 && strstr(last_toast(), "load these subtitles"));

  /* an empty file: the same */
  pick("ext1:1");
  sub_answer(2, 200, 0, "");
  frames(3);
  assert(nSubReqs == 3 && shows("ext:" SUBS_URL "a", "A") && T_toasts == 2);
  assert(T_prefs == 1); /* a series remembers what worked */

  /* a hiccup is tried once more, then it gives up; or it works */
  static const int hiccups[] = { 0, -1, 503, 429 };
  for (int i = 0; i < 4; i++) {
    with_a(0);
    pick("ext1:1");
    sub_answer(1, hiccups[i], 0, "");
    frames(3);
    assert(nSubReqs == 3 && !strcmp(subReqs[2].url, SUBS_URL "b") && shows("ext:" SUBS_URL "a", "A") && !T_toasts);
    if (i & 1)
      sub_answer(2, 200, 4, "B");
    else
      sub_answer(2, hiccups[i], 0, "");
    frames(5);
    assert(nSubReqs == 3 && (i & 1 ? shows("ext:" SUBS_URL "b", "B") : shows("ext:" SUBS_URL "a", "A")) &&
           T_toasts == !(i & 1));
  }

  /* only the last choice counts, whatever order the answers come in */
  with_a(0);
  pick("ext1:1");
  pick("ext1:2");
  sub_answer(1, 200, 4, "B");
  assert(shows("ext:" SUBS_URL "a", "A"));
  sub_answer(2, 200, 4, "C");
  assert(shows("ext:" SUBS_URL "c", "C") && !T_toasts);

  /* back to the one that is on: nothing to load, and the other one's answer is too late */
  pick("ext1:0");
  assert(nSubReqs == 4);
  pick("ext1:2");
  assert(nSubReqs == 4);
  sub_answer(3, 200, 4, "A");
  assert(shows("ext:" SUBS_URL "c", "C"));

  /* Off cancels a choice on its way, and its second try */
  for (int late = 0; late < 2; late++) {
    with_a(0);
    pick("ext1:1");
    if (late)
      sub_answer(1, 0, 0, "");
    pick("off");
    assert(!strcmp(P.curSub, "off") && !P.ncues);
    if (!late)
      sub_answer(1, 200, 4, "B");
    frames(5);
    assert(!strcmp(P.curSub, "off") && !P.ncues && nSubReqs == 2 && !T_toasts);
  }

  /* nothing was on: a file that fails leaves it off, after the same second try */
  watching(0);
  pick("ext1:0");
  sub_answer(0, 502, 0, "");
  frames(3);
  assert(nSubReqs == 2 && !T_toasts);
  sub_answer(1, 502, 0, "");
  assert(!strcmp(P.curSub, "off") && T_toasts == 1);

  /* leaving, or another title, with one on its way */
  with_a(0);
  pick("ext1:1");
  Stream s = link_of("http://a.test/film2");
  player_play(&s, "movie", "tt2", "tt2", 0);
  sub_answer(1, 200, 4, "B");
  frames(4);
  assert(!strcmp(P.curSub, "off") && !P.ncues);
  with_a(0);
  pick("ext1:1");
  player_close();
  frames(3);
  assert(!P.open);
  sub_answer(1, 200, 4, "B");

  /* a track in the file takes over once it has lines */
  with_a(1);
  assert(P.nEmb == 3 && P.mkvTracksOk);
  pick("emb:1");
  frames(10);
  assert(shows("ext:" SUBS_URL "a", "A") && (M.a == 1 || M.b == 1));
  M.status[1] = 1;
  frames(1);
  assert(!strcmp(P.curSub, "emb:1") && !SL.wait && !P.ncues && M.a == 1 && !T_toasts);
  /* ...the reader follows both while another is looked for */
  pick("emb:2");
  assert(!strcmp(P.curSub, "emb:1") && ((M.a == 1 && M.b == 2) || (M.a == 2 && M.b == 1)));
  M.status[2] = -1; /* it can't be read, and the TV has no such track */
  frames(1);
  assert(!strcmp(P.curSub, "emb:1") && !SL.wait && M.a == 1 && M.b == -1 && T_toasts == 1);
  /* ...and a download that fails leaves the file's own on */
  pick("ext1:1");
  sub_answer(1, 404, 0, "");
  frames(1);
  assert(!strcmp(P.curSub, "emb:1") && M.a == 1 && T_toasts == 2);

  /* the TV draws a track the reader can't: that counts as having it */
  with_a(1);
  T_tvText = 2;
  M.status[1] = -1;
  int selects = V.textSelects;
  pick("emb:1");
  frames(1);
  assert(!strcmp(P.curSub, "emb:1") && SL.tv && V.text == 1 && V.textSelects > selects && !T_toasts);
  /* and keeps drawing it while a download is on its way, or if it fails */
  pick("ext1:1");
  assert(V.text == 1 && !strcmp(P.curSub, "emb:1"));
  sub_answer(1, 404, 0, "");
  assert(V.text == 1 && !strcmp(P.curSub, "emb:1") && T_toasts == 1);
  pick("ext1:1");
  sub_answer(2, 200, 3, "B");
  assert(V.text == -1 && shows("ext:" SUBS_URL "b", "B"));

  /* the second track, the same way */
  with_a(1);
  second_choose(-1, 1, entry(3));
  sub_answer(1, 0, 0, "");
  frames(3);
  assert(nSubReqs == 3 && !T_toasts);
  sub_answer(2, 200, 4, "D");
  assert(secondSub.n == 4 && !strcmp(secondSub.url, SUBS_URL "d"));
  second_choose(-1, 1, entry(2));
  frames(.5);
  assert(secondSub.n == 4 && !strcmp(secondSub.url, SUBS_URL "d"));
  sub_answer(3, 404, 0, "");
  assert(secondSub.n == 4 && !strcmp(secondSub.url, SUBS_URL "d") && T_toasts == 1);
  second_choose(2, 0, NULL); /* one in the file */
  frames(1);
  assert(secondSub.n == 4 && (M.a == 2 || M.b == 2));
  M.status[2] = -1;
  frames(1);
  assert(secondSub.n == 4 && secondSub.embedded == -1 && T_toasts == 2 && M.a == -1 && M.b == -1);
  M.status[2] = 1;
  second_choose(2, 0, NULL);
  frames(1);
  assert(!secondSub.n && secondSub.embedded == 2 && !secondSub.wait && shows("ext:" SUBS_URL "a", "A"));
  second_choose(-1, 1, entry(2));
  second_choose(-1, 1, entry(3)); /* the later choice */
  sub_answer(4, 200, 4, "C");
  assert(secondSub.embedded == 2);
  second_choose(-1, 0, NULL); /* off cancels it */
  sub_answer(5, 200, 4, "D");
  assert(secondSub.embedded == -1 && !secondSub.n && !secondSub.list);
  second_choose(-1, 1, entry(3)); /* and so does turning subtitles off altogether */
  pick("off");
  sub_answer(6, 200, 4, "D");
  frames(3);
  assert(!secondSub.n && !secondSub.list && nSubReqs == 7 && T_toasts == 2);

  /* a trailer's captions that can't be read: the CC button says so, and one press asks again */
  fresh();
  TrailerSub t = { .url = "http://s.test/t", .lang = "eng" };
  player_trailer_subs(&t, 1);
  s = link_of("http://a.test/trailer");
  player_play(&s, "other", "tt1", "", 0);
  frames(3);
  assert(P.isTrailer && P.live);
  cc_toggle();
  assert(strcmp(P.curSub, "off"));
  T_trCb(NULL, 0, T_trUd);
  assert(!strcmp(P.curSub, "off") && T_toasts == 1);
  puts("subtitles: the working track stays until the next has lines, for both tracks");
}
