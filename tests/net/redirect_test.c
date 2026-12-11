/* Account and addon requests through the production libcurl wrappers. */
#include "core/net.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

const char *plat_device_name(void) { return "fixture"; }
const char *update_current(void) { return "0.0.0"; }
void plat_thread_background(int nice) { (void)nice; }
int plat_mem_total_mb(void) { return 1024; }
Uint32 SDL_GetTicks(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (Uint32)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void response(int status, const unsigned char *body, size_t len, void *ud) {
  (void)body; (void)len;
  *(int *)ud = status;
}

static void wait_status(int *status, int expected) {
  for (int i = 0; *status == -2 && i < 500; i++) {
    net_pump();
    usleep(10000);
  }
  assert(*status == expected);
}

static void headers(const char *line, void *ud) { (void)line; (void)ud; }
static int data(const unsigned char *p, size_t len, void *ud) {
  (void)p; (void)len; (void)ud;
  return 1;
}

int main(int argc, char **argv) {
  assert(argc == 2 && net_init(NULL));
  const char *custom = "Authorization: Bearer fixture\nCookie: example=fixture\nX-Addon: fixture";
  char url[256];
  int status = -2;
  snprintf(url, sizeof url, "%s/account", argv[1]);
  net_account(url, custom, "{\"password\":\"fixture\"}", 25000, response, &status);
  wait_status(&status, 307);

  status = -2;
  snprintf(url, sizeof url, "%s/read", argv[1]);
  net_account(url, custom, NULL, 25000, response, &status);
  wait_status(&status, 308);

  status = -2;
  snprintf(url, sizeof url, "%s/addon", argv[1]);
  net_get_hdr(url, custom, response, &status);
  wait_status(&status, 200);
  assert(net_pipe_sync(url, custom, "0-1", 0, headers, data, NULL, 2) == 200);
}
