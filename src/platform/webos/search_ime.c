/* LG's text_model protocol is optional. SDL already owns and pumps the Wayland connection.
   Use that display and its focused surface, never dispatch or block on a second event loop. */
#include "platform/webos/search_ime.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifndef SB_IME_TEST
#include <SDL2/SDL.h>
/* The cross SDK's dummy SDL configuration hides this public member of the fixed-size WMInfo union. */
#ifndef SDL_VIDEO_DRIVER_WAYLAND
#define SDL_VIDEO_DRIVER_WAYLAND 1
#endif
#include <SDL2/SDL_syswm.h>
#include <dlfcn.h>
#include <wayland-text-client-protocol.h>
#endif

/* The SDL lifecycle watcher may run outside the main thread. Only share the ownership flag. */
static int active;
static struct {
  int pending, visible, hidden, changed, result, edited, lost, retried;
  double opened, shownAt, hiddenAt, retryAt;
  char text[QUERY_CAP];
} input;

static void insert_text(const char *s) {
  size_t n = strlen(input.text), room = sizeof input.text - 1 - n;
  size_t len = 0;
  while (len < room && (unsigned char)s[len] >= 32 && s[len] != 127)
    len++;
  while (len && ((unsigned char)s[len] & 0xc0) == 0x80)
    len--;
  if (len) {
    memcpy(input.text + n, s, len);
    input.text[n + len] = 0;
    input.changed = input.edited = 1;
  }
}
/* text_model reports UTF-8 byte offsets relative to the cursor at the end of our search box. */
static void erase_text(int32_t index, uint32_t length) {
  int n = (int)strlen(input.text);
  if (index >= 0 || index < -n || !length)
    return;
  int start = n + index;
  int end = length >= (unsigned)-index ? n : start + (int)length;
  while (start && ((unsigned char)input.text[start] & 0xc0) == 0x80)
    start--;
  while (end < n && ((unsigned char)input.text[end] & 0xc0) == 0x80)
    end++;
  memmove(input.text + start, input.text + end, n - end + 1);
  input.changed = input.edited = 1;
}
/* A panel that vanishes on the opening press can recover once. Let a real
   Back, a text commit or the panel reappearing cancel the pending retry. */
static int opening(double now) {
  return !input.edited && !input.retried && now - (input.visible ? input.shownAt : input.opened) < .5;
}
static void panel_state(int shown, double now) {
  if (shown) {
    if (!input.visible || input.hidden) {
      fprintf(stderr, "[ime] panel active\n");
      input.shownAt = now;
    }
    input.visible = 1;
    input.hidden = 0;
    input.retryAt = 0;
  } else if (input.visible && !input.hidden) {
    fprintf(stderr, "[ime] panel hidden\n");
    input.hidden = 1;
    input.hiddenAt = now;
    if (opening(now))
      input.retryAt = now + .2;
  }
}
static void panel_leave(double now) {
  input.lost = 1;
  if (opening(now))
    input.retryAt = now + .2;
  else
    input.result = IME_DISMISSED;
}
static void submit_key(double now) {
  /* Measure from actual presentation. A cold keyboard can take longer than
     the debounce interval to appear. Committed text can submit immediately. */
  if (input.edited || (input.visible && !input.hidden && now - input.shownAt >= .25))
    input.result = IME_SUBMIT;
  else
    fprintf(stderr, "[ime] ignored opening OK\n");
}
static void ime_key(uint32_t sym, double now) {
  if (sym == 0xff08) /* Backspace */
    erase_text(-1, 1);
  else if (sym == 0xff0d || sym == 0xff8d)
    submit_key(now);
  else if (sym == 0xff1b || sym == 0x1008ff26)
    input.result = IME_DISMISSED;
}

#ifndef SB_IME_TEST
/* Resolve both libraries lazily. Firmware without these extensions must still launch. */
static struct {
  __typeof__(&wl_proxy_marshal_constructor) create;
  __typeof__(&wl_proxy_marshal) send;
  __typeof__(&wl_proxy_add_dispatcher) dispatch;
  __typeof__(&wl_proxy_destroy) destroy;
  const struct wl_interface *registryType, *seatType, *factoryType, *modelType;
  struct wl_proxy *display, *surface, *registry, *factory, *seat, *model;
  uint32_t seatId, factoryId, serial;
  int loaded, activated;
} wl;

static int load_protocol(void) {
  if (wl.loaded)
    return wl.loaded > 0;
  wl.loaded = -1;
  void *client = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL);
  void *webos = dlopen("libwayland-webos-client.so.1", RTLD_NOW | RTLD_LOCAL);
  if (!client || !webos)
    return 0;
  *(void **)(&wl.create) = dlsym(client, "wl_proxy_marshal_constructor");
  *(void **)(&wl.send) = dlsym(client, "wl_proxy_marshal");
  *(void **)(&wl.dispatch) = dlsym(client, "wl_proxy_add_dispatcher");
  *(void **)(&wl.destroy) = dlsym(client, "wl_proxy_destroy");
  wl.registryType = dlsym(client, "wl_registry_interface");
  wl.seatType = dlsym(client, "wl_seat_interface");
  wl.factoryType = dlsym(webos, "text_model_factory_interface");
  wl.modelType = dlsym(webos, "text_model_interface");
  if (!wl.create || !wl.send || !wl.dispatch || !wl.destroy || !wl.registryType || !wl.seatType || !wl.factoryType ||
      !wl.modelType || wl.modelType->method_count <= TEXT_MODEL_HIDE_INPUT_PANEL)
    return 0;
  wl.loaded = 1;
  return 1;
}
static void surrounding(void) {
  uint32_t n = (uint32_t)strlen(input.text);
  wl.send(wl.model, TEXT_MODEL_SET_SURROUNDING_TEXT, input.text, n, n);
  wl.send(wl.model, TEXT_MODEL_COMMIT);
}
static int event(const void *data, void *target, uint32_t op, const struct wl_message *msg, union wl_argument *args);
static void activate(void) {
  if (!webos_ime_active() || input.pending || input.result || wl.model || !wl.seat || !wl.factory)
    return;
  wl.model = wl.create(wl.factory, TEXT_MODEL_FACTORY_CREATE_TEXT_MODEL, wl.modelType, NULL);
  if (!wl.model || wl.dispatch(wl.model, event, NULL, NULL)) {
    input.result = IME_UNAVAILABLE;
    return;
  }
  wl.send(wl.model, TEXT_MODEL_ACTIVATE, ++wl.serial, wl.seat, wl.surface);
  wl.activated = 1;
}
static struct wl_proxy *bind_global(uint32_t name, const struct wl_interface *type) {
  struct wl_proxy *proxy = wl.create(wl.registry, WL_REGISTRY_BIND, type, name, type->name, 1u, NULL);
  if (proxy && wl.dispatch(proxy, event, NULL, NULL)) {
    wl.destroy(proxy);
    return NULL;
  }
  return proxy;
}
static void close_panel(void) {
  if (wl.model) {
    if (wl.activated && wl.seat) {
      wl.send(wl.model, TEXT_MODEL_HIDE_INPUT_PANEL);
      wl.send(wl.model, TEXT_MODEL_DEACTIVATE, wl.seat);
    }
    wl.destroy(wl.model);
    wl.model = NULL;
    wl.activated = 0;
  }
}
static void reshow_panel(void) {
  /* A hidden panel can still be collecting dictation. Keep its text model. */
  if (wl.model && wl.activated)
    wl.send(wl.model, TEXT_MODEL_SHOW_INPUT_PANEL);
}
static int event(const void *data, void *target, uint32_t op, const struct wl_message *msg, union wl_argument *args) {
  (void)data;
  if (target == wl.registry) {
    if (op == 0 && args[2].u) {
      if (!wl.seat && !strcmp(args[1].s, "wl_seat"))
        wl.seat = bind_global(wl.seatId = args[0].u, wl.seatType);
      if (!wl.factory && !strcmp(args[1].s, "text_model_factory"))
        wl.factory = bind_global(wl.factoryId = args[0].u, wl.factoryType);
      activate();
    } else if (op == 1 && (args[0].u == wl.seatId || args[0].u == wl.factoryId)) {
      close_panel();
      struct wl_proxy **lost = args[0].u == wl.seatId ? &wl.seat : &wl.factory;
      if (*lost)
        wl.destroy(*lost);
      *lost = NULL;
      if (webos_ime_active())
        input.result = IME_UNAVAILABLE;
    }
    return 0;
  }
  if (target != wl.model || !webos_ime_active() || input.result || input.lost)
    return 0;
  double now = SDL_GetTicks() / 1000.0;
  if (!strcmp(msg->name, "enter")) {
    wl.send(wl.model, TEXT_MODEL_SET_CONTENT_TYPE, TEXT_MODEL_CONTENT_HINT_DEFAULT, TEXT_MODEL_CONTENT_PURPOSE_NORMAL);
    if (wl.modelType->method_count > TEXT_MODEL_SET_ENTER_KEY_TYPE &&
        !strcmp(wl.modelType->methods[TEXT_MODEL_SET_ENTER_KEY_TYPE].name, "set_enter_key_type"))
      wl.send(wl.model, TEXT_MODEL_SET_ENTER_KEY_TYPE, TEXT_MODEL_ENTER_KEY_TYPE_SEARCH);
    surrounding();
    wl.send(wl.model, TEXT_MODEL_SHOW_INPUT_PANEL);
  } else if (!strcmp(msg->name, "input_panel_state")) {
    panel_state(args[0].u != 0, now);
  } else if (!strcmp(msg->name, "leave")) {
    wl.activated = 0;
    panel_leave(now);
  } else if (!strcmp(msg->name, "preedit_string") && args[1].s && *args[1].s) {
    input.edited = 1;
  } else if (!strcmp(msg->name, "commit_string") && args[1].s) {
    if (!input.visible)
      panel_state(1, now);
    if (input.hidden)
      input.hiddenAt = now;
    insert_text(args[1].s);
    surrounding();
  } else if (!strcmp(msg->name, "delete_surrounding_text")) {
    erase_text(args[1].i, args[2].u);
    surrounding();
  } else if (!strcmp(msg->name, "keysym") && args[3].u) {
    ime_key(args[2].u, now);
    if (input.changed)
      surrounding();
  }
  return 0;
}
static int show_panel(void) {
  SDL_Window *window = SDL_GetKeyboardFocus();
  SDL_SysWMinfo info = { 0 };
  SDL_VERSION(&info.version);
  if (!window)
    return -1; /* A pointer click or a return from another app can precede focus. */
  if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WAYLAND || !info.info.wl.display ||
      !info.info.wl.surface) {
    fprintf(stderr, "[ime] no Wayland surface\n");
    return 0;
  }
  if (!load_protocol()) {
    fprintf(stderr, "[ime] text protocol unavailable\n");
    return 0;
  }
  if (wl.display && wl.display != (struct wl_proxy *)info.info.wl.display) {
    fprintf(stderr, "[ime] display changed\n");
    return 0;
  }
  wl.display = (struct wl_proxy *)info.info.wl.display;
  wl.surface = (struct wl_proxy *)info.info.wl.surface;
  if (!wl.registry) {
    wl.registry = wl.create(wl.display, WL_DISPLAY_GET_REGISTRY, wl.registryType, NULL);
    if (!wl.registry || wl.dispatch(wl.registry, event, NULL, NULL)) {
      if (wl.registry)
        wl.destroy(wl.registry);
      wl.registry = NULL;
      return 0;
    }
  }
  activate(); /* On the first request, registry callbacks finish activation asynchronously. */
  return 1;
}
#endif

int webos_ime_active(void) {
  return __atomic_load_n(&active, __ATOMIC_RELAXED);
}
void webos_ime_close(void) {
  close_panel();
  __atomic_store_n(&active, 0, __ATOMIC_RELAXED);
  memset(&input, 0, sizeof input);
}
int webos_ime_open(const char *query, double now) {
  if (webos_ime_active())
    return 1;
  __atomic_store_n(&active, 1, __ATOMIC_RELAXED);
  input.opened = now;
  insert_text(query);
  input.changed = input.edited = 0;
  int state = show_panel();
  input.pending = state < 0;
  fprintf(stderr, "[ime] %s\n", state > 0 ? "requested" : state < 0 ? "waiting for focus" : "unavailable");
  if (state)
    return 1;
  webos_ime_close();
  return 0;
}
void webos_ime_remote(int ok, double now) {
  if (!webos_ime_active() || input.result)
    return;
  if (!ok)
    input.result = IME_DISMISSED;
  else if (input.hidden && !input.lost) {
    /* The panel might stay hidden without a leave. A fresh remote OK
       should reopen it without submitting a stale query or losing speech. */
    if (now - input.hiddenAt >= .25) {
      input.retryAt = 0;
      input.hiddenAt = now;
      reshow_panel();
    }
  } else if (!input.lost)
    submit_key(now);
}
int webos_ime_poll(char out[QUERY_CAP], double now) {
  if (!webos_ime_active())
    return IME_WAIT;
  if (!input.result && input.retryAt && now >= input.retryAt) {
    input.retryAt = 0;
    if (!input.edited) {
      input.retried = 1;
      if (input.lost) {
        fprintf(stderr, "[ime] retry after early focus loss\n");
        close_panel();
        input.lost = input.hidden = input.visible = 0;
        input.opened = now;
        input.pending = 1;
      } else {
        fprintf(stderr, "[ime] retry after early hide\n");
        reshow_panel();
      }
    }
  }
  if (!input.result && !input.visible && now - input.opened >= 2.5) {
    fprintf(stderr, "[ime] timeout waiting for %s\n", input.pending ? "focus" : "panel");
    input.result = IME_UNAVAILABLE;
  }
  if (!input.result && input.pending) {
    input.pending = 0;
    int state = show_panel();
    if (state > 0)
      input.opened = now;
    else if (state < 0)
      input.pending = 1;
    else
      input.result = IME_UNAVAILABLE;
  }
  if (input.hidden && !input.result && now - input.hiddenAt >= 8)
    input.result = IME_DISMISSED;
  int result = input.result ? input.result : input.changed ? IME_CHANGED : IME_WAIT;
  if (result)
    memcpy(out, input.text, sizeof input.text);
  input.changed = 0;
  if (input.result) {
    fprintf(stderr, "[ime] %s\n", result == IME_SUBMIT ? "submit" : result == IME_DISMISSED ? "dismiss" : "fallback");
    webos_ime_close();
  }
  return result;
}
