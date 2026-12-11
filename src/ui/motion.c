#include "ui/motion.h"
#include "ui/tokens.h"
#include "core/store.h"
#include <stdlib.h>
#include <string.h>

/* read again only when the store changed (asked every frame by whatever moves) */
int ui_reduce_motion(void) {
  static unsigned ser = ~0u; static int on, dev = -1;
  if (dev < 0) { const char *e = getenv("SB_REDUCE_MOTION"); dev = e && *e && strcmp(e, "0") ? 1 : 0; }
  if (dev) return 1;
  if (store_serial() != ser) { ser = store_serial(); on = !strcmp(store_get("reduceMotion", "false"), "true"); }
  return on;
}
float ui_motion_zoom(float zoom) { return ui_reduce_motion() ? 0 : zoom; }
float ui_motion_dur(float dur) { return ui_reduce_motion() ? M_FADE_RM : dur; }
