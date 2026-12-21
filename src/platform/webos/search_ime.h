#pragma once
#include "core/recent.h"
/* Search only. The system keyboard owns the microphone and sends committed text. */
enum { IME_WAIT, IME_CHANGED, IME_SUBMIT, IME_DISMISSED, IME_UNAVAILABLE };
int webos_ime_open(const char *query, double now);
int webos_ime_active(void);
void webos_ime_remote(int ok, double now);
int webos_ime_poll(char out[QUERY_CAP], double now);
void webos_ime_close(void);
