#ifndef SB_CWMENU_H
#define SB_CWMENU_H
#include "core/stremio.h"
void cwmenu_show(const Item *it); /* hold OK on any card: its menu */
/* the menu's Play for a title that is not a channel: its words, and what choosing it does (the reviews offer it too) */
void cwmenu_play_label(const Item *it, char *out, size_t cap);
void cwmenu_play(const Item *it);
void cwmenu_fx_lib(int added,
                   const Item *it); /* the Library chip for an action taken elsewhere (the title page's button) */
#endif
