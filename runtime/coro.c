/*
 * coro.c - see coro.h. Built on SDL threads and semaphores so it works the
 * same on every platform SDL supports.
 */
#include "coro.h"

#include <SDL3/SDL.h>
#include <setjmp.h>

static SDL_Thread    *s_thread;
static SDL_Semaphore *s_run_game;
static SDL_Semaphore *s_run_host;
static CoroEntry      s_entry;
static bool           s_finished;
static bool           s_stopping;
static jmp_buf        s_unwind;

static int SDLCALL game_thread(void *unused)
{
    (void)unused;
    SDL_WaitSemaphore(s_run_game);
    if (!s_stopping && setjmp(s_unwind) == 0)
        s_entry();
    s_finished = true;
    SDL_SignalSemaphore(s_run_host);
    return 0;
}

bool coro_start(CoroEntry entry)
{
    s_entry = entry;
    s_finished = false;
    s_stopping = false;
    s_run_game = SDL_CreateSemaphore(0);
    s_run_host = SDL_CreateSemaphore(0);
    if (!s_run_game || !s_run_host)
        return false;
    s_thread = SDL_CreateThread(game_thread, "game", NULL);
    return s_thread != NULL;
}

bool coro_resume(void)
{
    if (s_finished)
        return false;
    SDL_SignalSemaphore(s_run_game);
    SDL_WaitSemaphore(s_run_host);
    return !s_finished;
}

void coro_yield(void)
{
    SDL_SignalSemaphore(s_run_host);
    SDL_WaitSemaphore(s_run_game);
    if (s_stopping)
        longjmp(s_unwind, 1);
}

void coro_stop(void)
{
    if (!s_thread)
        return;
    if (!s_finished) {
        s_stopping = true;
        SDL_SignalSemaphore(s_run_game);
        SDL_WaitSemaphore(s_run_host);
    }
    SDL_WaitThread(s_thread, NULL);
    SDL_DestroySemaphore(s_run_game);
    SDL_DestroySemaphore(s_run_host);
    s_thread = NULL;
}
