#include "core/dialogue.h"
#include "core/net.h"
#include "core/subsync.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static char reference[16384];
int net_stream_sync(const char *url, int timeoutMs, NetSink sink, void *ud) {
  (void)timeoutMs;
  assert(!strcmp(url, "https://fixture.invalid/cut.srt"));
  return sink((const unsigned char *)reference, strlen(reference), ud) ? 200 : 0;
}

static SyncResult wait_for_job(SubSync *job) {
  assert(job);
  SyncResult result;
  for (int i = 0; i < 10000; i++) {
    if (subsync_poll(job, &result)) {
      subsync_drop(job);
      return result;
    }
    usleep(1000);
  }
  assert(!"timeout");
  return (SyncResult){ 0 };
}

static void search(void) {
  Dialogue d;
  assert(!dialogue_begin(&d, "  -- "));
  assert(dialogue_begin(&d, "  HELLO  world "));
  dialogue_add(&d, 10, .25, "hello,\nworld!");
  dialogue_add(&d, 2, -4, "Hello WORLD");
  dialogue_add(&d, 14, 0, "no match");
  dialogue_add(&d, 1e15, 0, "Hello world"); /* outside the time formatter's range */
  dialogue_sort(&d);
  assert(d.count == 2 && !d.partial && d.hits[0].time == 0 && d.hits[1].time == 10.25);
  assert(!strcmp(d.hits[1].line, "hello, world!"));
  assert(dialogue_begin(&d, "привет"));
  dialogue_add(&d, 10, 0, "ПРИВЕТ");
  assert(d.count == 1);
  char field[7] = "";
  dialogue_append(field, sizeof field, "字幕字");
  assert(!strcmp(field, "字幕"));
  dialogue_append(field, sizeof field, "\b");
  assert(!strcmp(field, "字"));
  dialogue_begin(&d, field);
  for (int i = 0; i <= DIALOGUE_RESULTS; i++)
    dialogue_add(&d, i, 0, "字幕");
  assert(d.count == DIALOGUE_RESULTS && d.partial);
}

enum { N = 72 };
static void cuts(void) {
  char words[N][64];
  Cue x[N];
  SyncLine lines[N];
  double base[2 * N], at = 1;
  unsigned seed = 8642;
  for (int i = 0; i < N; i++) {
    snprintf(words[i], sizeof words[i], "A line from scene number %03d", i);
    seed = seed * 1664525u + 1013904223u;
    at += 1.5 + (seed % 937) / 300.;
    base[2 * i] = at;
    base[2 * i + 1] = at + 1;
    x[i] = (Cue){ at, at + 1, words[i] };
    double t = at + (i < 24 ? 0 : 11);
    lines[N - 1 - i] = (SyncLine){ t, t + 1, words[i] };
  }
  SyncResult r = wait_for_job(subsync_start(x, N, lines, N, 100));
  assert(r.st == SYNC_OK && r.ncuts == 1 && r.f == 1 && r.d == 0);
  assert(fabs(r.cut[0].start - x[24].s) < .001 && fabs(subsync_shift(&r, 160) - 11) < .001);
  assert(wait_for_job(subsync_follow(x, N, lines, N, 100)).ncuts == 1);
  for (int i = 0; i < N; i++)
    lines[i].t = "different language";
  r = wait_for_job(subsync_start(x, N, lines, N, 100));
  assert(r.st == SYNC_OK && r.ncuts == 1 && fabs(r.cut[0].d - 11) < .001);

  /* A later window confirms another edit. Do not move the earlier run. */
  SyncResult next = { .st = SYNC_OK, .f = 1, .d = 11, .ncuts = 1, .cut = { { x[48].s, 4 } } };
  assert(subsync_extend(&r, &next) == 1 && !subsync_extend(&r, &next));
  assert(r.ncuts == 2);
  subsync_apply(&r, x, base, N);
  subsync_apply(&r, x, base, N);
  assert(x[0].s == base[0] && fabs(x[30].s - base[60] - 11) < .001 && fabs(x[50].s - base[100] - 4) < .001);
  for (int i = 1; i < N; i++)
    assert(x[i].s >= x[i - 1].s && x[i].e >= x[i].s);
  assert(x[47].e <= x[48].s);
  for (int i = 0; i < N; i++) {
    x[i].s = base[2 * i];
    x[i].e = base[2 * i + 1];
    double t = x[i].s * (25. / 24) + (i < 36 ? 2 : 9);
    lines[i] = (SyncLine){ t, t + 1, words[i] };
  }
  r = wait_for_job(subsync_start(x, N, lines, N, 100));
  assert(r.ncuts == 1 && fabs(r.f - 25. / 24) < .0001);
  for (int i = 0; i < N; i++)
    lines[i] = (SyncLine){ x[i].s + 2, x[i].e + 2, words[i] };
  r = wait_for_job(subsync_start(x, N, lines, N, 100));
  assert(!r.ncuts && r.st == SYNC_OK && fabs(r.d - 2) < .001);
  /* Isolated timing errors do not warrant a change to the rest of the file. */
  lines[24].s += 3;
  lines[24].e += 3;
  assert(wait_for_job(subsync_follow(x, N, lines, N, 100)).st == SYNC_UNSURE);
  SyncResult full = { .st = SYNC_OK, .f = 1, .ncuts = SYNC_MAX_CUTS };
  assert(!subsync_extend(&full, &next));
  /* Two edits in one window, including source-only lines removed in this cut. */
  int nr = 0;
  for (int i = 0; i < N; i++) {
    if (i >= 44 && i < 48)
      continue;
    double t = x[i].s + (i < 24 ? 1 : i < 48 ? 13 : 6);
    lines[nr++] = (SyncLine){ t, t + 1, words[i] };
  }
  r = wait_for_job(subsync_follow(x, N, lines, nr, 100));
  assert(r.ncuts == 2 && r.d == 1 && r.cut[0].d == 13 && r.cut[1].d == 6);
  /* A translation has no shared words, and one scene is absent. Check that
     both timing changes survive without shifting the surrounding scenes. */
  for (int i = 0; i < nr; i++)
    lines[i].t = "Otra escena";
  r = wait_for_job(subsync_follow(x, N, lines, nr, 100));
  assert(r.st == SYNC_OK && r.ncuts == 2);
  assert(fabs(subsync_shift(&r, x[10].s) - 1) < .001);
  assert(fabs(subsync_shift(&r, x[32].s) - 13) < .001);
  assert(fabs(subsync_shift(&r, x[58].s) - 6) < .001);
  assert(wait_for_job(subsync_start(x, 3, lines, 3, 100)).st == SYNC_NOSUB);
  subsync_drop(subsync_start(x, N, lines, N, 100));

  /* The second half of a downloaded reference fits a different cut. */
  for (int i = 0; i < N; i++) {
    int t = 3 * i + (i < 36 ? 2 : 13);
    x[i] = (Cue){ i * 3, i * 3 + 1, words[i] };
    size_t n = strlen(reference);
    snprintf(reference + n, sizeof reference - n,
             "%d\n00:%02d:%02d,000 --> 00:%02d:%02d,000\n%s\n\n", i + 1, t / 60, t % 60, (t + 1) / 60,
             (t + 1) % 60, words[i]);
  }
  SubQuery query = { .skipOpenSubtitles = 1 };
  SyncRef ref = { .url = "https://fixture.invalid/cut.srt", .own = 1 };
  r = wait_for_job(subsync_start_ref(x, N, 10, &query, "other", "eng", &ref, 1));
  assert(r.st == SYNC_OK && r.ncuts == 1 && r.d == 2 && r.cut[0].d == 13);
}
int main(void) {
  search();
  cuts();
  puts("Dialogue search and subtitle alignment passed");
}
