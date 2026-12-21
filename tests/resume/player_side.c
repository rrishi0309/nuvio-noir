/* The player's rule, from the player itself. */
#include "screens/player.c"
#include "resume.h"
double player_starts_at(const char *type, const char *id, const char *vid) {
  int fromLib;
  memset(&P, 0, sizeof P);
  snprintf(P.type, sizeof P.type, "%s", type);
  snprintf(P.id, sizeof P.id, "%s", id);
  snprintf(P.vid, sizeof P.vid, "%s", vid);
  return resume_sec(&fromLib);
}
