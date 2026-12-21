/* Only the panel is mocked. The same buffer and poll functions run in Search on the TV. */
#define SB_IME_TEST 1
#include <assert.h>
static int supported, requests, reshows;
static void reshow_panel(void) {
  ++reshows;
}
static int show_panel(void) {
  ++requests;
  return supported;
}
static void close_panel(void) {}
#include "../../src/platform/webos/search_ime.c"

int main(void) {
  char query[QUERY_CAP] = "";
  assert(!webos_ime_open("original", 0) && !webos_ime_active());
  supported = 1;
  assert(webos_ime_open("original", 1));
  assert(webos_ime_poll(query, 2) == IME_WAIT);
  assert(webos_ime_poll(query, 3.6) == IME_UNAVAILABLE && !strcmp(query, "original"));
  assert(!webos_ime_active());
  assert(webos_ime_open("a", 5));
  panel_state(1, 5);
  insert_text("旅é");
  assert(webos_ime_poll(query, 12) == IME_CHANGED && !strcmp(query, "a旅é"));
  ime_key(0xff08, 13);
  assert(webos_ime_poll(query, 13) == IME_CHANGED && !strcmp(query, "a旅"));
  erase_text(-3, 3);
  insert_text(" movie");
  ime_key(0xff0d, 14);
  assert(webos_ime_poll(query, 14) == IME_SUBMIT && !strcmp(query, "a movie"));
  assert(webos_ime_poll(query, 14) == IME_WAIT && !webos_ime_active());
  assert(webos_ime_open("1234567890123456789012345678901234567890123456789012345678901", 15));
  insert_text("🙂");
  assert(strlen(input.text) == QUERY_CAP - 3);
  insert_text("éx");
  erase_text(INT32_MIN, UINT32_MAX);
  assert(strlen(input.text) == QUERY_CAP - 1 && !strcmp(input.text + QUERY_CAP - 3, "é"));
  ime_key(0xff1b, 16);
  assert(webos_ime_poll(query, 16) == IME_DISMISSED && !webos_ime_active());
  /* A spoken title in a script of two bytes a letter: 40 bytes used to cut this one short. */
  assert(webos_ime_open("", 17));
  panel_state(1, 17);
  insert_text("властелин колец две крепости");
  ime_key(0xff0d, 17.1);
  assert(webos_ime_poll(query, 17.1) == IME_SUBMIT && !strcmp(query, "властелин колец две крепости"));
  /* A click can arrive before SDL has given the application keyboard focus. */
  supported = -1;
  assert(webos_ime_open("pending", 20) && webos_ime_active());
  webos_ime_remote(1, 20.2);
  assert(webos_ime_poll(query, 20.4) == IME_WAIT);
  supported = 1;
  assert(webos_ime_poll(query, 21) == IME_WAIT);
  assert(webos_ime_poll(query, 22.9) == IME_WAIT);
  panel_state(0, 22.91); /* initial hidden notification */
  panel_state(1, 22.92);
  assert(webos_ime_open("newer", 23)); /* opening twice must not replace the first buffer */
  panel_state(0, 22.95);
  assert(webos_ime_poll(query, 23) == IME_WAIT);
  assert(webos_ime_poll(query, 26) == IME_WAIT);
  insert_text(" voice");
  panel_state(1, 27);
  assert(webos_ime_poll(query, 27) == IME_CHANGED && !strcmp(query, "pending voice"));
  assert(webos_ime_poll(query, 40) == IME_WAIT);
  panel_state(0, 41);
  assert(webos_ime_poll(query, 41) == IME_WAIT);
  panel_state(0, 42);
  assert(webos_ime_poll(query, 50) == IME_DISMISSED);
  supported = -1;
  assert(webos_ime_open("", 51));
  assert(webos_ime_poll(query, 54) == IME_UNAVAILABLE && !webos_ime_active());
  assert(webos_ime_open("", 55));
  webos_ime_remote(0, 55.01);
  assert(webos_ime_poll(query, 55.02) == IME_DISMISSED);
  supported = 1;
  assert(webos_ime_open("", 56));
  panel_state(1, 56);
  webos_ime_remote(1, 56.1);
  assert(webos_ime_poll(query, 56.11) == IME_WAIT);
  insert_text("done");
  ime_key(0xff0d, 56.12);
  webos_ime_remote(0, 57);
  assert(webos_ime_poll(query, 57) == IME_SUBMIT && !strcmp(query, "done"));
  /* A remote press can reach the text model as Return immediately after opening. */
  assert(webos_ime_open("existing", 60));
  panel_state(1, 60);
  ime_key(0xff0d, 60.05);
  assert(webos_ime_poll(query, 60.05) == IME_WAIT && webos_ime_active());
  webos_ime_close();
  /* Slow initial display. Both remote and text-model echoes arrive well
     after the request, but just after the actual panel becomes visible. */
  assert(webos_ime_open("existing", 61));
  panel_state(1, 62.1);
  webos_ime_remote(1, 62.14);
  ime_key(0xff8d, 62.15);
  assert(webos_ime_poll(query, 62.16) == IME_WAIT);
  panel_state(0, 62.17);
  int before = requests, shows = reshows;
  assert(webos_ime_poll(query, 62.25) == IME_WAIT && reshows == shows);
  assert(webos_ime_poll(query, 62.41) == IME_WAIT && reshows == shows + 1);
  assert(requests == before && !strcmp(input.text, "existing"));
  panel_state(1, 62.45);
  webos_ime_remote(1, 62.46);
  assert(webos_ime_poll(query, 62.47) == IME_WAIT);
  ime_key(0xff0d, 62.8);
  assert(webos_ime_poll(query, 62.81) == IME_SUBMIT && !strcmp(query, "existing"));

  /* A deactivated model needs a fresh request. Retry once, even if the
     window has not regained focus yet. A second loss ends the session. */
  assert(webos_ime_open("retained", 70));
  panel_state(1, 70.1);
  panel_state(0, 70.2);
  panel_leave(70.21);
  supported = -1;
  assert(webos_ime_poll(query, 70.43) == IME_WAIT && input.pending);
  supported = 1;
  assert(webos_ime_poll(query, 70.51) == IME_WAIT && !input.pending);
  assert(!strcmp(input.text, "retained") && !input.changed && !input.edited);
  panel_state(1, 70.6);
  panel_leave(70.61);
  assert(webos_ime_poll(query, 70.62) == IME_DISMISSED && !webos_ime_active());
  assert(!strcmp(query, "retained"));

  /* Never fight a deliberate dismissal, a naturally restored panel, or
     someone who has already started typing or dictating. */
  assert(webos_ime_open("", 80));
  panel_state(1, 80.1);
  panel_state(0, 80.15);
  ime_key(0xff1b, 80.18);
  assert(webos_ime_poll(query, 80.4) == IME_DISMISSED);
  assert(webos_ime_open("", 81));
  panel_state(1, 81.05);
  panel_state(0, 81.1);
  panel_state(1, 81.2);
  assert(webos_ime_poll(query, 81.4) == IME_WAIT);
  panel_state(0, 81.43);
  insert_text("voice");
  assert(webos_ime_poll(query, 81.7) == IME_CHANGED && !strcmp(query, "voice"));
  panel_leave(81.71);
  assert(webos_ime_poll(query, 81.72) == IME_DISMISSED);
  assert(reshows == shows + 1);
  assert(webos_ime_open("", 82));
  panel_state(1, 82.05);
  panel_leave(83);
  assert(webos_ime_poll(query, 83.01) == IME_DISMISSED);
  assert(webos_ime_open("text", 90));
  panel_state(1, 90.05);
  panel_state(0, 91);
  webos_ime_remote(1, 91.1);
  assert(reshows == shows + 1);
  webos_ime_remote(1, 91.5);
  assert(reshows == shows + 2 && webos_ime_poll(query, 91.6) == IME_WAIT);
  panel_state(1, 91.65);
  webos_ime_remote(0, 91.7);
  assert(webos_ime_poll(query, 91.71) == IME_DISMISSED && !strcmp(query, "text"));
  puts("webOS Search input, UTF-8 edits, submit, dismiss and fallback passed");
}
