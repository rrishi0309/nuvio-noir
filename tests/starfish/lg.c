/* Test double for the C++ ABI, including a callback from inside Feed. */
#include "lg.h"
#include "core/json.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
typedef void (*Event)(int, int64_t, const char *, void *);
static Event event;
static void *id;
Counts counts;
void _ZN17StarfishMediaAPIsC1EPKc(void *self, const char *uid) {
  assert(self && !uid);
}
void _ZN17StarfishMediaAPIsD1Ev(void *self) {
  assert(self);
  counts.destroys++;
}
bool _ZN17StarfishMediaAPIs16notifyForegroundEv(void *self) {
  return self != NULL;
}
bool _ZN17StarfishMediaAPIs4LoadEPKcPFvixS1_PvES2_(void *self, const char *json, Event callback, void *ctx) {
  assert(self && !strstr(json, "PRIVATE") && !strstr(json, "http"));
  cJSON *j = cJSON_ParseWithOpts(json, NULL, 1);
  const cJSON *arg = cJSON_GetArrayItem(js_arr(j, "args"), 0);
  assert(!strcmp(js_str(arg, "mediaTransportType", ""), "BUFFERSTREAM"));
  const cJSON *opt = js_obj(arg, "option");
  assert(!strcmp(js_str(opt, "windowId", ""), "window"));
  const cJSON *contents = js_obj(js_obj(opt, "externalStreamingInfo"), "contents");
  assert(!strcmp(js_str(js_obj(contents, "codec"), "video", ""), "H264"));
  assert(!strcmp(js_str(js_obj(contents, "aacInfo"), "format", ""), "adts"));
  cJSON_Delete(j);
  event = callback;
  id = ctx;
  counts.loads++;
  counts.backpressure = 2;
  return true;
}
bool _ZN17StarfishMediaAPIs4PlayEv(void *self) {
  counts.plays++;
  return self != NULL;
}
bool _ZN17StarfishMediaAPIs5PauseEv(void *self) {
  counts.pauses++;
  return self != NULL;
}
bool _ZN17StarfishMediaAPIs4SeekEPKc(void *self, const char *ms) {
  assert(self && strtol(ms, NULL, 10) >= 2900 && strtol(ms, NULL, 10) < 3500);
  counts.seeks++;
  return !counts.reject;
}
bool _ZN17StarfishMediaAPIs7pushEOSEv(void *self) {
  counts.eos++;
  event(0x1c, 0, NULL, id);
  return self != NULL;
}
bool _ZN17StarfishMediaAPIs6UnloadEv(void *self) {
  counts.unloads++;
  if (!counts.deferRelease)
    event(0x17, 0, NULL, id);
  return self != NULL;
}
void _ZN17StarfishMediaAPIs4FeedB5cxx11EPKc(void *out, void *self, const char *json) {
  assert(self && !strstr(json, "PRIVATE"));
  cJSON *j = cJSON_ParseWithOpts(json, NULL, 1);
  void *data = NULL;
  assert(sscanf(js_str(j, "bufferAddr", ""), "%p", &data) == 1 && data);
  int video = js_num(j, "esData", 0) == 1;
  assert(js_num(j, "bufferSize", 0) > 1);
  int64_t pts = (int64_t)js_num(j, "pts", -1);
  assert(pts >= 0);
  cJSON_Delete(j);
  const char *reply = "Ok";
  counts.feeds++;
  if (counts.backpressure > 0) {
    if (--counts.backpressure == 0) {
      event(0x25, 0, NULL, id);
      event(0x30, 3, NULL, id);
      reply = "Pending";
    } else
      reply = "BufferFull";
  } else if (video) {
    assert(*(unsigned char *)data == 0);
    usleep(1800);
    if (!counts.stall)
      event(0, pts, NULL, id);
  } else {
    assert(*(unsigned char *)data == 255);
    counts.audio++;
  }
  memcpy(out, &reply, sizeof reply);
}
void _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEED1Ev(void *reply) {
  assert(reply);
  counts.freed++;
}
