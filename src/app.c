/* Testprogramm fuer TomTom GO 700: Display, Touch, Fernbedienung, Ton, Mikrofon, GPS, System.
 * Reine Oberflaeche ohne Betriebssystemaufrufe; laeuft auch im Mac-Test. */
#include "app.h"
#include "font.h"

#define RGB(r, g, b) ((u16)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define BLACK 0
#define WHITE 0xFFFF
#define NAVY  RGB(12, 24, 48)
#define PANEL RGB(40, 60, 96)
#define SEL   RGB(0, 110, 200)
#define GREEN RGB(0, 150, 60)
#define YELL  RGB(255, 210, 0)
#define GREY  RGB(150, 165, 185)

#define IDLE_SUB   20000   /* Unterseite ohne Eingabe -> Menue */
#define IDLE_MENU  60000   /* Menue ohne Eingabe -> Ende */
#define IDLE_GPS   900000  /* die erste Positionssuche dauert Minuten */
#define PIC_TIME    4000
#define NPICS 8

u16 fb[SW * SH];
int app_screen, app_dirty;
u32 key_count[NCODES], key_other;
u8 cell[GY][GX];
int touch_events;
int ans_sound, ans_mic, mic_level[MICS][2], mic_sel, mic_stall, gps_lines, gps_seen, gps_used, gps_fix, acc_moved, light_done;

enum { A_IDLE, A_REC, A_PLAY, A_DONE, A_ERR, A_SAVE };
static int aud, clip;              /* Ton- und Mikrofonseite */
static u32 t_poll, t_light;
static struct sysinfo si;
static int acc_min[3], acc_max[3], acc_have, dimmed;
static struct { short prn, snr; } sat[12];
static int nsat, gps_ok, gps_len;
static char gps_line[100], gps_time[12], gps_lat[16], gps_lon[16];

static u32 t_input, t_pic, t_hold, t_flash;
static int sel, pic, down, tx = -1, ty = -1, hx, hy, last_code, armed, shown_left;

/* Kennziffern am Geraet abgeglichen (22.12.2026); Lage wie auf der Fernbedienung.
 * x, y, r: runde Taste in der Zeichnung */
static const struct { u8 code; const char *name; short x, y, r; } keys[10] = {
	{ 9, "VOL -",     42,  32, 18 }, { 5, "VOL +",    158,  32, 18 },
	{ 3, "HOCH",     100,  50, 19 }, { 7, "LINKS",     54,  96, 19 },
	{10, "OK",       100,  96, 22 }, { 4, "RECHTS",   146,  96, 19 },
	{ 8, "RUNTER",   100, 142, 19 }, { 6, "MENÜ L",    42, 172, 19 },
	{ 1, "MENÜ R",   158, 172, 19 }, { 2, "TASTATUR", 100, 204, 20 },
};

static void rect(int x, int y, int w, int h, u16 c)
{
	int i, j;
	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > SW) w = SW - x;
	if (y + h > SH) h = SH - y;
	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++) fb[(y + j) * SW + x + i] = c;
}

static void disc(int cx, int cy, int r, u16 c)
{
	int x, y;
	for (y = -r; y <= r; y++) {
		for (x = r; x * x + y * y > r * r + r / 2; x--) ;
		rect(cx - x, cy + y, 2 * x + 1, 1, c);
	}
}

static void rounded(int x, int y, int w, int h, int r, u16 c)
{
	rect(x + r, y, w - 2 * r, h, c); rect(x, y + r, w, h - 2 * r, c);
	disc(x + r, y + r, r, c); disc(x + w - 1 - r, y + r, r, c);
	disc(x + r, y + h - 1 - r, r, c); disc(x + w - 1 - r, y + h - 1 - r, r, c);
}

static int glyph(const char **s)
{
	int c = (u8)*(*s)++;
	if (c == 0xC3) {                       /* UTF-8-Umlaute */
		c = (u8)*(*s)++;
		if (c == 0x84 || c == 0xA4) return 59;
		if (c == 0x96 || c == 0xB6) return 60;
		if (c == 0x9C || c == 0xBC) return 61;
		return 0;
	}
	if (c >= 'a' && c <= 'z') c -= 32;
	return (c >= 32 && c <= 'Z') ? c - 32 : 0;
}

static int text_w(const char *s, int k)
{
	int n = 0;
	while (*s) { glyph(&s); n++; }
	return n * 6 * k - k;
}

static void text(int x, int y, const char *s, int k, u16 c)
{
	while (*s) {
		int g = glyph(&s), i, j;
		for (i = 0; i < 5; i++)
			for (j = 0; j < 7; j++)
				if (font[g][i] >> j & 1) rect(x + i * k, y + j * k, k, k, c);
		x += 6 * k;
	}
}

static void center(int x, int y, int w, int h, const char *s, int k, u16 c)
{
	if (text_w(s, k) > w - 4 && k > 1) k--;
	text(x + (w - text_w(s, k)) / 2, y + (h - 7 * k) / 2, s, k, c);
}

static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *num(char *p, int v)
{
	char t[12]; int n = 0;
	if (v < 0) { *p++ = '-'; v = -v; }
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *p++ = t[--n];
	*p = 0; return p;
}

static int seconds_left(u32 now)
{
	u32 lim = app_screen == SCR_MENU || app_screen == SCR_SYS ? IDLE_MENU : app_screen == SCR_GPS ? IDLE_GPS
		: app_screen == SCR_MIC ? IDLE_MENU : app_screen == SCR_SOUND ? 30000 : IDLE_SUB, el = now - t_input;
	return el >= lim ? 0 : (int)((lim - el + 999) / 1000);
}

static void go(int screen, u32 now)
{
	int j;
	if (app_screen == SCR_SOUND || app_screen == SCR_MIC) { plat_rec_stop(); plat_play_stop(); plat_save_stop(); }
	if (app_screen == SCR_GPS) plat_gps_close();
	if (app_screen == SCR_SYS) { if (dimmed) plat_light(-1); dimmed = 0; plat_sys_close(); }
	aud = A_IDLE; clip = 0; t_poll = now;
	if (screen == SCR_GPS) { gps_ok = !plat_gps_open(); gps_len = nsat = 0; }
	if (screen == SCR_SYS) { plat_sys_open(); acc_have = 0; for (j = 0; j < 3; j++) acc_min[j] = acc_max[j] = 0; plat_sys_poll(&si); }
	app_screen = screen; app_dirty = 1; t_input = now; armed = !down;
	if (screen == SCR_DISPLAY) { pic = 0; t_pic = now; }
	if (screen == SCR_TOUCH) { int i; for (i = 0; i < GX * GY; i++) cell[0][i] = 0; tx = ty = -1; t_flash = 0; }
	if (screen == SCR_REMOTE) { int i; for (i = 0; i < NCODES; i++) key_count[i] = 0; key_other = 0; last_code = 0; }
}

static int cells_done(void)
{
	int i, n = 0;
	for (i = 0; i < GX * GY; i++) n += cell[0][i];
	return n;
}

static int keys_done(void)
{
	int i, n = 0;
	for (i = 0; i < 10; i++) n += key_count[keys[i].code] != 0;
	return n;
}

void app_init(u32 now) { down = 0; sel = 0; go(SCR_MENU, now); }

static void next_pic(u32 now)
{
	t_pic = now; app_dirty = 1;
	if (++pic >= NPICS) go(SCR_MENU, now);
}

static void menu_pick(int i, u32 now)
{
	static const u8 dst[8] = { SCR_DISPLAY, SCR_TOUCH, SCR_REMOTE, SCR_SOUND, SCR_MIC, SCR_GPS, SCR_SYS, SCR_QUIT };
	sel = i; go(dst[i], now);
}

/* ---- Ton und Mikrofon ---- */
static void aud_start(void)
{
	int bad;
	if (aud == A_REC || aud == A_PLAY || aud == A_SAVE) return;
	if (app_screen == SCR_SOUND) { bad = plat_play(0); aud = bad ? A_ERR : A_PLAY; }
	else {
		int i;
		for (i = 0; i < MICS; i++) mic_level[i][0] = mic_level[i][1] = 0;
		clip = 0; mic_sel = mic_stall = 0; bad = plat_rec_start(); aud = bad ? A_ERR : A_REC;
	}
	app_dirty = 1;
}

static int loud(int i) { return mic_level[i][0] > mic_level[i][1] ? mic_level[i][0] : mic_level[i][1]; }

static void mic_play(int i)
{
	if (aud != A_DONE && aud != A_PLAY) return;
	mic_sel = i; aud = plat_play(i + 1) ? A_ERR : A_PLAY; app_dirty = 1;
}

static void aud_answer(int a, u32 now)
{
	if (aud != A_DONE) return;
	if (app_screen == SCR_SOUND) ans_sound = a; else ans_mic = a;
	go(SCR_MENU, now);
}

static void aud_tick(void)
{
	int st;
	if (aud == A_REC) {
		int old = clip, i;
		st = plat_rec_poll(&clip);
		if (clip != old) app_dirty = 1;
		if (st != 1) {
			plat_rec_stop(); aud = st < 0 ? A_ERR : A_SAVE; clip = 0; app_dirty = 1;
			for (i = 1; i < MICS; i++) if (loud(i) > loud(mic_sel)) mic_sel = i;
		}
	} else if (aud == A_SAVE) {
		static int shown;
		if (!shown) { shown = 1; return; }      /* erst "SPEICHERN" zeichnen, dann schreiben */
		st = plat_save_step(); app_dirty = 1;
		if (st < 0) { aud = A_ERR; shown = 0; }
		else if (st == 100) { shown = 0; aud = A_DONE; mic_play(mic_sel); }   /* die lauteste zuerst */
		else clip = st;
	} else if (aud == A_PLAY) {
		st = plat_play_state();
		if (st != 1) { aud = st ? A_ERR : A_DONE; app_dirty = 1; }
	}
}

/* ---- GPS: NMEA-Zeilen ---- */
static int hexd(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int dec(const char *s) { int v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + *s++ - '0'; return v; }

/* "4812.3456" + "N" -> "48 12.345 N" */
static void degree(char *d, const char *s, const char *hemi, int nd)
{
	int i;
	if (!*s) { *d = 0; return; }
	for (i = 0; s[i] && i < nd + 6; i++) { if (i == nd) *d++ = ' '; *d++ = s[i]; }
	*d++ = ' '; *d++ = *hemi; *d = 0;
}

static void nmea(char *l)
{
	static char none[1];
	char *f[24]; int n = 0, i, sum = 0, a, b;
	for (i = 1; l[i] && l[i] != '*'; i++) sum ^= l[i];
	if (l[i] != '*') return;
	a = hexd(l[i + 1]); b = a < 0 ? -1 : hexd(l[i + 2]);
	if (b < 0 || a * 16 + b != sum) return;
	l[i] = 0;
	for (i = 0; i < 24; i++) f[i] = none;
	f[n++] = l;
	for (i = 0; l[i]; i++) if (l[i] == ',') { l[i] = 0; if (n < 24) f[n++] = l + i + 1; }
	gps_lines++; app_dirty = 1;
	for (i = 0; l[i]; i++) ;
	if (i != 6) return;
	if (l[3] == 'G' && l[4] == 'G' && l[5] == 'A') {
		if (dec(f[1]) || f[1][0] == '0') {
			const char *t = f[1]; char *d = gps_time;
			for (i = 0; i < 6 && t[i]; i++) { if (i == 2 || i == 4) *d++ = ':'; *d++ = t[i]; }
			*d = 0;
		}
		gps_used = dec(f[7]);
		if (dec(f[6])) { gps_fix = 1; degree(gps_lat, f[2], f[3], 2); degree(gps_lon, f[4], f[5], 3); }
		else gps_lat[0] = gps_lon[0] = 0;
	}
	if (l[3] == 'G' && l[4] == 'S' && l[5] == 'V') {
		if (dec(f[2]) == 1) { nsat = 0; }
		if (dec(f[3]) > gps_seen) gps_seen = dec(f[3]);
		for (i = 4; i + 3 < n && nsat < 12; i += 4) if (*f[i]) { sat[nsat].prn = (short)dec(f[i]); sat[nsat++].snr = (short)dec(f[i + 3]); }
	}
}

void app_gps(const char *s, int n)
{
	while (n--) {
		char c = *s++;
		if (c == '$') gps_len = 0;
		else if (!gps_len) continue;
		if (c == '\r' || c == '\n') { gps_line[gps_len] = 0; gps_len = 0; nmea(gps_line); continue; }
		if (gps_len < (int)sizeof gps_line - 1) gps_line[gps_len++] = c;
	}
}

/* ---- System ---- */
static void light_start(u32 now) { if (!dimmed) { dimmed = 1; t_light = now; plat_light(15); app_dirty = 1; } }

static void sys_tick(u32 now)
{
	int i;
	if (dimmed && now - t_light >= 1500) { plat_light(-1); dimmed = 0; light_done = si.light >= 0; app_dirty = 1; }
	if (now - t_poll < 200) return;
	t_poll = now; plat_sys_poll(&si); app_dirty = 1;
	if (!si.acc_ok) return;
	for (i = 0; i < 3; i++) {
		if (!acc_have || si.acc[i] < acc_min[i]) acc_min[i] = si.acc[i];
		if (!acc_have || si.acc[i] > acc_max[i]) acc_max[i] = si.acc[i];
		if (acc_max[i] - acc_min[i] >= 40) acc_moved = 1;
	}
	acc_have = 1;
}

void app_touch(int p, int x, int y, u32 now)
{
	int first = p && !down;
	t_input = now; touch_events++;
	if (!p) { down = 0; armed = 1; app_dirty = 1; return; }
	down = 1;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	if (x >= SW) x = SW - 1;
	if (y >= SH) y = SH - 1;
	tx = x; ty = y;
	if (first || x - hx > 12 || hx - x > 12 || y - hy > 12 || hy - y > 12) { hx = x; hy = y; t_hold = now; }
	app_dirty = 1;
	if (!armed) return;            /* Finger liegt noch vom Seitenwechsel */
	switch (app_screen) {
	case SCR_MENU:
		if (first && y >= 34 && y < 34 + 4 * 46) menu_pick((y - 34) / 46 * 2 + (x >= 160), now);
		break;
	case SCR_DISPLAY:
		if (first) next_pic(now);
		break;
	case SCR_TOUCH:
		cell[y * GY / SH][x * GX / SW] = 1;
		if (cells_done() == GX * GY && !t_flash) t_flash = now ? now : 1;
		break;
	case SCR_REMOTE:
		if (first && x >= 196 && y >= 180) go(SCR_MENU, now);
		break;
	case SCR_MIC:
		if (!first) break;
		if (y >= 200) go(SCR_MENU, now);
		else if (y >= 166) aud_answer(x < 160 ? 1 : 2, now);
		else if (y >= 90) mic_play((y >= 127) * 4 + x / 80);
		else if (y >= 50) aud_start();
		break;
	case SCR_SOUND:
		if (!first) break;
		if (y >= 188) go(SCR_MENU, now);
		else if (y >= 134) aud_answer(x < 160 ? 1 : 2, now);
		else if (y >= 56 && y < 104) aud_start();
		break;
	case SCR_GPS:
		if (first && y >= 196) go(SCR_MENU, now);
		break;
	case SCR_SYS:
		if (first && y >= 196) { if (x < 160) light_start(now); else go(SCR_MENU, now); }
		break;
	}
}

void app_key(int code, u32 now)
{
	t_input = now; last_code = code; app_dirty = 1;
	if (code >= 1 && code <= 10) key_count[code]++; else key_other++;
	switch (app_screen) {
	case SCR_MENU:
		if (code == 3) sel = (sel + 6) & 7;
		if (code == 8) sel = (sel + 2) & 7;
		if (code == 4 || code == 7) sel ^= 1;
		if (code == 10) menu_pick(sel, now);
		break;
	case SCR_DISPLAY: next_pic(now); break;
	case SCR_TOUCH: case SCR_GPS: go(SCR_MENU, now); break;
	case SCR_SOUND: case SCR_MIC:
		if (code == 10) aud_start();
		else if (app_screen == SCR_MIC && code == 3) mic_play((mic_sel + MICS - 1) % MICS);
		else if (app_screen == SCR_MIC && code == 8) mic_play((mic_sel + 1) % MICS);
		else if (code == 7) aud_answer(1, now);
		else if (code == 4) aud_answer(2, now);
		else if (code == 1) go(SCR_MENU, now);
		break;
	case SCR_SYS: if (code == 10) light_start(now); else if (code == 1) go(SCR_MENU, now); break;
	}
}

void app_tick(u32 now)
{
	int l;
	if (app_screen == SCR_QUIT) return;
	if (app_screen == SCR_DISPLAY) {
		if (now - t_pic >= PIC_TIME) next_pic(now);
		t_input = now;
		return;
	}
	if (app_screen == SCR_TOUCH) {
		if (down && armed && now - t_hold >= 3000) { go(SCR_MENU, now); return; }
		if (t_flash && now - t_flash >= 3000) { go(SCR_MENU, now); return; }
	}
	if (app_screen == SCR_SOUND || app_screen == SCR_MIC) {
		aud_tick();
		if (aud == A_REC || aud == A_SAVE || aud == A_PLAY) t_input = now;   /* Zeitgrenze erst danach */
	}
	if (app_screen == SCR_GPS && gps_ok) plat_gps_poll();
	if (app_screen == SCR_SYS) sys_tick(now);
	l = seconds_left(now);
	if (!l) { go(app_screen == SCR_MENU ? SCR_QUIT : SCR_MENU, now); return; }
	if (l != shown_left) { shown_left = l; app_dirty = 1; }
}

static void draw_display(void)
{
	static const u16 full[5] = { RGB(255,0,0), RGB(0,255,0), RGB(0,0,255), WHITE, BLACK };
	static const u16 bar[8] = { WHITE, RGB(255,255,0), RGB(0,255,255), RGB(0,255,0),
		RGB(255,0,255), RGB(255,0,0), RGB(0,0,255), BLACK };
	int i, x, y;
	if (pic < 5) { rect(0, 0, SW, SH, full[pic]); return; }
	if (pic == 5) { for (i = 0; i < 8; i++) rect(i * 40, 0, 40, SH, bar[i]); return; }
	if (pic == 6) {                       /* Verlaeufe Grau, Rot, Gruen, Blau */
		for (y = 0; y < SH; y++)
			for (x = 0; x < SW; x++) {
				int v = x * 255 / (SW - 1), b = y / 60;
				fb[y * SW + x] = b == 0 ? RGB(v, v, v) : b == 1 ? RGB(v, 0, 0) : b == 2 ? RGB(0, v, 0) : RGB(0, 0, v);
			}
		return;
	}
	rect(0, 0, SW, SH, BLACK);            /* Gitter mit Rand: Lage und Randpixel */
	for (x = 0; x < SW; x += 20) rect(x, 0, 1, SH, GREY);
	for (y = 0; y < SH; y += 20) rect(0, y, SW, 1, GREY);
	rect(0, 0, SW, 1, YELL); rect(0, SH - 1, SW, 1, YELL);
	rect(0, 0, 1, SH, YELL); rect(SW - 1, 0, 1, SH, YELL);
}

static void symbol(int code, int x, int y)
{
	int i, j;
	switch (code) {
	case 9: rect(x - 7, y - 1, 15, 3, WHITE); break;
	case 5: rect(x - 7, y - 1, 15, 3, WHITE); rect(x - 1, y - 7, 3, 15, WHITE); break;
	case 3: for (i = 0; i < 10; i++) rect(x - i, y - 5 + i, 2 * i + 1, 1, WHITE); break;
	case 8: for (i = 0; i < 10; i++) rect(x - i, y + 5 - i, 2 * i + 1, 1, WHITE); break;
	case 7: for (i = 0; i < 10; i++) rect(x - 5 + i, y - i, 1, 2 * i + 1, WHITE); break;
	case 4: for (i = 0; i < 10; i++) rect(x + 5 - i, y - i, 1, 2 * i + 1, WHITE); break;
	case 10: center(x - 20, y - 10, 41, 21, "OK", 2, WHITE); break;
	case 6: center(x - 15, y - 12, 31, 25, "L", 2, WHITE); break;
	case 1: center(x - 15, y - 12, 31, 25, "R", 2, WHITE); break;
	case 2: for (j = 0; j < 2; j++) for (i = 0; i < 5; i++) rect(x - 11 + i * 5, y - 6 + j * 5, 3, 3, WHITE);
		rect(x - 6, y + 4, 13, 3, WHITE); break;
	}
}

static void draw_remote(void)
{
	char b[32], *p;
	int i, done = keys_done(), hit = -1;
	rect(0, 0, SW, SH, NAVY);
	rounded(6, 1, 189, 238, 30, GREY);
	rounded(8, 3, 185, 234, 28, BLACK);
	disc(100, 96, 68, RGB(24, 32, 48));
	for (i = 0; i < 10; i++) {
		int last = last_code == keys[i].code;
		if (last) { hit = i; disc(keys[i].x, keys[i].y, keys[i].r + 3, YELL); }
		disc(keys[i].x, keys[i].y, keys[i].r, key_count[keys[i].code] ? GREEN : PANEL);
		symbol(keys[i].code, keys[i].x, keys[i].y);
	}
	p = num(b, done); put(p, "/10");
	center(200, 8, 116, 30, b, 3, WHITE);
	center(200, 40, 116, 12, done == 10 ? "ALLE KNÖPFE OK" : "KNÖPFE GEDRÜCKT", 1, done == 10 ? YELL : GREY);
	if (last_code) {
		center(200, 72, 116, 22, hit >= 0 ? keys[hit].name : "UNBEKANNT", 2, YELL);
		p = put(b, "CODE "); num(p, last_code);
		center(200, 100, 116, 18, b, 2, WHITE);
		if (hit >= 0) { p = num(b, (int)key_count[last_code]); put(p, " X"); center(200, 124, 116, 18, b, 2, WHITE); }
	}
	rect(200, 190, 116, 44, PANEL);
	center(200, 192, 116, 26, "ZURÜCK", 2, WHITE);
	p = put(b, "IN "); p = num(p, shown_left); put(p, " S");
	center(200, 218, 116, 12, b, 1, GREY);
}

static void button(int x, int y, int w, int h, const char *s, u16 c) { rect(x, y, w, h, c); center(x, y, w, h, s, 2, WHITE); }

static void draw_sound(void)
{
	char b[48];
	rect(0, 0, SW, SH, NAVY);
	center(0, 4, SW, 24, "TON", 2, WHITE);
	button(10, 56, 300, 44, "TON ABSPIELEN", aud == A_PLAY ? PANEL : SEL);
	if (aud == A_ERR) num(put(b, "FEHLER "), plat_err);
	else put(b, aud == A_PLAY ? "TON LÄUFT..." : aud == A_DONE ? "WAREN DREI TÖNE ZU HÖREN?" : "ANTIPPEN ODER OK DRÜCKEN");
	center(0, 30, SW, 22, b, aud == A_ERR ? 2 : 1, aud == A_ERR ? RGB(255, 80, 60) : YELL);
	button(10, 134, 145, 44, "JA", aud == A_DONE ? GREEN : PANEL);
	button(165, 134, 145, 44, "NEIN", aud == A_DONE ? RGB(190, 40, 30) : PANEL);
	button(10, 190, 300, 32, "ZURÜCK", PANEL);
	center(0, 224, SW, 14, "OK: START  LINKS: JA  RECHTS: NEIN  R: ZURÜCK", 1, GREY);
}

static void draw_mic(void)
{
	char b[48], *p;
	int i;
	rect(0, 0, SW, SH, NAVY);
	center(0, 2, SW, 20, "MIKROFON", 2, WHITE);
	if (aud == A_ERR) num(put(b, "FEHLER "), plat_err);
	else if (aud == A_REC) { p = put(b, "WEITER SPRECHEN  "); p = num(p, clip + 1); num(put(p, "/"), MICS); }
	else if (aud == A_SAVE) { p = num(put(b, "SPEICHERN "), clip); put(p, " PROZENT"); }
	else if (aud == A_PLAY) num(put(b, "WIEDERGABE "), mic_sel + 1);
	else put(b, aud == A_DONE ? "STIMME GEHÖRT? SONST ANDERE NUMMER ANTIPPEN" : "STARTEN UND 20 SEKUNDEN LAUT ZÄHLEN");
	center(0, 24, SW, 22, b, aud == A_DONE || aud == A_IDLE ? 1 : 2, aud == A_ERR ? RGB(255, 80, 60) : YELL);
	button(10, 50, 300, 34, "AUFNEHMEN", aud == A_REC || aud == A_SAVE ? PANEL : SEL);
	for (i = 0; i < MICS; i++) {
		int x = 4 + (i & 3) * 79, y = 90 + (i >> 2) * 37, v = loud(i), w = 0;
		int on = aud == A_REC ? i == clip : aud == A_PLAY || aud == A_DONE ? i == mic_sel : 0;
		rect(x, y, 75, 34, on ? YELL : PANEL); rect(x + 2, y + 2, 71, 30, RGB(24, 38, 66));
		num(b, i + 1); text(x + 6, y + 6, b, 2, WHITE);
		if (v) { num(b, v); text(x + 30, y + 9, b, 1, GREY); }
		while (v) { w++; v >>= 1; }                /* Balken logarithmisch */
		rect(x + 5, y + 25, w * 65 / 15, 4, GREEN);
	}
	button(10, 166, 145, 30, "JA", aud == A_DONE ? GREEN : PANEL);
	button(165, 166, 145, 30, "NEIN", aud == A_DONE ? RGB(190, 40, 30) : PANEL);
	button(10, 200, 300, 24, "ZURÜCK", PANEL);
	center(0, 226, SW, 12, "OK: START  HOCH/RUNTER: NUMMER  LINKS: JA", 1, GREY);
}

static void draw_gps(void)
{
	char b[48], *p;
	int i;
	rect(0, 0, SW, SH, NAVY);
	center(0, 4, SW, 22, "GPS-EMPFANG", 2, WHITE);
	center(0, 28, SW, 20, !gps_ok ? "EMPFÄNGER NICHT GEFUNDEN" : !gps_lines ? "WARTE AUF DATEN" : gps_lat[0] ? "POSITION GEFUNDEN" : "SUCHE SATELLITEN", 2,
		gps_lat[0] ? RGB(80, 230, 120) : YELL);
	p = put(b, "SATELLITEN "); p = num(p, nsat); p = put(p, "  GENUTZT "); num(p, gps_used); text(10, 54, b, 1, WHITE);
	p = put(b, "UTC "); put(p, gps_time); text(230, 54, b, 1, WHITE);
	p = put(b, gps_lat); p = put(p, "   "); put(p, gps_lon); text(10, 68, b, 1, WHITE);
	p = put(b, "DATENZEILEN "); num(p, gps_lines); text(200, 68, b, 1, GREY);
	for (i = 0; i < 12; i++) {
		int x = 10 + i * 25, h = i < nsat ? sat[i].snr * 3 / 2 : 0;
		if (h > 84) h = 84;
		rect(x, 84, 22, 86, RGB(24, 38, 66));
		rect(x, 170 - h, 22, h, sat[i].snr >= 30 ? GREEN : SEL);
		if (i < nsat) { num(b, sat[i].prn); center(x, 172, 22, 12, b, 1, WHITE); }
	}
	button(10, 196, 300, 28, "ZURÜCK", PANEL);
	center(0, 226, SW, 12, "AM BESTEN IM FREIEN. ERSTE SUCHE: EINIGE MINUTEN", 1, GREY);
}

static void draw_sys(void)
{
	char b[64], *p;
	rect(0, 0, SW, SH, NAVY);
	center(0, 4, SW, 22, "SYSTEM", 2, WHITE);
	text(10, 36, "AKKU", 1, GREY);
	if (si.bat < 0) put(b, "FEHLER");
	else { p = num(b, si.bat); p = put(p, si.bat_state >= 3 ? "  LÄDT" : si.bat_state ? "  NETZTEIL" : "  AKKUBETRIEB"); }
	text(110, 32, b, 2, WHITE);
	text(10, 62, "BEWEGUNG", 1, GREY);
	if (!acc_have) put(b, "KEINE DATEN");
	else { p = num(b, si.acc[0]); p = put(p, " "); p = num(p, si.acc[1]); p = put(p, " "); num(p, si.acc[2]); }
	text(110, 58, b, 2, acc_moved ? RGB(80, 230, 120) : WHITE);
	text(110, 78, acc_moved ? "SENSOR REAGIERT" : "GERÄT KRÄFTIG KIPPEN UND DREHEN", 1, acc_moved ? RGB(80, 230, 120) : YELL);
	text(10, 100, "BLUETOOTH", 1, GREY); text(110, 96, si.bt ? "GEFUNDEN" : "NICHT GEFUNDEN", 2, WHITE);
	text(10, 126, "SPEICHER", 1, GREY); p = num(b, si.free_mb); put(p, " MB FREI");
	text(110, 122, si.free_mb < 0 ? "FEHLER" : b, 2, WHITE);
	text(10, 152, "HELLIGKEIT", 1, GREY); p = num(b, si.light); put(p, dimmed ? " %  GEDIMMT" : light_done ? " %  GETESTET" : " %");
	text(110, 148, si.light < 0 ? "FEHLER" : b, 2, WHITE);
	button(10, 196, 145, 28, "DIMMEN", SEL); button(165, 196, 145, 28, "ZURÜCK", PANEL);
	center(0, 226, SW, 12, "OK: DIMMEN  R: ZURÜCK", 1, GREY);
}

void app_draw(void)
{
	char b[64], *p;
	int i, x, y;
	app_dirty = 0;
	switch (app_screen) {
	case SCR_DISPLAY: draw_display(); return;
	case SCR_MENU: {
		static const char *const item[8] = { "DISPLAY", "TOUCH", "TASTEN", "TON", "MIKROFON", "GPS", "SYSTEM", "BEENDEN" };
		rect(0, 0, SW, SH, NAVY);
		center(0, 4, SW, 24, "GO 700 TEST  VERSION 10", 2, WHITE);
		for (i = 0; i < 8; i++) button(10 + (i & 1) * 155, 34 + (i >> 1) * 46, 145, 40, item[i], i == sel ? SEL : PANEL);
		p = put(b, "ANTIPPEN ODER PFEILE + OK - ENDE IN "); p = num(p, shown_left); put(p, " S");
		center(0, 222, SW, 14, b, 1, GREY);
		return; }
	case SCR_TOUCH:
		for (y = 0; y < GY; y++)
			for (x = 0; x < GX; x++) {
				rect(x * 40, y * 40, 40, 40, NAVY);
				rect(x * 40 + 1, y * 40 + 1, 38, 38, cell[y][x] ? GREEN : PANEL);
			}
		if (t_flash) { rect(40, 90, 240, 60, BLACK); center(40, 90, 240, 60, "TOUCH KOMPLETT", 2, WHITE); }
		else {
			center(0, 84, SW, 20, "ALLE FELDER BERÜHREN", 2, WHITE);
			p = num(b, cells_done()); p = put(p, " VON 48");
			if (tx >= 0) { p = put(p, "   X "); p = num(p, tx); p = put(p, " Y "); num(p, ty); }
			center(0, 110, SW, 20, b, 2, YELL);
			center(0, 136, SW, 12, "ZURÜCK: 3 S STILL HALTEN ODER FERNBEDIENUNG", 1, WHITE);
		}
		if (tx >= 0) { rect(0, ty, SW, 1, YELL); rect(tx, 0, 1, SH, YELL); }
		return;
	case SCR_REMOTE: draw_remote(); return;
	case SCR_SOUND: draw_sound(); return;
	case SCR_MIC: draw_mic(); return;
	case SCR_GPS: draw_gps(); return;
	case SCR_SYS: draw_sys(); return;
	}
}
