/*
 * z80.c - a Zilog Z80 interpreter (see z80.h).
 *
 * Decoding follows the usual octal view of an opcode, x = bits 7-6,
 * y = bits 5-3, z = bits 2-0. The DD and FD prefixes put IX or IY in place
 * of HL (and (IX+d) in place of (HL)) for the one instruction after them.
 */
#include "z80.h"

#include <string.h>

enum { FC = 0x01, FN = 0x02, FPV = 0x04, FX = 0x08, FH = 0x10, FY = 0x20, FZ = 0x40, FS = 0x80 };

static uint8_t g_sz[256], g_szp[256];
static bool g_tables;

static void init_tables(void)
{
    for (int i = 0; i < 256; i++) {
        uint8_t sz = (uint8_t)((i & 0x80) | (i == 0 ? FZ : 0));
        int p = i;
        p ^= p >> 4;
        p ^= p >> 2;
        p ^= p >> 1;
        g_sz[i] = sz;
        g_szp[i] = (uint8_t)(sz | ((p & 1) ? 0 : FPV));
    }
    g_tables = true;
}

/* ---- memory ---------------------------------------------------------------- */

static uint8_t rd(Z80 *z, uint16_t a) { return z->read(z->ctx, a); }
static void wr(Z80 *z, uint16_t a, uint8_t v) { z->write(z->ctx, a, v); }
static uint16_t rd16(Z80 *z, uint16_t a) { return (uint16_t)(rd(z, a) | (rd(z, (uint16_t)(a + 1)) << 8)); }
static void wr16(Z80 *z, uint16_t a, uint16_t v) { wr(z, a, (uint8_t)v); wr(z, (uint16_t)(a + 1), (uint8_t)(v >> 8)); }
static uint8_t fetch(Z80 *z) { return rd(z, z->pc++); }
static uint16_t fetch16(Z80 *z) { uint16_t v = rd16(z, z->pc); z->pc = (uint16_t)(z->pc + 2); return v; }
static void push(Z80 *z, uint16_t v) { z->sp = (uint16_t)(z->sp - 2); wr16(z, z->sp, v); }
static uint16_t pop(Z80 *z) { uint16_t v = rd16(z, z->sp); z->sp = (uint16_t)(z->sp + 2); return v; }

/* ---- register pairs ---------------------------------------------------------- */

#define BC(z) ((uint16_t)(((z)->b << 8) | (z)->c))
#define DE(z) ((uint16_t)(((z)->d << 8) | (z)->e))
#define HL(z) ((uint16_t)(((z)->h << 8) | (z)->l))
#define AF(z) ((uint16_t)(((z)->a << 8) | (z)->f))
static void set_bc(Z80 *z, uint16_t v) { z->b = (uint8_t)(v >> 8); z->c = (uint8_t)v; }
static void set_de(Z80 *z, uint16_t v) { z->d = (uint8_t)(v >> 8); z->e = (uint8_t)v; }
static void set_hl(Z80 *z, uint16_t v) { z->h = (uint8_t)(v >> 8); z->l = (uint8_t)v; }
static void set_af(Z80 *z, uint16_t v) { z->a = (uint8_t)(v >> 8); z->f = (uint8_t)v; }

/* The instruction being run: which register stands for HL (0 HL, 1 IX,
 * 2 IY), and the effective address of (HL) / (IX+d). */
typedef struct {
    int idx;
    uint16_t ea;
    int cycles;
} Ins;

static uint16_t get_xhl(Z80 *z, const Ins *in)
{
    return in->idx == 0 ? HL(z) : in->idx == 1 ? z->ix : z->iy;
}

static void set_xhl(Z80 *z, const Ins *in, uint16_t v)
{
    if (in->idx == 0) set_hl(z, v);
    else if (in->idx == 1) z->ix = v;
    else z->iy = v;
}

/* (HL) or (IX+d): with a prefix, d is fetched here (once). */
static uint16_t mem_ea(Z80 *z, Ins *in)
{
    if (in->idx == 0)
        return HL(z);
    int8_t d = (int8_t)fetch(z);
    in->cycles += 8;
    return (uint16_t)((in->idx == 1 ? z->ix : z->iy) + d);
}

/* 8-bit register r (0 B, 1 C, 2 D, 3 E, 4 H, 5 L, 7 A). With `index` the
 * H and L slots mean IXH/IXL (IYH/IYL). r = 6 is memory, handled by callers. */
static uint8_t get_r(Z80 *z, int r, int idx)
{
    switch (r) {
    case 0: return z->b;
    case 1: return z->c;
    case 2: return z->d;
    case 3: return z->e;
    case 4: return idx == 0 ? z->h : (uint8_t)((idx == 1 ? z->ix : z->iy) >> 8);
    case 5: return idx == 0 ? z->l : (uint8_t)(idx == 1 ? z->ix : z->iy);
    default: return z->a;
    }
}

static void set_r(Z80 *z, int r, int idx, uint8_t v)
{
    switch (r) {
    case 0: z->b = v; break;
    case 1: z->c = v; break;
    case 2: z->d = v; break;
    case 3: z->e = v; break;
    case 4:
        if (idx == 0) z->h = v;
        else if (idx == 1) z->ix = (uint16_t)((z->ix & 0xFF) | (v << 8));
        else z->iy = (uint16_t)((z->iy & 0xFF) | (v << 8));
        break;
    case 5:
        if (idx == 0) z->l = v;
        else if (idx == 1) z->ix = (uint16_t)((z->ix & 0xFF00) | v);
        else z->iy = (uint16_t)((z->iy & 0xFF00) | v);
        break;
    default: z->a = v; break;
    }
}

/* Register pair p for the 00-group and arithmetic: 0 BC, 1 DE, 2 HL/IX/IY, 3 SP. */
static uint16_t get_rp(Z80 *z, const Ins *in, int p)
{
    switch (p) {
    case 0: return BC(z);
    case 1: return DE(z);
    case 2: return get_xhl(z, in);
    default: return z->sp;
    }
}

static void set_rp(Z80 *z, const Ins *in, int p, uint16_t v)
{
    switch (p) {
    case 0: set_bc(z, v); break;
    case 1: set_de(z, v); break;
    case 2: set_xhl(z, in, v); break;
    default: z->sp = v; break;
    }
}

/* Same, with AF in place of SP (PUSH / POP). */
static uint16_t get_rp2(Z80 *z, const Ins *in, int p) { return p == 3 ? AF(z) : get_rp(z, in, p); }
static void set_rp2(Z80 *z, const Ins *in, int p, uint16_t v)
{
    if (p == 3) set_af(z, v);
    else set_rp(z, in, p, v);
}

static bool cond(const Z80 *z, int y)
{
    switch (y) {
    case 0: return !(z->f & FZ);
    case 1: return (z->f & FZ) != 0;
    case 2: return !(z->f & FC);
    case 3: return (z->f & FC) != 0;
    case 4: return !(z->f & FPV);
    case 5: return (z->f & FPV) != 0;
    case 6: return !(z->f & FS);
    default: return (z->f & FS) != 0;
    }
}

/* ---- ALU ---------------------------------------------------------------------- */

static void alu(Z80 *z, int op, uint8_t v)
{
    uint8_t a = z->a;
    unsigned r;
    switch (op) {
    case 0:   /* ADD */
    case 1: { /* ADC */
        unsigned c = (op == 1) ? (z->f & FC) : 0;
        r = a + v + c;
        z->f = (uint8_t)(g_sz[r & 0xFF] | ((r >> 8) & FC) | ((a ^ v ^ r) & FH)
                         | ((((a ^ ~v) & (a ^ r)) & 0x80) ? FPV : 0));
        z->a = (uint8_t)r;
        break;
    }
    case 2:   /* SUB */
    case 3:   /* SBC */
    case 7: { /* CP */
        unsigned c = (op == 3) ? (z->f & FC) : 0;
        r = (unsigned)a - v - c;
        z->f = (uint8_t)(g_sz[r & 0xFF] | ((r >> 8) & FC) | FN | ((a ^ v ^ r) & FH)
                         | ((((a ^ v) & (a ^ r)) & 0x80) ? FPV : 0));
        if (op != 7)
            z->a = (uint8_t)r;
        break;
    }
    case 4: z->a = a & v; z->f = (uint8_t)(g_szp[z->a] | FH); break;
    case 5: z->a = a ^ v; z->f = g_szp[z->a]; break;
    default: z->a = a | v; z->f = g_szp[z->a]; break;
    }
}

static uint8_t inc8(Z80 *z, uint8_t v)
{
    uint8_t r = (uint8_t)(v + 1);
    z->f = (uint8_t)((z->f & FC) | g_sz[r] | ((r & 0x0F) == 0 ? FH : 0) | (r == 0x80 ? FPV : 0));
    return r;
}

static uint8_t dec8(Z80 *z, uint8_t v)
{
    uint8_t r = (uint8_t)(v - 1);
    z->f = (uint8_t)((z->f & FC) | g_sz[r] | FN | ((v & 0x0F) == 0 ? FH : 0) | (v == 0x80 ? FPV : 0));
    return r;
}

static uint16_t add16(Z80 *z, uint16_t a, uint16_t b)
{
    uint32_t r = (uint32_t)a + b;
    z->f = (uint8_t)((z->f & (FS | FZ | FPV)) | ((r >> 16) & FC) | (((a ^ b ^ r) >> 8) & FH));
    return (uint16_t)r;
}

static uint16_t adc16(Z80 *z, uint16_t a, uint16_t b)
{
    uint32_t r = (uint32_t)a + b + (z->f & FC);
    z->f = (uint8_t)(((r >> 8) & FS) | ((r & 0xFFFF) == 0 ? FZ : 0) | ((r >> 16) & FC)
                     | (((a ^ b ^ r) >> 8) & FH) | ((((a ^ ~b) & (a ^ r)) & 0x8000) ? FPV : 0));
    return (uint16_t)r;
}

static uint16_t sbc16(Z80 *z, uint16_t a, uint16_t b)
{
    uint32_t r = (uint32_t)a - b - (z->f & FC);
    z->f = (uint8_t)(((r >> 8) & FS) | ((r & 0xFFFF) == 0 ? FZ : 0) | ((r >> 16) & FC) | FN
                     | (((a ^ b ^ r) >> 8) & FH) | ((((a ^ b) & (a ^ r)) & 0x8000) ? FPV : 0));
    return (uint16_t)r;
}

/* CB rotates and shifts: 0 RLC 1 RRC 2 RL 3 RR 4 SLA 5 SRA 6 SLL 7 SRL. */
static uint8_t rot(Z80 *z, int op, uint8_t v)
{
    uint8_t c;
    switch (op) {
    case 0: c = v >> 7; v = (uint8_t)((v << 1) | c); break;
    case 1: c = v & 1; v = (uint8_t)((v >> 1) | (c << 7)); break;
    case 2: c = v >> 7; v = (uint8_t)((v << 1) | (z->f & FC)); break;
    case 3: c = v & 1; v = (uint8_t)((v >> 1) | ((z->f & FC) << 7)); break;
    case 4: c = v >> 7; v = (uint8_t)(v << 1); break;
    case 5: c = v & 1; v = (uint8_t)((v >> 1) | (v & 0x80)); break;
    case 6: c = v >> 7; v = (uint8_t)((v << 1) | 1); break;
    default: c = v & 1; v = (uint8_t)(v >> 1); break;
    }
    z->f = (uint8_t)(g_szp[v] | c);
    return v;
}

static void daa(Z80 *z)
{
    uint8_t a = z->a, corr = 0;
    bool carry = (z->f & FC) != 0;
    if ((z->f & FH) || (a & 0x0F) > 9)
        corr |= 0x06;
    if (carry || a > 0x99) {
        corr |= 0x60;
        carry = true;
    }
    uint8_t r;
    uint8_t h;
    if (z->f & FN) {
        r = (uint8_t)(a - corr);
        h = (uint8_t)((z->f & FH) && (a & 0x0F) < 6 ? FH : 0);
    } else {
        r = (uint8_t)(a + corr);
        h = (uint8_t)((a & 0x0F) > 9 ? FH : 0);
    }
    z->a = r;
    z->f = (uint8_t)(g_szp[r] | (z->f & FN) | h | (carry ? FC : 0));
}

/* ---- prefixed groups ------------------------------------------------------------ */

static void exec_cb(Z80 *z, Ins *in)
{
    uint16_t ea = 0;
    uint8_t op;
    if (in->idx) {   /* DD CB d op: the displacement comes before the opcode */
        int8_t d = (int8_t)fetch(z);
        ea = (uint16_t)((in->idx == 1 ? z->ix : z->iy) + d);
        op = fetch(z);
        in->cycles += 12;   /* with the prefix: BIT 20, the others 23 */
    } else {
        op = fetch(z);
        z->r = (uint8_t)((z->r & 0x80) | ((z->r + 1) & 0x7F));
        in->cycles += 8;
    }
    int x = op >> 6, y = (op >> 3) & 7, r = op & 7;
    bool mem = in->idx || r == 6;
    if (!in->idx && r == 6)
        ea = HL(z);
    uint8_t v = mem ? rd(z, ea) : get_r(z, r, 0);
    switch (x) {
    case 0:
        v = rot(z, y, v);
        break;
    case 1:   /* BIT */
        z->f = (uint8_t)((z->f & FC) | FH | (g_szp[v & (1 << y)] & (FS | FZ | FPV)));
        in->cycles += mem ? 4 : 0;
        return;
    case 2: v = (uint8_t)(v & ~(1 << y)); break;
    default: v = (uint8_t)(v | (1 << y)); break;
    }
    if (mem) {
        wr(z, ea, v);
        in->cycles += 7;
        if (in->idx && r != 6)   /* undocumented: copy to a register too */
            set_r(z, r, 0, v);
    } else {
        set_r(z, r, 0, v);
    }
}

static void block_ld(Z80 *z, int dir, bool repeat, Ins *in)
{
    uint8_t v = rd(z, HL(z));
    wr(z, DE(z), v);
    set_hl(z, (uint16_t)(HL(z) + dir));
    set_de(z, (uint16_t)(DE(z) + dir));
    set_bc(z, (uint16_t)(BC(z) - 1));
    z->f = (uint8_t)((z->f & (FS | FZ | FC)) | (BC(z) ? FPV : 0));
    in->cycles += 16;
    if (repeat && BC(z)) {
        z->pc = (uint16_t)(z->pc - 2);
        in->cycles += 5;
    }
}

static void block_cp(Z80 *z, int dir, bool repeat, Ins *in)
{
    uint8_t v = rd(z, HL(z));
    uint8_t r = (uint8_t)(z->a - v);
    set_hl(z, (uint16_t)(HL(z) + dir));
    set_bc(z, (uint16_t)(BC(z) - 1));
    z->f = (uint8_t)((z->f & FC) | g_sz[r] | FN | ((z->a ^ v ^ r) & FH) | (BC(z) ? FPV : 0));
    in->cycles += 16;
    if (repeat && BC(z) && r != 0) {
        z->pc = (uint16_t)(z->pc - 2);
        in->cycles += 5;
    }
}

static void block_io(Z80 *z, int dir, bool repeat, bool out, Ins *in)
{
    if (out) {
        uint8_t v = rd(z, HL(z));
        z->b--;
        z->out(z->ctx, BC(z), v);
    } else {
        uint8_t v = z->in(z->ctx, BC(z));
        wr(z, HL(z), v);
        z->b--;
    }
    set_hl(z, (uint16_t)(HL(z) + dir));
    z->f = (uint8_t)((z->f & FC) | g_sz[z->b] | FN);
    in->cycles += 16;
    if (repeat && z->b) {
        z->pc = (uint16_t)(z->pc - 2);
        in->cycles += 5;
    }
}

static void exec_ed(Z80 *z, Ins *in)
{
    uint8_t op = fetch(z);
    z->r = (uint8_t)((z->r & 0x80) | ((z->r + 1) & 0x7F));
    int x = op >> 6, y = (op >> 3) & 7, zz = op & 7, p = y >> 1, q = y & 1;
    in->idx = 0;   /* ED ignores a DD / FD in front of it */
    if (x == 1) {
        switch (zz) {
        case 0: {   /* IN r,(C) */
            uint8_t v = z->in(z->ctx, BC(z));
            if (y != 6)
                set_r(z, y, 0, v);
            z->f = (uint8_t)((z->f & FC) | g_szp[v]);
            in->cycles += 12;
            return;
        }
        case 1:   /* OUT (C),r */
            z->out(z->ctx, BC(z), y == 6 ? 0 : get_r(z, y, 0));
            in->cycles += 12;
            return;
        case 2:
            set_hl(z, q ? adc16(z, HL(z), get_rp(z, in, p)) : sbc16(z, HL(z), get_rp(z, in, p)));
            in->cycles += 15;
            return;
        case 3: {
            uint16_t nn = fetch16(z);
            if (q) set_rp(z, in, p, rd16(z, nn));
            else wr16(z, nn, get_rp(z, in, p));
            in->cycles += 20;
            return;
        }
        case 4: {   /* NEG */
            uint8_t a = z->a;
            z->a = 0;
            alu(z, 2, a);
            in->cycles += 8;
            return;
        }
        case 5:   /* RETN / RETI */
            z->pc = pop(z);
            z->iff1 = z->iff2;
            in->cycles += 14;
            return;
        case 6:
            z->im = (uint8_t)((y & 3) == 0 ? 0 : (y & 3) == 2 ? 1 : (y & 3) == 3 ? 2 : 0);
            in->cycles += 8;
            return;
        default:
            switch (y) {
            case 0: z->i = z->a; in->cycles += 9; return;
            case 1: z->r = z->a; in->cycles += 9; return;
            case 2:
                z->a = z->i;
                z->f = (uint8_t)((z->f & FC) | g_sz[z->a] | (z->iff2 ? FPV : 0));
                in->cycles += 9;
                return;
            case 3:
                z->a = z->r;
                z->f = (uint8_t)((z->f & FC) | g_sz[z->a] | (z->iff2 ? FPV : 0));
                in->cycles += 9;
                return;
            case 4: {   /* RRD */
                uint8_t m = rd(z, HL(z));
                wr(z, HL(z), (uint8_t)((z->a << 4) | (m >> 4)));
                z->a = (uint8_t)((z->a & 0xF0) | (m & 0x0F));
                z->f = (uint8_t)((z->f & FC) | g_szp[z->a]);
                in->cycles += 18;
                return;
            }
            case 5: {   /* RLD */
                uint8_t m = rd(z, HL(z));
                wr(z, HL(z), (uint8_t)((m << 4) | (z->a & 0x0F)));
                z->a = (uint8_t)((z->a & 0xF0) | (m >> 4));
                z->f = (uint8_t)((z->f & FC) | g_szp[z->a]);
                in->cycles += 18;
                return;
            }
            default: in->cycles += 8; return;
            }
        }
    }
    if (x == 2 && y >= 4 && zz <= 3) {
        int dir = (y & 1) ? -1 : 1;
        bool rep = y >= 6;
        switch (zz) {
        case 0: block_ld(z, dir, rep, in); return;
        case 1: block_cp(z, dir, rep, in); return;
        case 2: block_io(z, dir, rep, false, in); return;
        default: block_io(z, dir, rep, true, in); return;
        }
    }
    in->cycles += 8;   /* anything else is a two-byte NOP */
}

/* ---- the main group --------------------------------------------------------------- */

static void exec(Z80 *z, Ins *in, uint8_t op)
{
    int x = op >> 6, y = (op >> 3) & 7, zz = op & 7, p = y >> 1, q = y & 1;
    switch (x) {
    case 0:
        switch (zz) {
        case 0:
            switch (y) {
            case 0: in->cycles += 4; return;                                    /* NOP */
            case 1: {                                                           /* EX AF,AF' */
                uint8_t t = z->a; z->a = z->a2; z->a2 = t;
                t = z->f; z->f = z->f2; z->f2 = t;
                in->cycles += 4;
                return;
            }
            case 2: {                                                           /* DJNZ */
                int8_t d = (int8_t)fetch(z);
                if (--z->b) { z->pc = (uint16_t)(z->pc + d); in->cycles += 13; }
                else in->cycles += 8;
                return;
            }
            case 3: { int8_t d = (int8_t)fetch(z); z->pc = (uint16_t)(z->pc + d); in->cycles += 12; return; }
            default: {                                                          /* JR cc */
                int8_t d = (int8_t)fetch(z);
                if (cond(z, y - 4)) { z->pc = (uint16_t)(z->pc + d); in->cycles += 12; }
                else in->cycles += 7;
                return;
            }
            }
        case 1:
            if (q) { set_xhl(z, in, add16(z, get_xhl(z, in), get_rp(z, in, p))); in->cycles += 11; }
            else { set_rp(z, in, p, fetch16(z)); in->cycles += 10; }
            return;
        case 2:
            switch (y) {
            case 0: wr(z, BC(z), z->a); in->cycles += 7; return;
            case 1: z->a = rd(z, BC(z)); in->cycles += 7; return;
            case 2: wr(z, DE(z), z->a); in->cycles += 7; return;
            case 3: z->a = rd(z, DE(z)); in->cycles += 7; return;
            case 4: wr16(z, fetch16(z), get_xhl(z, in)); in->cycles += 16; return;
            case 5: set_xhl(z, in, rd16(z, fetch16(z))); in->cycles += 16; return;
            case 6: wr(z, fetch16(z), z->a); in->cycles += 13; return;
            default: z->a = rd(z, fetch16(z)); in->cycles += 13; return;
            }
        case 3:
            set_rp(z, in, p, (uint16_t)(get_rp(z, in, p) + (q ? -1 : 1)));
            in->cycles += 6;
            return;
        case 4:
        case 5:
            if (y == 6) {
                uint16_t ea = mem_ea(z, in);
                wr(z, ea, zz == 4 ? inc8(z, rd(z, ea)) : dec8(z, rd(z, ea)));
                in->cycles += 11;
            } else {
                uint8_t v = get_r(z, y, in->idx);
                set_r(z, y, in->idx, zz == 4 ? inc8(z, v) : dec8(z, v));
                in->cycles += 4;
            }
            return;
        case 6:
            if (y == 6) {
                uint16_t ea = mem_ea(z, in);
                wr(z, ea, fetch(z));
                in->cycles += in->idx ? 7 : 10;   /* DD 36 d n is 19 */
            } else {
                set_r(z, y, in->idx, fetch(z));
                in->cycles += 7;
            }
            return;
        default:
            switch (y) {
            case 0: { uint8_t c = z->a >> 7; z->a = (uint8_t)((z->a << 1) | c);
                      z->f = (uint8_t)((z->f & (FS | FZ | FPV)) | c); break; }       /* RLCA */
            case 1: { uint8_t c = z->a & 1; z->a = (uint8_t)((z->a >> 1) | (c << 7));
                      z->f = (uint8_t)((z->f & (FS | FZ | FPV)) | c); break; }       /* RRCA */
            case 2: { uint8_t c = z->a >> 7; z->a = (uint8_t)((z->a << 1) | (z->f & FC));
                      z->f = (uint8_t)((z->f & (FS | FZ | FPV)) | c); break; }       /* RLA */
            case 3: { uint8_t c = z->a & 1; z->a = (uint8_t)((z->a >> 1) | ((z->f & FC) << 7));
                      z->f = (uint8_t)((z->f & (FS | FZ | FPV)) | c); break; }       /* RRA */
            case 4: daa(z); break;
            case 5: z->a = (uint8_t)~z->a; z->f = (uint8_t)(z->f | FH | FN); break;  /* CPL */
            case 6: z->f = (uint8_t)((z->f & (FS | FZ | FPV)) | FC); break;          /* SCF */
            default:                                                                /* CCF */
                z->f = (uint8_t)(((z->f & (FS | FZ | FPV | FC)) | ((z->f & FC) << 4)) ^ FC);
                break;
            }
            in->cycles += 4;
            return;
        }
    case 1:
        if (op == 0x76) {   /* HALT */
            z->halted = true;
            z->pc--;
            in->cycles += 4;
            return;
        }
        if (y == 6) {
            uint16_t ea = mem_ea(z, in);
            wr(z, ea, get_r(z, zz, 0));
            in->cycles += 7;
        } else if (zz == 6) {
            uint16_t ea = mem_ea(z, in);
            set_r(z, y, 0, rd(z, ea));
            in->cycles += 7;
        } else {
            set_r(z, y, in->idx, get_r(z, zz, in->idx));
            in->cycles += 4;
        }
        return;
    case 2:
        if (zz == 6) {
            uint16_t ea = mem_ea(z, in);
            alu(z, y, rd(z, ea));
            in->cycles += 7;
        } else {
            alu(z, y, get_r(z, zz, in->idx));
            in->cycles += 4;
        }
        return;
    default:
        switch (zz) {
        case 0:
            if (cond(z, y)) { z->pc = pop(z); in->cycles += 11; }
            else in->cycles += 5;
            return;
        case 1:
            if (!q) { set_rp2(z, in, p, pop(z)); in->cycles += 10; return; }
            switch (p) {
            case 0: z->pc = pop(z); in->cycles += 10; return;                       /* RET */
            case 1: {                                                               /* EXX */
                uint8_t t;
                t = z->b; z->b = z->b2; z->b2 = t; t = z->c; z->c = z->c2; z->c2 = t;
                t = z->d; z->d = z->d2; z->d2 = t; t = z->e; z->e = z->e2; z->e2 = t;
                t = z->h; z->h = z->h2; z->h2 = t; t = z->l; z->l = z->l2; z->l2 = t;
                in->cycles += 4;
                return;
            }
            case 2: z->pc = get_xhl(z, in); in->cycles += 4; return;                /* JP (HL) */
            default: z->sp = get_xhl(z, in); in->cycles += 6; return;               /* LD SP,HL */
            }
        case 2: {
            uint16_t nn = fetch16(z);
            if (cond(z, y)) z->pc = nn;
            in->cycles += 10;
            return;
        }
        case 3:
            switch (y) {
            case 0: z->pc = fetch16(z); in->cycles += 10; return;
            case 1: exec_cb(z, in); return;
            case 2: z->out(z->ctx, (uint16_t)((z->a << 8) | fetch(z)), z->a); in->cycles += 11; return;
            case 3: z->a = z->in(z->ctx, (uint16_t)((z->a << 8) | fetch(z))); in->cycles += 11; return;
            case 4: {                                                               /* EX (SP),HL */
                uint16_t v = rd16(z, z->sp);
                wr16(z, z->sp, get_xhl(z, in));
                set_xhl(z, in, v);
                in->cycles += 19;
                return;
            }
            case 5: {                                                               /* EX DE,HL */
                uint16_t t = DE(z);
                set_de(z, HL(z));
                set_hl(z, t);
                in->cycles += 4;
                return;
            }
            case 6: z->iff1 = z->iff2 = false; in->cycles += 4; return;             /* DI */
            default: z->iff1 = z->iff2 = true; z->ei_delay = 1; in->cycles += 4; return;  /* EI */
            }
        case 4: {
            uint16_t nn = fetch16(z);
            if (cond(z, y)) { push(z, z->pc); z->pc = nn; in->cycles += 17; }
            else in->cycles += 10;
            return;
        }
        case 5:
            if (!q) { push(z, get_rp2(z, in, p)); in->cycles += 11; return; }
            switch (p) {
            case 0: { uint16_t nn = fetch16(z); push(z, z->pc); z->pc = nn; in->cycles += 17; return; }
            case 2: exec_ed(z, in); return;
            default: return;   /* DD / FD: taken by step() before this */
            }
        case 6:
            alu(z, y, fetch(z));
            in->cycles += 7;
            return;
        default:
            push(z, z->pc);
            z->pc = (uint16_t)(y * 8);
            in->cycles += 11;
            return;
        }
    }
}

/* ---- running ----------------------------------------------------------------------- */

void z80_reset(Z80 *z)
{
    if (!g_tables)
        init_tables();
    z->a = z->f = 0xFF;
    z->b = z->c = z->d = z->e = z->h = z->l = 0;
    z->a2 = z->f2 = z->b2 = z->c2 = z->d2 = z->e2 = z->h2 = z->l2 = 0;
    z->ix = z->iy = 0xFFFF;
    z->sp = 0xFFFF;
    z->pc = 0;
    z->i = z->r = 0;
    z->iff1 = z->iff2 = false;
    z->halted = false;
    z->im = 0;
    z->ei_delay = 0;
}

void z80_set_irq(Z80 *z, bool asserted) { z->irq_line = asserted; }

static int take_irq(Z80 *z)
{
    z->iff1 = z->iff2 = false;
    if (z->halted) {
        z->halted = false;
        z->pc++;
    }
    push(z, z->pc);
    if (z->im == 2) {
        z->pc = rd16(z, (uint16_t)((z->i << 8) | 0xFF));
        return 19;
    }
    z->pc = 0x38;   /* IM 1 (and IM 0 with RST 38h on the bus, as on the Mega Drive) */
    return 13;
}

static int step(Z80 *z)
{
    bool blocked = z->ei_delay != 0;   /* the instruction after EI runs first */
    z->ei_delay = 0;
    if (z->irq_line && z->iff1 && !blocked)
        return take_irq(z);
    Ins in = { 0, 0, 0 };
    uint8_t op = fetch(z);
    z->r = (uint8_t)((z->r & 0x80) | ((z->r + 1) & 0x7F));
    while (op == 0xDD || op == 0xFD) {   /* prefixes: the next opcode uses IX / IY */
        in.idx = op == 0xDD ? 1 : 2;
        in.cycles += 4;
        op = fetch(z);
        z->r = (uint8_t)((z->r & 0x80) | ((z->r + 1) & 0x7F));
    }
    exec(z, &in, op);
    return in.cycles;
}

int z80_run(Z80 *z, int cycles)
{
    int done = 0;
    while (done < cycles)
        done += step(z);
    return done;
}
