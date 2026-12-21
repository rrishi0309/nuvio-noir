#include "core/livewords.h"
#include <stdlib.h>
#include <string.h>

/* sure: enough by itself. shared: enough unless another sport is named outright ("Premier League Darts"; a Grand Prix
   is Formula 1's unless it is MotoGP's). weak: enough on a sport channel only. A phrase after '*' is also a name a
   viewer types for the whole sport. */
static const struct {
  const char *name, *sure, *shared, *weak;
} SPORTS[SPORT_COUNT + 1] = {
  [SPORT_F1] = { "Formula 1",
    "*f1|*f 1|*formula 1|*formula1|*formula one|*formula uno|*formel 1|*formule 1|*formel eins|*formuła 1|*формула 1|"
    "*فورمولا 1|*الفورمولا 1|f1tv",
    "*grand prix|gran premio|grande prêmio|grande prémio|großer preis|grosser preis|гран при", "gp" },
  [SPORT_FOOTBALL] = { "Football",
    "*soccer|*fußball|*fútbol|*calcio|*voetbal|*piłka nożna|*futebol|*футбол|*كرة القدم|*كرة قدم|uefa|fifa|la liga|"
    "laliga|bundesliga|fa cup|dfb pokal|coppa italia|copa del rey|copa libertadores|copa sudamericana|eredivisie|"
    "ekstraklasa|süper lig|brasileirão|coupe de france|mls",
    "*football|premier league|champions league|europa league|conference league|europa conference league|serie a|"
    "ligue 1|ligue 2|nations league", "liga|efl|carabao cup|copa" },
  [SPORT_BASKETBALL] = { "Basketball",
    "*basketball|*baloncesto|*pallacanestro|*koszykówka|*basquete|*basquetebol|*баскетбол|*basketbol|*كرة السلة|nba|"
    "wnba|euroleague|euroliga|eurocup|ncaab", "", "basket" },
  [SPORT_TENNIS] = { "Tennis",
    "*tennis|*tenis|*tênis|*ténis|*теннис|*التنس|*تنس|wimbledon|roland garros|davis cup|billie jean king cup|wta",
    "", "atp|us open|australian open" },
  [SPORT_NFL] = { "American football",
    "*american football|*nfl|college football|ncaa football|super bowl|superbowl|*football américain|"
    "*fútbol americano|*futebol americano|*футбол американский|*американский футбол|*futbol amerykański|"
    "*amerikan futbolu", "", "redzone" },
  [SPORT_CRICKET] = { "Cricket",
    "*cricket|*крикет|*الكريكيت|*كريكيت|indian premier league|big bash|the ashes|t20", "", "ipl|odi|test match" },
  [SPORT_RUGBY] = { "Rugby", "*rugby|*регби|*الرغبي|*رغبي|six nations|super rugby", "", "nrl|top 14" },
  [SPORT_BASEBALL] = { "Baseball",
    "*baseball|*béisbol|*beisebol|*honkbal|*бейсбол|*beyzbol|*بيسبول|*البيسبول|mlb|world series baseball", "",
    "world series" },
  [SPORT_HOCKEY] = { "Ice hockey",
    "*ice hockey|*eishockey|*hockey sur glace|*hockey su ghiaccio|*hockey sobre hielo|*hóquei no gelo|"
    "*hóquei sobre gelo|*ijshockey|*hokej|*hokej na lodzie|*хоккей|*buz hokeyi|*هوكي الجليد|nhl|stanley cup|khl", "",
    "*hockey" },
  [SPORT_GOLF] = { "Golf",
    "*golf|*гольф|*الغولف|*غولف|*جولف|ryder cup|pga tour|pga championship|lpga|dp world tour|liv golf", "",
    "pga|the masters" },
  [SPORT_FIGHT] = { "Boxing and MMA",
    "boxing|boxen|boxe|boxeo|pugilato|boks|бокс|الملاكمة|ملاكمة|mma|ufc|mixed martial arts|bellator|kickboxing|"
    "muay thai", "", "fight night" },
  [SPORT_MOTOR] = { "Motorsport",
    "*motorsport|*motorsports|motogp|moto gp|moto2|moto3|motoe|nascar|indycar|indy 500|wrc|rallycross|"
    "formula 2|formula 3|formula 4|formula two|formula three|formel 2|formel 3|formel 4|formel e|"
    "formule 2|formule 3|formule 4|formule e|f2|f3|f4|le mans|superbike|superbikes|wsbk|worldsbk|sbk|speedway|"
    "motocross|supercross|mxgp|dtm|superbike world championship|karting|gt world challenge|imsa|*мотоспорт|"
    "*رياضة السيارات", "", "wec|supercars|formula e|rally|rallye" },
  [SPORT_CYCLING] = { "Cycling",
    "*cycling|*ciclismo|*cyclisme|*radsport|*wielrennen|*kolarstwo|*велоспорт|*bisiklet|*الدراجات|tour de france|"
    "giro d italia|giro ditalia|vuelta a españa|paris roubaix", "", "giro|vuelta" },
  [SPORT_OTHER] = { "More sport",
    "athletics|leichtathletik|atletica|atletismo|athlétisme|snooker|darts|handball|balonmano|pallamano|volleyball|"
    "voleibol|pallavolo|swimming|biathlon|skiing|ski jumping|skispringen|olympics|olympic games|olympische spiele|"
    "jeux olympiques|juegos olímpicos|badminton|table tennis|figure skating|gymnastics|horse racing|equestrian|"
    "dressage|show jumping|kabaddi|netball|lacrosse|water polo|powerboat|taekwondo|diamond league|afl|wwe|aew|"
    "x games", "",
    "volley|bowls|skating|fencing|surfing|sailing|rowing|judo|curling|wrestling|poker|chess|ski" },
  /* Only there to keep a song contest out of Formula 1 */
  [SPORT_COUNT] = { "", "melodi grand prix|eurovision", "", "" },
};
static const char *const SPORTY[] = {
  "sport", "sports", "sporting", "deportes", "deporte", "esporte", "esportes", "desporto", "desportos", "spor", "sportowe",
  "sportowy", "sporty", "sportive", "sportivi", "спорт", "رياضة", "الرياضة", "رياضي", "الرياضية", "espn", "espn2",
  "eurosport", "dazn", "bein", "supersport", "sportsnet", "motorsport",
};

const char *livewords_sport(int sport) {
  return sport >= 0 && sport < SPORT_COUNT ? SPORTS[sport].name : "";
}

/* ---- words ---- */
static unsigned next_cp(const unsigned char **s) {
  const unsigned char *p = *s;
  unsigned c = *p++;
  int more = c >= 0xf0 && c < 0xf5 ? 3 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xc2 && c < 0xe0 ? 1 : 0;
  if (c >= 0x80 && !more)
    c = ' '; /* not UTF-8 */
  else if (more) {
    c &= 0x3f >> more;
    for (; more; more--) {
      if ((*p & 0xc0) != 0x80) {
        c = ' ';
        break;
      }
      c = c << 6 | (*p++ & 0x3f);
    }
  }
  *s = p;
  return c;
}
/* U+00C0-U+017F without accents; '.' is a letter spelled with two, '-' is no letter */
static const char LATIN[] = "aaaaaa.ceeeeiiiidnooooo-ouuuuy..aaaaaa.ceeeeiiiidnooooo-ouuuuy.y"
                            "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiii..jjkkklllllll"
                            "lllnnnnnnnnnoooooo..rrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
_Static_assert(sizeof LATIN == 0x180 - 0xc0 + 1, "one letter for each");
/* The letter to keep: 0 drops it, ' ' ends a word. two: a second letter. */
static unsigned plain(unsigned c, char *two) {
  *two = 0;
  if (c >= 0xff01 && c <= 0xff5e)
    c -= 0xfee0; /* full width */
  if (c < 0x80) {
    if (c >= 'A' && c <= 'Z')
      return c + 32;
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
      return c;
    return c == '\'' ? 0 : ' ';
  }
  if (c >= 0xc0 && c < 0x180) {
    static const struct { unsigned short cp; char a, b; } PAIRS[] = {
      { 0xc6, 'a', 'e' }, { 0xe6, 'a', 'e' }, { 0xde, 't', 'h' }, { 0xfe, 't', 'h' }, { 0xdf, 's', 's' },
      { 0x132, 'i', 'j' }, { 0x133, 'i', 'j' }, { 0x152, 'o', 'e' }, { 0x153, 'o', 'e' } };
    char l = LATIN[c - 0xc0];
    if (l == '.')
      for (size_t i = 0; i < sizeof PAIRS / sizeof *PAIRS; i++)
        if (PAIRS[i].cp == c) {
          *two = PAIRS[i].b;
          return (unsigned char)PAIRS[i].a;
        }
    return l == '-' || l == '.' ? ' ' : (unsigned char)l;
  }
  if (c < 0xc0)
    return c == 0xaa ? 'a' : c == 0xba ? 'o' : c == 0xad ? 0 : ' ';
  if ((c >= 0x300 && c < 0x370) || c == 0x2019 || c == 0x2018 || (c >= 0x200b && c <= 0x200f) ||
      (c >= 0x202a && c <= 0x202e) || (c >= 0x2060 && c <= 0x2069) || c == 0xfeff || (c >= 0xfe00 && c <= 0xfe0f))
    return 0; /* accents by themselves, apostrophes, invisible marks */
  if (c >= 0x370 && c < 0x400) { /* Greek */
    static const struct { unsigned short from, to; } G[] = {
      { 0x386, 0x3b1 }, { 0x388, 0x3b5 }, { 0x389, 0x3b7 }, { 0x38a, 0x3b9 }, { 0x38c, 0x3bf }, { 0x38e, 0x3c5 },
      { 0x38f, 0x3c9 }, { 0x390, 0x3b9 }, { 0x3aa, 0x3b9 }, { 0x3ab, 0x3c5 }, { 0x3ac, 0x3b1 }, { 0x3ad, 0x3b5 },
      { 0x3ae, 0x3b7 }, { 0x3af, 0x3b9 }, { 0x3b0, 0x3c5 }, { 0x3c2, 0x3c3 }, { 0x3ca, 0x3b9 }, { 0x3cb, 0x3c5 },
      { 0x3cc, 0x3bf }, { 0x3cd, 0x3c5 }, { 0x3ce, 0x3c9 } };
    for (size_t i = 0; i < sizeof G / sizeof *G; i++)
      if (G[i].from == c)
        return G[i].to;
    return c >= 0x391 && c <= 0x3a9 ? c + 32 : c;
  }
  if (c >= 0x400 && c < 0x530) { /* Cyrillic */
    if (c < 0x410)
      c += 0x50;
    else if (c < 0x430)
      c += 0x20;
    else if (c >= 0x460 && !(c & 1) && c != 0x482)
      c++;
    return c == 0x451 ? 0x435 : c == 0x439 ? 0x438 : c;
  }
  if (c >= 0x218 && c <= 0x21b)
    return c < 0x21a ? 's' : 't'; /* Romanian */
  if (c >= 0x591 && c <= 0x5c7)
    return 0; /* Hebrew points */
  if (c >= 0x600 && c < 0x700) { /* Arabic */
    if (c == 0x640 || (c >= 0x64b && c <= 0x65f) || c == 0x670)
      return 0;
    if (c == 0x622 || c == 0x623 || c == 0x625 || c == 0x671)
      return 0x627;
    if (c == 0x649 || c == 0x6cc)
      return 0x64a;
    if (c == 0x6a9)
      return 0x643;
    if (c == 0x629)
      return 0x647;
    if (c >= 0x660 && c <= 0x669)
      return c - 0x660 + '0';
    if (c >= 0x6f0 && c <= 0x6f9)
      return c - 0x6f0 + '0';
    return c == 0x60c || c == 0x61b || c == 0x61f || (c >= 0x66a && c <= 0x66d) || c == 0x6d4 ? ' ' : c;
  }
  if (c >= 0x1ea0 && c <= 0x1ef9) /* Vietnamese */
    return c < 0x1eb8 ? 'a' : c < 0x1ec8 ? 'e' : c < 0x1ecc ? 'i' : c < 0x1ee4 ? 'o' : c < 0x1ef2 ? 'u' : 'y';
  if ((c >= 0x2000 && c < 0x2c00) || (c >= 0x3000 && c < 0x3005) || (c >= 0x3008 && c < 0x3021) || c == 0x30fb ||
      (c >= 0xe000 && c < 0xf900) || c >= 0x1f000)
    return ' '; /* punctuation, symbols, emoji */
  return c;
}
/* Scripts written without spaces: every character is a word, so a part of a title is still found. */
static int alone(unsigned c) {
  return (c >= 0x3041 && c <= 0x30ff) || (c >= 0x3400 && c <= 0x9fff) || (c >= 0xac00 && c <= 0xd7a3) ||
         (c >= 0xf900 && c <= 0xfaff);
}
static int put(unsigned c, char *o) {
  if (c < 0x80) {
    o[0] = (char)c;
    return 1;
  }
  if (c < 0x800) {
    o[0] = (char)(0xc0 | c >> 6);
    o[1] = (char)(0x80 | (c & 0x3f));
    return 2;
  }
  o[0] = (char)(0xe0 | c >> 12);
  o[1] = (char)(0x80 | (c >> 6 & 0x3f));
  o[2] = (char)(0x80 | (c & 0x3f));
  return 3;
}
size_t livewords_fold(const char *text, char *out, size_t cap) {
  size_t n = 0;
  if (cap)
    *out = 0;
  if (!text || cap < 8)
    return 0;
  for (const unsigned char *p = (const unsigned char *)text; *p && n + 6 < cap;) {
    char two;
    unsigned c = plain(next_cp(&p), &two);
    if (!c)
      continue;
    if (c == ' ' || c > 0xffff) {
      if (n && out[n - 1] != ' ')
        out[n++] = ' ';
      continue;
    }
    if (!n || (alone(c) && out[n - 1] != ' '))
      out[n++] = ' ';
    n += (size_t)put(c, out + n);
    if (two)
      out[n++] = two;
    if (alone(c))
      out[n++] = ' ';
  }
  if (n && out[n - 1] != ' ')
    out[n++] = ' ';
  out[n] = 0;
  return n;
}

/* ---- sports ---- */
enum { SURE, SHARED, WEAK, GENERAL };
typedef struct {
  const char *text; /* folded, without the outer spaces */
  unsigned char len, sport, kind, typed;
} Phrase;
#define PHRASES 420
#define PHRASE_TEXT 8192
static Phrase phrases[PHRASES];
static char phraseText[PHRASE_TEXT];
static int nPhrases;

static int by_text(const void *a, const void *b) {
  return strcmp(((const Phrase *)a)->text, ((const Phrase *)b)->text);
}
static void phrase_add(const char *s, size_t len, int sport, int kind, size_t *used) {
  char raw[96], folded[128];
  int typed = *s == '*';
  s += typed;
  len -= (size_t)typed;
  if (!len || len >= sizeof raw || nPhrases >= PHRASES)
    return;
  memcpy(raw, s, len);
  raw[len] = 0;
  size_t n = livewords_fold(raw, folded, sizeof folded);
  if (n < 3 || *used + n >= sizeof phraseText)
    return;
  char *to = phraseText + *used;
  memcpy(to, folded + 1, n - 2);
  to[n - 2] = 0;
  *used += n - 1;
  phrases[nPhrases++] = (Phrase){ to, (unsigned char)(n - 2), (unsigned char)sport, (unsigned char)kind,
                                  (unsigned char)typed };
}
static void phrases_ready(void) {
  if (nPhrases)
    return;
  size_t used = 0;
  for (int s = 0; s <= SPORT_COUNT; s++) {
    const char *lists[] = { SPORTS[s].sure, SPORTS[s].shared, SPORTS[s].weak };
    for (int k = 0; k < 3; k++)
      for (const char *p = lists[k]; *p;) {
        size_t len = strcspn(p, "|");
        phrase_add(p, len, s, k, &used);
        p += len + (p[len] == '|');
      }
  }
  for (size_t i = 0; i < sizeof SPORTY / sizeof *SPORTY; i++)
    phrase_add(SPORTY[i], strlen(SPORTY[i]), SPORT_OTHER, GENERAL, &used);
  qsort(phrases, (size_t)nPhrases, sizeof *phrases, by_text);
}
static int word_len(const char *s) {
  return (int)strcspn(s, " ");
}
static int first_word_cmp(const char *phrase, const char *word, int len) {
  int l = word_len(phrase), c = memcmp(phrase, word, (size_t)(l < len ? l : len));
  return c ? c : l - len;
}
/* The phrases that start with the word at p */
static int phrases_at(const char *p, int *end) {
  int len = word_len(p), lo = 0, hi = nPhrases;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (first_word_cmp(phrases[mid].text, p, len) < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  *end = lo;
  while (*end < nPhrases && !first_word_cmp(phrases[*end].text, p, len))
    (*end)++;
  return lo;
}
static int phrase_here(const Phrase *ph, const char *p) {
  return !strncmp(p, ph->text, ph->len) && p[ph->len] == ' ';
}
static unsigned scan(const char *folded, unsigned *weak, int *general) {
  phrases_ready();
  unsigned sure = 0, shared = 0;
  *weak = 0;
  *general = 0;
  for (const char *p = folded; *p; p += word_len(p)) {
    if (!*++p)
      break;
    int end;
    /* The longest names decide: "American football" is not football as well. */
    int best = 0, i = phrases_at(p, &end), from = i;
    for (; i < end; i++)
      if (phrases[i].kind == SURE && phrases[i].len > best && phrase_here(&phrases[i], p))
        best = phrases[i].len;
    for (i = from; i < end; i++) {
      const Phrase *ph = &phrases[i];
      if (!phrase_here(ph, p))
        continue;
      unsigned bit = 1u << ph->sport;
      if (ph->kind == GENERAL)
        *general = 1;
      else if (ph->kind == WEAK)
        *weak |= bit;
      else if (ph->kind == SHARED)
        shared |= bit;
      else if (ph->len == best)
        sure |= bit;
    }
  }
  unsigned found = sure;
  for (int s = 0; s < SPORT_COUNT; s++)
    if ((shared | *weak) >> s & 1 && sure & ~(1u << s)) {
      shared &= ~(1u << s);
      *weak &= ~(1u << s);
    }
  found = (found | shared) & ((1u << SPORT_COUNT) - 1);
  *weak &= ~found;
  return found;
}
unsigned livewords_sports(const char *folded, unsigned *maybe) {
  unsigned weak;
  int general;
  unsigned found = scan(folded, &weak, &general);
  if (maybe)
    *maybe = weak;
  return found;
}
int livewords_sporty(const char *folded) {
  unsigned weak;
  int general;
  return scan(folded, &weak, &general) != 0 || general;
}

/* ---- a typed search ---- */
int livewords_query(const char *typed, LiveQuery *q) {
  memset(q, 0, sizeof *q);
  size_t n = livewords_fold(typed, q->text, sizeof q->text), used = 0;
  int letters = 0;
  for (size_t i = 0; i < n; i++)
    letters += q->text[i] != ' ' && (q->text[i] & 0xc0) != 0x80;
  if (letters < 2)
    return 0;
  phrases_ready();
  for (const char *p = q->text; *p && p[1] && q->n < LIVEWORDS_TERMS;) {
    int end, len = word_len(p + 1), sport = -1, best = 0;
    for (int i = phrases_at(p + 1, &end); i < end; i++)
      if (phrases[i].typed && phrases[i].len > best && phrase_here(&phrases[i], p + 1)) {
        best = phrases[i].len;
        sport = phrases[i].sport;
      }
    if (sport >= 0)
      len = best;
    q->term[q->n].at = (short)used;
    q->term[q->n++].sport = (short)sport;
    memcpy(q->words + used, p, (size_t)len + 2);
    used += (size_t)len + 3; /* its end is already there */
    p += len + 1;
  }
  return q->n;
}
unsigned livewords_match(const LiveQuery *q, const char *folded, unsigned sports, unsigned want) {
  unsigned got = 0;
  for (int i = 0; i < q->n; i++) {
    if (!(want >> i & 1))
      continue;
    if (!(q->term[i].sport >= 0 && sports >> q->term[i].sport & 1) && !strstr(folded, q->words + q->term[i].at))
      break;
    got |= 1u << i;
  }
  return got;
}
