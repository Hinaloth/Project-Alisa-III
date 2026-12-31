/*
 * coro.h - runs the game code as a coroutine.
 *
 * The original code waits for VBlank in the middle of routines (fades, title
 * animations, text boxes...). Instead of rewriting each of those as a state
 * machine, the game runs on its own thread that only ever runs while the host
 * is blocked, so exactly one side executes at a time. coro_yield() hands one
 * frame back to the host; coro_resume() runs the game until it yields again.
 */
#ifndef PS3_RUNTIME_CORO_H
#define PS3_RUNTIME_CORO_H

#include <stdbool.h>

typedef void (*CoroEntry)(void);

bool coro_start(CoroEntry entry);

/* Host side: run the game until its next coro_yield(). Returns false once
 * the game entry function has returned. */
bool coro_resume(void);

/* Game side: give control back to the host for one frame. */
void coro_yield(void);

/* Host side: unwinds the game thread (its pending coro_yield never returns)
 * and joins it. */
void coro_stop(void);

#endif
