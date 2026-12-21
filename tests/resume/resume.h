#pragma once
#include "cJSON.h"
#include "core/app.h"
/* the player's own answer: the second it starts this video at */
double player_starts_at(const char *type, const char *id, const char *vid);
/* the title page: opened with its details, an episode in view, what its Play button says and does */
void page_open(const Item *it, const char *meta);
int page_select(const char *vid);
const char *page_video(void);
const char *page_label(void);
int page_restart(void);
void page_press(void);
void page_back_from_player(void);
void page_close(void);
int page_seasons(void), page_season(void);
const char *page_player_label(const char *vid); /* the line under the title while the player opens */
float page_rise(float y, float formats, float facts, float buttons, float *formatsA, float *factsA);
/* the hold menu on a card: its first row */
void menu_open(const Item *it);
const char *menu_label(void);
int menu_has(const char *label);
const char *menu_subtitle(void);
void menu_press(void);
/* My List: one of its filters, the titles in it by id, the title in focus */
void list_open(int tab);
void list_tick(void);
const char *list_ids(void);
int list_count(int tab), list_size(void), list_order(void), list_leaving(void);
void list_select(const char *id);
const Item *list_focused(void);
/* what a press led to */
typedef struct {
  char how[16], vid[80];
} Pressed;
extern Pressed pressed;
