/* TomTom-Seite: Linux 2.6.13 (alte ARM-ABI), ohne Bibliotheken.
 * Haelt das Navigationsprogramm an, weil es sonst Touch- und Tastenereignisse
 * wegliest und ueber das Bild malt; setzt es am Ende immer fort. */
#include "app.h"

#define O_RDONLY 0
#define O_RDWR 2
#define O_WRITE_NEW (1 | 0100 | 01000)
#define O_NONBLOCK 04000
#define SIGKILL 9
#define SIGCONT 18
#define SIGSTOP 19
#define BASE "/mnt/sdcard/testapp/"

#define STR2(x) #x
#define STR(x) STR2(x)
#define SYS(name, nr) \
__attribute__((naked, noinline)) static int name(int a, int b, int c, int d) \
{ __asm__ volatile("swi #" STR(0x900000 + nr) "\n\tbx lr" : : : "memory"); }
SYS(sys_exit, 1) SYS(sys_fork, 2) SYS(sys_read, 3) SYS(sys_write, 4) SYS(sys_open, 5)
SYS(sys_close, 6) SYS(sys_alarm, 27) SYS(sys_kill, 37) SYS(sys_ioctl, 54)
SYS(sys_gettimeofday, 78) SYS(sys_readlink, 85) SYS(sys_wait4, 114) SYS(sys_getdents, 141)
SYS(sys_fsync, 118) SYS(sys_nanosleep, 162) SYS(sys_munmap, 91) SYS(sys_statfs, 99)

__attribute__((naked, noinline)) static void *sys_mmap2(int addr, int len, int prot, int flags, int fd, int pgoff)
{ __asm__ volatile("push {r4, r5, lr}\n\tldr r4, [sp, #12]\n\tldr r5, [sp, #16]\n\t"
	"swi #" STR(0x900000 + 192) "\n\tpop {r4, r5, lr}\n\tbx lr" : : : "memory"); }

/* vom Compiler erwartete Hilfen; ARM920T hat keine Division */
void *memset(void *d, int c, unsigned n) { volatile u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { volatile u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
void __aeabi_memset(void *d, unsigned n, int c) { memset(d, c, n); }
void __aeabi_memset4(void *d, unsigned n, int c) { memset(d, c, n); }
void __aeabi_memset8(void *d, unsigned n, int c) { memset(d, c, n); }
void __aeabi_memclr(void *d, unsigned n) { memset(d, 0, n); }
void __aeabi_memclr4(void *d, unsigned n) { memset(d, 0, n); }
void __aeabi_memclr8(void *d, unsigned n) { memset(d, 0, n); }
void __aeabi_memcpy(void *d, const void *s, unsigned n) { memcpy(d, s, n); }
void __aeabi_memcpy4(void *d, const void *s, unsigned n) { memcpy(d, s, n); }
void __aeabi_memcpy8(void *d, const void *s, unsigned n) { memcpy(d, s, n); }
unsigned __udivsi3(unsigned n, unsigned d)
{
	unsigned q = 0, r = 0; int i;
	for (i = 31; i >= 0; i--) { r = r << 1 | (n >> i & 1); if (r >= d) { r -= d; q |= 1u << i; } }
	return q;
}
int __divsi3(int a, int b)
{
	unsigned q = __udivsi3(a < 0 ? -(unsigned)a : (unsigned)a, b < 0 ? -(unsigned)b : (unsigned)b);
	return (a ^ b) < 0 ? -(int)q : (int)q;
}
unsigned __aeabi_uidiv(unsigned a, unsigned b) { return __udivsi3(a, b); }
int __aeabi_idiv(int a, int b) { return __divsi3(a, b); }
int __modsi3(int a, int b) { return a - __divsi3(a, b) * b; }
unsigned __umodsi3(unsigned a, unsigned b) { return a - __udivsi3(a, b) * b; }
__attribute__((naked)) void __aeabi_idivmod(void)
{ __asm__ volatile("push {r0, r1, lr}\n\tbl __divsi3\n\tpop {r1, r2, lr}\n\tmul r3, r0, r2\n\tsub r1, r1, r3\n\tbx lr"); }
__attribute__((naked)) void __aeabi_uidivmod(void)
{ __asm__ volatile("push {r0, r1, lr}\n\tbl __udivsi3\n\tpop {r1, r2, lr}\n\tmul r3, r0, r2\n\tsub r1, r1, r3\n\tbx lr"); }

static void msleep(int ms) { int ts[2]; ts[0] = 0; ts[1] = ms * 1000000; sys_nanosleep((int)ts, 0, 0, 0); }
static u32 now_ms(void) { u32 tv[2]; sys_gettimeofday((int)tv, 0, 0, 0); return tv[0] * 1000u + tv[1] / 1000u; }
static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static char *cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *catn(char *p, u32 v)
{ char t[12]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *p++ = t[--n]; *p = 0; return p; }

static char big[4096], small[128], path[64];

/* 1, wenn der Prozess den Hardware-Watchdog offen haelt (Anhalten wuerde einen Neustart ausloesen) */
static int holds_watchdog(const char *pid)
{
	int fd, n;
	for (fd = 0; fd < 64; fd++) {
		char *p = cat(cat(cat(path, "/proc/"), pid), "/fd/"); catn(p, (u32)fd);
		n = sys_readlink((int)path, (int)small, sizeof small - 1, 0);
		if (n < 8) continue;
		small[n] = 0;
		if (small[n - 8] == 'w' && small[n - 7] == 'a' && small[n - 3] == 'd' && small[n - 1] == 'g') return 1;
	}
	return 0;
}

/* sig = 0: nur pruefen. Alle Threads von "ttn" sind unter diesem Kernel eigene Prozesse. */
static int signal_ttn(int sig, int *dog)
{
	int d = sys_open((int)"/proc", O_RDONLY, 0, 0), n, cnt = 0;
	if (d < 0) return 0;
	while ((n = sys_getdents(d, (int)big, sizeof big, 0)) > 0) {
		int o = 0;
		while (o < n) {
			const char *name = big + o + 10;            /* ino, off, reclen(16), name */
			int rl = *(u16 *)(void *)(big + o + 8), f, r, pid = 0, i;
			o += rl;
			if (name[0] < '0' || name[0] > '9') continue;
			for (i = 0; name[i]; i++) pid = pid * 10 + name[i] - '0';
			cat(cat(cat(path, "/proc/"), name), "/stat");
			f = sys_open((int)path, O_RDONLY, 0, 0);
			if (f < 0) continue;
			r = sys_read(f, (int)small, sizeof small - 1, 0);
			sys_close(f, 0, 0, 0);
			if (r < 1) continue;
			small[r] = 0;
			for (i = 0; small[i] && small[i] != '('; i++) ;
			if (small[i] != '(' || small[i+1] != 't' || small[i+2] != 't' || small[i+3] != 'n' || small[i+4] != ')') continue;
			cnt++;
			if (dog && holds_watchdog(name)) *dog = 1;
			if (sig) sys_kill(pid, sig, 0, 0);
		}
	}
	sys_close(d, 0, 0, 0);
	return cnt;
}

int plat_err;
static int fail(int step, int r) { plat_err = step * 1000 + (r < 0 ? -r : 0); return -1; }
static u16 saved[SW * SH];

/* ---- Ton ----
 * Wiedergabe ueber /dev/dsp (OSS-Nachbildung im TomTom-Kernel, nur Ausgabe, 16 Bit stereo).
 * Aufnahme ueber /dev/barc-snd: Puffer anfordern, einblenden, laufen lassen, Position abfragen. */
#define RECMAX 24000               /* Abtastwerte je Aufnahme: 1,5 s */
#define RING 32768                 /* Ringpuffer im Kernel, stereo */
static short rec[MICS][RECMAX][2];
static int rec_n, rec_clip, rec_skip, ring_pos, rec_rate = 16000, play_pid, snd = -1, snd_h = -1;
static volatile short *snd_buf;
#define SND_BYTES (RING * 4)

static int wave(u32 ph)            /* sinusaehnlich aus Parabeln, +-8000 */
{
	int x = (int)(ph >> 16 & 0x7FFF), y = (x >> 7) * (256 - (x >> 7)) * 125 >> 8;
	return (ph >> 31) ? -y : y;
}

static void player(int c)
{
	static short out[1024 * 2];
	static const int hz[3] = { 440, 880, 1760 };
	int f, rate = 16000, i, k, r, o, total, ch = 0, mean = 0, gain = 256; u32 ph = 0, step, pos = 0;
	sys_alarm(20, 0, 0, 0);
	f = sys_open((int)"/dev/dsp", 1, 0, 0);
	if (f < 0) sys_exit(-f & 127, 0, 0, 0);
	r = sys_ioctl(f, (int)0xC0045002, (int)&rate, 0);          /* SNDCTL_DSP_SPEED; liefert die echte Rate */
	if (r < 0 || rate < 4000 || rate > 96000) sys_exit(126, 0, 0, 0);
	if (c) {                                                   /* lauteren Kanal waehlen, auf gute Lautstaerke bringen */
		int max = 1;
		c--; ch = mic_level[c][1] > mic_level[c][0];
		for (i = 0; i < RECMAX; i++) mean += rec[c][i][ch];
		mean /= RECMAX;
		for (i = 0; i < RECMAX; i++) { int v = rec[c][i][ch] - mean; if (v < 0) v = -v; if (v > max) max = v; }
		gain = 16000 * 256 / max; if (gain > 64 * 256) gain = 64 * 256;
		c++;
	}
	step = (u32)rec_rate * 4096u / (u32)rate;
	total = c ? (int)(RECMAX * 4u / (step >> 10 ? step >> 10 : 1)) : rate * 3 / 2;
	for (i = 0; i < total; ) {
		for (k = 0; k < 1024; k++, i++) {
			int v = 0;
			if (c) {
				u32 q = pos >> 12;
				if (q < RECMAX) v = (rec[c - 1][q][ch] - mean) * (gain >> 4) >> 4;
				v = v > 32000 ? 32000 : v < -32000 ? -32000 : v; pos += step;
			}
			else if (i < total) {
				int n = i / (rate / 2), in = i - n * (rate / 2), left = rate / 2 - in;
				if (n > 2) n = 2;
				ph += (u32)hz[n] * (0xFFFFFFFFu / (u32)rate);
				v = wave(ph);
				if (in < 256) v = v * in >> 8;             /* weich ein- und ausblenden */
				if (left < 1024) v = left < 256 ? 0 : v * (left - 256) >> 10;
			}
			out[k * 2] = out[k * 2 + 1] = (short)v;
		}
		for (o = 0; o < (int)sizeof out; o += r) {
			r = sys_write(f, (int)out + o, (int)sizeof out - o, 0);
			if (r <= 0) sys_exit(125, 0, 0, 0);
		}
	}
	sys_ioctl(f, 0x5001, 0, 0);                                /* SNDCTL_DSP_SYNC */
	sys_close(f, 0, 0, 0);
	sys_exit(0, 0, 0, 0);
}

int plat_play(int clip)
{
	plat_play_stop();
	play_pid = sys_fork(0, 0, 0, 0);
	if (!play_pid) player(clip);
	if (play_pid < 0) { int r = play_pid; play_pid = 0; return fail(1, r); }
	return 0;
}

int plat_play_state(void)
{
	int st = 0, r;
	if (!play_pid) return 0;
	r = sys_wait4(play_pid, (int)&st, 1, 0);                    /* WNOHANG */
	if (r == 0 || r == -4) return 1;
	play_pid = 0;
	return st ? fail(2, -(st >> 8 & 127 ? st >> 8 & 127 : st & 127)) : 0;
}

void plat_play_stop(void)
{
	int st;
	if (!play_pid) return;
	sys_kill(play_pid, SIGKILL, 0, 0);
	while (sys_wait4(play_pid, (int)&st, 0, 0) == -4) ;
	play_pid = 0;
}

/* Der Kernel fuellt den Puffer unter einer anderen Adresse. Der virtuell adressierte
 * Daten-Cache (16 KB) muss vor dem Lesen verdraengt werden. */
static void evict(void) { volatile u16 *p = saved; int i; for (i = 0; i < 76800; i += 16) (void)p[i]; }

/* Aufnahme mit Version 8: nach dem Umschalten 0,3 s Einschwingstoss, danach Ruhe ohne Stimme; nur Eingang 2
 * rechts rauscht 20mal staerker als der Rest. Deshalb hier volle Verstaerkung und 1 s Wartezeit:
 * 1 Eingang 2, 2 Eingang 2 ohne Mikrofonspannung, 3 Eingang 3, 4 Eingang 1, 5 Eingang 2 mit Schalter 0x5308,
 * 6 Eingang 1 ohne Mikrofonspannung, 7 Vorverstaerker stumm, 8 Wandler digital stumm (muss genau 0 liefern). */
static void codec_set(int reg, int v) { sys_ioctl(snd, 0x40045301, reg << 9 | v, 0); }

static void mic_select(int c)
{
	static const u8 path[MICS] = { 0x70, 0x70, 0xB0, 0x30, 0x70, 0x30, 0x70, 0x70 };
	codec_set(25, c == 1 || c == 5 ? 0xFC : 0xFE);             /* Bit 1: Mikrofonspannung */
	codec_set(0, c == 6 ? 0x180 : 0x13F);
	codec_set(1, c == 6 ? 0x180 : 0x13F);
	codec_set(21, c == 7 ? 0x100 : 0x1C3);
	codec_set(22, c == 7 ? 0x100 : 0x1C3);
	codec_set(32, path[c]);
	codec_set(33, path[c]);
	if (c == 4 || c == 5) sys_ioctl(snd, c == 4 ? 0x5308 : 0x5309, 0, 0);
	rec_skip = rec_rate;                                       /* Einschwingen verwerfen */
	rec_n = 0;
}

/* Alle Abschnitte hintereinander, stereo, 16 Bit; nur auf der Speicherkarte des Geraets. Stueckweise, damit
 * die Anzeige den Fortschritt zeigt und nach einem Haenger das schon Geschriebene erhalten bleibt. */
static int wav = -1, last_pos;
static u32 wav_o, t_pos;

void plat_save_stop(void) { if (wav >= 0) sys_close(wav, 0, 0, 0); wav = -1; wav_o = 0; }

int plat_save_step(void)
{
	u32 h[11], n = sizeof rec, part = n - wav_o > 32768 ? 32768 : n - wav_o;
	int r;
	if (wav < 0) {
		wav_o = 0;
		wav = sys_open((int)(BASE "aufnahme.wav"), O_WRITE_NEW, 0666, 0);
		if (wav < 0) return fail(8, wav);
		h[0] = 0x46464952; h[1] = n + 36; h[2] = 0x45564157; h[3] = 0x20746D66; h[4] = 16;
		h[5] = 2 << 16 | 1; h[6] = (u32)rec_rate; h[7] = (u32)rec_rate * 4; h[8] = 16 << 16 | 4;
		h[9] = 0x61746164; h[10] = n;
		r = sys_write(wav, (int)h, 44, 0);
	} else {
		r = sys_write(wav, (int)rec + (int)wav_o, (int)part, 0);
		if (r > 0) wav_o += (u32)r;
	}
	if (r <= 0) { plat_save_stop(); return fail(9, r); }
	sys_fsync(wav, 0, 0, 0);
	if (wav_o < n) return (int)(wav_o >> 10) * 100 / (int)(n >> 10);
	plat_save_stop();
	return 100;
}

static void mic_measure(int c)
{
	int ch, i;
	for (ch = 0; ch < 2; ch++) {
		int mean = 0, sum = 0;
		for (i = 0; i < RECMAX; i++) mean += rec[c][i][ch];
		mean /= RECMAX;
		for (i = 0; i < RECMAX; i++) { int v = rec[c][i][ch] - mean; sum += v < 0 ? -v : v; }
		mic_level[c][ch] = sum / RECMAX;
	}
}

int plat_rec_start(void)
{
	/* Mikrofoneingang des Wandlers WM8971, Werte wie im Navigationsprogramm: Register << 9 | Wert */
	static const u16 codec[5] = { 0x0124, 0x0324, 0x2BC3, 0x2DC3, 0x18C4 };
	static const int rates[5] = { 16000, 8000, 11025, 22050, 44100 };
	int i, r = 0, q[5];
	plat_play_stop(); plat_rec_stop();
	rec_clip = ring_pos = 0; last_pos = -1;
	snd = sys_open((int)"/dev/barc-snd", O_RDWR, 0, 0);
	if (snd < 0) return fail(3, snd);
	for (i = 0; i < 5; i++) sys_ioctl(snd, 0x40045301, codec[i], 0);
	q[0] = 0; sys_ioctl(snd, (int)0x80045310, (int)q, 0);      /* internes Mikrofon, ausser ein externes steckt */
	q[0] = 16000; q[1] = 2; q[2] = 16; q[3] = 1024; q[4] = 4;   /* belegt: dann bleibt die laufende Rate */
	sys_ioctl(snd, 0x4014531D, (int)q, 0);
	for (i = 0; i < 5; i++) {
		q[0] = rates[i]; q[1] = 2; q[2] = 16; q[3] = RING; q[4] = 2;
		snd_h = sys_ioctl(snd, 0x40145314, (int)q, 0);
		if (snd_h < 0) { r = snd_h; snd_h = -1; plat_rec_stop(); return fail(4, r); }
		sys_ioctl(snd, 0x40045316, snd_h, 0);
		snd_buf = sys_mmap2(0, SND_BYTES, 3, 1, snd, 0);
		if ((u32)snd_buf >= 0xFFFFF000u) { r = (int)snd_buf; snd_buf = 0; plat_rec_stop(); return fail(5, r); }
		r = sys_ioctl(snd, 0x40045317, snd_h, 0);
		if (r >= 0) { rec_rate = rates[i]; mic_select(0); return 0; }
		sys_munmap((int)snd_buf, SND_BYTES, 0, 0); snd_buf = 0;
		sys_ioctl(snd, 0x40045315, snd_h, 0); snd_h = -1;
	}
	plat_rec_stop();
	return fail(6, r);
}

int plat_rec_poll(int *clip)
{
	int pos;
	if (snd_h < 0) return -1;
	pos = sys_ioctl(snd, 0x4004531A, snd_h, 0);                /* in Bytes */
	if (pos < 0) return fail(7, pos);
	pos = pos / 4 & (RING - 1);
	if (pos != last_pos) { last_pos = pos; t_pos = now_ms(); }
	else if (now_ms() - t_pos > 1500) {                        /* Wandler liefert nichts: Abschnitt auslassen */
		mic_stall |= 1 << rec_clip;
		memset(rec[rec_clip], 0, sizeof rec[0]);
		mic_level[rec_clip][0] = mic_level[rec_clip][1] = 0;
		t_pos = now_ms(); ring_pos = pos;
		if (++rec_clip == MICS) return 0;
		*clip = rec_clip;
		mic_select(rec_clip);
		return 1;
	}
	evict();
	while (ring_pos != pos) {
		int l = snd_buf[ring_pos * 2], r = snd_buf[ring_pos * 2 + 1];
		ring_pos = (ring_pos + 1) & (RING - 1);
		if (rec_skip) { rec_skip--; continue; }
		rec[rec_clip][rec_n][0] = (short)l; rec[rec_clip][rec_n][1] = (short)r;
		if (++rec_n < RECMAX) continue;
		mic_measure(rec_clip);
		if (++rec_clip == MICS) return 0;
		*clip = rec_clip;
		mic_select(rec_clip);
		ring_pos = pos;                                        /* Rest gehoert noch zum alten Eingang */
	}
	return 1;
}

void plat_rec_stop(void)
{
	if (snd < 0) return;
	if (snd_h >= 0) sys_ioctl(snd, 0x40045318, snd_h, 0);
	if (snd_h >= 0) {                                          /* Werte des Navigationsprogramms */
		sys_ioctl(snd, 0x5309, 0, 0);
		codec_set(25, 0xFE); codec_set(0, 0x124); codec_set(1, 0x124);
		codec_set(21, 0x1C3); codec_set(22, 0x1C3); codec_set(32, 0x60); codec_set(33, 0x60);
	}
	if (snd_buf) sys_munmap((int)snd_buf, SND_BYTES, 0, 0);
	if (snd_h >= 0) sys_ioctl(snd, 0x40045315, snd_h, 0);
	sys_close(snd, 0, 0, 0);
	snd = snd_h = -1; snd_buf = 0;
}

/* ---- GPS: dieselben Quellen in derselben Reihenfolge wie das Navigationsprogramm ---- */
static int gps = -1;
int plat_gps_open(void)
{
	gps = sys_open((int)"/var/run/gpspipe", O_RDWR | O_NONBLOCK | 0400, 0, 0);
	if (gps < 0) gps = sys_open((int)"/dev/gpsdata", O_RDWR | O_NONBLOCK | 0400, 0, 0);
	return gps < 0;
}
void plat_gps_poll(void)
{
	int n, i;
	for (i = 0; i < 8 && (n = sys_read(gps, (int)big, 512, 0)) > 0; i++) app_gps(big, n);
}
void plat_gps_close(void) { if (gps >= 0) sys_close(gps, 0, 0, 0); gps = -1; }

/* ---- Akku, Bewegungssensor, Beleuchtung, Bluetooth, Speicher ---- */
static int bat = -1, acc = -1, pwm = -1, light0 = -1;
void plat_sys_open(void)
{
	bat = sys_open((int)"/dev/battery", O_RDWR, 0, 0);
	acc = sys_open((int)"/dev/acc", O_NONBLOCK, 0, 0);
	pwm = sys_open((int)"/dev/pwm", O_RDWR, 0, 0);
	if (pwm >= 0) light0 = sys_ioctl(pwm, (int)0x8004540B, 0, 0);
}
void plat_sys_poll(struct sysinfo *s)
{
	u8 b[8]; int a[7], i, f; u32 fs[32];
	s->bat = -1; s->acc_ok = 0; s->free_mb = -1;
	if (bat >= 0 && sys_ioctl(bat, (int)0x80084203, (int)b, 0) >= 0) { s->bat = b[0] | b[1] << 8; s->bat_ref = b[2] | b[3] << 8; s->bat_state = b[4]; }
	if (acc >= 0) for (i = 0; i < 300 && sys_read(acc, (int)a, 28, 0) == 28; i++) { s->acc_ok = 1; s->acc[0] = a[1]; s->acc[1] = a[2]; s->acc[2] = a[3]; }
	s->light = pwm >= 0 ? sys_ioctl(pwm, (int)0x8004540B, 0, 0) : -1;
	f = sys_open((int)"/sys/class/bluetooth/hci0", O_RDONLY, 0, 0);
	s->bt = f >= 0; if (f >= 0) sys_close(f, 0, 0, 0);
	if (!sys_statfs((int)"/mnt/sdcard", (int)fs, 0, 0) && fs[1] >= 512) s->free_mb = (int)((fs[4] >> 4) * (fs[1] >> 9) >> 7);
}
void plat_sys_close(void)
{
	if (bat >= 0) sys_close(bat, 0, 0, 0);
	if (acc >= 0) sys_close(acc, 0, 0, 0);
	if (pwm >= 0) sys_close(pwm, 0, 0, 0);
	bat = acc = pwm = -1;
}
void plat_light(int percent)       /* < 0: urspruengliche Helligkeit */
{
	if (percent < 0) percent = light0 > 0 && light0 <= 100 ? light0 : 100;
	if (pwm >= 0) sys_ioctl(pwm, 0x40045409, percent, 0);
}

static char *hw(char *p, const char *name)
{
	int f, n = 0; char *q;
	p = cat(cat(cat(p, "  "), name), "=");
	cat(cat(path, "/proc/barcelona/"), name);
	f = sys_open((int)path, O_RDONLY, 0, 0);
	if (f >= 0) { n = sys_read(f, (int)small, 20, 0); sys_close(f, 0, 0, 0); }
	for (q = small; n-- > 0 && *q > ' '; ) *p++ = *q++;
	*p = 0;
	return cat(p, "\r\n");
}

static void save_result(int fb_ok, int bpp, int w, int h, int ts, int rc, int stopped)
{
	int f = sys_open((int)(BASE "ergebnis.txt"), O_WRITE_NEW, 0666, 0), i, x, y, n = 0;
	static const char *const kname[11] = { "", "Menue rechts", "Tastatur", "hoch", "rechts", "Vol +", "Menue links", "links", "runter", "Vol -", "OK" };
	char *p = big;
	if (f < 0) return;
	p = cat(p, "Version 10\r\nDisplay: "); p = cat(p, fb_ok ? "geoeffnet " : "FEHLER ");
	p = catn(p, (u32)w); p = cat(p, "x"); p = catn(p, (u32)h); p = cat(p, " "); p = catn(p, (u32)bpp); p = cat(p, " bpp\r\n");
	for (y = 0; y < GY; y++) for (x = 0; x < GX; x++) n += cell[y][x];
	p = cat(p, "Touch: "); p = cat(p, ts >= 0 ? "geoeffnet, " : "FEHLER, ");
	p = catn(p, (u32)touch_events); p = cat(p, " Ereignisse, "); p = catn(p, (u32)n); p = cat(p, " von 48 Feldern\r\n");
	p = cat(p, "Fernbedienung: "); p = cat(p, rc >= 0 ? "geoeffnet\r\n" : "FEHLER\r\n");
	for (i = 1; i <= 10; i++) { p = cat(p, "  Code "); p = catn(p, (u32)i); p = cat(p, " "); p = cat(p, kname[i]); p = cat(p, ": "); p = catn(p, key_count[i]); p = cat(p, "x\r\n"); }
	p = cat(p, "  andere: "); p = catn(p, key_other);
	p = cat(p, "\r\nNavigation angehalten: "); p = cat(p, stopped ? "ja\r\n" : "nein (Watchdog aktiv)\r\n");
	{
		static const char *const yn[3] = { "nicht beantwortet\r\n", "ja\r\n", "NEIN\r\n" };
		p = cat(cat(p, "Ton gehoert: "), yn[ans_sound]);
		p = cat(cat(p, "Mikrofon gehoert: "), yn[ans_mic]);
		p = cat(catn(cat(p, "  gehoerte Nummer "), (u32)mic_sel + 1), ", Rate ");
		p = cat(catn(p, (u32)rec_rate), "\r\n  Pegel links/rechts:");
		for (i = 0; i < MICS; i++) { p = cat(catn(cat(p, " "), (u32)i + 1), "="); p = catn(cat(catn(p, (u32)mic_level[i][0]), "/"), (u32)mic_level[i][1]); }
		p = cat(catn(cat(p, "\r\n  Abschnitte ohne Daten (Bitmaske): "), (u32)mic_stall), "\r\n");
		p = cat(catn(cat(p, "  letzter Tonfehler: "), (u32)plat_err), "\r\n");
		p = cat(catn(cat(p, "GPS: Datenzeilen "), (u32)gps_lines), ", Satelliten max. ");
		p = cat(cat(catn(p, (u32)gps_seen), ", Position gefunden: "), gps_fix ? "ja\r\n" : "nein\r\n");
		p = cat(cat(p, "Bewegungssensor reagiert: "), acc_moved ? "ja\r\n" : "nein\r\n");
		p = cat(cat(p, "Helligkeit getestet: "), light_done ? "ja\r\n" : "nein\r\n");
		p = cat(p, "Hardwarekennung:\r\n");
		p = hw(hw(hw(hw(hw(hw(hw(p, "codectype"), "canrecordaudio"), "acctype"), "gpstype"), "gldetected"), "gpsephemeris"), "lightsensor");
	}
	sys_write(f, (int)big, len(big), 0);
	sys_close(f, 0, 0, 0);
}

/* Der GO 700 hat sein Bild hochkant im Speicher (240x320). Drehung wie im Navigationsprogramm:
 * Bildpunkt (x, y) liegt in Speicherzeile x, Spalte Breite-1-y. */
static void blit(u8 *mem, int w, int h, int line)
{
	int x, y;
	if (h > w) {
		int cw = h < SW ? h : SW, ch = w < SH ? w : SH;
		for (x = 0; x < cw; x++) {
			u16 *d = (u16 *)(void *)(mem + x * line) + w - 1;
			const u16 *s = fb + x;
			for (y = 0; y < ch; y++, s += SW) *d-- = *s;
		}
	} else {
		int cw = w < SW ? w : SW, ch = h < SH ? h : SH;
		for (y = 0; y < ch; y++) for (x = 0; x < cw; x++) ((u16 *)(void *)(mem + y * line))[x] = fb[y * SW + x];
	}
}

static void run(int stopped)
{
	struct { short p, x, y, pad; } te;
	struct { u32 id; u8 battery, key; u16 pad; } ke;
	u32 fix[32], var[48];
	int f, ts, rc, w = 0, h = 0, bpp = 0, line = 0, ok = 0, x, y;
	u8 *mem = 0;

	f = sys_open((int)"/dev/fb", O_RDWR, 0, 0);
	if (f >= 0 && !sys_ioctl(f, 0x4602, (int)fix, 0) && !sys_ioctl(f, 0x4600, (int)var, 0)) {
		w = (int)var[0]; h = (int)var[1]; bpp = (int)var[6]; line = (int)fix[11];
		if (!line) line = w * 2;
		mem = sys_mmap2(0, (int)fix[5], 3, 1, f, 0);
		if ((u32)mem < 0xFFFFF000u && bpp == 16 && line * (h + (int)var[5]) <= (int)fix[5]) { ok = 1; mem += line * (int)var[5]; }
	}
	ts = sys_open((int)"/dev/ts", O_NONBLOCK, 0, 0);
	rc = sys_open((int)"/dev/remote", O_NONBLOCK, 0, 0);
	if (!ok) { save_result(0, bpp, w, h, ts, rc, stopped); return; }
	for (y = 0; y < h; y++) for (x = 0; x < w && y * w + x < SW * SH; x++) saved[y * w + x] = ((u16 *)(void *)(mem + y * line))[x];

	/* alte Ereignisse verwerfen */
	if (ts >= 0) for (x = 0; x < 512 && sys_read(ts, (int)&te, 8, 0) == 8; x++) ;
	if (rc >= 0) for (x = 0; x < 512 && sys_read(rc, (int)&ke, 8, 0) == 8; x++) ;
	app_init(now_ms());
	while (app_screen != SCR_QUIT) {
		sys_alarm(20, 0, 0, 0);          /* haengt das Programm, beendet es der Kernel */
		if (ts >= 0) for (x = 0; x < 64 && sys_read(ts, (int)&te, 8, 0) == 8; x++) app_touch(te.p, te.x, te.y, now_ms());
		if (rc >= 0) for (x = 0; x < 64 && sys_read(rc, (int)&ke, 8, 0) == 8; x++) app_key(ke.key, now_ms());
		app_tick(now_ms());
		if (app_dirty && app_screen != SCR_QUIT) {
			app_draw();
			blit(mem, w, h, line);
		}
		msleep(20);
	}
	sys_alarm(60, 0, 0, 0);
	save_result(1, bpp, w, h, ts, rc, stopped);
	if (ts >= 0) for (x = 0; x < 512 && sys_read(ts, (int)&te, 8, 0) == 8; x++) ;
	for (y = 0; y < h; y++) for (x = 0; x < w && y * w + x < SW * SH; x++) ((u16 *)(void *)(mem + y * line))[x] = saved[y * w + x];
}

void _start(void)
{
	int dog = 0, stopped = 0, pid, st;
	msleep(700);                             /* Startvorgang des Navigationsprogramms abwarten */
	if (signal_ttn(0, &dog) && !dog) { signal_ttn(SIGSTOP, 0); stopped = 1; }
	pid = sys_fork(0, 0, 0, 0);
	if (pid == 0) { run(stopped); sys_exit(0, 0, 0, 0); }
	if (pid > 0) while (sys_wait4(pid, (int)&st, 0, 0) == -4) ;   /* EINTR */
	if (stopped) signal_ttn(SIGCONT, 0);
	sys_exit(0, 0, 0, 0);
	for (;;) ;
}
