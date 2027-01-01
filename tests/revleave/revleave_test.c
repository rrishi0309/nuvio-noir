/* The reviews risen into a title page are an overlay over every screen: leaving the page (OK on Similar or on a face)
   must take them along, or they stay drawn over the next screen and keep its keys. */
#include "../../src/screens/detail.c"
#include <assert.h>

static int risen;
void revpanel_page_drop(void) {
  risen = 0;
}
void streams_close(int now) {
  (void)now;
}
void faces_cancel(void) {}

int main(void) {
  risen = 1;
  leave();
  if (risen) {
    puts("revleave: FAIL, the reviews stay over the next screen");
    return 1;
  }
  puts("revleave: ok");
  return 0;
}
