/*
 * audio.c - the sound side of the console (see audio.h).
 *
 * Z80 memory map: $0000-$1FFF RAM (mirrored to $3FFF), $4000-$5FFF the
 * YM2612 (four ports, mirrored), $6000 the bank register (one bit per
 * write, nine bits), $7F11 the PSG, $8000-$FFFF a 32 KiB window on the
 * 68000's address space chosen by the bank register.
 *
 * Each frame the Z80 and the two chips run in step, one YM2612 sample at a
 * time, so the driver sees its timers tick at the right moments. The Z80
 * gets its interrupt at the start of the frame (vertical blank).
 */
#include "audio.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#include "bus.h"
#include "psg.h"
#include "ym2612.h"
#include "z80.h"

#define Z80_CLOCK   3579545
#define FRAME_RATE  60
#define IRQ_SAMPLES 3            /* how long /INT stays low (a scanline or so) */
#define MIN_QUEUED_FRAMES 3      /* keep this much sound ahead of the speakers */
#define MAX_QUEUED_FRAMES 8      /* drop samples rather than fall further behind */

static struct {
    Z80 cpu;
    uint8_t ram[Z80_RAM_SIZE];
    uint16_t bank;
    bool running;
    double sample_frac, cycle_frac, psg_frac;
    SDL_AudioStream *stream;
    bool primed;                 /* the queue has been filled ahead once */
    FILE *wav;
    uint32_t wav_bytes;
    int16_t buf[2 * (YM2612_RATE / FRAME_RATE + 32)];
} g;

/* PC volume settings (kept across audio_init: they are not hardware). */
static int  s_master = 100, s_music = 100, s_effects = 100;
static bool s_muted;

/* ---- the Z80's bus ------------------------------------------------------------ */

static uint8_t z_read(void *ctx, uint16_t a)
{
    (void)ctx;
    if (a < 0x4000)
        return g.ram[a & 0x1FFF];
    if (a < 0x6000)
        return ym2612_read_status();
    if (a < 0x8000)
        return 0xFF;
    return bus_read8(((uint32_t)g.bank << 15) | (a & 0x7FFF));
}

static void z_write(void *ctx, uint16_t a, uint8_t v)
{
    (void)ctx;
    if (a < 0x4000)
        g.ram[a & 0x1FFF] = v;
    else if (a < 0x6000)
        ym2612_write(a & 3, v);
    else if (a < 0x6100)
        g.bank = (uint16_t)(((g.bank >> 1) | ((v & 1) << 8)) & 0x1FF);
    else if (a == 0x7F11 || a == 0x7F13 || a == 0x7F15 || a == 0x7F17)
        psg_write(v);
}

static uint8_t z_in(void *ctx, uint16_t port) { (void)ctx; (void)port; return 0xFF; }
static void z_out(void *ctx, uint16_t port, uint8_t v) { (void)ctx; (void)port; (void)v; }

/* ---- the 68000's side ------------------------------------------------------------ */

void audio_z80_write(uint16_t addr, uint8_t v) { z_write(NULL, addr, v); }
uint8_t audio_z80_read(uint16_t addr) { return z_read(NULL, addr); }

void audio_z80_reset(bool held)
{
    if (held) {
        g.running = false;
        return;
    }
    if (!g.running) {
        z80_reset(&g.cpu);
        ym2612_reset();
        g.running = true;
    }
}

void audio_init(bool play)
{
    memset(&g, 0, sizeof g);
    g.cpu.read = z_read;
    g.cpu.write = z_write;
    g.cpu.in = z_in;
    g.cpu.out = z_out;
    z80_reset(&g.cpu);
    ym2612_reset();
    psg_reset();
    if (!play)
        return;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_Log("no sound: %s", SDL_GetError());
        return;
    }
    SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, YM2612_RATE };
    g.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!g.stream) {
        SDL_Log("no sound: %s", SDL_GetError());
        return;
    }
    SDL_ResumeAudioStreamDevice(g.stream);
}

void audio_set_volume(int master, int music, int effects)
{
    s_master = master, s_music = music, s_effects = effects;
}

void audio_set_muted(bool muted) { s_muted = muted; }

/* The driver's sound effect tracks (Z80 RAM): six at $1E80 and two
 * "special" ones at $1E20, $30 bytes each. Byte 0 bit 7: playing; byte 1:
 * the channel (0-2, 4-6 FM; $80/$A0/$C0 PSG tone, $E0 noise). */
static void set_channel_gains(void)
{
    bool fx_fm[6] = { false }, fx_psg[4] = { false };
    static const uint16_t k_tracks[] = {
        0x1E80, 0x1EB0, 0x1EE0, 0x1F10, 0x1F40, 0x1F70, 0x1E20, 0x1E50,
    };
    for (unsigned i = 0; i < sizeof k_tracks / sizeof k_tracks[0]; i++) {
        uint16_t t = k_tracks[i];
        if (!(g.ram[t] & 0x80))
            continue;
        uint8_t ch = g.ram[t + 1];
        if (ch & 0x80)
            fx_psg[(ch >> 5) & 3] = true;
        else if ((ch & 3) != 3)
            fx_fm[(ch & 3) + ((ch & 4) ? 3 : 0)] = true;
    }
    int music = s_muted ? 0 : s_master * s_music * 256 / 10000;
    int fx    = s_muted ? 0 : s_master * s_effects * 256 / 10000;
    for (int c = 0; c < 6; c++)
        ym2612_set_gain(c, fx_fm[c] ? fx : music);
    for (int c = 0; c < 4; c++)
        psg_set_gain(c, fx_psg[c] ? fx : music);
}

static void put_le(FILE *f, uint32_t v, int n)
{
    for (int i = 0; i < n; i++)
        fputc((int)((v >> (8 * i)) & 0xFF), f);
}

static void wav_header(FILE *f, uint32_t data_bytes)
{
    fwrite("RIFF", 1, 4, f);
    put_le(f, 36 + data_bytes, 4);
    fwrite("WAVEfmt ", 1, 8, f);
    put_le(f, 16, 4);
    put_le(f, 1, 2);                    /* PCM */
    put_le(f, 2, 2);                    /* stereo */
    put_le(f, YM2612_RATE, 4);
    put_le(f, YM2612_RATE * 4, 4);
    put_le(f, 4, 2);
    put_le(f, 16, 2);
    fwrite("data", 1, 4, f);
    put_le(f, data_bytes, 4);
}

void audio_record(const char *path)
{
    g.wav = fopen(path, "wb");
    if (g.wav)
        wav_header(g.wav, 0);
}

void audio_shutdown(void)
{
    if (g.wav) {
        fseek(g.wav, 0, SEEK_SET);
        wav_header(g.wav, g.wav_bytes);
        fclose(g.wav);
        g.wav = NULL;
    }
    if (g.stream)
        SDL_DestroyAudioStream(g.stream);
    g.stream = NULL;
}

static int16_t clamp16(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

void audio_run_frame(void)
{
    /* The game makes one frame of sound per frame of video, but the
     * speakers' clock never quite matches our frames. Rather than let the
     * queue run dry (the sound breaks up) or patch it (each patch is a
     * click), make slightly more or fewer samples per frame so that about
     * MIN_QUEUED_FRAMES stay queued. The change is a few hundredths of a
     * percent, far too little to hear. */
    double step = (double)YM2612_RATE / FRAME_RATE;
    int queued = 0;
    if (g.stream) {
        queued = SDL_GetAudioStreamQueued(g.stream);
        if (g.primed) {
            double target = step * MIN_QUEUED_FRAMES;
            double err = (target - queued / 4.0) / target;
            if (err > 1.0) err = 1.0;
            if (err < -1.0) err = -1.0;
            step *= 1.0 + 0.003 * err;
        }
    }
    g.sample_frac += step;
    int samples = (int)g.sample_frac;
    g.sample_frac -= samples;
    const double cycles_per_sample = (double)Z80_CLOCK / YM2612_RATE;

    set_channel_gains();
    if (g.running)
        z80_set_irq(&g.cpu, true);
    for (int i = 0; i < samples; i++) {
        g.cycle_frac += cycles_per_sample;
        int cycles = (int)g.cycle_frac;
        if (g.running) {
            if (i == IRQ_SAMPLES)
                z80_set_irq(&g.cpu, false);
            g.cycle_frac -= z80_run(&g.cpu, cycles);
        } else {
            g.cycle_frac -= cycles;
        }
        int32_t l, r;
        ym2612_sample(&l, &r);
        /* The PSG keeps its own count: the Z80 often runs a few cycles
         * past its share, and the PSG's pitch must not follow that. */
        g.psg_frac += cycles_per_sample;
        int psg_clocks = (int)g.psg_frac;
        g.psg_frac -= psg_clocks;
        int32_t p = psg_run(psg_clocks);
        g.buf[2 * i]     = clamp16(l * 3 / 4 + p / 2);
        g.buf[2 * i + 1] = clamp16(r * 3 / 4 + p / 2);
    }
    z80_set_irq(&g.cpu, false);

    if (g.wav) {
        for (int i = 0; i < 2 * samples; i++)
            put_le(g.wav, (uint16_t)g.buf[i], 2);
        g.wav_bytes += (uint32_t)samples * 4;
    }
    if (g.stream) {
        int frame_bytes = samples * 4;
        if (!g.primed || queued < frame_bytes) {
            /* Start a few frames ahead; after a long stall (the window
             * being dragged, say) get back ahead the same way. */
            static const int16_t silence[sizeof g.buf / sizeof g.buf[0]];
            for (int i = 1; i < MIN_QUEUED_FRAMES; i++)
                SDL_PutAudioStreamData(g.stream, silence, frame_bytes);
            g.primed = true;
        }
        if (queued < frame_bytes * MAX_QUEUED_FRAMES)   /* else far ahead: drop */
            SDL_PutAudioStreamData(g.stream, g.buf, frame_bytes);
    }
}
