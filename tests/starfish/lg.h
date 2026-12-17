#include <stdatomic.h>
typedef struct {
  atomic_int loads, plays, pauses, seeks, eos, destroys, feeds, freed, audio, reject, stall, backpressure;
  atomic_int deferRelease, unloads;
} Counts;
