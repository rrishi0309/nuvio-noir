/* The Nuvio merge: what came down for a profile (library, watch progress, watched) against this device's copy of its
   library. Pure work on trees it is given: no store, no network, no drawing, so it runs on a thread of its own and is
   tested alone (tests/nuvio). Writes carry only local edits and remain pending until acknowledged. */
#ifndef SB_NUVIO_MERGE_H
#define SB_NUVIO_MERGE_H
#include "cJSON.h"

#define NM_LIBRARY_EDIT "nvLibraryEdit"
#define NM_STATUS "nvStatus"
#define NM_STATUS_AT "nvStatusAt"
typedef enum {
  NM_UNSET, NM_WATCHING, NM_PLAN, NM_HOLD, NM_COMPLETED, NM_DROPPED, NM_STATUS_COUNT
} NmStatus;
NmStatus nm_status(const cJSON *item);
int nm_status_allowed(const char *type, NmStatus status);
int nm_status_choose(cJSON *item, NmStatus status, double at);
int nm_status_activity(cJSON *item, double at, int finished);

#define NM_PROGRESS_EDIT "nvProgressEdit"
#define NM_PROGRESS_PULL_LIMIT 200
#define NM_PROGRESS_WRITE_LIMIT 50
#define NM_WATCHED_EDITS "nvWatchedEdits"
#define NM_WATCHED_TITLE "title"
/* When the account's latest watched mark for the title was made (ms). For ordering on this TV only: "lastWatched" is
   the progress merge's clock and stays its own. */
#define NM_SEEN_AT "nvSeenAt"

typedef struct NmEdit {
  struct NmEdit *next;
  char *id, *key, *seenKey, *serverKey;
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
  const cJSON *prevIds, *prevW, *prevP; /* server identities observed on this profile */
  double now; /* epoch ms at the start of the pull */
  int profile; /* p_profile_id */
  const char *client; /* p_origin_client_id */
  int libCapped, watCapped; /* absence from these pulls is inconclusive */
  int progCapped, progDeltaIncomplete;
  const cJSON *progDeleted; /* exact keys explicitly deleted in a complete delta */
} NmIn;

typedef struct {
  cJSON **changed;
  int nChanged; /* items of in->lib that differ from what the device had */
  NmWrite *writes;
  cJSON *libIds, *wKeys, *pKeys; /* observed server identities, owned here */
  int retired; /* a complete pull consumed previously observed absences */
} NmOut;

typedef enum { NM_LIBRARY, NM_PROGRESS, NM_WATCHED, NM_COLLECTIONS } NmCollection;
/* Overlay the latest delta event for each row on a snapshot and add observed keys to the profile's history. */
cJSON *nm_reconcile_delta(NmCollection collection, const cJSON *snapshot, const cJSON *events, cJSON *history,
                          cJSON *acknowledgedDeletes, cJSON *deleted);

/* Update the identity of a local playback position. Returns whether the identity changed. */
int nm_progress_playback(cJSON *state, const char *id, const char *video, int season, int episode);

void nm_merge(const NmIn *in, NmOut *out);
void nm_out_free(NmOut *out);
double nm_now_ms(void);

/* times as Nuvio's rows carry them: epoch ms, epoch seconds or ISO text */
double nm_row_ms(const cJSON *v);
void nm_ms_iso(double ms, char *out, size_t cap);
#endif
