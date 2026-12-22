/* Fuehrt build/testapp auf dem Mac aus: kleiner ARMv4T-Interpreter (nur ARM-Befehle)
 * mit nachgebildeten Geraeten /dev/fb, /dev/ts, /dev/remote und /proc.
 * Aufruf: armtest testapp szenario ausgabeordner
 * Szenariozeilen: "<ms> touch p x y" | "<ms> key code" | "<ms> shot name" | "0 watchdog" | "0 yoff n" | "0 quer" | "0 ohne" (neue Geraete fehlen) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/wait.h>
typedef uint32_t u;
#define MEM 0x4000000u
#define FBA 0x3000000u
static uint8_t *m; static u r[16]; static int N,Z,C,V;
static uint64_t clk = 5000000, steps; static int t0ms = 5000, watchdog, dirpos, nev, evts, evrc, evsh, alarm_at;
static const char *outdir; static int yoff, FW = 240, FH = 320;   /* wie am GO 700; "0 quer": 320x240 */
static struct { int t; char k; int a, b, c; char n[40]; int used; } ev[4096];
static int child, child_end = -1, child_st, nodev, halt, slow, rec_on = -1, light = 80, play_no, gps_t, gps_off, acc_t; static int primary = 16000, insel, recpos, creg[64];
static FILE *wav; static FILE *ton;
#define RECA 0x3200000u
static void die(const char *s, u v) { fprintf(stderr, "FEHLER %s %08x pc=%08x lr=%08x\n", s, v, r[15] - 8, r[14]); exit(3); }
static u ck(u a, u n) { if (a < 0x8000 || a >= MEM - n) die("Speicher", a); if (a & (n - 1)) die("Ausrichtung", a); return a; }
static u rw(u a) { u v; ck(a, 4); memcpy(&v, m + a, 4); return v; }
static void ww(u a, u v) { ck(a, 4); if (a < 0xb000 && a < 0x8000 + 0x10) die("Code", a); memcpy(m + a, &v, 4); }
static void shot(const char *n)
{
	char p[300]; int x, y; uint8_t h[54] = {'B','M'}; FILE *f;
	snprintf(p, sizeof p, "%s/%s.bmp", outdir, n); f = fopen(p, "wb");
	*(u *)(h + 2) = 54 + 320 * 240 * 3; *(u *)(h + 10) = 54; *(u *)(h + 14) = 40; *(u *)(h + 18) = 320; *(u *)(h + 22) = 240;
	h[26] = 1; h[28] = 24; fwrite(h, 1, 54, f);
	for (y = 239; y >= 0; y--) for (x = 0; x < 320; x++) {
		uint16_t c; memcpy(&c, FH > FW ? m + FBA + (x + yoff) * FW * 2 + (FW - 1 - y) * 2 : m + FBA + (y + yoff) * FW * 2 + x * 2, 2);
		fputc((c & 31) * 255 / 31, f); fputc((c >> 5 & 63) * 255 / 63, f); fputc((c >> 11) * 255 / 31, f);
	}
	fclose(f); printf("%6d ms  Bild %s\n", (int)(clk / 1000) - t0ms, n);
}
static int now(void) { return (int)(clk / 1000) - t0ms; }
static void timers(void)
{
	int i;
	for (i = 0; i < nev; i++) if (ev[i].k == 's' && !ev[i].used && ev[i].t <= now()) { ev[i].used = 1; shot(ev[i].n); }
	if (alarm_at && now() >= alarm_at) { printf("%6d ms  SIGALRM\n", now()); exit(9); }
}
static int nmea_block(char *o, int t)     /* erfundene Daten: ab 6 s mit Position; eine Zeile mit falscher Pruefsumme */
{
	char l[4][120]; int i, n = 0;
	int fix = t >= 6;
	snprintf(l[0], 120, "GPGGA,1204%02d.000,%s,%d,%02d,1.2,50.0,M,0.0,M,,", t % 60, fix ? "5000.1234,N,01000.5678,E" : ",,,", fix, fix ? 5 : 0);
	snprintf(l[1], 120, "GPGSV,2,1,06,03,45,120,%s,07,30,200,41,11,60,090,28,14,20,300,", fix ? "45" : "18");
	snprintf(l[2], 120, "GPGSV,2,2,06,19,15,040,33,22,70,010,38");
	snprintf(l[3], 120, "GPGSV,1,1,99,01,01,001,99");
	for (i = 0; i < 4; i++) { int c = i == 3 ? 1 : 0; char *q; for (q = l[i]; *q; q++) c ^= *q; n += sprintf(o + n, "$%s*%02X\r\n", l[i], c & 255); }
	return n;
}
static int dent(uint8_t *p, const char *n) { int l = (10 + (int)strlen(n) + 1 + 3) & ~3; *(uint16_t *)(p + 8) = (uint16_t)l; strcpy((char *)p + 10, n); return l; }
static u sys(int nr)
{
	char *s; int i; u a = r[0], b = r[1], c = r[2];
	switch (nr) {
	case 1: printf("%6d ms  exit %d (%s), %llu Befehle\n", now(), a, "Prozess", (unsigned long long)steps); fflush(stdout); _exit((int)a);
	case 2: { int p; fflush(stdout); p = fork(); if (p > 0) { child = p; child_end = -1; } else { child = 0; alarm_at = 0; } return (u)p; }
	case 114: if (c & 1) {                   /* WNOHANG: Kind laeuft wirklich fertig, zaehlt aber 1,5 s nachgestellte Zeit */
			if ((int)a != child) return (u)-10;
			if (child_end < 0) { while (waitpid(child, &child_st, 0) < 0) { } child_end = now() + 1500; }
			if (now() < child_end) return 0;
			if (b) ww(b, (u)child_st);
			return a; }
		{ int st; if ((int)a == child && child_end >= 0) return a; p_wait: if (waitpid((int)a, &st, 0) < 0) goto p_wait; printf("         Kind beendet, Status %x\n", st); if (b) ww(b, (u)st); return a; }
	case 27: alarm_at = now() + (int)a * 1000; return 0;
	case 37: printf("%6d ms  kill pid=%d sig=%d\n", now(), (int)a == child ? 0 : (int)a, b); return 0;
	case 6: if (a == 48 && wav) { fclose(wav); wav = 0; } return 0;
	case 5: s = (char *)m + ck(a, 1);
		if (!strcmp(s, "/proc")) { dirpos = 0; return 10; }
		if (!strcmp(s, "/dev/fb")) return 11;
		if (!strcmp(s, "/dev/ts")) return 12;
		if (!strcmp(s, "/dev/remote")) return 13;
		if (!strcmp(s, "/proc/1/stat")) return 21;
		if (!strcmp(s, "/proc/77/stat")) return 22;
		if (!strcmp(s, "/proc/78/stat")) return 23;
		if (strstr(s, "ergebnis.txt")) return 30;
		if (strstr(s, "aufnahme.wav")) { char p[300]; snprintf(p, sizeof p, "%s/aufnahme.wav", outdir); wav = fopen(p, "wb"); return 48; }
		if (nodev) return (u)-19;
		if (!strcmp(s, "/dev/dsp")) { char p[300]; snprintf(p, sizeof p, "%s/ton%d.raw", outdir, (int)now()); ton = fopen(p, "wb"); return 40; }
		if (!strcmp(s, "/dev/barc-snd")) return 41;
		if (!strcmp(s, "/dev/gpsdata")) { gps_t = 0; gps_off = 0; return 42; }
		if (!strcmp(s, "/dev/battery")) return 43;
		if (!strcmp(s, "/dev/acc")) { acc_t = now(); return 44; }
		if (!strcmp(s, "/dev/pwm")) return 45;
		if (!strcmp(s, "/sys/class/bluetooth/hci0")) return 46;
		if (!strncmp(s, "/proc/barcelona/", 16)) return 47;
		return (u)-2;
	case 118: if (a != 48) die("fsync", a); if (slow) clk += 2600000; return 0;
	case 91: if (a != RECA) die("munmap", a); return 0;
	case 99: if (nodev) return (u)-2; memset(m + ck(b, 4), 0, 64); ww(b, 0x4d44); ww(b + 4, 32768); ww(b + 16, 3200); return 0;
	case 85: s = (char *)m + a; if (watchdog && !strcmp(s, "/proc/77/fd/9")) { memcpy(m + b, "/dev/watchdog", 13); return 13; } return (u)-2;
	case 141: if (dirpos++) return 0; { uint8_t *p = m + b; i = dent(p, "."); i += dent(p + i, "1"); i += dent(p + i, "77"); i += dent(p + i, "78"); i += dent(p + i, "bus"); return (u)i; }
	case 3:
		if (a == 21) { memcpy(m + b, "1 (rc) S 0", 10); return 10; }
		if (a == 22 || a == 23) { memcpy(m + b, "77 (ttn) S 1", 12); return 12; }
		if (a == 12 || a == 13) for (i = 0; i < nev; i++) if (!ev[i].used && ev[i].k == (a == 12 ? 't' : 'k') && ev[i].t <= now()) {
			int16_t t[4] = { (int16_t)ev[i].a, (int16_t)ev[i].b, (int16_t)ev[i].c, 0 }; uint8_t k[8] = { 0x34, 0x12, 0, 0, 80, (uint8_t)ev[i].a, 0, 0 };
			ev[i].used = 1; memcpy(m + ck(b, 4), a == 12 ? (void *)t : (void *)k, 8); return 8; }
		if (a == 47) { memcpy(m + b, "1\n", 2); return 2; }
		if (a == 42) { char o[900]; int len; static int started; if (!started) started = now(); i = (now() - started) / 1000;
			if (gps_t > i) return (u)-11;
			len = nmea_block(o, gps_t) - gps_off; if (len > 77) len = 77; if (len > (int)c) len = (int)c;
			memcpy(m + b, o + gps_off, (size_t)len); gps_off += len; if (gps_off >= nmea_block(o, gps_t)) { gps_off = 0; gps_t++; } return (u)len; }
		if (a == 44) { if (acc_t >= now()) return (u)-11; ww(b, 512); ww(b + 4, (u)(500 + (now() / 400 % 2) * 60)); ww(b + 8, (u)-20); ww(b + 12, 0); acc_t += 50; return 28; }
		return (u)-11;
	case 4: if (a == 40) { ck(b, 2); if (c & 3) die("dsp", c); i = c > 4096 ? 4096 : (int)c; fwrite(m + b, 1, (size_t)i, ton); clk += (uint64_t)i * 1000000 / 64000; return (u)i; }
		if (a == 48) { ck(b, 1); ck(b + c - 1, 1); fwrite(m + b, 1, c, wav); fflush(wav); return c; }
		printf("--- ergebnis.txt ---\n%.*s--------------------\n", (int)c, (char *)m + b); return c;
	case 54: if (b == 0x4602) { memset(m + c, 0, 68); ww(c + 20, (u)(FW * FH * 4)); ww(c + 44, (u)FW * 2); return 0; }
		if (b == 0x4600) { memset(m + c, 0, 160); ww(c, (u)FW); ww(c + 4, (u)FH); ww(c + 8, (u)FW); ww(c + 12, (u)FH * 2); ww(c + 20, (u)yoff); ww(c + 24, 16); return 0; }
		if (a == 40) { if (b == 0xc0045002) { if (rw(c) != 16000) die("Rate", rw(c)); return 0; } if (b == 0x5001) { fclose(ton); return 0; } die("dsp ioctl", b); }
		if (a == 41) switch (b) {
			case 0x40045301: if (c >> 9 > 42) die("Wandlerregister", c); creg[c >> 9] = (int)(c & 511); insel = creg[32] >> 6 & 3; return 0;
			case 0x5303: case 0x5304: case 0x5308: case 0x5309: return (u)-25;
			case 0x80045310: if (rw(c)) die("Mikrofonwahl", c); return 0;
			case 0x4004530f: case 0x40045316: return b == 0x40045316 ? 0 : (u)-25;
			case 0x4014531d: primary = (int)rw(c); return 0;
			case 0x40145314: if (rw(c + 4) != 2 || rw(c + 8) != 16 || rw(c + 12) != 32768 || rw(c + 16) != 2) die("Puffer", c); return (int)rw(c) == primary ? 3 : (u)-22;
			case 0x40045317: rec_on = now(); recpos = 0; return c == 3 ? 0 : (u)-22;
			case 0x4004531a: { int n = (int)((int64_t)(now() - rec_on) * primary / 1000); if (halt && !(creg[25] & 2)) { rec_on += now() - (rec_on + (int)((int64_t)recpos * 1000 / primary)); n = recpos; }
				for (; recpos < n; recpos++) { int16_t v[2] = { (int16_t)(recpos * 7919 % 61 - 30), (int16_t)(insel || !(creg[25] & 2) || creg[0] & 128 ? recpos * 104729 % 81 - 40 : (recpos / 20 & 1 ? 700 : -700) + 200) }; if (!(creg[21] & 255)) v[0] = v[1] = 0; memcpy(m + RECA + (recpos & 32767) * 4, v, 4); }
				return (u)(n & 32767) * 4; }
			case 0x40045318: rec_on = -1; return 0;
			case 0x40045315: return (u)-25;
		}
		if (a == 43 && b == 0x80084203) { ww(c, 4012 | 4000 << 16); ww(c + 4, 3); return 0; }
		if (a == 45) { if (b == 0x8004540b) return (u)light; if (b == 0x40045409) { light = (int)c; printf("%6d ms  Licht %d\n", now(), light); return 0; } }
		return (u)-22;
	case 192: if (r[4] == 41) { if (b != 131072 || r[5]) die("mmap", b); return RECA; }
		if (r[4] != 11 || r[5] || c != 3 || r[3] != 1) die("mmap", r[4]); return FBA;
	case 78: ww(a, (u)(clk / 1000000)); ww(a + 4, (u)(clk % 1000000)); return 0;
	case 162: clk += rw(a) * 1000000ull + rw(a + 4) / 1000; timers(); return 0;
	}
	die("Systemaufruf", (u)nr); return 0;
}
static u shift(u op, int *co)
{
	u v = r[op & 15], n; int t = op >> 5 & 3; *co = C;
	if (op & 16) { n = r[op >> 8 & 15] & 255; if ((op & 15) == 15) v += 4; if (!n) return v; }
	else { n = op >> 7 & 31; if (!n) { if (t == 0) return v; if (t == 3) { *co = v & 1; return (u)C << 31 | v >> 1; } n = 32; } }
	switch (t) {
	case 0: *co = n > 32 ? 0 : v >> (32 - n) & 1; return n > 31 ? 0 : v << n;
	case 1: *co = n > 32 ? 0 : v >> (n - 1) & 1; return n > 31 ? 0 : v >> n;
	case 2: if (n > 31) { *co = v >> 31; return (u)((int)v >> 31); } *co = v >> (n - 1) & 1; return (u)((int)v >> n);
	}
	n &= 31; if (!n) { *co = v >> 31; return v; } *co = v >> (n - 1) & 1; return v >> n | v << (32 - n);
}
static int cond(int c)
{
	int x;
	switch (c >> 1) { case 0: x = Z; break; case 1: x = C; break; case 2: x = N; break; case 3: x = V; break;
	case 4: x = C && !Z; break; case 5: x = N == V; break; case 6: x = !Z && N == V; break; default: return 1; }
	return x ^ (c & 1);
}
static void run(void)
{
	for (;;) {
		u pc = r[15], op; ck(pc, 4); memcpy(&op, m + pc, 4); r[15] = pc + 8; steps++;
		u rn = op >> 16 & 15, rd = op >> 12 & 15, nx = pc + 4;
		if (op >> 28 == 15) die("Befehl", op);
		if (!cond(op >> 28)) { r[15] = nx; continue; }
		if ((op & 0x0F000000) == 0x0F000000) { int nr = op & 0xFFFFFF; if (nr < 0x900000) die("swi", op); r[0] = sys(nr - 0x900000); }
		else if ((op & 0x0E000000) == 0x0A000000) { if (op & 1 << 24) r[14] = nx; nx = pc + 8 + (u)((int)(op << 8) >> 6); }
		else if ((op & 0x0FFFFFF0) == 0x012FFF10) { nx = r[op & 15]; if (nx & 1) die("Thumb", nx); }
		else if ((op & 0x0FC000F0) == 0x90) { u v = r[op & 15] * r[op >> 8 & 15]; if (op & 1 << 21) v += r[rd]; r[rn] = v; if (op & 1 << 20) { N = v >> 31; Z = !v; } }
		else if ((op & 0x0F8000F0) == 0x800090) {
			uint64_t v = op & 1 << 22 ? (uint64_t)((int64_t)(int)r[op & 15] * (int)r[op >> 8 & 15]) : (uint64_t)r[op & 15] * r[op >> 8 & 15];
			if (op & 1 << 21) v += (uint64_t)r[rn] << 32 | r[rd];
			r[rd] = (u)v; r[rn] = (u)(v >> 32); if (op & 1 << 20) { N = v >> 63; Z = !v; } }
		else if ((op & 0x0E000090) == 0x90 && (op & 0x60)) {
			u off = op & 1 << 22 ? (op >> 4 & 0xF0) | (op & 15) : r[op & 15], a = r[rn], e = op & 1 << 23 ? a + off : a - off; int p = op >> 24 & 1, w = op >> 21 & 1;
			u ad = p ? e : a; int k = op >> 5 & 3; uint16_t h;
			if (op & 1 << 20) { u v; if (k == 2) v = (u)(int8_t)m[ck(ad, 1)]; else { memcpy(&h, m + ck(ad, 2), 2); v = k == 1 ? h : (u)(int16_t)h; }
				if (!p || w) r[rn] = e; r[rd] = v; }
			else { if (k != 1) die("ldrd/strd", op); h = (uint16_t)r[rd]; memcpy(m + ck(ad, 2), &h, 2); if (!p || w) r[rn] = e; } }
		else if ((op & 0x0C000000) == 0x04000000) {
			int co; u off = op & 1 << 25 ? shift(op & 0xFEF, &co) : op & 0xFFF, a, e; if ((op & 1 << 25) && (op & 16)) die("Befehl", op);
			a = r[rn]; e = op & 1 << 23 ? a + off : a - off; int p = op >> 24 & 1, w = op >> 21 & 1; u ad = p ? e : a;
			if (op & 1 << 20) { u v = op & 1 << 22 ? m[ck(ad, 1)] : rw(ad); if (!p || w) r[rn] = e; if (rd == 15) nx = v & ~3u; else r[rd] = v; }
			else { u v = r[rd]; if (op & 1 << 22) m[ck(ad, 1)] = (uint8_t)v; else ww(ad, v); if (!p || w) r[rn] = e; } }
		else if ((op & 0x0E000000) == 0x08000000) {
			int i, n = __builtin_popcount(op & 0xFFFF); u a = r[rn], ad = op & 1 << 23 ? a : a - 4 * n, wb = op & 1 << 23 ? a + 4 * n : ad;
			if (op & 1 << 22) die("Befehl", op);
			if (!!(op & 1 << 24) == !!(op & 1 << 23)) ad += 4;
			if (op & 1 << 20) { if (op & 1 << 21) r[rn] = wb; for (i = 0; i < 16; i++) if (op >> i & 1) { u v = rw(ad); ad += 4; if (i == 15) nx = v & ~3u; else r[i] = v; } }
			else { for (i = 0; i < 16; i++) if (op >> i & 1) { ww(ad, r[i]); ad += 4; } if (op & 1 << 21) r[rn] = wb; } }
		else if ((op & 0x0C000000) == 0) {
			int o = op >> 21 & 15, s = op >> 20 & 1, co = C; u a = r[rn], b, v = 0; uint64_t q; int ar = 0;
			if (o >= 8 && o < 12 && !s) die("Befehl", op);
			if (!(op & 1 << 25) && (op & 0x90) == 0x90) die("Befehl", op);
			if (op & 1 << 25) { int ro = op >> 7 & 30; b = op & 255; if (ro) { b = b >> ro | b << (32 - ro); co = b >> 31; } } else b = shift(op & 0xFFF, &co);
			#define ADD(x, y, c) (ar = 1, q = (uint64_t)(x) + (u)(y) + (c), v = (u)q, s ? (co = q >> 32 & 1, V = (~((x) ^ (y)) & ((x) ^ v)) >> 31) : 0)
			switch (o) {
			case 0: case 8: v = a & b; break; case 1: case 9: v = a ^ b; break;
			case 2: case 10: ADD(a, ~b, 1u); break; case 3: ADD(b, ~a, 1u); break;
			case 4: case 11: ADD(a, b, 0u); break; case 5: ADD(a, b, (u)C); break;
			case 6: ADD(a, ~b, (u)C); break; case 7: ADD(b, ~a, (u)C); break;
			case 12: v = a | b; break; case 13: v = b; break; case 14: v = a & ~b; break; case 15: v = ~b; }
			(void)ar; if (s) { if (rd == 15) die("Befehl", op); N = v >> 31; Z = !v; C = co; }
			if (o < 8 || o > 11) { if (rd == 15) nx = v & ~3u; else r[rd] = v; } }
		else die("Befehl", op);
		r[15] = nx;
		if (steps > 4000000000ull) die("Endlosschleife", 0);
	}
}
int main(int ac, char **av)
{
	FILE *f; char l[200]; uint8_t *e; long n; int i; (void)ac; (void)evts; (void)evrc; (void)evsh;
	m = calloc(1, MEM); outdir = av[3]; f = fopen(av[1], "rb"); e = malloc(1 << 20); n = (long)fread(e, 1, 1 << 20, f); fclose(f); (void)n;
	for (i = 0; i < *(uint16_t *)(e + 44); i++) { u *p = (u *)(void *)(e + 52 + 32 * i); memcpy(m + p[2], e + p[1], p[4]); }
	r[15] = *(u *)(void *)(e + 24); r[13] = MEM - 0x100;
	f = fopen(av[2], "r");
	while (fgets(l, sizeof l, f)) { int t; char k[20]; if (sscanf(l, "%d %19s", &t, k) != 2) continue;
		if (!strcmp(k, "watchdog")) { watchdog = 1; continue; }
		if (!strcmp(k, "langsam")) { slow = 1; continue; }
		if (!strcmp(k, "stillstand")) { halt = 1; continue; }
		if (!strcmp(k, "ohne")) { nodev = 1; continue; }
		if (!strcmp(k, "quer")) { FW = 320; FH = 240; continue; }
		if (!strcmp(k, "yoff")) { sscanf(l, "%*d %*s %d", &yoff); continue; }
		ev[nev].t = t; ev[nev].k = k[0];
		if (k[0] == 's') sscanf(l, "%*d %*s %39s", ev[nev].n); else sscanf(l, "%*d %*s %d %d %d", &ev[nev].a, &ev[nev].b, &ev[nev].c);
		nev++; }
	fclose(f);
	for (i = 0; i < 320 * 240; i++) { uint16_t c = 0x1234; memcpy(m + FBA + yoff * FW * 2 + i * 2, &c, 2); }
	run(); return 0;
}
