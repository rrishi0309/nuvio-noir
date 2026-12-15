/* Only the panel is mocked. The same buffer and poll functions run in Search on the TV. */
#define SB_IME_TEST 1
#include <assert.h>
static int supported;
static int show_panel(void) { return supported; }
static void close_panel(void) {}
#include "../../src/platform/webos/search_ime.c"

int main(void) {
  char query[41] = "";
  assert(!webos_ime_open("original", 0) && !webos_ime_active());
  supported = 1;
  assert(webos_ime_open("original", 1));
  assert(webos_ime_poll(query, 2) == IME_WAIT);
  assert(webos_ime_poll(query, 3) == IME_UNAVAILABLE && !strcmp(query, "original"));
  assert(!webos_ime_active());
  assert(webos_ime_open("a", 5));
  input.visible = 1;
  insert_text("旅é");
  assert(webos_ime_poll(query, 12) == IME_CHANGED && !strcmp(query, "a旅é"));
  ime_key(0xff08);
  assert(webos_ime_poll(query, 13) == IME_CHANGED && !strcmp(query, "a旅"));
  erase_text(-3, 3);
  insert_text(" movie");
  ime_key(0xff0d);
  assert(webos_ime_poll(query, 14) == IME_SUBMIT && !strcmp(query, "a movie"));
  assert(webos_ime_poll(query, 14) == IME_WAIT && !webos_ime_active());
  assert(webos_ime_open("12345678901234567890123456789012345678", 15));
  insert_text("🙂");
  assert(strlen(input.text) == 38);
  insert_text("éx");
  erase_text(INT32_MIN, UINT32_MAX);
  assert(strlen(input.text) == 40 && !strcmp(input.text + 38, "é"));
  ime_key(0xff1b);
  assert(webos_ime_poll(query, 16) == IME_DISMISSED && !webos_ime_active());
  puts("webOS Search input, UTF-8 edits, submit, dismiss and fallback passed");
}
