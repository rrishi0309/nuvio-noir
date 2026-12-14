/* The fallback GLib dispatch can deliver a subscription while a worker waits for a one-shot reply. */
#define SB_APP_ID "test.luna"
#include "../../src/platform/webos/luna_webos.c"
#include <assert.h>
#include <stdatomic.h>

struct LSHandle { int unused; };
struct LSMessage { const char *payload; };

static struct LSHandle fakeBus;
static LSFilterFunc subscriber, oneShot;
static void *subContext, *shotContext;
static pthread_t mainThread;
static int delivered, sent, dispatchSubscription;
static atomic_int waiting;
static int holdReply; /* guarded by the adapter's callMu */

Uint32 SDL_GetTicks(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (Uint32)(now.tv_sec * 1000 + now.tv_nsec / 1000000);
}

static const char *payload(LSMessage *message) { return message->payload; }

static bool subscribe(LSHandle *handle, const char *uri, const char *body, LSFilterFunc cb, void *user,
                      unsigned long *token, void *error) {
  (void)handle; (void)uri; (void)body; (void)error;
  if (!strcmp(uri, "audio"))
    holdReply = 0;
  subscriber = cb;
  subContext = user;
  *token = 1;
  return true;
}

static bool call(LSHandle *handle, const char *uri, const char *body, LSFilterFunc cb, void *user,
                 unsigned long *token, void *error) {
  (void)handle; (void)body; (void)error;
  if (!strcmp(uri, "nested"))
    sent++;
  else {
    oneShot = cb;
    shotContext = user;
  }
  *token = 2;
  return true;
}

static int iterate(void *context, int block) {
  (void)context; (void)block;
  if (dispatchSubscription) {
    dispatchSubscription = 0;
    LSMessage message = { "subscription" };
    subscriber(bus, &message, subContext);
    return 1;
  }
  if (oneShot && holdReply) {
    atomic_store(&waiting, 1);
    return 0;
  }
  if (oneShot) {
    LSMessage message = { "reply" };
    LSFilterFunc cb = oneShot;
    oneShot = NULL;
    cb(bus, &message, shotContext);
    return 1;
  }
  return 0;
}

static void on_subscription(const char *p, void *user) {
  (void)user;
  assert(pthread_equal(pthread_self(), mainThread));
  assert(!strcmp(p, "subscription"));
  assert(plat_luna_send("nested", "{}"));
  delivered++;
}

static void *worker(void *u) {
  (void)u;
  char *value = plat_luna_call("sync", "{}", 500);
  assert(value && !strcmp(value, "reply"));
  free(value);
  return NULL;
}

static HCtx *helper;
static int helper_call(const char *uri, const char *body, HCtx *context) {
  (void)uri; (void)body;
  helper = context;
  return 0;
}

int main(void) {
  mainThread = pthread_self();
  hState = -1;
  bus = &fakeBus;
  ctx = &fakeBus;
  lsPayload = payload;
  lsCall = subscribe;
  lsCallOne = call;
  gCtxIter = iterate;
  /* The locale reply cannot arrive until the first frame subscribes to sound.
     Holding callMu across the worker's wait would force a timeout here. */
  pthread_t thread;
  holdReply = 1;
  assert(!pthread_create(&thread, NULL, worker, NULL));
  while (!atomic_load(&waiting))
    usleep(1000);
  unsigned long audio = plat_luna_subscribe("audio", "{}", on_subscription, NULL);
  assert(audio);
  assert(!pthread_join(thread, NULL));
  plat_luna_cancel(audio);

  unsigned long first = plat_luna_subscribe("subscribe", "{}", on_subscription, NULL);
  assert(first);
  dispatchSubscription = 1;
  assert(!pthread_create(&thread, NULL, worker, NULL));
  assert(!pthread_join(thread, NULL));
  assert(delivered == 0);
  plat_luna_pump();
  assert(delivered == 1 && sent == 1);

  LSMessage message = { "subscription" };
  void *oldContext = subContext;
  subscriber(bus, &message, oldContext);
  plat_luna_cancel(first);
  assert(plat_luna_subscribe("subscribe", "{}", on_subscription, NULL) != first);
  subscriber(bus, &message, oldContext);
  plat_luna_pump();
  assert(delivered == 1);

  hState = 1;
  hCall = helper_call;
  hMsg = payload;
  first = plat_luna_subscribe("subscribe", "{}", on_subscription, NULL);
  HCtx *old = helper;
  old->cb(bus, &message, old);
  plat_luna_cancel(first);
  assert(plat_luna_subscribe("subscribe", "{}", on_subscription, NULL) != first);
  old->cb(bus, &message, old);
  plat_luna_pump();
  assert(delivered == 1);

  enum { CYCLES = 512 };
  int before = 0;
  for (HSub *s = retiredHelpers; s; s = s->next)
    before++;
  assert(before == 1);
  for (int i = 0; i < CYCLES; i++) {
    unsigned long handle = plat_luna_subscribe("subscribe", "{}", on_subscription, NULL);
    assert(handle);
    HCtx *stale = helper;
    plat_luna_cancel(handle);
    stale->cb(bus, &message, stale);
  }
  int after = 0;
  for (HSub *s = retiredHelpers; s; s = s->next) {
    assert(!s->handle);
    after++;
  }
  plat_luna_pump();
  assert(after == before + CYCLES && delivered == 1);
  printf("Luna subscription delivery passed with %d retired helper contexts\n", after);
}
