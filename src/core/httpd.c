#include "core/httpd.h"
#include "core/guide_ai.h"
#include "core/phone_gemini_js.h"
#include "sbcrypto.h"
#include "core/collections.h"
#include "core/app.h"
#include "core/i18n.h"
#include "core/applog.h"
#include "core/tvprobe.h"
#include "core/diag.h"
#include "platform/plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <poll.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0 /* the Mac: SO_NOSIGPIPE on each socket instead */
#endif
#define IDLE_SEC (15 * 60)
#define MAX_REQ 4096 /* a request line and its headers; anything longer is not one of ours */
#define MAX_CONN 8
#define MAX_PENDING 24
#define MAX_UPLOAD 2
#ifndef HTTPD_READ_SECONDS
#define HTTPD_READ_SECONDS 3.0
#endif

typedef struct {
  int fd, uploading;
  double deadline;
  size_t got, bodyAt, methodEnd, targetEnd;
  long contentLength;
  char bytes[MAX_REQ + 1];
} HttpRequest;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int alive, nconn, nupload;
typedef enum { PHONE_SEARCH, PHONE_TMDB, PHONE_TRAKT, PHONE_COLLECTIONS, PHONE_LOGS, PHONE_REPORT, PHONE_GEMINI, PHONE_COUNT } Phone;
#define PHONE_TOKEN_LEN 32
static struct {
  char token[PHONE_TOKEN_LEN + 1];
  double deadline;
  char *snapshot;
} shares[PHONE_COUNT];
static const char *const phonePages[] = { "", "/tmdb", "/trakt", "/collections", "/logs", "/tvprobe", "/gemini" };
static const struct {
  const char *suffix;
  Phone purpose;
  int post;
} phoneActions[] = {
  { "/q", PHONE_SEARCH, 0 },
  { "/tmdb/set", PHONE_TMDB, 1 },
  { "/trakt/set", PHONE_TRAKT, 1 },
  { "/gemini/set", PHONE_GEMINI, 1 },
  { "/collections/set", PHONE_COLLECTIONS, 1 },
  { "/collections/clear", PHONE_COLLECTIONS, 1 },
};
static struct {
  int seq;
  char text[400];
} typed;
static unsigned hits;
/* Only the QR code carries the random encryption key. The phone submits
   hex(IV | ciphertext | tag) and the token in the path authenticates the pairing as AAD.
   As the page itself uses HTTP, use a trusted network. */
static struct {
  unsigned char secret[32];
  char pending[GUIDE_KEY_CAP];
  double expires;
} gemini;
static void wipe(void *p, size_t n) {
  volatile unsigned char *b = p;
  while (n--)
    *b++ = 0;
}
static int (*keyFn)(const char *key), (*traktFn)(const char *key);

/* the pages speak the app's language: its translations of these, taken when a screen asks for the server
   (the server thread never reads the dictionaries, which a language change rebuilds) */
static const char *PK[] = {
  "Search on TV",
  "Search on your TV",
  "What you type or dictate appears on the TV.",
  "Film or series",
  "Sent",
  "Can\xe2\x80\x99t reach the TV",
  "Titles and descriptions",
  "Titles and descriptions in your language",
  "Paste your TMDB API key (or API Read Access Token). Get one at",
  "It stays on your TV.",
  "API key",
  "Save",
  "Checking\xe2\x80\xa6",
  "Saved. You can close this page.",
  "TMDB didn\xe2\x80\x99t accept this key.",
  ("TMDB didn\xe2\x80\x99t answer the TV. Some internet providers block it: try again in a moment, or change the DNS "
   "server in the TV\xe2\x80\x99s network settings."),
  "Ratings and reviews",
  "Ratings and reviews from Trakt",
  "Paste your Trakt Client ID. To get one:",
  "open",
  "sign in, then Settings \xe2\x80\xba Your API Apps \xe2\x80\xba New Application. Any name; as the redirect URI paste",
  "then Save and copy the Client ID.",
  "Client ID",
  "Trakt didn\xe2\x80\x99t accept this id.",
  "The TV could not reach Trakt. Try again in a moment.",
  "The TV could not save the Trakt Client ID.",
  "Gemini API key",
  "Paste a key from Google AI Studio. Use this page only on a trusted network.",
  "Open Google AI Studio",
  "Send to TV",
  "Sent. Confirm on your TV.",
  "Scan a new code on the TV and try again.",
  "Check the key and try again.",
  "Collections",
  "Pick a Nuvio collections export, or paste it. It stays on your TV.",
  "Import",
  "Remove",
  "Removed",
  "That is not a collections export"
};
#define NPK (int)(sizeof PK / sizeof PK[0])
static struct {
  char lang[8];
  int rtl;
  char *t[NPK];
} str;

static double mono(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}
static int make_token(char token[PHONE_TOKEN_LEN + 1]) {
  unsigned char bytes[PHONE_TOKEN_LEN / 2];
  if (!plat_random(bytes, sizeof bytes))
    return 0;
  for (size_t i = 0; i < sizeof bytes; i++)
    snprintf(token + 2 * i, 3, "%02x", bytes[i]);
  return 1;
}

static int phone_valid(Phone purpose, const char *token) { /* mu held; the caller checked the length */
  if (shares[purpose].deadline <= mono() || !shares[purpose].token[0])
    return 0;
  unsigned diff = 0;
  for (size_t i = 0; i < PHONE_TOKEN_LEN; i++)
    diff |= (unsigned char)shares[purpose].token[i] ^ (unsigned char)token[i];
  return !diff;
}

static int phone_route(const char *rest, int post) {
  if (!post)
    for (int i = 0; i < PHONE_COUNT; i++)
      if (!strcmp(phonePages[i], rest))
        return i;
  for (size_t i = 0; i < sizeof phoneActions / sizeof phoneActions[0]; i++)
    if (post == phoneActions[i].post && !strcmp(phoneActions[i].suffix, rest))
      return phoneActions[i].purpose;
  return -1;
}

static void clear_share(Phone purpose) { /* mu held */
  if (purpose == PHONE_GEMINI)
    wipe(&gemini, sizeof gemini);
  shares[purpose].token[0] = 0;
  shares[purpose].deadline = 0;
  free(shares[purpose].snapshot);
  shares[purpose].snapshot = NULL;
}
static void take_strings(void) {
  pthread_mutex_lock(&mu);
  snprintf(str.lang, sizeof str.lang, "%s", i18n_lang());
  str.rtl = i18n_rtl();
  for (int i = 0; i < NPK; i++) {
    free(str.t[i]);
    const char *v = T(PK[i]);
    size_t n = strlen(v);
    if (n > 300 * 4)
      n = 300 * 4;
    str.t[i] = malloc(n + 1);
    if (!str.t[i])
      continue;
    memcpy(str.t[i], v, n);
    str.t[i][n] = 0;
  }
  pthread_mutex_unlock(&mu);
}
static const char *pt(const char *k) {
  for (int i = 0; i < NPK; i++)
    if (!strcmp(PK[i], k))
      return str.t[i] && *str.t[i] ? str.t[i] : k;
  return k;
}

/* ---- a growing text buffer ---------------------------------------------------------------------- */
typedef struct {
  char *p;
  size_t n, cap;
} Buf;
static void b_put(Buf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    b->cap = (b->n + n + 1) * 2;
    b->p = realloc(b->p, b->cap);
  }
  memcpy(b->p + b->n, s, n);
  b->n += n;
  b->p[b->n] = 0;
}
static void b_s(Buf *b, const char *s) {
  b_put(b, s, strlen(s));
}
static void hx(Buf *b, const char *s) { /* HTML text and attributes */
  for (; *s; s++) {
    switch (*s) {
    case '&':
      b_s(b, "&amp;");
      break;
    case '<':
      b_s(b, "&lt;");
      break;
    case '>':
      b_s(b, "&gt;");
      break;
    case '"':
      b_s(b, "&quot;");
      break;
    default:
      b_put(b, s, 1);
    }
  }
}
static void js(Buf *b, const char *s) { /* a JavaScript string literal; "<" escaped so no text can close the script */
  b_s(b, "\"");
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    char e[8];
    if (c == '"' || c == '\\') {
      e[0] = '\\';
      e[1] = (char)c;
      b_put(b, e, 2);
    } else if (c == '<')
      b_s(b, "\\u003c");
    else if (c < 0x20) {
      snprintf(e, sizeof e, "\\u%04x", c);
      b_s(b, e);
    } else
      b_put(b, s, 1);
  }
  b_s(b, "\"");
}

/* ---- the pages (as the helper served them) ----------------------------------------------------- */
static void head(Buf *b, const char *title) {
  b_s(b, "<!doctype html><html lang=\"");
  hx(b, str.lang);
  b_s(b, "\" dir=\"");
  b_s(b, str.rtl ? "rtl" : "ltr");
  b_s(b, "\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">");
  /* the page in the app's accent (the colour chosen in Settings) */
  char acc[8], acc2[8], accR[24];
  snprintf(acc, sizeof acc, "#%06x", (unsigned)(ACC & 0xffffff));
  snprintf(acc2, sizeof acc2, "#%06x", (unsigned)(ACC2 & 0xffffff));
  snprintf(accR, sizeof accR, "%u,%u,%u", (unsigned)((ACC >> 16) & 255), (unsigned)((ACC >> 8) & 255),
           (unsigned)(ACC & 255));
  b_s(b, "<title>");
  hx(b, title);
  b_s(b, "</title><style>:root{--a:");
  b_s(b, acc);
  b_s(b, ";--a2:");
  b_s(b, acc2);
  b_s(b, ";--ar:");
  b_s(b, accR);
  b_s(b,
      "}body{margin:0;background:#0c0b11;color:#fff;font:17px -apple-system,Segoe UI,Roboto,\"Noto Sans Arabic\",Tahoma,sans-serif;display:flex;flex-direction:column;align-items:center;padding:52px 20px;text-align:center}"
      "h1{font-size:22px;margin:0 0 6px}p{margin:0 0 24px;color:#a9a3c0;max-width:520px;line-height:1.5}a{color:var(--a2)}input{width:100%;max-width:520px;box-sizing:border-box;font-size:19px;padding:16px 18px;border-radius:14px;border:2px solid var(--a);background:#16131f;color:#fff;outline:none}"
      "button{margin-top:14px;font-size:18px;font-weight:700;padding:14px 34px;border:0;border-radius:14px;background:var(--a);color:#fff}small{margin-top:14px;color:#a9a3c0}"
      /* the TV's two soft glows behind the page, slowly turning; sending, they sweep up towards the TV */
      "body{position:relative;overflow-x:hidden;min-height:100vh;box-sizing:border-box}body>*{position:relative;z-index:1}"
      ".g{position:fixed;z-index:0;width:120vmax;height:95vmax;border-radius:50%;pointer-events:none;background:radial-gradient(closest-side,rgba(var(--ar),.42),rgba(var(--ar),0));will-change:transform}"
      "#g1{left:-62vmax;top:-48vmax;animation:o1 70s linear infinite}#g2{right:-62vmax;bottom:-48vmax;opacity:.8;animation:o2 90s linear infinite}"
      "@keyframes o1{0%{transform:rotate(0) translate(6vmax,0)}100%{transform:rotate(360deg) translate(6vmax,0)}}@keyframes o2{0%{transform:rotate(0) translate(-6vmax,0)}100%{transform:rotate(-360deg) translate(-6vmax,0)}}"
      "#w{position:fixed;inset:0;z-index:0;pointer-events:none}"
      ".go #w{animation:up .7s cubic-bezier(.3,.7,.3,1)}@keyframes up{0%{transform:none;opacity:1}45%{transform:translateY(-14vh) scale(1.06);opacity:.55}100%{transform:none;opacity:1}}"
      "</style></head><body><div id=\"w\"><div class=\"g\" id=\"g1\"></div><div class=\"g\" id=\"g2\"></div></div>");
}
static void search_page(Buf *b) {
  head(b, pt("Search on TV"));
  b_s(b, "<h1>");
  hx(b, pt("Search on your TV"));
  b_s(b, "</h1><p>");
  hx(b, pt("What you type or dictate appears on the TV."));
  b_s(b, "</p>");
  b_s(b, "<input id=\"q\" inputmode=\"search\" enterkeyhint=\"search\" autofocus autocomplete=\"off\" placeholder=\"");
  hx(b, pt("Film or series"));
  b_s(b,
      "\"><small id=\"s\"></small><script>"
      "var q=document.getElementById(\"q\"),s=document.getElementById(\"s\"),t=null,composing=false;function send(){var x=new XMLHttpRequest();x.open(\"GET\",location.pathname+\"/q?text=\"+encodeURIComponent(q.value));"
      "var d=document.body;d.classList.remove(\"go\");void d.offsetWidth;d.classList.add(\"go\");" /* the glows sweep up
                                                                                                      towards the TV */
      "x.onload=function(){s.textContent=");
  js(b, pt("Sent"));
  b_s(b, ";};x.onerror=function(){s.textContent=");
  js(b, pt("Can\xe2\x80\x99t reach the TV"));
  b_s(b,
      ";};x.send();}"
      "setTimeout(function(){document.body.classList.add(\"go\");},250);" /* opened: the glows sweep up once, towards
                                                                             the TV */
      "function queue(){clearTimeout(t);if(!composing)t=setTimeout(send,250);}"
      "q.addEventListener(\"compositionstart\",function(){composing=true;clearTimeout(t);});"
      "q.addEventListener(\"compositionend\",function(){composing=false;queue();});"
      "q.addEventListener(\"input\",function(e){if(!e.isComposing)queue();});"
      "q.addEventListener(\"keydown\",function(e){if(e.key===\"Enter\"&&!composing&&!e.isComposing&&e.keyCode!==229){clearTimeout(t);send();q.blur();}});</script></body></html>");
}
static void gemini_page(Buf *b) {
  head(b, pt("Gemini API key"));
  b_s(b, "<h1>");
  hx(b, pt("Gemini API key"));
  b_s(b, "</h1><p>");
  hx(b, pt("Paste a key from Google AI Studio. Use this page only on a trusted network."));
  b_s(b, "<br><a href=\"https://aistudio.google.com/apikey\" target=\"_blank\" rel=\"noreferrer noopener\">");
  hx(b, pt("Open Google AI Studio"));
  b_s(b, "</a></p><form id=\"setup\" autocomplete=\"off\" style=\"width:100%;max-width:520px\">"
         "<input id=\"key\" dir=\"ltr\" type=\"password\" required autocomplete=\"off\" "
         "autocorrect=\"off\" autocapitalize=\"off\" spellcheck=\"false\" aria-label=\"");
  hx(b, pt("Gemini API key"));
  b_s(b, "\" placeholder=\"");
  hx(b, pt("API key"));
  b_s(b, "\"><button disabled type=\"submit\" id=\"send\">");
  hx(b, pt("Send to TV"));
  b_s(b, "</button></form><small role=\"status\" id=\"status\" data-sent=\"");
  hx(b, pt("Sent. Confirm on your TV."));
  b_s(b, "\" data-expired=\"");
  hx(b, pt("Scan a new code on the TV and try again."));
  b_s(b, "\" data-invalid=\"");
  hx(b, pt("Check the key and try again."));
  b_s(b, "\" data-busy=\"");
  hx(b, pt("Checking…"));
  b_s(b, "\"></small><script>");
  b_s(b, phoneGeminiJS);
  b_s(b, "</script></body></html>");
}
static void tmdb_page(Buf *b) {
  head(b, pt("Titles and descriptions"));
  b_s(b, "<h1>");
  hx(b, pt("Titles and descriptions in your language"));
  b_s(b, "</h1><p>");
  hx(b, pt("Paste your TMDB API key (or API Read Access Token). Get one at"));
  b_s(b,
      " <a href=\"https://www.themoviedb.org/settings/api\" target=\"_blank\" rel=\"noopener\" dir=\"ltr\">themoviedb.org/settings/api</a>. ");
  hx(b, pt("It stays on your TV."));
  b_s(b, "</p>");
  b_s(b, "<input id=\"k\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"");
  hx(b, pt("API key"));
  b_s(b, "\"><button id=\"b\">");
  hx(b, pt("Save"));
  b_s(b,
      "</button><small id=\"s\"></small><script>"
      "var k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent=");
  js(b, pt("Checking\xe2\x80\xa6"));
  b_s(b,
      ";var x=new XMLHttpRequest();"
      "x.open(\"POST\",location.pathname+\"/set\");x.onload=function(){s.textContent=x.status===204?");
  js(b, pt("Saved. You can close this page."));
  b_s(b, ":x.status===503?");
  js(b, pt("TMDB didn\xe2\x80\x99t answer the TV. Some internet providers block it: try again in a moment, or change "
           "the DNS server in the TV\xe2\x80\x99s network settings."));
  b_s(b, ":");
  js(b, pt("TMDB didn\xe2\x80\x99t accept this key."));
  b_s(b, ";};"
         "x.onerror=function(){s.textContent=");
  js(b, pt("Can\xe2\x80\x99t reach the TV"));
  b_s(b, ";};x.send(k.value.trim());};</script></body></html>");
}
static void trakt_page(Buf *b) {
  head(b, pt("Ratings and reviews"));
  b_s(b, "<h1>");
  hx(b, pt("Ratings and reviews from Trakt"));
  b_s(b, "</h1><p>");
  hx(b, pt("Paste your Trakt Client ID. To get one:"));
  b_s(b, " ");
  hx(b, pt("open"));
  b_s(b,
      " <a href=\"https://trakt.tv/oauth/applications/new\" target=\"_blank\" rel=\"noopener\" dir=\"ltr\">trakt.tv/oauth/applications</a>, ");
  hx(b,
     pt("sign in, then Settings \xe2\x80\xba Your API Apps \xe2\x80\xba New Application. Any name; as the redirect URI paste"));
  b_s(b, " <code dir=\"ltr\">urn:ietf:wg:oauth:2.0:oob</code>, ");
  hx(b, pt("then Save and copy the Client ID."));
  b_s(b, " ");
  hx(b, pt("It stays on your TV."));
  b_s(b, "</p>");
  b_s(b, "<input id=\"k\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"");
  hx(b, pt("Client ID"));
  b_s(b, "\"><button id=\"b\">");
  hx(b, pt("Save"));
  b_s(b,
      "</button><small id=\"s\"></small><script>"
      "var k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent=");
  js(b, pt("Checking\xe2\x80\xa6"));
  b_s(b,
      ";var x=new XMLHttpRequest();"
      "x.open(\"POST\",location.pathname+\"/set\");x.onload=function(){s.textContent=x.status===204?");
  js(b, pt("Saved. You can close this page."));
  b_s(b, ":x.status===503?");
  js(b, pt("The TV could not reach Trakt. Try again in a moment."));
  b_s(b, ":x.status===507?");
  js(b, pt("The TV could not save the Trakt Client ID."));
  b_s(b, ":");
  js(b, pt("Trakt didn\xe2\x80\x99t accept this id."));
  b_s(b, ";};"
         "x.onerror=function(){s.textContent=");
  js(b, pt("Can\xe2\x80\x99t reach the TV"));
  b_s(b, ";};x.send(k.value.trim());};</script></body></html>");
}

/* Collections: paste an export or pick its file; it is checked here, and the main thread takes it in */
static void col_page(Buf *b) {
  head(b, pt("Collections"));
  b_s(b, "<h1>");
  hx(b, pt("Collections"));
  b_s(b, "</h1><p>");
  hx(b, pt("Pick a Nuvio collections export, or paste it. It stays on your TV."));
  b_s(b, "</p>");
  b_s(b,
      "<input id=\"f\" type=\"file\" accept=\".json,application/json,text/plain\"><textarea id=\"t\" rows=\"6\" dir=\"ltr\" autocomplete=\"off\" spellcheck=\"false\" style=\"width:100%;box-sizing:border-box\"></textarea><button id=\"b\">");
  hx(b, pt("Import"));
  b_s(b, "</button> <button id=\"r\">");
  hx(b, pt("Remove"));
  b_s(b,
      "</button><small id=\"s\"></small><script>"
      "var t=document.getElementById(\"t\"),s=document.getElementById(\"s\"),p=location.pathname;function send(v){s.textContent=");
  js(b, pt("Checking\xe2\x80\xa6"));
  b_s(b, ";var x=new XMLHttpRequest();x.open(\"POST\",p+\"/set\");x.setRequestHeader(\"Content-Type\",\"text/plain\");"
         "x.onload=function(){s.textContent=x.status===204?");
  js(b, pt("Saved. You can close this page."));
  b_s(b, ":");
  js(b, pt("That is not a collections export"));
  b_s(b, ";};x.onerror=function(){s.textContent=");
  js(b, pt("Can\xe2\x80\x99t reach the TV"));
  b_s(b,
      ";};x.send(v);}"
      "document.getElementById(\"f\").onchange=function(e){var r=new FileReader();r.onload=function(){send(r.result);};if(e.target.files[0])r.readAsText(e.target.files[0]);};"
      "document.getElementById(\"b\").onclick=function(){send(t.value);};document.getElementById(\"r\").onclick=function(){var x=new XMLHttpRequest();x.open(\"POST\",p+\"/clear\");x.onload=function(){s.textContent=");
  js(b, pt("Removed"));
  b_s(b, ";};x.send();};</script></body></html>");
}
static void reply(int fd, int code, const char *extra, const char *body, size_t blen);
static char *colPend; /* (under mu) the export waiting for the main thread; "" = remove them */
/* deep nesting would run this thread's small stack out while parsing: an export is only a few levels deep */
static int too_deep(const char *s) {
  int d = 0, q = 0;
  for (; *s; s++) {
    if (q) {
      if (*s == '\\' && s[1])
        s++;
      else if (*s == '"')
        q = 0;
    } else if (*s == '"')
      q = 1;
    else if (*s == '[' || *s == '{') {
      if (++d > 16)
        return 1;
    } else if (*s == ']' || *s == '}')
      d--;
  }
  return 0;
}
static int wait_socket(int fd, short events, double deadline) {
  for (;;) {
    double ms = 1000 * (deadline - mono());
    if (ms <= 0)
      return 0;
    struct pollfd p = { fd, events, 0 };
    int ready = poll(&p, 1, (int)ms + 1);
    if (ready > 0)
      return (p.revents & events) && mono() < deadline;
    if (!ready || errno != EINTR)
      return 0;
  }
}
/* Finish a single text upload within the original request deadline, including bytes read with the headers. */
static int read_body(const HttpRequest *request, char *out, size_t cap) {
  if (request->contentLength <= 0 || (size_t)request->contentLength >= cap)
    return 0;
  size_t want = (size_t)request->contentLength, n = request->got - request->bodyAt;
  if (n > want)
    return 0;
  memcpy(out, request->bytes + request->bodyAt, n);
  while (n < want && wait_socket(request->fd, POLLIN, request->deadline)) {
    ssize_t r = recv(request->fd, out + n, want - n, MSG_DONTWAIT);
    if (r < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
      continue;
    if (r <= 0)
      return 0;
    n += (size_t)r;
  }
  out[n] = 0;
  return n == want && !memchr(out, 0, n);
}
/* An upload can finish after Back, a profile switch, or a new scan.
   Validate against the still-active link after reading the entire body. */
static int gemini_upload(const HttpRequest *request, const char *token) {
  unsigned char packet[12 + GUIDE_KEY_CAP - 1 + 16];
  char hex[2 * sizeof packet + 1];
  if (!read_body(request, hex, sizeof hex))
    return 400;
  size_t len = strlen(hex);
  if (len < 2 * (12 + 20 + 16) || len % 2 || strspn(hex, "0123456789abcdef") != len)
    return 400;
  for (size_t i = 0; i < len / 2; i++) {
    unsigned hi = hex[2 * i], lo = hex[2 * i + 1];
    packet[i] = (unsigned char)(((hi <= '9' ? hi - '0' : hi - 'a' + 10) << 4) |
                               (lo <= '9' ? lo - '0' : lo - 'a' + 10));
  }
  size_t n = len / 2 - 12 - 16;
  int status = 404;
  pthread_mutex_lock(&mu);
  if (phone_valid(PHONE_GEMINI, token)) {
    unsigned char key[GUIDE_KEY_CAP] = { 0 };
    status = 400;
    if (sbc_gcm_decrypt(gemini.secret, 256, packet, (const unsigned char *)token, PHONE_TOKEN_LEN,
                        packet + 12, n, packet + 12 + n, key) &&
        !memchr(key, 0, n) && guide_valid_key((const char *)key)) {
      memcpy(gemini.pending, key, n + 1);
      wipe(gemini.secret, sizeof gemini.secret);
      shares[PHONE_GEMINI].token[0] = 0; /* no second submission, even while confirmation is open */
      status = 204;
    }
    wipe(key, sizeof key);
  }
  pthread_mutex_unlock(&mu);
  return status;
}
double httpd_pairing_time(void) { return mono(); }
void httpd_gemini_cancel(void) {
  pthread_mutex_lock(&mu);
  clear_share(PHONE_GEMINI);
  pthread_mutex_unlock(&mu);
}
int httpd_gemini_take(char *key, size_t cap) {
  int result = 0;
  pthread_mutex_lock(&mu);
  if (gemini.expires <= mono() || cap < sizeof gemini.pending) {
    result = -1;
  } else if (gemini.pending[0]) {
    memcpy(key, gemini.pending, sizeof gemini.pending);
    result = 1;
  }
  if (result)
    clear_share(PHONE_GEMINI);
  pthread_mutex_unlock(&mu);
  return result;
}
static void col_set(const HttpRequest *request, const char *token) {
  int fd = request->fd;
  long want = request->contentLength;
  if (want <= 0 || want > COL_MAX_BYTES) {
    reply(fd, want > 0 ? 413 : 400, NULL, NULL, 0);
    return;
  }
  char *t = malloc((size_t)want + 1);
  if (!t) {
    reply(fd, 500, NULL, NULL, 0);
    return;
  }
  ColSet s = { 0 };
  int ok = read_body(request, t, (size_t)want + 1) && !too_deep(t) && col_parse_text(t, &s) > 0;
  col_free(&s);
  if (!ok) {
    free(t);
    reply(fd, 400, NULL, NULL, 0);
    return;
  }
  pthread_mutex_lock(&mu);
  if (!phone_valid(PHONE_COLLECTIONS, token)) {
    pthread_mutex_unlock(&mu);
    free(t);
    reply(fd, 404, NULL, NULL, 0);
    return;
  }
  free(colPend);
  colPend = t;
  pthread_mutex_unlock(&mu);
  reply(fd, 204, NULL, NULL, 0);
}
char *httpd_take_collections(void) {
  pthread_mutex_lock(&mu);
  char *t = colPend;
  colPend = NULL;
  pthread_mutex_unlock(&mu);
  return t;
}

/* ---- requests ------------------------------------------------------------------------------------ */
static int sendall(int fd, const char *p, size_t n, double deadline) {
  while (n && wait_socket(fd, POLLOUT, deadline)) {
    ssize_t w = send(fd, p, n, MSG_NOSIGNAL | MSG_DONTWAIT);
    if (w <= 0) {
      if (w < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
        continue;
      return 0;
    }
    p += w;
    n -= (size_t)w;
  }
  return n == 0;
}
static void reply(int fd, int code, const char *extra, const char *body, size_t blen) {
  const char *st = code == 200   ? "OK"
                   : code == 204 ? "No Content"
                   : code == 302 ? "Found"
                   : code == 400 ? "Bad Request"
                   : code == 404 ? "Not Found"
                                 : "Error";
  char h[1024];
  int n = snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\n%s%sContent-Length: %zu\r\nConnection: close\r\n\r\n", code, st,
                   code == 404 ? "" : "Cache-Control: no-store\r\n", extra ? extra : "", body ? blen : 0);
  double deadline = mono() + 2;
  if (n > 0 && n < (int)sizeof h && sendall(fd, h, (size_t)n, deadline) && body && blen)
    sendall(fd, body, blen, deadline);
}
static int hexv(int c) {
  return c >= '0' && c <= '9'   ? c - '0'
         : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                : -1;
}
/* one query parameter, decoded as a form value ('+' is a space); "" when absent */
static void qparam(const char *q, const char *name, char *out, size_t cap) {
  size_t nl = strlen(name), o = 0;
  out[0] = 0;
  while (q && *q) {
    const char *amp = strchr(q, '&'), *end = amp ? amp : q + strlen(q);
    if ((size_t)(end - q) > nl && !strncmp(q, name, nl) && q[nl] == '=') {
      for (const char *s = q + nl + 1; s < end && o + 1 < cap; s++) {
        if (*s == '+')
          out[o++] = ' ';
        else if (*s == '%' && s + 2 < end && hexv(s[1]) >= 0 && hexv(s[2]) >= 0) {
          out[o++] = (char)(hexv(s[1]) * 16 + hexv(s[2]));
          s += 2;
        } else
          out[o++] = *s;
      }
      out[o] = 0;
      return;
    }
    q = amp ? amp + 1 : NULL;
  }
}
/* what the phone typed, as the helper kept it: 80 characters at most, control characters and <> as spaces,
   broken UTF-8 dropped */
static void clean_text(const char *in, char *out, size_t cap) {
  size_t o = 0;
  int units = 0;
  const unsigned char *s = (const unsigned char *)in;
  while (*s && units < 80) {
    unsigned c = *s;
    int n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0, ok = n > 0;
    for (int i = 1; ok && i < n; i++)
      if ((s[i] & 0xc0) != 0x80)
        ok = 0;
    if (!ok) {
      s++;
      continue;
    }
    if (o + n + 1 > cap)
      break;
    if (n == 1 && (c < 0x20 || c == '<' || c == '>'))
      out[o++] = ' ';
    else {
      memcpy(out + o, s, n);
      o += n;
    }
    units += n == 4 ? 2 : 1;
    s += n;
  }
  out[o] = 0;
}
static int header_token(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
         (c && strchr("!#$%&'*+-.^_`|~", c));
}
static int parse_headers(HttpRequest *request, const char *end) {
  const char *start = request->bytes, *line = strstr(start, "\r\n");
  const char *methodEnd = strchr(start, ' ');
  if (!line || !methodEnd || methodEnd == start || methodEnd >= line)
    return 0;
  for (const char *p = start; p < methodEnd; p++)
    if (!header_token((unsigned char)*p))
      return 0;
  const char *target = methodEnd + 1, *targetEnd = strchr(target, ' ');
  if (target[0] != '/' || !targetEnd || line - targetEnd != 9 ||
      (memcmp(targetEnd + 1, "HTTP/1.1", 8) && memcmp(targetEnd + 1, "HTTP/1.0", 8)))
    return 0;
  for (const unsigned char *p = (const unsigned char *)target; p < (const unsigned char *)targetEnd; p++)
    if (*p <= 0x20 || *p == 0x7f)
      return 0;
  request->methodEnd = (size_t)(methodEnd - start);
  request->targetEnd = (size_t)(targetEnd - start);
  request->bodyAt = (size_t)(end - start) + 4;

  int hasLength = 0;
  for (const char *p = line + 2; p < end;) {
    const char *eol = strstr(p, "\r\n"), *colon = strchr(p, ':');
    if (!eol || !colon || p == colon || colon >= eol)
      return 0;
    for (const char *name = p; name < colon; name++)
      if (!header_token((unsigned char)*name))
        return 0;
    for (const unsigned char *v = (const unsigned char *)colon + 1; v < (const unsigned char *)eol; v++)
      if ((*v < ' ' && *v != '\t') || *v == 0x7f)
        return 0;
    size_t nameLen = (size_t)(colon - p);
    if (nameLen == 17 && !strncasecmp(p, "Transfer-Encoding", nameLen))
      return 0;
    if (nameLen == 14 && !strncasecmp(p, "Content-Length", nameLen)) {
      if (hasLength++)
        return 0;
      const char *v = colon + 1;
      while (*v == ' ' || *v == '\t')
        v++;
      const char *digit = v;
      for (; v < eol && *v >= '0' && *v <= '9'; v++)
        if (request->contentLength <= COL_MAX_BYTES)
          request->contentLength = request->contentLength * 10 + *v - '0';
      if (v == digit)
        return 0;
      while (*v == ' ' || *v == '\t')
        v++;
      if (v != eol)
        return 0;
    }
    p = eol + 2;
  }
  request->uploading = request->contentLength > 0 && !strncmp(start, "POST ", 5);
  return 1;
}

/* The listener owns incomplete headers. Only validated requests are handed to workers. */
static int read_headers(HttpRequest *request) {
  if (mono() >= request->deadline)
    return -1;
  char *bytes = request->bytes;
  ssize_t n = recv(request->fd, bytes + request->got, MAX_REQ - request->got, MSG_DONTWAIT);
  if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
    return 0;
  if (n <= 0)
    return -1;
  request->got += (size_t)n;
  bytes[request->got] = 0;
  const char *end = strstr(bytes, "\r\n\r\n");
  if (end)
    return parse_headers(request, end) ? 1 : -1;
  return request->got == MAX_REQ || memchr(bytes, 0, request->got) ? -1 : 0;
}
static void handle(HttpRequest *request) {
  if (mono() >= request->deadline)
    return;
  int fd = request->fd;
  char *req = request->bytes;
  int post = !strncmp(req, "POST ", 5);
  char *sp1 = req + request->methodEnd, *sp2 = req + request->targetEnd;
#if SB_WEBOS || SB_PREVIEW || defined(SB_DIAG_TEST)
  if (!strncmp(sp1 + 1, "/d/", 3)) {
    *sp1 = *sp2 = 0;
    char *target = sp1 + 1, *query = strchr(target, '?');
    if (query)
      *query++ = 0;
    struct sockaddr_in peer;
    socklen_t len = sizeof peer;
    uint32_t ip = !getpeername(fd, (struct sockaddr *)&peer, &len) && peer.sin_family == AF_INET
                      ? ntohl(peer.sin_addr.s_addr)
                      : 0;
    const char *type;
    char *body;
    int code = diag_route(ip, req, target, query, &type, &body);
    char headers[200];
    snprintf(headers, sizeof headers, "%sX-Content-Type-Options: nosniff\r\n%s%s", type,
             code == 404 ? "Cache-Control: no-store\r\n" : "", code == 429 ? "Retry-After: 1\r\n" : "");
    reply(fd, code, headers, body, body ? strlen(body) : 0);
    free(body);
    return;
  }
#endif
  if (strncmp(req, "GET ", 4) && !post) {
    reply(fd, 404, NULL, NULL, 0);
    return;
  }
  *sp2 = 0;
  char *target = sp1 + 1, *q = strchr(target, '?');
  if (q)
    *q++ = 0;
  if (strncmp(target, "/t/", 3) || strlen(target) < 3 + PHONE_TOKEN_LEN) {
    reply(fd, 404, NULL, NULL, 0);
    return;
  }
  const char *token = target + 3, *rest = token + PHONE_TOKEN_LEN;
  int purpose = phone_route(rest, post);
  pthread_mutex_lock(&mu);
  if (purpose < 0 || !phone_valid(purpose, token)) {
    pthread_mutex_unlock(&mu);
    reply(fd, 404, NULL, NULL, 0);
    return;
  }
  if (purpose == PHONE_LOGS || purpose == PHONE_REPORT) {
    char *snapshot = shares[purpose].snapshot ? strdup(shares[purpose].snapshot) : NULL;
    pthread_mutex_unlock(&mu);
    if (purpose == PHONE_LOGS) {
      snapshot = applog_share_read();
      pthread_mutex_lock(&mu);
      int allowed = phone_valid(PHONE_LOGS, token);
      pthread_mutex_unlock(&mu);
      if (!allowed) {
        free(snapshot);
        reply(fd, 404, NULL, NULL, 0);
        return;
      }
    }
    const char *headers = purpose == PHONE_LOGS
        ? "Content-Type: text/plain; charset=utf-8\r\nX-Content-Type-Options: nosniff\r\n"
          "Content-Disposition: inline; filename=\"nuvio-noir-logs.txt\"\r\nCache-Control: no-store\r\n"
        : "Content-Type: text/plain; charset=utf-8\r\nX-Content-Type-Options: nosniff\r\nCache-Control: no-store\r\n";
    const char *body = snapshot ? snapshot : purpose == PHONE_LOGS
        ? "Share logs again on the TV.\n" : "No report is ready yet. Refresh it on the TV and share again.\n";
    reply(fd, 200, headers, body, strlen(body));
    free(snapshot);
    return;
  }
  pthread_mutex_unlock(&mu);
  if (purpose == PHONE_GEMINI && (post || q)) {
    int status = q ? 400 : gemini_upload(request, token);
    reply(fd, status, NULL, NULL, 0);
    return;
  }
  if (!strcmp(rest, "/collections/set")) {
    col_set(request, token);
    return;
  }
  if (!strcmp(rest, "/collections/clear")) {
    char *e = calloc(1, 1);
    int allocated = e != NULL;
    pthread_mutex_lock(&mu);
    int allowed = phone_valid(PHONE_COLLECTIONS, token);
    if (e && allowed) {
      free(colPend);
      colPend = e;
    } else
      free(e);
    pthread_mutex_unlock(&mu);
    reply(fd, !allowed ? 404 : allocated ? 204 : 500, NULL, NULL, 0);
    return;
  }
  if (post && (purpose == PHONE_TMDB || purpose == PHONE_TRAKT)) {
    char key[1024];
    if (q || !read_body(request, key, sizeof key) || !key[strspn(key, " \t\r\n\v\f")]) {
      reply(fd, 400, NULL, NULL, 0);
      return;
    }
    pthread_mutex_lock(&mu);
    int allowed = phone_valid(purpose, token);
    int (*fn)(const char *) = purpose == PHONE_TMDB ? keyFn : traktFn;
    pthread_mutex_unlock(&mu);
    int r = allowed && fn ? fn(key) : 0;
    reply(fd, !allowed ? 404 : r > 0 ? 204 : r == -2 ? 507 : r < 0 ? 503 : 400, NULL, NULL, 0);
    return;
  }
  if (!strcmp(rest, "/q")) {
    char raw[1024], t[400];
    qparam(q, "text", raw, sizeof raw);
    clean_text(raw, t, sizeof t);
    pthread_mutex_lock(&mu);
    int allowed = phone_valid(PHONE_SEARCH, token);
    if (allowed) {
      typed.seq++;
      snprintf(typed.text, sizeof typed.text, "%s", t);
    }
    pthread_mutex_unlock(&mu);
    reply(fd, allowed ? 204 : 404, NULL, NULL, 0);
    return;
  }
  Buf b = { 0 };
  pthread_mutex_lock(&mu);
  hits++; /* a code was opened */
  if (purpose == PHONE_GEMINI)
    gemini_page(&b);
  else if (!strcmp(rest, "/tmdb"))
    tmdb_page(&b);
  else if (!strcmp(rest, "/trakt"))
    trakt_page(&b);
  else if (!strcmp(rest, "/collections"))
    col_page(&b);
  else
    search_page(&b);
  pthread_mutex_unlock(&mu);
  const char *html = purpose == PHONE_GEMINI
      ? "Content-Type: text/html; charset=utf-8\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n"
        "X-Content-Type-Options: nosniff\r\nContent-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; "
        "style-src 'unsafe-inline'; connect-src 'self'; form-action 'none'; base-uri 'none'; frame-ancestors 'none'\r\n"
      : "Content-Type: text/html; charset=utf-8\r\n";
  reply(fd, 200, html, b.p, b.n);
  free(b.p);
}
static void *conn_main(void *arg) {
  HttpRequest *request = arg;
  handle(request);
  shutdown(request->fd, SHUT_WR);
  close(request->fd);
  pthread_mutex_lock(&mu);
  nconn--;
  nupload -= request->uploading;
  pthread_mutex_unlock(&mu);
  free(request);
  return NULL;
}
static int start_request(HttpRequest *request) {
  pthread_mutex_lock(&mu);
  int busy = nconn >= MAX_CONN || (request->uploading && nupload >= MAX_UPLOAD);
  if (!busy) {
    nconn++;
    nupload += request->uploading;
  }
  pthread_mutex_unlock(&mu);
  if (busy)
    return 0;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  pthread_attr_setstacksize(&at, 128 * 1024);
  int ok = !pthread_create(&t, &at, conn_main, request);
  pthread_attr_destroy(&at);
  if (!ok) {
    pthread_mutex_lock(&mu);
    nconn--;
    nupload -= request->uploading;
    pthread_mutex_unlock(&mu);
  }
  return ok;
}
static void drop_request(HttpRequest *request) {
  if (request) {
    close(request->fd);
    free(request);
  }
}
static int listen_on(void) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  fcntl(fd, F_SETFD, FD_CLOEXEC);
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_port = htons(HTTPD_PORT);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
#if SB_PREVIEW
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); /* the preview: this machine only (an open port made macOS ask for network
                                                 access at every new build) */
#endif
  if (fcntl(fd, F_SETFL, O_NONBLOCK) || bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, MAX_PENDING)) {
    close(fd);
    return -1;
  }
  return fd;
}
static void *srv_main(void *arg) {
  int lfd = (int)(size_t)arg;
  HttpRequest *pending[MAX_PENDING] = { 0 };
  for (;;) {
    pthread_mutex_lock(&mu);
    double now = mono();
    int active = 0;
    for (int i = 0; i < PHONE_COUNT; i++)
      if (shares[i].deadline > now)
        active = 1;
      else if (shares[i].token[0] || (i == PHONE_GEMINI && gemini.expires))
        clear_share(i);
    if (!active
#if SB_WEBOS || SB_PREVIEW || defined(SB_DIAG_TEST)
        && !diag_left()
#endif
    ) {
      close(lfd);
      for (int i = 0; i < MAX_PENDING; i++)
        drop_request(pending[i]);
      alive = 0;
      pthread_mutex_unlock(&mu);
      return NULL;
    } /* closed before it says so: a new start can bind again */
    pthread_mutex_unlock(&mu);
    struct pollfd fds[1 + MAX_PENDING] = { { lfd, POLLIN, 0 } };
    int any = 0;
    for (int i = 0; i < MAX_PENDING; i++) {
      fds[i + 1] = (struct pollfd){ pending[i] ? pending[i]->fd : -1, POLLIN, 0 };
      any |= pending[i] != NULL;
    }
    if (poll(fds, 1 + MAX_PENDING, any ? 75 : 500) < 0)
      continue;
    double nowRead = mono();
    int slot = -1, oldest = -1;
    for (int i = 0; i < MAX_PENDING; i++) {
      HttpRequest *r = pending[i];
      if (r) {
        int ready = nowRead >= r->deadline ? -1 : fds[i + 1].revents ? read_headers(r) : 0;
        if (ready) {
          if (ready < 0 || !start_request(r))
            drop_request(r);
          pending[i] = NULL;
        } else if (oldest < 0 || r->deadline < pending[oldest]->deadline) {
          oldest = i;
        }
      }
      if (!pending[i] && slot < 0)
        slot = i;
    }
    if (!(fds[0].revents & POLLIN))
      continue;
    int fd = accept(lfd, NULL, NULL);
    if (fd < 0)
      continue;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    HttpRequest *r = calloc(1, sizeof *r);
    if (!r) {
      close(fd);
      continue;
    }
    r->fd = fd;
    r->deadline = mono() + HTTPD_READ_SECONDS;
    if (slot < 0) {
      slot = oldest;
      drop_request(pending[slot]);
    }
    pending[slot] = r;
  }
}

/* ---- the main thread's side ---------------------------------------------------------------------- */
static int start_listener(void) { /* mu held */
  if (alive)
    return 1;
  int fd = listen_on();
  if (fd < 0) {
    fprintf(stderr, "[httpd] port %d: %s\n", HTTPD_PORT, strerror(errno));
    return 0;
  }
  alive = 1;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  pthread_attr_setstacksize(&at, 128 * 1024);
  int bad = pthread_create(&t, &at, srv_main, (void *)(size_t)fd);
  pthread_attr_destroy(&at);
  if (bad) {
    close(fd);
    alive = 0;
    return 0;
  }
  return 1;
}
void httpd_logs_revoke(void) {
  pthread_mutex_lock(&mu);
  clear_share(PHONE_LOGS);
  pthread_mutex_unlock(&mu);
}

int httpd_search_extend(const char *url) {
  const char *token = strstr(url, "/t/");
  if (!token || strlen(token + 3) != PHONE_TOKEN_LEN)
    return 0;
  pthread_mutex_lock(&mu);
  int ok = alive && phone_valid(PHONE_SEARCH, token + 3);
  if (ok)
    shares[PHONE_SEARCH].deadline = mono() + IDLE_SEC;
  pthread_mutex_unlock(&mu);
  return ok;
}
#if SB_WEBOS || SB_PREVIEW || defined(SB_DIAG_TEST)
int httpd_diag_start(void) {
  pthread_mutex_lock(&mu);
  int ok = start_listener();
  pthread_mutex_unlock(&mu);
  return ok;
}
#endif
/* the first IPv4 address that is up and not the loopback (nor a self-assigned 169.254 one) */
static int lan_ip(char *out, size_t cap, int diagnostics) {
#if SB_PREVIEW
  struct in_addr a = { .s_addr = htonl(INADDR_LOOPBACK) };
  return inet_ntop(AF_INET, &a, out, (socklen_t)cap) != NULL;
#else
  struct ifaddrs *ifs = NULL, *i;
  out[0] = 0;
  if (getifaddrs(&ifs))
    return 0;
  char linkLocal[INET_ADDRSTRLEN] = "";
  for (i = ifs; i && !out[0]; i = i->ifa_next) {
    if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP))
      continue;
    struct in_addr a = ((struct sockaddr_in *)i->ifa_addr)->sin_addr;
    unsigned h = ntohl(a.s_addr);
#if SB_WEBOS || SB_PREVIEW || defined(SB_DIAG_TEST)
    if (diagnostics && !diag_lan_peer(h))
      continue;
#else
    (void)diagnostics;
#endif
    if ((h >> 16) == 0xa9fe) {
      inet_ntop(AF_INET, &a, linkLocal, sizeof linkLocal);
      continue;
    }
    if (h == 0)
      continue;
    inet_ntop(AF_INET, &a, out, (socklen_t)cap);
  }
  freeifaddrs(ifs);
  if (diagnostics && !out[0])
    snprintf(out, cap, "%s", linkLocal);
  return out[0] != 0;
#endif
}
int httpd_url(const char *suffix, char *out, size_t cap) {
  if (!cap)
    return 0;
  out[0] = 0;
  if (!suffix)
    suffix = "";
  int purpose = phone_route(suffix, 0);
  if (purpose < 0 || strcmp(suffix, phonePages[purpose]))
    return 0;
  pthread_mutex_lock(&mu);
  clear_share(purpose);
  pthread_mutex_unlock(&mu);

  char ip[64], token[PHONE_TOKEN_LEN + 1];
  if (!lan_ip(ip, sizeof ip, 0) || !make_token(token))
    return 0;
  int length = snprintf(out, cap, "http://%s:%d/t/%s%s", ip, HTTPD_PORT, token, suffix);
  if (length < 0 || (size_t)length >= cap) {
    out[0] = 0;
    return 0;
  }
  unsigned char secret[32] = { 0 };
  if (purpose == PHONE_GEMINI) {
    if (cap - (size_t)length < 2 + 2 * sizeof secret || !plat_random(secret, sizeof secret)) {
      out[0] = 0;
      wipe(secret, sizeof secret);
      return 0;
    }
    out[length++] = '#';
    for (size_t i = 0; i < sizeof secret; i++)
      snprintf(out + length + 2 * i, 3, "%02x", secret[i]);
  }
  char *snapshot = purpose == PHONE_REPORT ? tvprobe_read(NULL, NULL) : NULL;
  take_strings();
  pthread_mutex_lock(&mu);
  int ok = start_listener();
  if (ok) {
    memcpy(shares[purpose].token, token, sizeof token);
    shares[purpose].deadline = mono() + IDLE_SEC;
    shares[purpose].snapshot = snapshot;
    if (purpose == PHONE_GEMINI) {
      gemini.expires = shares[purpose].deadline = mono() + 300;
      memcpy(gemini.secret, secret, sizeof secret);
    }
  }
  pthread_mutex_unlock(&mu);
  wipe(secret, sizeof secret);
  if (!ok) {
    wipe(out, cap);
    free(snapshot);
  }
  return ok;
}
#if SB_WEBOS || SB_PREVIEW || defined(SB_DIAG_TEST)
int httpd_diag_url(char *out, size_t cap) {
  char ip[64], key[DIAG_TOKEN_LEN + 1];
  out[0] = 0;
  if (!diag_token(key) || !lan_ip(ip, sizeof ip, 1))
    return 0;
  return snprintf(out, cap, "http://%s:%d/d/%s/", ip, HTTPD_PORT, key) < (int)cap;
}
#endif
void httpd_url_shown(const char *url, char *out, size_t cap) {
  const char *t = strstr(url, "/t/");
  if (!t) {
    snprintf(out, cap, "%s", url);
    return;
  }
  const char *e = t + 3;
  while ((*e >= '0' && *e <= '9') || (*e >= 'a' && *e <= 'f'))
    e++;
  snprintf(out, cap, "%.*s/t/\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2%s", (int)(t - url), url, e);
}
int httpd_typed(int since, char *out, size_t cap) {
  pthread_mutex_lock(&mu);
  int s = typed.seq;
  if (s > since && out && cap)
    snprintf(out, cap, "%s", typed.text);
  pthread_mutex_unlock(&mu);
  return s;
}
unsigned httpd_hits(void) {
  pthread_mutex_lock(&mu);
  unsigned h = hits;
  pthread_mutex_unlock(&mu);
  return h;
}
void httpd_set_key_handler(int (*fn)(const char *key)) {
  pthread_mutex_lock(&mu);
  keyFn = fn;
  pthread_mutex_unlock(&mu);
}
void httpd_set_trakt_handler(int (*fn)(const char *key)) {
  pthread_mutex_lock(&mu);
  traktFn = fn;
  pthread_mutex_unlock(&mu);
}
