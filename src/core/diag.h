#ifndef SB_DIAG_H
#define SB_DIAG_H
#include "core/json.h"
#include <stdint.h>

#define DIAG_TOKEN_LEN 32

/* The main thread owns the session file and publishes snapshots. */
void diag_restore(void);
int diag_set(int hours); /* 0, 2 or 8; 0 returned on failure */
void diag_maintain(void); /* retry the listener after a relaunch, or clear an expired session */
int diag_left(void); /* seconds remaining; safe from the HTTP listener thread */
int diag_token(char out[DIAG_TOKEN_LEN + 1]);
const char *diag_build_commit(void);
typedef enum { DIAG_ERROR_NONE, DIAG_ERROR_PLAYBACK, DIAG_ERROR_NATIVE, DIAG_ERROR_CONVERSION,
               DIAG_ERROR_TIMEOUT, DIAG_ERROR_PACKAGING } DiagError;
void diag_error(cJSON *obj, DiagError error, int serviceCode);
const char *diag_choice(const char *value, const char *const choices[]);
void diag_string(cJSON *obj, const char *key, const char *value);
void diag_publish(const cJSON *status);
int diag_lan_peer(uint32_t peer);

/* peer is an IPv4 address in host byte order. Caller frees the response body. */
int diag_route(uint32_t peer, const char *method, const char *path, const char *query,
               const char **type, char **body);
#endif
