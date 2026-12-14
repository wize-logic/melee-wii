/* Host test: so_suggest.c, Slippi 3.7.0's input suggestions: which controller
 * changes are sent, which received ones feed the game's predictions, and when
 * an opponent's are ignored. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "so_suggest.h"

void so_log(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	printf("  log: ");
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
}

/* buttons (big endian), stick x/y, C-stick x/y, L, R */
#define A_HI 0x01	/* PAD_BUTTON_A, high byte */
#define B_HI 0x02
#define Z_LO 0x10	/* PAD_BUTTON_TRIGGER_Z, low byte */
#define DPAD_LO 0x01	/* D-pad left */

static void pad(u8 out[SO_SUGGEST_PAD], u8 hi, u8 lo, int sx, int sy, u8 l)
{
	memset(out, 0, SO_SUGGEST_PAD);
	out[0] = hi;
	out[1] = lo;
	out[2] = (u8)(s8)sx;
	out[3] = (u8)(s8)sy;
	out[6] = l;
}

static void test_meaningful(void)
{
	u8 a[8], b[8];
	pad(a, 0, 0, 0, 0, 0);
	pad(b, A_HI, 0, 0, 0, 0);
	assert(so_suggest_meaningful(a, b));	/* A pressed */
	assert(so_suggest_meaningful(b, a));	/* and released */
	pad(b, 0, Z_LO, 0, 0, 0);
	assert(so_suggest_meaningful(a, b));
	pad(b, 0, DPAD_LO, 0, 0, 0);
	assert(!so_suggest_meaningful(a, b));	/* the D-pad starts nothing */
	pad(b, 0, 0, 10, 5, 0);
	assert(!so_suggest_meaningful(a, b));	/* inside the deadzone */
	pad(b, 0, 0, 70, 0, 0);
	assert(so_suggest_meaningful(a, b));	/* into dash */
	assert(!so_suggest_meaningful(b, a));	/* back out: the real input brings it */
	pad(b, 0, 0, 0, 60, 0);
	assert(so_suggest_meaningful(a, b));	/* tap jump */
	pad(b, 0, 0, 0, -60, 0);
	assert(so_suggest_meaningful(a, b));	/* crouch */
	pad(b, 0, 0, 0, 0, 43);
	assert(so_suggest_meaningful(a, b));	/* past the light shield line */
	pad(b, 0, 0, 0, 0, 42);
	assert(!so_suggest_meaningful(a, b));
	/* the extremes, for the products' range */
	pad(a, 0, 0, -128, -128, 0);
	pad(b, 0, 0, 127, 127, 0);
	assert(so_suggest_meaningful(a, b));
	printf("meaningful: ok\n");
}

/* the newest received report: inputs, then the random bits and the rest */
static void report(u8 out[SO_SUGGEST_REPORT], const u8 in[SO_SUGGEST_PAD], u8 rng)
{
	memset(out, 0, SO_SUGGEST_REPORT);
	memcpy(out, in, SO_SUGGEST_PAD);
	out[8] = rng;
}

static void test_predictions(void)
{
	u8 idle[8], press[8], other[8], latest[12], out[SO_SUGGEST_FRAMES][SO_SUGGEST_REPORT];
	int k;
	pad(idle, 0, 0, 0, 0, 0);
	pad(press, A_HI, 0, 0, 0, 0);
	pad(other, B_HI, 0, 0, 0, 0);
	report(latest, idle, 0x5A);

	so_suggest_start(1, 0, 1);
	so_suggest_on_input(0, 10, idle);
	/* nothing received: the newest input again */
	so_suggest_fill(0, 10, 0, latest, out);
	for (k = 0; k < SO_SUGGEST_FRAMES; k++)
		assert(!memcmp(out[k], latest, SO_SUGGEST_REPORT));

	/* A for frame 12: frame 11 still the newest, 12 on with A, the random
	 * bits kept */
	so_suggest_on_suggestion(0, 12, 1, press);
	so_suggest_fill(0, 10, 0, latest, out);
	assert(!memcmp(out[0], latest, SO_SUGGEST_REPORT));
	for (k = 1; k < SO_SUGGEST_FRAMES; k++) {
		assert(!memcmp(out[k], press, SO_SUGGEST_PAD));
		assert(out[k][8] == 0x5A);
	}
	/* a newer one (by sequence) for 14 */
	so_suggest_on_suggestion(0, 14, 2, other);
	so_suggest_fill(0, 10, 0, latest, out);
	assert(!memcmp(out[1], press, SO_SUGGEST_PAD) && !memcmp(out[2], press, SO_SUGGEST_PAD));
	assert(!memcmp(out[3], other, SO_SUGGEST_PAD) && !memcmp(out[6], other, SO_SUGGEST_PAD));

	/* a disconnected opponent: the newest input */
	so_suggest_fill(0, 10, 1, latest, out);
	assert(!memcmp(out[1], latest, SO_SUGGEST_REPORT));

	/* too old or too far ahead: not kept */
	so_suggest_start(1, 0, 1);
	so_suggest_on_input(0, 100, idle);
	so_suggest_on_suggestion(0, 100, 1, press);
	so_suggest_on_suggestion(0, 221, 2, press);
	so_suggest_fill(0, 100, 0, latest, out);
	for (k = 0; k < SO_SUGGEST_FRAMES; k++)
		assert(!memcmp(out[k], latest, SO_SUGGEST_REPORT));
	so_suggest_on_suggestion(0, 220, 3, press);	/* 120 ahead: kept */
	so_suggest_fill(0, 213, 0, latest, out);
	assert(!memcmp(out[6], press, SO_SUGGEST_PAD));

	/* the real input passes it: dropped */
	so_suggest_start(1, 0, 1);
	so_suggest_on_input(0, 10, idle);
	so_suggest_on_suggestion(0, 11, 1, press);
	so_suggest_on_input(0, 11, press);
	so_suggest_fill(0, 11, 0, latest, out);
	for (k = 0; k < SO_SUGGEST_FRAMES; k++)
		assert(!memcmp(out[k], latest, SO_SUGGEST_REPORT));

	/* use_suggestions=0, or an opponent who isn't there: the newest input */
	so_suggest_start(0, 0, 1);
	so_suggest_on_input(0, 10, idle);
	so_suggest_on_suggestion(0, 11, 1, press);
	so_suggest_fill(0, 10, 0, latest, out);
	assert(!memcmp(out[0], latest, SO_SUGGEST_REPORT));
	so_suggest_start(1, 0, 1);
	so_suggest_on_suggestion(1, 11, 1, press);
	so_suggest_on_suggestion(-1, 11, 1, press);
	so_suggest_fill(1, 10, 0, latest, out);
	assert(!memcmp(out[0], latest, SO_SUGGEST_REPORT));
	so_suggest_log();
	so_suggest_end();
	printf("predictions: ok\n");
}

/* Suggestions with a button the player never pressed: ignored once the
 * misses outrun the draining (3 points each, 15 to be ignored, a point
 * drained every 200 frames) */
static void test_ignored(void)
{
	u8 idle[8], press[8], latest[12], out[SO_SUGGEST_FRAMES][SO_SUGGEST_REPORT];
	s32 f = 1;
	int misses = 0;
	pad(idle, 0, 0, 0, 0, 0);
	pad(press, A_HI, 0, 0, 0, 0);
	report(latest, idle, 0);
	so_suggest_start(1, 0, 1);
	so_suggest_on_input(0, f, idle);
	for (; misses < 5; misses++) {
		so_suggest_on_suggestion(0, f + 1, (u32)f, press);
		so_suggest_on_input(0, ++f, idle);
	}
	so_suggest_on_suggestion(0, f + 1, (u32)f, press);
	so_suggest_fill(0, f, 0, latest, out);
	assert(!memcmp(out[0], press, SO_SUGGEST_PAD));	/* 5 misses: still used */
	so_suggest_on_input(0, ++f, idle);	/* the 6th: 18 points */
	so_suggest_on_suggestion(0, f + 1, (u32)f, press);
	so_suggest_fill(0, f, 0, latest, out);
	assert(!memcmp(out[0], latest, SO_SUGGEST_REPORT));

	/* right ones are never held against them */
	so_suggest_start(1, 0, 1);
	f = 1;
	so_suggest_on_input(0, f, idle);
	for (int i = 0; i < 50; i++) {
		so_suggest_on_suggestion(0, f + 1, (u32)f, i & 1 ? idle : press);
		so_suggest_on_input(0, ++f, i & 1 ? idle : press);
	}
	so_suggest_on_suggestion(0, f + 1, (u32)f, press);
	so_suggest_fill(0, f, 0, latest, out);
	assert(!memcmp(out[0], press, SO_SUGGEST_PAD));
	so_suggest_log();
	so_suggest_end();
	printf("ignored: ok\n");
}

static void test_sending(void)
{
	u8 idle[8], press[8], dash[8], got[8];
	u32 seq;
	pad(idle, 0, 0, 0, 0, 0);
	pad(press, A_HI, 0, 0, 0, 0);
	pad(dash, A_HI, 0, 80, 0, 0);

	so_suggest_start(1, 0, 1);	/* not sending: nothing kept */
	assert(!so_suggest_sending());
	so_suggest_poll_pad(idle);
	so_suggest_poll_pad(press);
	assert(!so_suggest_take(got, &seq));

	so_suggest_start(1, 1, 1);
	assert(so_suggest_sending());
	so_suggest_poll_pad(press);	/* the first poll: nothing to compare */
	assert(!so_suggest_take(got, &seq));
	so_suggest_poll_pad(press);	/* no change */
	assert(!so_suggest_take(got, &seq));
	so_suggest_poll_pad(idle);	/* A released */
	assert(so_suggest_take(got, &seq) && seq == 1 && !memcmp(got, idle, 8));
	assert(!so_suggest_take(got, &seq));
	/* two changes before the network thread looks: the newest goes */
	so_suggest_poll_pad(press);
	so_suggest_poll_pad(dash);
	assert(so_suggest_take(got, &seq) && seq == 2 && !memcmp(got, dash, 8));
	so_suggest_log();
	so_suggest_end();
	assert(!so_suggest_sending());
	so_suggest_poll_pad(idle);
	assert(!so_suggest_take(got, &seq));
	printf("sending: ok\n");
}

int main(void)
{
	test_meaningful();
	test_predictions();
	test_ignored();
	test_sending();
	printf("suggest_test: all passed\n");
	return 0;
}
