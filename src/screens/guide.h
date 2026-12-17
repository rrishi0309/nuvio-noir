#ifndef SB_GUIDE_H
#define SB_GUIDE_H
#include "cJSON.h"

void guide_settings(void);
int guide_enabled(void);
int guide_key_input(void); /* don't log keys while entering a credential */
void guide_show(const cJSON *videos, const int *watched, const cJSON *selected);
#endif
