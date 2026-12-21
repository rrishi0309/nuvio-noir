/* Recent channels and reminders: order, limits, once only, and each profile's own. */
#include "core/livekept.h"
#include "core/json.h"
#include "core/store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static cJSON *profiles[2];
static int profile;
static unsigned changes = 1;
static cJSON *root(void) {
  if (!profiles[profile])
    profiles[profile] = cJSON_CreateObject();
  return profiles[profile];
}
unsigned store_serial(void) { return changes; }
cJSON *store_node(const char *k) { return cJSON_GetObjectItemCaseSensitive(root(), k); }
int store_set_node(const char *k, cJSON *n) {
  changes++;
  if (store_node(k) == n)
    return 1;
  cJSON_DeleteItemFromObjectCaseSensitive(root(), k);
  return cJSON_AddItemToObject(root(), k, n);
}
cJSON *store_branch(const char *k, int array) {
  if (!store_node(k))
    store_set_node(k, cJSON_CreateArray());
  return store_node(k);
}
void store_remove(const char *k) {
  cJSON_DeleteItemFromObjectCaseSensitive(root(), k);
  changes++;
}
static void turn(int to) {
  profile = to;
  changes++;
}
static Reminder rem(const char *channel, const char *title, time_t start) {
  Reminder r = { .start = start, .end = start + 7200 };
  snprintf(r.channel, sizeof r.channel, "%s", channel);
  snprintf(r.name, sizeof r.name, "Channel");
  snprintf(r.title, sizeof r.title, "%s", title);
  return r;
}

int main(void) {
  static Item out[20];
  char id[32], name[32];
  assert(!recent_channels(out, 20));
  recent_channel_add("", "Nameless", "", "");
  recent_channel_add("tv:x", "", NULL, NULL);
  assert(!recent_channels(out, 20));
  for (int i = 0; i < 15; i++) {
    snprintf(id, sizeof id, "tv:%d", i);
    snprintf(name, sizeof name, "Channel %d", i);
    recent_channel_add(id, name, "https://logo.invalid/a.png", NULL);
  }
  assert(recent_channels(out, 20) == 12 && !strcmp(out[0].id, "tv:14") && !strcmp(out[11].id, "tv:3"));
  assert(!strcmp(out[0].type, "tv") && !strcmp(out[0].name, "Channel 14") && *out[0].logo && !*out[0].poster);
  recent_channel_add("tv:7", "Channel 7", "", ""); /* again: to the front, not twice */
  assert(recent_channels(out, 20) == 12 && !strcmp(out[0].id, "tv:7") && !strcmp(out[1].id, "tv:14") && !strcmp(out[11].id, "tv:3"));
  unsigned was = changes;
  recent_channel_add("tv:7", "Channel 7", "", "");
  assert(changes == was); /* nothing to write */
  assert(recent_channels(out, 5) == 5);
  turn(1);
  assert(!recent_channels(out, 20));
  recent_channel_add("tv:kid", "Cartoons", "", "");
  turn(0);
  assert(recent_channels(out, 20) == 12);
  recent_channels_clear();
  assert(!recent_channels(out, 20));
  turn(1);
  assert(recent_channels(out, 20) == 1);
  turn(0);

  time_t now = 1798000000;
  static Reminder list[30];
  Reminder r = rem("tv:1", "Race", now + 3600), got;
  assert(!reminder_due(now, &got) && !reminders(list, 30, now));
  assert(reminder_add(&r, now) && reminder_on("tv:1", r.start, "Race") && !reminder_on("tv:2", r.start, "Race"));
  assert(reminder_add(&r, now) && reminders(list, 30, now) == 1); /* twice is once */
  Reminder early = rem("", "Qualifying", now + 1800), past = rem("tv:1", "Over", now - 10);
  assert(reminder_add(&early, now) && !reminder_add(&past, now));
  assert(reminders(list, 30, now) == 2 && !strcmp(list[0].title, "Qualifying") && !*list[0].channel);
  assert(!reminder_due(now, &got) && !reminder_due(now + 1499, &got));
  turn(1); /* another profile is not told */
  assert(!reminder_due(now + 1600, &got));
  turn(0);
  assert(reminder_due(now + 1500, &got) && !strcmp(got.title, "Qualifying") && got.start == early.start);
  assert(!reminder_due(now + 1500, &got) && !reminder_due(now + 1800, &got)); /* once */
  assert(!reminder_on("", early.start, "Qualifying") && reminders(list, 30, now) == 1);
  reminder_remove("tv:1", r.start, "Race");
  assert(!reminders(list, 30, now) && !reminder_due(now + 3600, &got));

  /* two at the same time come one after the other */
  Reminder a = rem("tv:1", "A", now + 1000), b = rem("tv:2", "B", now + 1000);
  assert(reminder_add(&a, now) && reminder_add(&b, now));
  assert(reminder_due(now + 700, &got) && !strcmp(got.title, "A") && reminder_due(now + 700, &got) && !strcmp(got.title, "B"));
  assert(!reminder_due(now + 700, &got));
  /* set a minute before: told at the start */
  Reminder soon = rem("tv:1", "Soon", now + 60);
  assert(reminder_add(&soon, now) && !reminder_due(now + 1, &got) && reminder_due(now + 60, &got));
  /* the app was closed: still told shortly after the start, dropped after that */
  assert(reminder_add(&a, now) && reminder_due(now + 1000 + 1700, &got));
  assert(reminder_add(&a, now) && !reminder_due(now + 1000 + 1801, &got) && !cJSON_GetArraySize(store_node("tvReminders")));
  Reminder brief = rem("tv:1", "Brief", now + 1000);
  brief.end = brief.start + 300;
  assert(reminder_add(&brief, now) && !reminder_due(now + 1301, &got));

  for (int i = 0; i < REMINDERS_MAX; i++) {
    snprintf(name, sizeof name, "Show %d", i);
    Reminder s = rem("tv:1", name, now + 5000 - i * 10);
    assert(reminder_add(&s, now));
  }
  assert(!reminder_add(&a, now) && reminders(list, 30, now) == REMINDERS_MAX); /* full: none is pushed out */
  assert(!strcmp(list[0].title, "Show 19") && !strcmp(list[19].title, "Show 0"));
  assert(reminder_add(&(Reminder){ .title = "Later", .start = now + 90000 }, now + 9000)); /* old ones make room */
  assert(reminders(list, 30, now + 9000) == 1);
  cJSON_Delete(profiles[0]);
  cJSON_Delete(profiles[1]);
  puts("Recent channels and reminders: order, limits, once only, late starts and profile isolation passed");
  return 0;
}
