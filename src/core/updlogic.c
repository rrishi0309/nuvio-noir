#include "core/updlogic.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

int upd_ver_cmp(const char *a, const char *b) {
  for (int i = 0; i < 3; i++) {
    long x = a ? strtol(a, NULL, 10) : 0, y = b ? strtol(b, NULL, 10) : 0;
    if (x != y)
      return x > y ? 1 : -1;
    a = a ? strchr(a, '.') : NULL;
    if (a)
      a++;
    b = b ? strchr(b, '.') : NULL;
    if (b)
      b++;
  }
  return 0;
}

static const char releasePath[] = "https://github.com/rrishi0309/nuvio-noir/releases/download/";

int upd_ver_valid(const char *version) {
  if (!version || strlen(version) >= UPD_VERSION_CAP)
    return 0;
  const char *p = version;
  for (int i = 0; i < 3; i++) {
    if (*p < '0' || *p > '9')
      return 0;
    int value = 0;
    do {
      int digit = *p++ - '0';
      if (value > (INT_MAX - digit) / 10)
        return 0;
      value = value * 10 + digit;
    } while (*p >= '0' && *p <= '9');
    if (*p != (i < 2 ? '.' : '\0'))
      return 0;
    if (i < 2)
      p++;
  }
  return 1;
}

int upd_release_asset(const char *appId, const char *version, const char *kind, const char *name, const char *url,
                      const char *sha256) {
  if (!appId || !kind || !name || !url || !upd_ver_valid(version) || !upd_sha_match(sha256, sha256))
    return 0;
  char expectedName[256], expectedUrl[512];
  int len = snprintf(expectedName, sizeof expectedName, "%s_%s%s", appId, version, kind);
  if (len < 0 || (size_t)len >= sizeof expectedName || strcmp(name, expectedName))
    return 0;
  len = snprintf(expectedUrl, sizeof expectedUrl, "%sv%s/%s", releasePath, version, expectedName);
  return len >= 0 && (size_t)len < sizeof expectedUrl && !strcmp(url, expectedUrl);
}

static int hex_val(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
int upd_sha_match(const char *got, const char *want) {
  if (!got || !want)
    return 0;
  for (int i = 0; i < 64; i++) {
    int g = hex_val(got[i]), w = hex_val(want[i]);
    if (g < 0 || w < 0 || g != w)
      return 0;
  }
  return !got[64] && !want[64];
}

static int is_app(const char *s) {
  size_t l = strlen(s);
  return l > 4 && s[0] != '.' && !strcmp(s + l - 4, ".app");
}
int upd_pick_app(const char *const *names, int n, const char *prefer, char *out, size_t cap) {
  int found = -1, count = 0;
  for (int i = 0; i < n; i++)
    if (names[i] && is_app(names[i])) {
      count++;
      if (found < 0 || (prefer && !strcmp(names[i], prefer)))
        found = i;
    }
  if (!count || (count > 1 && !(prefer && !strcmp(names[found], prefer))) || strlen(names[found]) >= cap)
    return 0;
  snprintf(out, cap, "%s", names[found]);
  return 1;
}

int upd_bundle_blocker(const char *path, int readOnly, int writable) {
  size_t l = path ? strlen(path) : 0;
  if (l < 6 || path[0] != '/' || strcmp(path + l - 4, ".app"))
    return UPD_BLOCK_NOT_APP;
  if (strstr(path, "/AppTranslocation/"))
    return UPD_BLOCK_TEMPORARY;
  if (readOnly)
    return UPD_BLOCK_READONLY;
  return writable ? UPD_BLOCK_NONE : UPD_BLOCK_FOLDER;
}

int upd_bundle_refusal(const char *runId, const char *runVer, const char *newId, const char *newVer,
                       const char *offeredVer) {
  if (!runId || !newId || !*runId || strcmp(runId, newId))
    return UPD_REFUSE_ID;
  if (!newVer || !*newVer || upd_ver_cmp(newVer, runVer) <= 0)
    return UPD_REFUSE_NOT_NEWER;
  if (offeredVer && *offeredVer && upd_ver_cmp(newVer, offeredVer) < 0)
    return UPD_REFUSE_OFFERED;
  return UPD_REFUSE_NONE;
}

int upd_sideload_url(const char *scheme, const char *ipaUrl, char *out, size_t cap) {
  if (!scheme || !*scheme || !ipaUrl || strncmp(ipaUrl, releasePath, sizeof releasePath - 1))
    return 0;
  const char *tag = ipaUrl + sizeof releasePath - 1;
  size_t l = strlen(ipaUrl), tagLen = strcspn(tag, "/");
  if (l > 1000 || !tagLen || tag[tagLen] != '/' ||
      tag[strspn(tag, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~/")] ||
      (tag[0] == '.' && (tagLen == 1 || (tagLen == 2 && tag[1] == '.'))))
    return 0;
  const char *asset = tag + tagLen + 1;
  if (strlen(asset) <= 4 || strchr(asset, '/') || strcmp(ipaUrl + l - 4, ".ipa"))
    return 0;
  size_t o = (size_t)snprintf(out, cap, "%s://install?url=", scheme);
  if (o >= cap)
    return 0;
  for (const char *p = ipaUrl; *p; p++) {
    unsigned char c = (unsigned char)*p;
    int plain = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '.' ||
                c == '_' || c == '~';
    if (o + (plain ? 1 : 3) >= cap)
      return 0;
    if (plain)
      out[o++] = (char)c;
    else
      o += (size_t)snprintf(out + o, cap - o, "%%%02X", c);
  }
  out[o] = 0;
  return 1;
}

void upd_safe_name(const char *ver, char *out, size_t cap) {
  size_t o = 0;
  for (const char *p = ver ? ver : ""; *p && o + 1 < cap; p++)
    if ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '.' || *p == '-')
      out[o++] = *p;
  out[o] = 0;
  if (!o)
    snprintf(out, cap, "0");
}
