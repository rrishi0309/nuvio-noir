#include "platform/webos/release.h"
#include <assert.h>

static void put(const char *path, const char *s) {
  if (!s) {
    remove(path);
    return;
  }
  FILE *f = fopen(path, "w");
  assert(f && fputs(s, f) >= 0 && !fclose(f));
}

static void check(const char *nyx, const char *starfish, const char *expected) {
  put("nyx", nyx);
  put("starfish", starfish);
  char release[32];
  webos_read_release(release, "nyx", "starfish");
  assert(!strcmp(release, expected));
}

int main(void) {
  const char *old = "Rockhopper release 4.10.2-31 (build 99)\n";
  check("{\"webos_release\":\"5.6.9\",\"other\":1}", old, "5.6.9");
  check("{\"webos_release\":\"11.2.0-5\"}", NULL, "11.2.0");
  check(NULL, old, "4.10.2");
  check("{\"other\":{\"webos_release\":\"11.0\"}}", old, "4.10.2");
  check("{\"webos_release\":null,\"5.0\":true}", "release 3.9.3\n", "3.9.3");
  check("{\"webos_release\":\"6.0\",\"webos_release\":\"3.0\"}", NULL, "");
  check("{\"webos_release\":\"6.0\"}junk", NULL, "");
  check("{\"webos_release\":\"6.0\\u0000junk\"}", NULL, "");
  check("{\"webos_release\":\"6.0", "prerelease 6.0", "");
  check("{\"webos_release\":\"11.x\"}", "release 6.0test", "");
  check(NULL, "build 55.33.22", "");
  check(NULL, "release 5..4", "");
  check(NULL, "release 999.1", "");
  check(NULL, NULL, "");
  puts("webOS release detection passed");
}
