/* The Nuvio merge: what came down for a profile (library, watch progress, watched) against this device's copy of its
   library. Pure work on trees it is given: no store, no network, no drawing, so it runs on a thread of its own and is
   tested alone (tests/nuvio). Writes carry only local edits and remain pending until acknowledged. */
#ifndef SB_NUVIO_MERGE_H
#define SB_NUVIO_MERGE_H
#include "cJSON.h"

#define NM_LIBRARY_EDIT "nvLibraryEdit"

typedef struct NmEdit {
  struct NmEdit *next;
  char *id, *key;
  double stamp;
} NmEdit;

typedef struct NmWrite {
  struct NmWrite *next;
  const char *rpc, *field;
  char *body;
  NmEdit *edits;
} NmWrite;

typedef struct {
  cJSON *lib; /* this device's library, a copy: object keyed by id, changed in place */
  const cJSON *rLib, *rProg, *rWat; /* the rows that came down (arrays) */
  const cJSON *prevIds, *prevW; /* what came down last time (arrays of strings, or NULL) */
  double last, now; /* epoch ms: the last finished sync (0 when never), this one */
  int profile; /* p_profile_id */
  const char *client; /* p_origin_client_id */
  int libCapped, watCapped; /* the list was longer than we fetch: nothing is pushed or inferred from it */
} NmIn;

typedef struct {
  cJSON **changed;
  int nChanged; /* items of in->lib that differ from what the device had */
  NmWrite *writes;
  char *pushProg, *delProg, *pushW, *delW; /* JSON bodies ready to send, NULL when nothing to do */
  int nProg, nW; /* the rows in those pushes (the log) */
  cJSON *libIds, *wKeys; /* to keep for next time (prevIds, prevW); owned here */
} NmOut;

void nm_merge(const NmIn *in, NmOut *out);
void nm_out_free(NmOut *out);
double nm_now_ms(void);

/* times as Nuvio's rows carry them: epoch ms, epoch seconds or ISO text */
double nm_row_ms(const cJSON *v);
void nm_ms_iso(double ms, char *out, size_t cap);
#endif
