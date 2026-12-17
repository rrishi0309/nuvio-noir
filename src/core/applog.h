/* The app's own log: every line written to stderr (the existing fprintf calls, untouched) still goes where it
   went (the terminal on the Mac, /tmp/<appid>.log on the TV) and is also kept, scrubbed, in a small rotating
   file in the data folder plus the last lines in memory. Settings > About > Share logs saves a local snapshot for the phone page. */
#ifndef SB_APPLOG_H
#define SB_APPLOG_H
#include <stddef.h>
#include <stdint.h>

/* the platform calls this once, as early as it knows the data folder */
void applog_start(const char *dataDir);
/* a datagram socket (-1 where there is none) whose messages join the log like stderr lines, but a full one drops them
   (send with MSG_DONTWAIT) instead of making the writer wait on the stderr lock */
int applog_side_fd(void);
/* the bundle as shared, before the sharing scrub: device details, recent playback events and the last 400 app lines (malloc'd) */
char *applog_bundle(void);
/* Keep the last TV sample outside the rotating log and shared log bundle. */
void applog_tvprobe(const char *report);
/* Prepare a scrubbed snapshot on a worker. A share still running can answer the next request. */
void applog_share_start(void);
/* 0 = working or never started, 1 = ready, -1 = failed. */
int applog_share_state(void);
/* Read the local share (malloc'd), or NULL. Safe off the main thread. */
char *applog_share_read(void);
typedef struct {
  uint64_t seq;
  char *text;
} AppLogLine;
/* Retained lines after since, oldest first. The caller frees each text. */
size_t applog_page(uint64_t since, AppLogLine *out, size_t cap, uint64_t *next);
char *applog_dolby_summaries(void); /* malloc'd, oldest first */
#endif
