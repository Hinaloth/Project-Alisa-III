/*
 * z80.h - a Zilog Z80 interpreter, for the Mega Drive's sound CPU.
 *
 * The Mega Drive's Z80 runs the game's own sound driver, copied out of the
 * cartridge at start-up; this core only has to run that program, so it
 * implements the documented instruction set (and the common undocumented
 * IXH/IXL forms) with exact cycle counts, but leaves out the undocumented
 * X/Y flag bits.
 */
#ifndef PS3_RUNTIME_Z80_H
#define PS3_RUNTIME_Z80_H

#include <stdbool.h>
#include <stdint.h>

typedef struct Z80 {
    /* main and alternate registers */
    uint8_t a, f, b, c, d, e, h, l;
    uint8_t a2, f2, b2, c2, d2, e2, h2, l2;
    uint16_t ix, iy, sp, pc;
    uint8_t i, r;
    bool iff1, iff2, halted;
    uint8_t im;
    int ei_delay;          /* EI takes effect after the next instruction */
    bool irq_line;         /* /INT held low */

    /* memory and ports */
    void   *ctx;
    uint8_t (*read)(void *ctx, uint16_t addr);
    void    (*write)(void *ctx, uint16_t addr, uint8_t v);
    uint8_t (*in)(void *ctx, uint16_t port);
    void    (*out)(void *ctx, uint16_t port, uint8_t v);
} Z80;

void z80_reset(Z80 *z);
/* Runs at least `cycles` clock cycles; returns how many it actually ran. */
int  z80_run(Z80 *z, int cycles);
void z80_set_irq(Z80 *z, bool asserted);

#endif
