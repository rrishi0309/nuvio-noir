/* tests/etckind: a picture with rounded corners keeps them in its blocks wherever the GPU can hold them */
#include "ui/etckind.h"
#include <stdio.h>
static int fails;
#define CHECK(c) ((c) ? (void)0 : (void)(fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c), fails++))
int main(void) {
  CHECK(etc_kind(0, 0, 3) == 1);  /* a plain backdrop: the small kind */
  CHECK(etc_kind(1, 0, 3) == 2);  /* a logo */
  CHECK(etc_kind(0, 12, 3) == 2); /* a card: its corners are baked, so it draws in one piece like an RGBA one */
  CHECK(etc_kind(0, 12, 2) == 1); /* ETC1 only: no alpha there, the shader rounds it */
  CHECK(etc_kind(1, 12, 2) == 2); /* (the caller leaves a logo alone on ETC1) */
  puts(fails ? "etckind: failed" : "etckind: ok");
  return fails != 0;
}
