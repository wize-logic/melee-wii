/* Host test: so_delay_adj.c, the input delay during a game by the ping.
 *
 *   delay_adj_test                      the rules, on made-up pings
 *   delay_adj_test --replay DELAY LEAST  a recorded game's polls on stdin
 *                                       (gamelog.py --csv FILE): the changes
 *                                       it would have made, and an estimate
 *                                       of the waits for inputs after them
 *
 * The estimate: time sync lines up both sides' pads by their frame numbers
 * (so_time_sync_sample: game frame + delay), so with k frames more delay
 * this side plays k frames later against the opponent's inputs, and each
 * wait for them (a run of polls on one frame) is k polls shorter; with k
 * fewer, a played frame that was more than 7 - k ahead of the opponent's
 * inputs would have waited. Not exact (a burst of the opponent's packets
 * ends a wait at once, whatever the delay), but the same either way. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "so_delay_adj.h"

#define WINDOW 7	/* ROLLBACK_MAX_FRAMES */

/* `n` played frames from `frame`, at `ping_ms`; the changes made as the game
 * would (each one applied at once); returns the delay */
static int play(SoDelayAdj *a, s32 *frame, int n, u32 ping_ms, int delay, int least, int *changes)
{
	for (int i = 0; i < n; i++, (*frame)++) {
		int step;
		so_delay_adj_note(a, ping_ms * 1000);
		step = so_delay_adj_look(a, *frame, delay, least);
		if (step != 0) {
			delay += step;
			so_delay_adj_changed(a, *frame);
			if (changes)
				(*changes)++;
		}
	}
	return delay;
}

static void test_level(void)
{
	SoDelayAdj a;
	so_delay_adj_reset(&a, 3);
	assert(so_delay_adj_level(&a) == 0);
	so_delay_adj_note(&a, 0);	/* no reading: not noted */
	assert(a.pings == 0);
	/* 90 readings of 20 ms, 10 of 200: the 90th percentile is 20 */
	for (int i = 0; i < 90; i++)
		so_delay_adj_note(&a, 20000);
	for (int i = 0; i < 10; i++)
		so_delay_adj_note(&a, 200000);
	assert(so_delay_adj_level(&a) == 20);
	/* one more of 200: 89 of 101 at 20, past the 90th */
	so_delay_adj_note(&a, 200000);
	assert(so_delay_adj_level(&a) == 200);
	/* rounding to the millisecond, and 255 the most */
	so_delay_adj_reset(&a, 3);
	so_delay_adj_note(&a, 49499);
	assert(so_delay_adj_level(&a) == 49);
	so_delay_adj_note(&a, 49500);
	so_delay_adj_note(&a, 49500);
	assert(so_delay_adj_level(&a) == 50);
	so_delay_adj_reset(&a, 3);
	so_delay_adj_note(&a, 900000);
	assert(so_delay_adj_level(&a) == 255);
	/* the window: only the newest SO_ADJ_WINDOW count */
	so_delay_adj_reset(&a, 3);
	for (int i = 0; i < SO_ADJ_WINDOW; i++)
		so_delay_adj_note(&a, 200000);
	for (int i = 0; i < SO_ADJ_WINDOW; i++)
		so_delay_adj_note(&a, 30000);
	assert(so_delay_adj_level(&a) == 30);
}

static void test_rules(void)
{
	SoDelayAdj a;
	s32 frame;
	int delay, changes;

	/* a steady ping in the least delay's rung: never a change */
	so_delay_adj_reset(&a, 3);
	frame = 1, changes = 0;
	delay = play(&a, &frame, 60 * 300, 40, 3, 3, &changes);
	assert(delay == 3 && changes == 0);

	/* 5 ms past the limit is not enough; 6 is */
	so_delay_adj_reset(&a, 3);
	frame = 1, changes = 0;
	delay = play(&a, &frame, 60 * 60, 55, 3, 3, &changes);
	assert(delay == 3 && changes == 0);
	delay = play(&a, &frame, 60 * 60, 56, 3, 3, &changes);
	assert(delay == 4 && changes == 1);

	/* up: not before the window is full and 3 s of looks agree; then once
	 * a 5 s at most, up to least + 3 */
	so_delay_adj_reset(&a, 3);
	frame = 1;
	delay = play(&a, &frame, SO_ADJ_WINDOW - 1, 250, 3, 3, NULL);
	assert(delay == 3);
	/* the first look with a full window is at frame 300, and the sixth
	 * agreeing one at 450 */
	delay = play(&a, &frame, 449 - frame, 250, 3, 3, NULL);
	assert(delay == 3);
	delay = play(&a, &frame, 1, 250, 3, 3, NULL);	/* frame 449 */
	assert(delay == 3);
	delay = play(&a, &frame, 1, 250, 3, 3, NULL);	/* frame 450 */
	assert(delay == 4 && a.last_change == 450);
	/* the next: 5 s on (and 6 agreeing looks by then) */
	delay = play(&a, &frame, 450 + SO_ADJ_UP_QUIET - frame, 250, delay, 3, NULL);
	assert(delay == 4);
	delay = play(&a, &frame, 1, 250, delay, 3, NULL);
	assert(delay == 5 && a.last_change == 750);
	delay = play(&a, &frame, 60 * 60, 250, delay, 3, NULL);
	assert(delay == 6);	/* least + SO_ADJ_RUNGS, and no further */

	/* down: one rung at a time, 10 ms under the rung below's limit for
	 * 10 s, 20 s after the last change */
	frame = 30000;
	changes = 0;
	delay = play(&a, &frame, SO_ADJ_DOWN_QUIET * 2, 140, delay, 3, &changes);
	assert(delay == 6 && changes == 0);	/* 140 + 10 is not under 150 */
	assert(frame % SO_ADJ_EVERY == 0);
	so_delay_adj_changed(&a, frame);
	delay = play(&a, &frame, SO_ADJ_DOWN_QUIET, 139, delay, 3, &changes);
	assert(delay == 6 && changes == 0);	/* under, but within 20 s of the last change */
	delay = play(&a, &frame, 1, 139, delay, 3, &changes);
	assert(delay == 5 && changes == 1 && a.last_change == frame - 1);
	/* 135 is in the rung of 100-150: 6 -> 5 only. At 30 ms: down to 3 */
	delay = play(&a, &frame, 60 * 120, 135, delay, 3, &changes);
	assert(delay == 5);
	delay = play(&a, &frame, 60 * 120, 30, delay, 3, &changes);
	assert(delay == 3);
	/* not down within 30 s of a wait for the opponent's inputs */
	delay = play(&a, &frame, 60 * 60, 250, delay, 3, &changes);
	assert(delay == 6);
	frame += SO_ADJ_EVERY - frame % SO_ADJ_EVERY;
	so_delay_adj_waited(&a, frame);
	{
		s32 waited = frame;
		changes = 0;
		delay = play(&a, &frame, SO_ADJ_DOWN_AFTER_WAIT, 30, delay, 3, &changes);
		assert(delay == 6 && changes == 0);
		delay = play(&a, &frame, 1, 30, delay, 3, &changes);	/* 30 s on */
		assert(delay == 5 && a.last_change == waited + SO_ADJ_DOWN_AFTER_WAIT);
	}
	/* never under the least */
	delay = play(&a, &frame, 60 * 120, 1, delay, 3, &changes);
	assert(delay == 3);

	/* a spike now and then (a third of a second in every 5 s: under 10% of
	 * the readings): no change */
	so_delay_adj_reset(&a, 3);
	frame = 1, changes = 0;
	delay = 3;
	for (int i = 0; i < 100; i++) {
		delay = play(&a, &frame, 20, 200, delay, 3, &changes);
		delay = play(&a, &frame, 280, 20, delay, 3, &changes);
	}
	assert(changes == 0 && delay == 3);
	/* late in bursts, 1 s in every 5 (a fifth of the readings), fine the
	 * rest: the level is the bursts', and the delay goes to the top */
	so_delay_adj_reset(&a, 3);
	frame = 1, changes = 0;
	delay = 3;
	for (int i = 0; i < 100; i++) {
		delay = play(&a, &frame, 60, 200, delay, 3, &changes);
		delay = play(&a, &frame, 240, 20, delay, 3, &changes);
	}
	assert(changes == 3 && delay == 6);

	/* never under the delay the game started at, however low the ping */
	so_delay_adj_reset(&a, 5);
	frame = 1, changes = 0;
	delay = play(&a, &frame, 60 * 300, 20, 5, 3, &changes);
	assert(delay == 5 && changes == 0);
	/* up from there and back down to it */
	delay = play(&a, &frame, 60 * 60, 170, delay, 3, &changes);
	assert(delay == 6 && changes == 1);
	delay = play(&a, &frame, 60 * 120, 20, delay, 3, &changes);
	assert(delay == 5 && changes == 2);

	/* a delay below the least (a manual one, say): up */
	so_delay_adj_reset(&a, 2);
	frame = 1;
	delay = play(&a, &frame, 1200, 10, 2, 3, NULL);
	assert(delay == 3);

	/* wired: least 2, up to 5 */
	so_delay_adj_reset(&a, 2);
	frame = 1;
	delay = play(&a, &frame, 60 * 120, 250, 2, 2, NULL);
	assert(delay == 5);

	/* never past SO_ADJ_DELAY_MAX */
	so_delay_adj_reset(&a, 8);
	frame = 1;
	delay = play(&a, &frame, 60 * 120, 250, 8, 7, NULL);
	assert(delay == SO_ADJ_DELAY_MAX);

	/* a change not made stays wanted at the next looks */
	so_delay_adj_reset(&a, 3);
	frame = 1;
	for (; frame < 450; frame++) {
		so_delay_adj_note(&a, 250000);
		assert(so_delay_adj_look(&a, frame, 3, 3) == 0);
	}
	so_delay_adj_note(&a, 250000);
	assert(so_delay_adj_look(&a, 450, 3, 3) == 1);	/* (not made) */
	for (frame = 451; frame < 480; frame++) {
		so_delay_adj_note(&a, 250000);
		assert(so_delay_adj_look(&a, frame, 3, 3) == 0);	/* (not a look) */
	}
	so_delay_adj_note(&a, 250000);
	assert(so_delay_adj_look(&a, 480, 3, 3) == 1);
}

/* ---- --replay ------------------------------------------------------------ */

static int replay(int delay0, int least)
{
	char line[512];
	SoDelayAdj a;
	int delay = delay0, header = 1;
	s32 wait_frame = -1;
	u32 run = 0, run_extra = 0;
	u32 plays = 0, at_delay[16] = {0}, changes = 0;
	u32 waits = 0, est_waits = 0;
	so_delay_adj_reset(&a, delay0);

	/* a wait run ends: what it would have been with `extra` frames more */
	#define END_RUN() do { \
		if (run) { \
			waits += run; \
			est_waits += run_extra >= 0x80000000u ? run + (0u - run_extra) : \
				(run > run_extra ? run - run_extra : 0); \
		} \
		run = 0; \
	} while (0)

	while (fgets(line, sizeof(line), stdin)) {
		char answer[32];
		long long t;
		int frame, ahead, rolled, packets, retraces, saves, save_us, load_us, wait_us, ping, offset;
		int extra;
		if (header) {	/* t_us,frame,answer,ahead,...,ping_100us,... */
			header = 0;
			if (!strncmp(line, "t_us", 4))
				continue;
		}
		if (sscanf(line, "%lld,%d,%31[^,],%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", &t, &frame, answer, &ahead, &rolled,
				&packets, &retraces, &saves, &save_us, &load_us, &wait_us, &ping, &offset) != 13)
			continue;
		extra = delay - delay0;
		if (!strcmp(answer, "wait:inputs")) {
			so_delay_adj_waited(&a, frame);
			if (frame != wait_frame)
				END_RUN();
			wait_frame = frame;
			run++;
			run_extra = (u32)extra;
			continue;
		}
		END_RUN();
		wait_frame = -1;
		if (strcmp(answer, "play") != 0)
			continue;
		/* a played frame: with less delay, one more than the window ahead waits */
		if (extra < 0 && ahead > WINDOW + extra)
			est_waits++;
		plays++;
		at_delay[delay < 15 ? delay : 15]++;
		so_delay_adj_note(&a, (u32)ping * 100);
		{
			int step = so_delay_adj_look(&a, frame, delay, least);
			if (step != 0) {
				printf("  frame %6d (%5.1f s): delay %d -> %d, ping level %u ms\n", frame,
					frame / 59.94, delay, delay + step, (unsigned)a.level_ms);
				delay += step;
				so_delay_adj_changed(&a, frame);
				changes++;
			}
		}
	}
	END_RUN();
	printf("  played %u frames; at each delay:", (unsigned)plays);
	for (int d = 0; d < 16; d++)
		if (at_delay[d])
			printf(" %d: %.0f%%", d, 100.0 * at_delay[d] / plays);
	printf("\n  changes %u; waits for inputs %u, about %u with the changes\n", (unsigned)changes,
		(unsigned)waits, (unsigned)est_waits);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 4 && !strcmp(argv[1], "--replay"))
		return replay(atoi(argv[2]), atoi(argv[3]));
	test_level();
	test_rules();
	printf("delay_adj_test: all passed\n");
	return 0;
}
