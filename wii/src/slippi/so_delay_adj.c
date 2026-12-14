/* slippi_online/so_delay_adj.c
 * The input delay during a game, by the ping (see so_delay_adj.h).
 */
#include "so_delay_adj.h"
#include "string.h"

const u16 so_delay_adj_limits[SO_ADJ_RUNGS] = {50, 100, 150};

void so_delay_adj_reset(SoDelayAdj *a, int delay)
{
	memset(a, 0, sizeof(*a));
	a->floor = (u8)(delay > 0 ? delay : 0);
}

void so_delay_adj_note(SoDelayAdj *a, u32 ping_us)
{
	u32 ms = (ping_us + 500) / 1000;
	if (ping_us == 0)
		return;
	a->ping_ms[a->pings % SO_ADJ_WINDOW] = (u8)(ms > 255 ? 255 : ms);
	a->pings++;
}

u32 so_delay_adj_level(const SoDelayAdj *a)
{
	u16 counts[256];
	u32 n = a->pings < SO_ADJ_WINDOW ? a->pings : SO_ADJ_WINDOW, i, seen = 0, rank;
	if (n == 0)
		return 0;
	memset(counts, 0, sizeof(counts));
	for (i = 0; i < n; i++)
		counts[a->ping_ms[i]]++;
	/* the reading with SO_ADJ_PERCENTILE% of them at or under it */
	rank = (n * SO_ADJ_PERCENTILE + 99) / 100;
	for (i = 0; i < 255; i++) {
		seen += counts[i];
		if (seen >= rank)
			break;
	}
	return i;
}

/* -1, 0 or +1: where the level says the delay should go from `rung` */
static int wanted(u32 level, int rung)
{
	if (rung < 0)
		return 1;
	if (rung < SO_ADJ_RUNGS && level > (u32)so_delay_adj_limits[rung] + SO_ADJ_UP_MARGIN_MS)
		return 1;
	if (rung > SO_ADJ_RUNGS)
		return -1;
	if (rung > 0 && level + SO_ADJ_DOWN_MARGIN_MS < (u32)so_delay_adj_limits[rung - 1])
		return -1;
	return 0;
}

int so_delay_adj_look(SoDelayAdj *a, s32 frame, int delay, int least)
{
	int want;
	if (frame % SO_ADJ_EVERY != 0 || a->pings < SO_ADJ_WINDOW)
		return 0;
	a->level_ms = so_delay_adj_level(a);
	want = wanted(a->level_ms, delay - least);
	if (want > 0 && delay >= SO_ADJ_DELAY_MAX)
		want = 0;
	if (want < 0 && (delay <= 1 || delay <= a->floor))
		want = 0;
	if (want == 0 || want != a->want) {
		a->want = (s8)want;
		a->looks = want != 0;
	} else if (a->looks < 255) {
		a->looks++;
	}
	if (want > 0)
		return a->looks >= SO_ADJ_UP_LOOKS && frame - a->last_change >= SO_ADJ_UP_QUIET ? 1 : 0;
	if (want < 0)
		return a->looks >= SO_ADJ_DOWN_LOOKS && frame - a->last_change >= SO_ADJ_DOWN_QUIET &&
			(a->last_wait == 0 || frame - a->last_wait >= SO_ADJ_DOWN_AFTER_WAIT) ? -1 : 0;
	return 0;
}

void so_delay_adj_waited(SoDelayAdj *a, s32 frame)
{
	a->last_wait = frame > 0 ? frame : 1;
}

void so_delay_adj_changed(SoDelayAdj *a, s32 frame)
{
	a->last_change = frame;
	a->want = 0;
	a->looks = 0;
}
