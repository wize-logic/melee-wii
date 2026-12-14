/* slippi_online/so_delay_adj.h
 * When the input delay changes during a game, by the ping: the decision only
 * (so_exi.c makes the change, a frame at a time, in the game's data). On
 * unless config.ini says delay_adjust=0.
 *
 * The ping here is the round trip of our pads to their acks, one reading a
 * played frame. A game's waits come from the opponent's packets running more
 * than the rollback window (7 frames) plus the delay behind, and the ping
 * climbs whenever they are late, so the level is the 90th percentile of the
 * last 5 s of readings, not the median: a connection that is fine half the
 * time and late in bursts the rest still counts as late.
 *
 * The delay follows the level on a ladder from the least delay the
 * connection gets (so_config_auto_delay with no ping: wired 1, Wi-Fi 3), a
 * frame a rung:
 *
 *   level up to 50 ms: the least; up to 100: +1; up to 150: +2; over: +3
 *
 * Up a rung when the level has been 5 ms past the rung's limit for 3 s, and
 * not within 5 s of the game's start or of the last change. Down when it has
 * been 10 ms under the rung below's limit for 10 s, not within 20 s of the
 * last change nor 30 s of a wait for the opponent's inputs, and never under
 * the delay the game started at (chosen by the ping before it): the
 * opponent's packets come late in bursts the level can miss, and on the
 * console's recordings going down by the ping alone doubled some games'
 * waits. Each change repeats or drops one input and makes one side wait a
 * frame for the time sync (so_exi.c), so the delay goes up quickly when the
 * waits would cost more, and down slowly. */
#ifndef SO_DELAY_ADJ_H
#define SO_DELAY_ADJ_H

#include "global.h"

#define SO_ADJ_WINDOW 300	/* readings (played frames): 5 s */
#define SO_ADJ_EVERY 30	/* frames between looks */
#define SO_ADJ_PERCENTILE 90
#define SO_ADJ_RUNGS 3	/* the most frames over the least */
#define SO_ADJ_UP_MARGIN_MS 5
#define SO_ADJ_DOWN_MARGIN_MS 10
#define SO_ADJ_UP_LOOKS 6	/* 3 s */
#define SO_ADJ_DOWN_LOOKS 20	/* 10 s */
#define SO_ADJ_UP_QUIET 300	/* frames: 5 s */
#define SO_ADJ_DOWN_QUIET 1200	/* frames: 20 s */
#define SO_ADJ_DOWN_AFTER_WAIT 1800	/* frames: 30 s */
#define SO_ADJ_DELAY_MAX 9	/* the most the game's delay is ever made */

typedef struct {
	u8 ping_ms[SO_ADJ_WINDOW];	/* (each at most 255) */
	u32 pings;	/* readings ever noted this game */
	s8 want;	/* the change the last looks wanted: -1, 0, +1 */
	u8 looks;	/* looks in a row that wanted it */
	s32 last_change;	/* the frame of the last change (0: the game's start) */
	s32 last_wait;	/* the last frame waited on for the opponent's inputs (0: none) */
	u32 level_ms;	/* the last look's level */
	u8 floor;	/* the delay the game started at: never lower */
} SoDelayAdj;

/* The rung limits: up to [i] ms is i frames over the least */
extern const u16 so_delay_adj_limits[SO_ADJ_RUNGS];

/* A game's start, at `delay` */
void so_delay_adj_reset(SoDelayAdj *a, int delay);
/* A played frame's ping reading (0: none yet, not noted) */
void so_delay_adj_note(SoDelayAdj *a, u32 ping_us);
/* The level now: the window's 90th percentile (ms), 0 before any reading */
u32 so_delay_adj_level(const SoDelayAdj *a);
/* As the game plays `frame` at `delay`, `least` the connection's least:
 * +1 or -1 when the delay should change now, else 0. A change wanted stays
 * wanted at the next looks until so_delay_adj_changed says it was made. */
int so_delay_adj_look(SoDelayAdj *a, s32 frame, int delay, int least);
/* The game waits at `frame` for the opponent's inputs */
void so_delay_adj_waited(SoDelayAdj *a, s32 frame);
/* The change was made at `frame` */
void so_delay_adj_changed(SoDelayAdj *a, s32 frame);

#endif
