/* slippi_online/so_suggest.c
 * Slippi 3.7.0's input suggestions (see so_suggest.h).
 */
#include "so_suggest.h"
#include "string.h"

#define MAX_LEAD_FRAMES 120	/* further past the newest real input: garbage */
#define MAX_STORED 64	/* per opponent; the oldest goes first */
#define TRIGGER_DEADZONE 42
#define IGNORE_AFTER_POINTS 15
#define FRAMES_PER_DRAINED_POINT 200
#define WRONG_BUTTON_COST 3
#define FARTHER_ANALOG_COST 1

typedef struct {
	s32 target;
	u32 seq;
	u8 pad[SO_SUGGEST_PAD];
} Suggestion;

typedef struct {
	Suggestion s[MAX_STORED];
	int count;
	int has_real;
	s32 latest_frame;
	u8 latest_pad[SO_SUGGEST_PAD];
	u32 worse_bucket;	/* in frames' worth of draining */
	u32 received, evaluated, better, worse, button_errors;
	int ignored;
} Remote;

static struct {
	int on, use, remotes;
	Remote r[3];
	u32 predicted;	/* answers that used one */
} g;

static u32 iabs(int v)
{
	return (u32)(v < 0 ? -v : v);
}

/* A, B, X, Y, Start; Z, R, L and the D-pad */
static u16 wrong_buttons(const u8 *p, const u8 *real)
{
	return (u16)((((p[0] ^ real[0]) & 0x1F) << 8) | ((p[1] ^ real[1]) & 0x7F));
}

static u32 analog_error(const u8 *p, const u8 *real)
{
	u32 a = iabs((int)(s8)p[2] - (int)(s8)real[2]), b = iabs((int)(s8)p[3] - (int)(s8)real[3]);
	u32 c = iabs((int)(s8)p[4] - (int)(s8)real[4]), d = iabs((int)(s8)p[5] - (int)(s8)real[5]);
	u32 stick = a > b ? a : b, cstick = c > d ? c : d;
	u32 t6 = p[6] <= TRIGGER_DEADZONE && real[6] <= TRIGGER_DEADZONE ? 0 : iabs((int)p[6] - (int)real[6]);
	u32 t7 = p[7] <= TRIGGER_DEADZONE && real[7] <= TRIGGER_DEADZONE ? 0 : iabs((int)p[7] - (int)real[7]);
	return stick + cstick + (t6 > t7 ? t6 : t7);
}

/* The newest suggestion for `frame` when the newest real input is for
 * `latest_frame`: one for T applies from T on, and is newer than the real
 * inputs only when T > latest_frame */
static const Suggestion *best(const Remote *r, s32 latest_frame, s32 frame)
{
	const Suggestion *found = NULL;
	int i;
	for (i = 0; i < r->count; i++) {
		const Suggestion *s = &r->s[i];
		if (s->target > latest_frame && s->target <= frame && (!found || s->seq >= found->seq))
			found = s;
	}
	return found;
}

/* What the suggestion cost against the last input, had that been predicted */
static u32 worse_cost(const u8 *previous, const u8 *suggested, const u8 *real)
{
	u16 pw = wrong_buttons(previous, real), sw = wrong_buttons(suggested, real);
	if (sw & ~pw)
		return WRONG_BUTTON_COST;
	if (sw == pw && analog_error(suggested, real) > analog_error(previous, real))
		return FARTHER_ANALOG_COST;
	return 0;
}

static void set_sending(int on);

void so_suggest_start(int use, int send, int remotes)
{
	memset(&g, 0, sizeof(g));
	g.on = 1;
	g.use = use != 0;
	g.remotes = remotes < 0 ? 0 : remotes > 3 ? 3 : remotes;
	set_sending(send);
}

void so_suggest_end(void)
{
	set_sending(0);
	g.on = 0;
}

void so_suggest_on_suggestion(int remote, s32 target, u32 seq, const u8 pad[SO_SUGGEST_PAD])
{
	Remote *r;
	s32 latest;
	if (!g.on || remote < 0 || remote >= g.remotes)
		return;
	r = &g.r[remote];
	r->received++;
	if (!g.use || r->ignored)
		return;
	latest = r->has_real ? r->latest_frame : 0;
	if (target <= latest || (u32)target - (u32)latest > MAX_LEAD_FRAMES)
		return;
	if (r->count == MAX_STORED) {
		memmove(&r->s[0], &r->s[1], (MAX_STORED - 1) * sizeof(Suggestion));
		r->count--;
	}
	r->s[r->count].target = target;
	r->s[r->count].seq = seq;
	memcpy(r->s[r->count].pad, pad, SO_SUGGEST_PAD);
	r->count++;
}

void so_suggest_on_input(int remote, s32 frame, const u8 pad[SO_SUGGEST_PAD])
{
	Remote *r;
	int had, i, n;
	s32 prev_frame;
	u8 prev_pad[SO_SUGGEST_PAD];
	const Suggestion *s;
	if (!g.on || !g.use || remote < 0 || remote >= g.remotes)
		return;
	r = &g.r[remote];
	had = r->has_real;
	prev_frame = r->latest_frame;
	if (had && frame <= prev_frame)
		return;
	memcpy(prev_pad, r->latest_pad, SO_SUGGEST_PAD);
	r->has_real = 1;
	r->latest_frame = frame;
	memcpy(r->latest_pad, pad, SO_SUGGEST_PAD);
	if (r->ignored)
		return;
	/* the suggestion in effect for this frame against what the player did */
	if (r->worse_bucket > 0)
		r->worse_bucket--;
	if ((s = best(r, frame - 1, frame)) != NULL && had && prev_frame == frame - 1) {
		u32 cost = worse_cost(prev_pad, s->pad, pad);
		r->evaluated++;
		if (cost == WRONG_BUTTON_COST)
			r->button_errors++;
		if (!cost && worse_cost(s->pad, prev_pad, pad))
			r->better++;
		r->worse_bucket += cost * FRAMES_PER_DRAINED_POINT;
		if (cost)
			r->worse++;
	}
	/* nothing at or before the newest real input is needed any more */
	for (i = n = 0; i < r->count; i++)
		if (r->s[i].target > frame)
			r->s[n++] = r->s[i];
	r->count = n;
	if (r->worse_bucket > IGNORE_AFTER_POINTS * FRAMES_PER_DRAINED_POINT) {
		r->ignored = 1;
		r->count = 0;
		so_log("suggest: opponent %d's mid-frame inputs keep missing (%u worse than the last input): ignored "
			"this game", remote + 1, (unsigned)r->worse);
	}
}

void so_suggest_fill(int remote, s32 latest_frame, int disconnected, const u8 latest[SO_SUGGEST_REPORT],
	u8 out[SO_SUGGEST_FRAMES][SO_SUGGEST_REPORT])
{
	const Remote *r;
	int k, used = 0;
	for (k = 0; k < SO_SUGGEST_FRAMES; k++)
		memcpy(out[k], latest, SO_SUGGEST_REPORT);
	if (!g.on || !g.use || disconnected || remote < 0 || remote >= g.remotes || g.r[remote].ignored ||
	    !g.r[remote].count)
		return;
	r = &g.r[remote];
	for (k = 0; k < SO_SUGGEST_FRAMES; k++) {
		const Suggestion *s = best(r, latest_frame, latest_frame + 1 + k);
		if (s) {
			/* the inputs only: the rest of the report (the random bits)
			 * stays the newest one's, as the prediction had it before */
			memcpy(out[k], s->pad, SO_SUGGEST_PAD);
			used = 1;
		}
	}
	g.predicted += used;
}

/* ---- sending this Wii's own ---------------------------------------------- */

static volatile int s_sending;
static u8 s_last[SO_SUGGEST_PAD];
static int s_have_last;
/* two buffers: the interrupt writes the one not being read (polls are 8 ms
 * apart, a read takes microseconds) */
static u8 s_buf[2][SO_SUGGEST_PAD];
static volatile u32 s_written, s_taken;
static u32 s_seq;
static u32 s_kept;	/* changes kept this game (some replaced before being sent) */

static void set_sending(int on)
{
	s_sending = 0;
	__asm__ volatile("" ::: "memory");
	s_have_last = 0;
	s_taken = s_written;
	s_kept = 0;
	__asm__ volatile("" ::: "memory");
	s_sending = on != 0;
}

int so_suggest_sending(void)
{
	return s_sending;
}

/* Which of the ranges that start an action a stick is in, its distance from
 * the centre clamped to the rim (radius 80): the deadzone's edge on each
 * axis (23), dash (64), tap jump (53) and crouch (`down`). All products fit
 * in 28 bits, even at (-128, -128). */
static unsigned stick_ranges(int x, int y, int down)
{
	int radius = x * x + y * y;
	int xx = x * x * 6400, yy = y * y * 6400;
	if (radius < 6400)
		radius = 6400;
	return (xx >= 23 * 23 * radius) | ((yy >= 23 * 23 * radius) << 1) |
	       (xx >= 64 * 64 * radius ? (x > 0 ? 4 : 8) : 0) |
	       (y > 0 ? (yy >= 53 * 53 * radius ? 16 : 0) : (yy >= down * down * radius ? 32 : 0));
}

/* Slippi 3.7.0's rules (Melee Unlocked's is_meaningful_change): pressing or
 * releasing A, B, X, Y, L, R, Z or Start; a trigger crossing the light
 * shield line; a stick entering the deadzone's edge, dash, tap jump, crouch
 * or smash range. Moving back out is not sent: the real input brings that. */
int so_suggest_meaningful(const u8 prev[SO_SUGGEST_PAD], const u8 next[SO_SUGGEST_PAD])
{
	int i;
	if (((prev[0] ^ next[0]) & 0x1F) != 0 || ((prev[1] ^ next[1]) & 0x70) != 0)
		return 1;
	for (i = 6; i < 8; i++)
		if ((prev[i] > TRIGGER_DEADZONE) != (next[i] > TRIGGER_DEADZONE))
			return 1;
	for (i = 2; i <= 4; i += 2) {
		int down = i == 2 ? 56 : 53;
		unsigned before, after;
		if (prev[i] == next[i] && prev[i + 1] == next[i + 1])
			continue;
		before = stick_ranges((s8)prev[i], (s8)prev[i + 1], down);
		after = stick_ranges((s8)next[i], (s8)next[i + 1], down);
		if (after & ~before)
			return 1;
	}
	return 0;
}

/* In the interrupt: byte by byte, so the compiler can't move 8 bytes
 * through the floating point registers the interrupted thread has in use */
static void copy_pad(u8 *dst, const u8 *src)
{
	volatile u8 *d = dst;
	const volatile u8 *p = src;
	int i;
	for (i = 0; i < SO_SUGGEST_PAD; i++)
		d[i] = p[i];
}

void so_suggest_poll_pad(const u8 pad[SO_SUGGEST_PAD])
{
	if (!s_sending)
		return;
	if (s_have_last && so_suggest_meaningful(s_last, pad)) {
		u32 w = s_written + 1;
		copy_pad(s_buf[w & 1], pad);
		__asm__ volatile("" ::: "memory");
		s_written = w;
		s_kept++;
	}
	copy_pad(s_last, pad);
	s_have_last = 1;
}

int so_suggest_take(u8 pad[SO_SUGGEST_PAD], u32 *seq)
{
	u32 w = s_written;
	if (!s_sending || w == s_taken)
		return 0;
	__asm__ volatile("" ::: "memory");
	memcpy(pad, s_buf[w & 1], SO_SUGGEST_PAD);
	__asm__ volatile("" ::: "memory");
	/* two polls while reading: that buffer was written again; the next
	 * look takes the newest */
	if (s_written != w)
		return 0;
	s_taken = w;
	*seq = ++s_seq;
	return 1;
}

void so_suggest_log(void)
{
	int i, ignored = 0;
	u32 received = 0;
	for (i = 0; i < g.remotes; i++) {
		const Remote *r = &g.r[i];
		ignored += r->ignored;
		received += r->received;
		if (r->evaluated)
			so_log("suggest: opponent %d's mid-frame inputs: %u checked against the real input, %u better than "
				"the last input, %u worse (%u with a wrong button)", i + 1, (unsigned)r->evaluated,
				(unsigned)r->better, (unsigned)r->worse, (unsigned)r->button_errors);
	}
	so_log("suggest: %u mid-frame inputs received (%s), used in %u answers, %d opponent%s ignored; this Wii's "
		"own %s (%u changes kept)", (unsigned)received, g.use ? "used" : "not used: use_suggestions=0",
		(unsigned)g.predicted, ignored, ignored == 1 ? "" : "s", s_sending ? "sent" : "not sent",
		(unsigned)s_kept);
}
