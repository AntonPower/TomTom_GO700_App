/* Gemeinsame Schnittstelle: app.c (Oberflaeche) <-> Plattform (TomTom oder Mac-Test) */
#ifndef APP_H
#define APP_H
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
#define SW 320
#define SH 240
#define NCODES 16
#define GX 8
#define GY 6
enum { SCR_MENU, SCR_DISPLAY, SCR_TOUCH, SCR_REMOTE, SCR_SOUND, SCR_MIC, SCR_GPS, SCR_SYS, SCR_QUIT };
extern u16 fb[SW * SH];            /* Bild, RGB565 */
extern int app_screen, app_dirty;
extern u32 key_count[NCODES], key_other;
extern u8 cell[GY][GX];
extern int touch_events;
void app_init(u32 now);
void app_touch(int pressure, int x, int y, u32 now);
void app_key(int code, u32 now);
void app_tick(u32 now);            /* ms; Zeitablaeufe */
void app_draw(void);

/* Stand der neuen Pruefungen, auch fuer ergebnis.txt */
extern int ans_sound, ans_mic;     /* 0 offen, 1 ja, 2 nein */
#define MICS 8                    /* Kombinationen aus Wandlereingang und Schalter */
extern int mic_level[MICS][2], mic_sel;   /* mittlerer Pegel links/rechts; gewaehlte Aufnahme */
extern int gps_lines, gps_seen, gps_used, gps_fix, acc_moved, light_done;
void app_gps(const char *s, int n);

/* Von der Plattform (tomtom.c) */
struct sysinfo { int bat, bat_ref, bat_state, acc_ok, acc[3], light, bt, free_mb; };
extern int plat_err;               /* Schritt * 1000 + Linux-Fehlernummer */
int plat_play(int clip);           /* 0 Testton, 1..MICS Aufnahme; 0 = gestartet */
int plat_play_state(void);         /* 1 laeuft, 0 fertig, -1 Fehler */
void plat_play_stop(void);
int plat_rec_start(void);
extern int mic_stall;             /* Bitmaske der Abschnitte, in denen keine Daten kamen */
int plat_save_step(void);         /* speichert ein Stueck; 0..99 Prozent, 100 fertig, -1 Fehler */
void plat_save_stop(void);
int plat_rec_poll(int *clip);      /* 1 laeuft (clip: aktuelle Nummer ab 0), 0 fertig, -1 Fehler */
void plat_rec_stop(void);
int plat_gps_open(void);
void plat_gps_poll(void);
void plat_gps_close(void);
void plat_sys_open(void);
void plat_sys_poll(struct sysinfo *i);
void plat_sys_close(void);
void plat_light(int percent);
#endif
