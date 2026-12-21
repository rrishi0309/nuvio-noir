#include "core/livekept.h"
#include "core/json.h"
#include "core/store.h"
#include <stdio.h>
#include <string.h>

#define RECENT "recentChannels"
#define REMIND "tvReminders"
#define LATE 1800 /* still worth a notice this long after the start, if the app was closed */

static void copy(char *out, size_t cap, const char *s) {
  size_t n = strlen(s);
  if (n >= cap)
    for (n = cap - 1; n && ((unsigned char)s[n] & 0xc0) == 0x80;)
      n--;
  memcpy(out, s, n);
  out[n] = 0;
}

/* ---- recent channels ---- */
void recent_channel_add(const char *id, const char *name, const char *logo, const char *poster) {
  if (!id || !*id || strlen(id) >= sizeof((Item *)0)->id || !name || !*name)
    return;
  const cJSON *old = store_node(RECENT), *c = cJSON_IsArray(old) ? old->child : NULL;
  logo = logo ? logo : "";
  poster = poster ? poster : "";
  if (c && !strcmp(js_str(c, "id", ""), id) && !strcmp(js_str(c, "name", ""), name) &&
      !strcmp(js_str(c, "logo", ""), logo) && !strcmp(js_str(c, "poster", ""), poster))
    return;
  cJSON *list = cJSON_CreateArray(), *o = cJSON_CreateObject();
  if (!list || !o || !cJSON_AddItemToArray(list, o)) {
    cJSON_Delete(list);
    return;
  }
  cJSON_AddStringToObject(o, "id", id);
  cJSON_AddStringToObject(o, "name", name);
  cJSON_AddStringToObject(o, "logo", logo);
  cJSON_AddStringToObject(o, "poster", poster);
  int n = 1;
  for (; c && n < LIVEKEPT_RECENT; c = c->next)
    if (strcmp(js_str(c, "id", ""), id) && cJSON_AddItemToArray(list, cJSON_Duplicate(c, 1)))
      n++;
  store_set_node(RECENT, list);
}
int recent_channels(Item *out, int max) {
  int n = 0;
  const cJSON *c, *list = store_node(RECENT);
  if (!cJSON_IsArray(list))
    return 0;
  cJSON_ArrayForEach(c, list) {
    if (n >= max || n >= LIVEKEPT_RECENT)
      break;
    Item *it = &out[n];
    memset(it, 0, sizeof *it);
    copy(it->id, sizeof it->id, js_str(c, "id", ""));
    copy(it->name, sizeof it->name, js_str(c, "name", ""));
    copy(it->logo, sizeof it->logo, js_str(c, "logo", ""));
    copy(it->poster, sizeof it->poster, js_str(c, "poster", ""));
    copy(it->type, sizeof it->type, "tv");
    n += *it->id != 0;
  }
  return n;
}
void recent_channels_clear(void) {
  store_remove(RECENT);
}

/* ---- reminders ---- */
static int same(const cJSON *r, const char *channel, time_t start, const char *title) {
  return (time_t)js_num(r, "start", 0) == start && !strcmp(js_str(r, "channel", ""), channel) &&
         !strcmp(js_str(r, "title", ""), title);
}
static time_t last_call(const cJSON *r) { /* after this it is of no use */
  time_t start = (time_t)js_num(r, "start", 0), end = (time_t)js_num(r, "end", 0);
  return end > start && end < start + LATE ? end : start + LATE;
}
static cJSON *kept(void) {
  cJSON *a = store_node(REMIND);
  return cJSON_IsArray(a) ? a : NULL;
}
/* Takes out what is over. The caller saves. */
static int drop_old(cJSON *a, time_t now) {
  int n = 0;
  for (cJSON *r = a ? a->child : NULL, *next; r; r = next) {
    next = r->next;
    if (last_call(r) <= now) {
      cJSON_Delete(cJSON_DetachItemViaPointer(a, r));
      n++;
    }
  }
  return n;
}
int reminder_on(const char *channel, time_t start, const char *title) {
  const cJSON *r;
  cJSON_ArrayForEach(r, kept())
    if (same(r, channel, start, title))
      return 1;
  return 0;
}
int reminder_add(const Reminder *r, time_t now) {
  if (!*r->title || r->start <= now)
    return 0;
  if (reminder_on(r->channel, r->start, r->title))
    return 1;
  cJSON *a = store_branch(REMIND, 1), *o;
  if (!a)
    return 0;
  drop_old(a, now);
  if (cJSON_GetArraySize(a) >= REMINDERS_MAX || !(o = cJSON_CreateObject()))
    return 0;
  cJSON_AddStringToObject(o, "channel", r->channel);
  cJSON_AddStringToObject(o, "name", r->name);
  cJSON_AddStringToObject(o, "title", r->title);
  cJSON_AddNumberToObject(o, "start", (double)r->start);
  cJSON_AddNumberToObject(o, "end", (double)r->end);
  /* Set in the last minutes: at the start, not at once */
  cJSON_AddNumberToObject(o, "at", (double)(r->start - REMIND_BEFORE > now ? r->start - REMIND_BEFORE : r->start));
  cJSON *at = a->child;
  int i = 0;
  for (; at && js_num(at, "start", 0) <= (double)r->start; at = at->next)
    i++;
  if (!cJSON_InsertItemInArray(a, i, o)) {
    cJSON_Delete(o);
    return 0;
  }
  return store_set_node(REMIND, a);
}
void reminder_remove(const char *channel, time_t start, const char *title) {
  cJSON *a = kept(), *r;
  cJSON_ArrayForEach(r, a)
    if (same(r, channel, start, title)) {
      cJSON_Delete(cJSON_DetachItemViaPointer(a, r));
      store_set_node(REMIND, a);
      return;
    }
}
static void read_one(const cJSON *r, Reminder *out) {
  memset(out, 0, sizeof *out);
  copy(out->channel, sizeof out->channel, js_str(r, "channel", ""));
  copy(out->name, sizeof out->name, js_str(r, "name", ""));
  copy(out->title, sizeof out->title, js_str(r, "title", ""));
  out->start = (time_t)js_num(r, "start", 0);
  out->end = (time_t)js_num(r, "end", 0);
}
int reminders(Reminder *out, int max, time_t now) {
  int n = 0;
  const cJSON *r;
  cJSON_ArrayForEach(r, kept())
    if (n < max && last_call(r) > now)
      read_one(r, &out[n++]);
  return n;
}
int reminder_due(time_t now, Reminder *out) {
  /* Every frame: the list is only read when it changed, or when the first of it is due. */
  static unsigned seen;
  static time_t next;
  static int any;
  if (seen == store_serial() && (!any || now < next))
    return 0;
  cJSON *a = kept(), *r;
  int found = 0, dropped = drop_old(a, now);
  cJSON_ArrayForEach(r, a)
    if ((time_t)js_num(r, "at", 0) <= now) {
      read_one(r, out);
      found = 1;
      cJSON_Delete(cJSON_DetachItemViaPointer(a, r));
      break;
    }
  if (found || dropped)
    store_set_node(REMIND, a);
  any = 0;
  cJSON_ArrayForEach(r, a) {
    time_t t = (time_t)js_num(r, "at", 0);
    if (!any || t < next)
      next = t;
    any = 1;
  }
  seen = store_serial();
  return found;
}
