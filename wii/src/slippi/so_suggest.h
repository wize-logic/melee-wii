/* slippi_online/so_suggest.h
 * Slippi 3.7.0's input suggestions (0x87): a player's newest controller state
 * between frames, stamped with the pad frame it first applies to. Slippi
 * Dolphin and Melee Unlocked send them.
 *
 * Taking them: when the game has to predict an opponent's input past the
 * newest received, it gets the newest suggestion that applies instead of the
 * last input again. They only feed predictions: the game keeps what it
 * predicted and rolls back when the real input differs, as before. An
 * opponent whose suggestions keep being worse than the last input is ignored
 * for the rest of the game.
 *
 * Sending: wii/src/pad.c reads the controllers at each of their polls (two a
 * frame), and a change that can start an action (Slippi's rules) goes to the
 * opponents from the network thread, up to half a frame before the game would
 * send it as its pad.
 *
 * The rules are Slippi's, as Melee Unlocked's slippi_input_suggestions.h has
 * them, ported to C in Hero88go and Seimy's Melee Unlocked for Wii
 * (GPL-2.0-or-later). The receiving side's state is used under the client's
 * lock (so_client_lock): the network thread adds to it in so_np_poll, the game
 * reads it in its 0xB0 answer. The sending side is lock-free: an interrupt
 * writes it.
 */
#ifndef SO_SUGGEST_H
#define SO_SUGGEST_H

#include "so_platform.h"

#define SO_SUGGEST_PAD 8	/* buttons (big endian), stick x/y, C-stick x/y, L, R */
#define SO_SUGGEST_REPORT 12	/* the game's whole pad report (so_exi.c PAD_FULL_SIZE) */
#define SO_SUGGEST_FRAMES 7	/* frames past the newest received the game can ask for */

/* A new game: `use` takes the opponents' suggestions, `send` sends this
 * Wii's own, `remotes` players (at most 3) */
void so_suggest_start(int use, int send, int remotes);
void so_suggest_end(void);

/* From the network thread */
void so_suggest_on_suggestion(int remote, s32 target_frame, u32 seq, const u8 pad[SO_SUGGEST_PAD]);
void so_suggest_on_input(int remote, s32 frame, const u8 pad[SO_SUGGEST_PAD]);

/* The game's predictions for the frames after `latest_frame`: `latest` (the
 * newest received report) again, but for the input bytes of a suggestion
 * that applies. */
void so_suggest_fill(int remote, s32 latest_frame, int disconnected, const u8 latest[SO_SUGGEST_REPORT],
	u8 out[SO_SUGGEST_FRAMES][SO_SUGGEST_REPORT]);

/* Sending: on while a game sends them (wii/src/pad.c asks, to read the
 * controllers at each poll) */
int so_suggest_sending(void);
/* From the controller poll's interrupt: the local player's 8 pad bytes. A
 * change that can start an action is kept for sending. No locks. */
void so_suggest_poll_pad(const u8 pad[SO_SUGGEST_PAD]);
/* From the network thread: the newest change not sent yet, and its sequence
 * number; 0 when there is none */
int so_suggest_take(u8 pad[SO_SUGGEST_PAD], u32 *seq);
/* Whether `next` differs from `prev` in a way that can start an action */
int so_suggest_meaningful(const u8 prev[SO_SUGGEST_PAD], const u8 next[SO_SUGGEST_PAD]);

/* The end-of-game log lines */
void so_suggest_log(void);

#endif
