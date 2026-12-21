/* The hold menu, as it is built for a card. */
#define SB_CWMENU_TEST 1
/* the press ends here, at the player's door */
#define player_choose_best test_choose_best
#define player_shuffle_episodes test_shuffle
#define player_prepare test_prepare
#define sb_resume_stream test_resume_stream
#include "screens/cwmenu.c"
#include "resume.h"
void menu_open(const Item *it) {
  memset(&M, 0, sizeof M);
  cwmenu_show(it);
}
const char *menu_label(void) {
  return M.labels[0];
}
int menu_has(const char *label) {
  for (int i = 0; i < M.n; i++)
    if (!strcmp(M.labels[i], label))
      return 1;
  return 0;
}
const char *menu_subtitle(void) {
  return M.sub;
}
void menu_press(void) {
  Item it = M.it;
  cwmenu_play(&it);
}
