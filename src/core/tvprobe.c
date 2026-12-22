#include "core/tvprobe.h"
#include "core/applog.h"
#include "core/json.h"
#include "platform/plat.h"
#include "ui/gl.h"
#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifndef _WIN32
#include <sys/utsname.h>
#endif
#include <time.h>
#if SB_WEBOS
#include <dlfcn.h>
#include <EGL/egl.h>
#include <gnu/libc-version.h>
#include <unistd.h>
#endif

/* Firmware replies and driver strings vary in size. Reserve room for an explicit truncation marker. */
#define REPORT_MAX (128 * 1024)
typedef struct {
  char *s;
  size_t n, cap;
  int cut;
} Report;
static SDL_Window *window;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int running;
static unsigned serial;
static char *latest;
static TvProbeIdentity identity;

static void add(Report *r, const char *fmt, ...) {
  if (r->cut)
    return;
  va_list a, b;
  va_start(a, fmt);
  va_copy(b, a);
  int len = vsnprintf(NULL, 0, fmt, a);
  va_end(a);
  if (len < 0 || (size_t)len >= REPORT_MAX - 64 - r->n)
    r->cut = 1;
  else if (r->n + (size_t)len + 64 > r->cap) {
    size_t cap = 2 * (r->n + (size_t)len + 64);
    if (cap < 1024)
      cap = 1024;
    char *p = realloc(r->s, cap > REPORT_MAX ? REPORT_MAX : cap);
    if (!p)
      r->cut = 1;
    else {
      r->s = p;
      r->cap = cap > REPORT_MAX ? REPORT_MAX : cap;
    }
  }
  if (!r->cut) {
    vsnprintf(r->s + r->n, r->cap - r->n, fmt, b);
    r->n += (size_t)len;
  }
  va_end(b);
}
static const char *value(const char *s) {
  return s && *s ? s : "(unavailable)";
}

#if SB_WEBOS
static void egl_report(Report *r) {
  void *lib = dlopen("libEGL.so.1", RTLD_LAZY | RTLD_LOCAL);
  if (!lib)
    lib = dlopen("libEGL.so", RTLD_LAZY | RTLD_LOCAL);
  if (!lib) {
    add(r, "EGL: library unavailable\n");
    return;
  }
  PFNEGLGETCURRENTDISPLAYPROC current = NULL;
  PFNEGLQUERYSTRINGPROC query = NULL;
  *(void **)&current = dlsym(lib, "eglGetCurrentDisplay");
  *(void **)&query = dlsym(lib, "eglQueryString");
  EGLDisplay display = current ? current() : EGL_NO_DISPLAY;
  if (display == EGL_NO_DISPLAY || !query)
    add(r, "EGL: current display unavailable\n");
  else {
    add(r, "EGL_VERSION: %s\nEGL_VENDOR: %s\nEGL_CLIENT_APIS: %s\nEGL_EXTENSIONS: %s\n",
        value(query(display, EGL_VERSION)), value(query(display, EGL_VENDOR)), value(query(display, EGL_CLIENT_APIS)),
        value(query(display, EGL_EXTENSIONS)));
  }
  dlclose(lib);
}
#endif

static void display_mode(Report *r, const char *label, const SDL_DisplayMode *m) {
  add(r, "%s: %dx%d @ %d Hz (%s)\n", label, m->w, m->h, m->refresh_rate, SDL_GetPixelFormatName(m->format));
}

/* SDL video and the active GL context belong to the video thread. No switch of surface, context or display mode. */
static void graphics(Report *r) {
  SDL_version ver;
  SDL_GetVersion(&ver);
  add(r, "\n[Graphics and display]\nSDL runtime: %u.%u.%u (%s)\n", (unsigned)ver.major, (unsigned)ver.minor,
      (unsigned)ver.patch, value(SDL_GetCurrentVideoDriver()));
  int w = 0, h = 0, dw = 0, dh = 0;
  SDL_GetWindowSize(window, &w, &h);
  SDL_GL_GetDrawableSize(window, &dw, &dh);
  add(r, "SDL window: %dx%d\nSDL drawable: %dx%d\nSDL swap interval: %d\n", w, h, dw, dh, SDL_GL_GetSwapInterval());
#if SB_WEBOS
  int panel = plat_panel_lines();
  if (panel > 0)
    add(r, "Panel height reported by platform: %d\n", panel);
  egl_report(r);
#endif
  if (SDL_GL_GetCurrentContext()) {
    const char *ver = (const char *)glGetString(GL_VERSION);
    GLint max = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max);
    add(r, "GL_VERSION: %s\nGL_RENDERER: %s\nGL_VENDOR: %s\nGL_SHADING_LANGUAGE_VERSION: %s\nGL_MAX_TEXTURE_SIZE: %d\n",
        value(ver), value((const char *)glGetString(GL_RENDERER)), value((const char *)glGetString(GL_VENDOR)),
        value((const char *)glGetString(GL_SHADING_LANGUAGE_VERSION)), (int)max);
#if SB_WEBOS
    int major = 0;
    if (ver && sscanf(ver, "OpenGL ES %d", &major) == 1 && major >= 3)
      add(r, "GLES3: reported by the active context\n");
    else
      add(r, "GLES3: untested (kept the active playback/UI surface)\n");
#endif
  } else
    add(r, "OpenGL context: unavailable\n");
  int display = SDL_GetWindowDisplayIndex(window);
  if (display < 0)
    add(r, "SDL window display: unavailable (%s)\n", SDL_GetError());
  else {
    add(r, "SDL window display %d: %s\n", display, value(SDL_GetDisplayName(display)));
    SDL_DisplayMode m;
    if (!SDL_GetCurrentDisplayMode(display, &m))
      display_mode(r, "Current mode", &m);
    if (!SDL_GetDesktopDisplayMode(display, &m))
      display_mode(r, "Desktop mode", &m);
    int n = SDL_GetNumDisplayModes(display);
    if (n < 0)
      add(r, "SDL display modes: unavailable (%s)\n", SDL_GetError());
    else {
      add(r, "SDL display modes: %d (0 Hz means the driver did not report a rate)\n", n);
      for (int i = 0; i < n; i++) {
        if (!SDL_GetDisplayMode(display, i, &m))
          display_mode(r, "  Mode", &m);
        else
          add(r, "  Mode %d: unavailable\n", i);
      }
    }
  }
  if (SDL_GL_GetCurrentContext())
    add(r, "GL_EXTENSIONS: %s\n", value((const char *)glGetString(GL_EXTENSIONS)));
}

#if SB_WEBOS
static int elf_bits(const char *path) {
  unsigned char e[5];
  FILE *f = fopen(path, "rb");
  if (!f)
    return 0;
  size_t n = fread(e, 1, sizeof e, f);
  fclose(f);
  if (n != sizeof e || memcmp(e, "\177ELF", 4))
    return 0;
  return e[4] == 1 ? 32 : e[4] == 2 ? 64 : 0;
}

static void loader_report(Report *r) {
  FILE *f = fopen("/proc/self/maps", "r");
  char line[2048], mapped[1024] = "";
  if (f) {
    while (fgets(line, sizeof line, f)) {
      char *p = strchr(line, '/'), *base = p ? strrchr(p, '/') + 1 : NULL;
      if (base && !strncmp(base, "ld-", 3) && strstr(base, ".so")) {
        snprintf(mapped, sizeof mapped, "%.*s", (int)strcspn(p, "\r\n"), p);
        break;
      }
    }
    fclose(f);
  }
  add(r, "Mapped loader: %s\nELF class of /bin/sh / PID 1: %d / %d bits (0 = unreadable)\n", value(mapped),
      elf_bits("/bin/sh"), elf_bits("/proc/1/exe"));
  const char *paths[] = { "/lib/ld-linux.so.3", "/lib/ld-linux-armhf.so.3", "/lib/ld-linux-aarch64.so.1",
                          "/lib64/ld-linux-aarch64.so.1", "/usr/lib/ld-linux-aarch64.so.1" };
  for (size_t i = 0; i < sizeof paths / sizeof *paths; i++) {
    int bits = elf_bits(paths[i]);
    if (bits)
      add(r, "Available loader: %s (%d-bit ELF)\n", paths[i], bits);
  }
}

static void prop(Report *r, const cJSON *p) {
  char *s = cJSON_PrintUnformatted(p);
  if (s) {
    add(r, "%s = %s\n", p->string, s);
    free(s);
  }
}
static int props(Report *r, const cJSON *j, const char *const *keys, size_t n) {
  int found = 0;
  for (size_t i = 0; i < n; i++) {
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(j, keys[i]);
    if (p) {
      prop(r, p);
      found++;
    }
  }
  return found;
}
#define PROPS(r, j, keys) props(r, j, keys, sizeof keys / sizeof *keys)

static void os_files(Report *r, TvProbeIdentity *id) {
  /* Use the same validated release as the player even when Nyx is unavailable. */
  const char *device = plat_device_name();
  if (!strncmp(device, "LG webOS ", 9) && isdigit((unsigned char)device[9]))
    snprintf(id->release, sizeof id->release, "%s", device + 9);
  char buf[8192];
  FILE *f = fopen("/var/run/nyx/os_info.json", "r");
  if (f) {
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    cJSON *j = cJSON_Parse(buf);
    const char *keys[] = { "webos_name",      "webos_release",    "webos_build_id", "webos_build_name", "webos_build",
                           "core_os_release", "core_os_build_id", "build_id",       "build_name" };
    if (!PROPS(r, j, keys))
      add(r, "Nyx OS version/build fields unavailable\n");
    cJSON_Delete(j);
  } else
    add(r, "Nyx OS info: unavailable\n");
  f = fopen("/var/run/nyx/device_info.json", "r");
  if (f) {
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    cJSON *j = cJSON_Parse(buf);
    snprintf(id->model, sizeof id->model, "%s", js_str(j, "model_name", ""));
    const char *keys[] = { "device_name", "model_name" };
    PROPS(r, j, keys);
    cJSON_Delete(j);
  }
  f = fopen("/etc/os-release", "r");
  if (f) {
    while (fgets(buf, sizeof buf, f))
      if (!strncmp(buf, "PRETTY_NAME=", 12) || !strncmp(buf, "VERSION_ID=", 11) || !strncmp(buf, "BUILD_ID=", 9))
        add(r, "/etc/os-release: %.*s\n", (int)strcspn(buf, "\r\n"), buf);
    fclose(f);
  }
}

static void proc_info(Report *r) {
  FILE *f = fopen("/proc/meminfo", "r");
  char line[4096];
  if (f) {
    while (fgets(line, sizeof line, f)) {
      if (!strncmp(line, "MemTotal:", 9) || !strncmp(line, "MemFree:", 8) || !strncmp(line, "MemAvailable:", 13))
        add(r, "%.*s\n", (int)strcspn(line, "\r\n"), line);
    }
    fclose(f);
  } else
    add(r, "/proc/meminfo: unavailable\n");
  f = fopen("/proc/cpuinfo", "r");
  if (!f) {
    add(r, "/proc/cpuinfo: unavailable\n");
    return;
  }
  add(r, "/proc/cpuinfo (CPU entries and kernel-reported features):\n");
  while (fgets(line, sizeof line, f)) {
    char *p = strchr(line, ':');
    if (!p)
      continue;
    while (p > line && isspace((unsigned char)p[-1]))
      p--;
    *p = 0;
    const char *keys[] = { "processor",        "model name", "Hardware",    "Features",     "CPU implementer",
                           "CPU architecture", "CPU part",   "CPU variant", "CPU revision", "flags" };
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
      if (!strcmp(line, keys[i])) {
        const char *s = p + 1;
        while (*s == ' ' || *s == '\t' || *s == ':')
          s++;
        add(r, "  %s: %.*s\n", line, (int)strcspn(s, "\r\n"), s);
        break;
      }
  }
  fclose(f);
}

static cJSON *luna(const char *uri, const char *payload) {
  char *s = plat_luna_call(uri, payload, 1200);
  cJSON *j = s ? cJSON_Parse(s) : NULL;
  free(s);
  return j;
}
static void missing(Report *r, const char *label, const cJSON *reply) {
  if (!reply) {
    add(r, "%s: no readable reply\n", label);
    return;
  }
  add(r, "%s: requested data absent or unavailable\n", label);
  const cJSON *returned = cJSON_GetObjectItemCaseSensitive(reply, "returnValue");
  const cJSON *code = cJSON_GetObjectItemCaseSensitive(reply, "errorCode");
  if (cJSON_IsBool(returned))
    prop(r, returned);
  if (cJSON_IsNumber(code))
    prop(r, code);
}

static void tv_identity(Report *r, TvProbeIdentity *id) {
  const char *uri = "luna://com.webos.service.tv.systemproperty/getSystemInfo";
  cJSON *j = luna(uri, "{\"keys\":[\"modelName\",\"firmwareVersion\",\"sdkVersion\",\"UHD\"]}");
  /* Older firmware can reject the entire request if it doesn't know one of the keys. */
  cJSON *extra = *js_str(j, "modelName", "") ? NULL : luna(uri, "{\"keys\":[\"modelName\"]}");
  const cJSON *source = extra ? extra : j;
  const char *model = js_str(source, "modelName", "");
  if (*model) {
    snprintf(id->model, sizeof id->model, "%s", model);
    prop(r, cJSON_GetObjectItemCaseSensitive(source, "modelName"));
  }
  const char *keys[] = { "firmwareVersion", "sdkVersion", "UHD" };
  if (!PROPS(r, j, keys) && !*model)
    missing(r, "TV system properties", j);
  cJSON_Delete(extra);
  cJSON_Delete(j);
}

static int earc_key(const char *key) {
  for (; *key; key++)
    if (!strncasecmp(key, "earc", 4))
      return 1;
  return 0;
}
static int sound_settings(Report *r, const cJSON *settings, const cJSON *already, int *earc) {
  int found = 0;
  const cJSON *p;
  if (!cJSON_IsObject(settings))
    return 0;
  cJSON_ArrayForEach(p, settings) {
    const char *k = p->string;
    int arc = earc_key(k);
    if (!strcmp(k, "soundOutput") || !strcmp(k, "digitalSoundOutput") || !strcmp(k, "soundOutputDigital") ||
        !strcmp(k, "digitalAudioPriority") || arc) {
      if (!cJSON_GetObjectItemCaseSensitive(already, k))
        prop(r, p);
      *earc |= arc;
      found++;
    }
  }
  return found;
}

static void media(Report *r) {
  const char *config = "luna://com.webos.service.config/getConfigs";
  add(r, "\n[Model configs: com.webos.service.config/getConfigs]\n");
  cJSON *j = luna(config, "{\"configNames\":[\"tv.model.*\"]}");
  const cJSON *cfg = cJSON_GetObjectItemCaseSensitive(j, "configs"), *p;
  int count = 0;
  if (cJSON_IsObject(cfg))
    cJSON_ArrayForEach(p, cfg)
      if (!strncmp(p->string, "tv.model.", 9)) {
        prop(r, p);
        count++;
      }
  if (!count)
    missing(r, "tv.model.*", j);
  if (!cJSON_GetObjectItemCaseSensitive(cfg, "tv.model.edidType") ||
      !cJSON_GetObjectItemCaseSensitive(cfg, "tv.model.supportHDR") ||
      !cJSON_GetObjectItemCaseSensitive(cfg, "tv.model.supportDolbyVisionHDR")) {
    cJSON *extra = luna(
        config, "{\"configNames\":[\"tv.model.edidType\",\"tv.model.supportHDR\",\"tv.model.supportDolbyVisionHDR\"]}");
    const cJSON *sub = cJSON_GetObjectItemCaseSensitive(extra, "configs");
    const char *keys[] = { "tv.model.edidType", "tv.model.supportHDR", "tv.model.supportDolbyVisionHDR" };
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
      if (!cJSON_GetObjectItemCaseSensitive(cfg, keys[i])) {
        p = cJSON_GetObjectItemCaseSensitive(sub, keys[i]);
        if (p)
          prop(r, p);
        else
          add(r, "%s: unreported\n", keys[i]);
      }
    cJSON_Delete(extra);
  }
  cJSON_Delete(j);

  add(r, "\n[Sound settings: com.webos.settingsservice/getSystemSettings]\n");
  const char *settings = "luna://com.webos.settingsservice/getSystemSettings";
  j = luna(settings, "{\"category\":\"sound\"}");
  const cJSON *sound = js_obj(j, "settings");
  int earc = 0;
  int found = sound_settings(r, sound, NULL, &earc);
  if (!earc || !cJSON_GetObjectItemCaseSensitive(sound, "soundOutput") ||
      (!cJSON_GetObjectItemCaseSensitive(sound, "digitalSoundOutput") &&
       !cJSON_GetObjectItemCaseSensitive(sound, "soundOutputDigital"))) {
    cJSON *extra = luna(
        settings,
        "{\"category\":\"sound\",\"keys\":[\"soundOutput\",\"digitalSoundOutput\",\"soundOutputDigital\",\"eArcSupport\"]}");
    if (!sound_settings(r, js_obj(extra, "settings"), sound, &earc) && !found)
      missing(r, "Sound output/eARC", extra);
    cJSON_Delete(extra);
  }
  if (!earc)
    add(r, "eARC setting: unreported\n");
  cJSON_Delete(j);

  add(r, "\n[Media service: com.webos.media/getActivePipelines]\n");
  j = luna("luna://com.webos.media/getActivePipelines", "{}");
  const cJSON *pipelines = cJSON_IsArray(j) ? j : js_arr(j, "pipelines");
  if (pipelines)
    add(r, "Active pipelines visible to this app: %d\n", cJSON_GetArraySize(pipelines));
  else
    missing(r, "Active pipelines", j);
  cJSON_Delete(j);
  add(r, "The active-pipeline query provides no installed decoder inventory.\n"
         "Model flags and EDID type are firmware hints. Confirm playback and receiver output with test clips.\n");
}
#endif

static void *collect(void *arg) {
  Report *g = arg, r = { 0 };
  TvProbeIdentity id = { 0 };
  plat_thread_background(5);
  time_t now = time(NULL);
  struct tm ts;
  char iso[32] = "";
#ifdef _WIN32
  if (!gmtime_s(&ts, &now))
#else
  if (gmtime_r(&now, &ts))
#endif
    strftime(iso, sizeof iso, "%Y-%m-%dT%H:%M:%SZ", &ts);
  add(&r, "Nuvio Noir - This TV\nSampled at %s\n\n[OS and hardware]\n%s\n", value(iso), plat_device_name());
#ifndef _WIN32
  struct utsname u;
  int have_uname = !uname(&u);
  if (have_uname)
    add(&r, "Kernel: %s %s\nuname -m: %s\n", u.sysname, u.release, u.machine);
  else
    add(&r, "Kernel / uname -m: unavailable\n");
#endif
  unsigned bits = (unsigned)(8 * sizeof(void *));
  add(&r, "App userspace: %u-bit\nLogical CPUs (SDL): %d\n", bits, SDL_GetCPUCount());
#if SB_WEBOS
  add(&r, "glibc runtime: %s\n", gnu_get_libc_version());
  if (have_uname && !strcmp(u.machine, "aarch64"))
    add(&r, "AArch64 kernel: reported%s\n", bits == 32 ? " (running this app in 32-bit compatibility mode)" : "");
  else
    add(&r, "AArch64 kernel/compatibility: unresolved by this process's uname\n");
  os_files(&r, &id);
  tv_identity(&r, &id);
  loader_report(&r);
  proc_info(&r);
#else
  add(&r, "System RAM (SDL): %d MiB\n", SDL_GetSystemRAM());
#endif
  add(&r, "%s", value(g->s));
  if (g->cut)
    add(&r, "\n[Graphics report shortened]\n");
  free(g->s);
  free(g);
#if SB_WEBOS
  media(&r);
#endif
  if (r.cut && r.s)
    strcpy(r.s + r.n, "\n[Report shortened at size limit]\n");
  if (r.s)
    applog_tvprobe(r.s);
  pthread_mutex_lock(&mu);
  identity = id;
  if (r.s) {
    free(latest);
    latest = r.s;
    serial++;
  }
  running = 0;
  pthread_mutex_unlock(&mu);
  return NULL;
}

void tvprobe_refresh(void) {
  pthread_mutex_lock(&mu);
  if (running || !window) {
    pthread_mutex_unlock(&mu);
    return;
  }
  running = 1;
  pthread_mutex_unlock(&mu);
  Report *g = calloc(1, sizeof *g);
  if (g) {
    graphics(g);
    pthread_t t;
    if (!pthread_create(&t, NULL, collect, g)) {
      pthread_detach(t);
      return;
    }
    free(g->s);
    free(g);
  }
  pthread_mutex_lock(&mu);
  running = 0;
  pthread_mutex_unlock(&mu);
}

void tvprobe_start(SDL_Window *w) {
  window = w;
  tvprobe_refresh();
}

char *tvprobe_read(unsigned *revision, int *busy) {
  pthread_mutex_lock(&mu);
  if (busy)
    *busy = running;
  char *s = latest && (!revision || *revision != serial) ? strdup(latest) : NULL;
  if (s && revision)
    *revision = serial;
  pthread_mutex_unlock(&mu);
  return s;
}
void tvprobe_identity(TvProbeIdentity *out) {
  pthread_mutex_lock(&mu);
  *out = identity;
  pthread_mutex_unlock(&mu);
}
