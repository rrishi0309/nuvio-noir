/* Subtitle files as they are found: what is read from them is what was written to be read. */
#include "core/subs.h"
#include <stdio.h>
#include <string.h>

static int bad;
/* the cues as "start|text;", in tenths of a second */
static void reads(const char *name, const char *file, const char *want) {
  Cue *c = NULL;
  char got[1024] = "";
  int n = subs_parse_body((const unsigned char *)file, strlen(file), &c);
  for (int i = 0; i < n; i++)
    snprintf(got + strlen(got), sizeof got - strlen(got), "%.0f|%s;", c[i].s * 10, c[i].t);
  subs_free(c, n);
  if (strcmp(got, want)) {
    printf("FAIL %s:\n  got  \"%s\"\n  want \"%s\"\n", name, got, want);
    bad = 1;
  }
}
#define A "1\n00:00:01,000 --> 00:00:02,000\n"
#define B "2\n00:00:03,000 --> 00:00:04,000\n"

int main(void) {
  reads("plain", A "One\ntwo\n\n" B "Three\n", "10|One\ntwo;30|Three;");
  reads("tags and positions", A "{\\an8}<i>One</i> <font color=\"#fff\">two</font>\n\n", "10|One two;");
  reads("the line between two holds a space", A "One\n \n" B "Two\n\t\n", "10|One;30|Two;");
  reads("no line between", A "One\n" B "Two\n", "10|One;30|Two;");
  reads("no line between, no numbers", "00:01.000 --> 00:02.000\nOne\n00:03.000 --> 00:04.000\n2\n", "10|One;30|2;");
  reads("no text between", A B "Two\n", "30|Two;");
  reads("line ends doubled", "1\r\r\n00:00:01,000 --> 00:00:02,000\r\r\nOne\r\r\ntwo\r\r\n\r\r\n2\r\r\n"
        "00:00:03,000 --> 00:00:04,000\r\r\nThree\r\r\n", "10|One\ntwo;30|Three;");
  reads("Mac line ends", "1\r00:00:01,000 --> 00:00:02,000\rOne\r\r2\r00:00:03,000 --> 00:00:04,000\rTwo\r",
        "10|One;30|Two;");
  reads("signs that are no tag", A "I <3 you\nall {sic\n\n", "10|I <3 you\nall {sic;");
  reads("an arrow in the words", A "Go --> there\n\n" B "Two\n", "10|Go --> there;30|Two;");
  reads("a year on its own line", A "In\n1984\n\n" B "Two\n", "10|In\n1984;30|Two;");
  reads("entities", "WEBVTT\n\nNOTE a --> b\n\n00:01.000 --> 00:02.000 line:0%\n<v Tom>Tom &amp; Jerry&nbsp;&lt;3&#39;s &copy\n",
        "10|Tom & Jerry <3's &copy;");
  reads("an entity's own code", A "&amp;lt;\n", "10|&lt;;");
  puts(bad ? "parse: FAILED" : "parse: all passed");
  return bad;
}
