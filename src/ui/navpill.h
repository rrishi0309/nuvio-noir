/* Nuvio Noir's navigation on Home (docs/design/SPEC.md 3.1): Origin's top bar gives way to a pill in the top-left corner
   (the face of the one watching, the page's name, a chevron) that opens a drawer of glass down that side with Origin's
   places: the face (switch profile), Search, Home, Discover, Library, Settings. For the OLED: the pill shows only on
   the first row and hides after 8 s without a key, and Home has no clock.
   The top bar's focus (topNav.active) is the pill's while it stands in for the bar: core/app.c hands it the bar's
   drawing, keys and tick; board.c opens the drawer from a row's first card and dims its rows behind it. */
#ifndef SB_NAVPILL_H
#define SB_NAVPILL_H
int   navpill_on(void);          /* Noir's Home shows now: the pill and the drawer stand in for the top bar */
void  navpill_tick(float dt);    /* once a frame (the top bar's tick): its motion; the drawer's glass targets made when Home loads */
void  navpill_draw(void);        /* the pill, and the drawer when open (topnav_draw hands over) */
int   navpill_key(int k);        /* a key with the bar's focus (topnav_key hands over) */
int   navpill_back(void);        /* Back: the drawer closes when it is open (1: done) */
void  navpill_open(int fromRow); /* the drawer opens (OK on the pill; Left on a row's first card: fromRow, the focus goes back there) */
float navpill_dim(void);         /* how far the drawer is in, 0..1 (the rows dim to half behind it) */
void  navpill_face_slot(float *cx, float *cy, float *d); /* where the pill draws the face (a chosen face flies there) */
#endif
