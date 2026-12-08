/* SPDX-License-Identifier: GPL-3.0-only */
/* MINO-LAB on a computer: fm1-dock's module host (hb_host_t) faked, the module compiled in unchanged.
 * A script turns knobs and presses keys over time; out come the screen (PPM at the times it asks) and the sound
 * (WAV, 44.1 kHz stereo 16-bit, as the module renders it), and the render's cost per block.
 *
 *   cc -O2 -DFM1_HOST -Imodule -Ifm1-dock/firmware/dock -Ifm1-dock/firmware/gen -o build/host tests/host.c -lm
 *   build/host OUT_PREFIX SCRIPT                     (tests/run_host.sh)
 *
 * SCRIPT lines, at a time in ms:  "ms SHOT name" | "ms BTN id" (down and up) | "ms HOLD id" / "ms UP id" |
 * "ms ENC id clicks" | "ms KEY k" (down 120 ms) | "ms MIDI st d1 d2" | "ms END" */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../module/minolab.c"

/* ---- the font, as fm1-dock draws it (firmware/src/gfx.c) ---- */
typedef struct {
    uint8_t h, pad, first, last;
    const uint8_t *adv, *bw;
    const uint16_t *off;
    const uint8_t *data;
    uint8_t x2;
} felucca_font_t;
#include "felucca_font.h"
static const felucca_font_t FONT_L = {32, 4, 32, 95, FONT_S_ADV, FONT_S_BW, FONT_S_OFF, FONT_S_DATA, 1};

static uint16_t fb[240 * 240];                  /* RGB565, native */
static uint32_t now_ms;
static uint16_t cvb[240 * 96];
static int32_t cvw, cvh;

static uint32_t glyph(const felucca_font_t *f, uint32_t ch)
{
    if (ch >= 'a' && ch <= 'z' && f->last < 'a') ch -= 32u;
    if (ch < f->first || ch > f->last) ch = '?';
    return ch - f->first;
}
typedef void (*pset_fn)(int32_t, int32_t, uint16_t);
static int32_t text_into(pset_fn ps, int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    for (; *s; s++) {
        uint32_t gi = glyph(f, (uint8_t)*s), gx, gy, w = f->bw[gi], bpr = (w + 7u) / 8u, k = f->x2, u;
        const uint8_t *gd = f->data + f->off[gi];
        for (gy = 0; gy < f->h; gy++)
            for (gx = 0; gx < w << k; gx++)
                if (u = gx >> k, gd[(gy >> k) * bpr + u / 8u] >> (7u - (u & 7u)) & 1u)
                    ps(x - f->pad + (int32_t)gx, y + (int32_t)gy, c);
        x += f->adv[gi] << k;
    }
    return x;
}
static int32_t tw(const felucca_font_t *f, const char *s)
{
    int32_t w = 0;
    for (; *s; s++) w += f->adv[glyph(f, (uint8_t)*s)] << f->x2;
    return w;
}
static void fb_pset(int32_t x, int32_t y, uint16_t c) { if (x >= 0 && y >= 0 && x < 240 && y < 240) fb[y * 240 + x] = c; }
static void cv_pset_(int32_t x, int32_t y, uint16_t c) { if (x >= 0 && y >= 0 && x < cvw && y < cvh) cvb[y * cvw + x] = c; }

static uint32_t h_ms(void) { return now_ms; }
static uint32_t h_ticks(void) { return now_ms * 24000u; }
static void h_log(const char *s) { fprintf(stderr, "[log] %s\n", s); }
static void h_log_u32(const char *s, uint32_t v) { fprintf(stderr, "[log] %s %08x\n", s, v); }
static void h_fill(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t i, j;
    for (j = y; j < y + h; j++) for (i = x; i < x + w; i++) fb_pset(i, j, c);
}
static void h_text(int32_t x, int32_t y, int32_t w, uint32_t big, const char *s, uint16_t fg, uint32_t center)
{
    const felucca_font_t *f = big ? &FONT_L : &FONT_S;
    int32_t tx = center ? (w - tw(f, s)) / 2 : 0;
    h_fill(x, y, w, f->h, 0);
    text_into(fb_pset, x + tx, y, f, s, fg);
}
static void h_cv_begin(int32_t w, int32_t h, uint16_t bg)
{
    int32_t i;
    if (w * h > 240 * 96) { fprintf(stderr, "canvas too big: %dx%d\n", w, h); exit(1); }
    cvw = w; cvh = h;
    for (i = 0; i < w * h; i++) cvb[i] = bg;
}
static void h_cv_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t i, j;
    for (j = y; j < y + h; j++) for (i = x; i < x + w; i++) cv_pset_(i, j, c);
}
static void h_cv_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c) { (void)x0; (void)y0; (void)x1; (void)y1; (void)c; }
static void h_cv_pixel(int32_t x, int32_t y, uint16_t c) { cv_pset_(x, y, c); }
static void h_cv_text(int32_t x, int32_t y, uint32_t big, const char *s, uint16_t fg) { text_into(cv_pset_, x, y, big ? &FONT_L : &FONT_S, s, fg); }
static uint32_t blits, blit_px;
static void h_cv_blit(int32_t x, int32_t y)
{
    int32_t i, j;
    if (x < 0 || y < 0 || x + cvw > 240 || y + cvh > 240) { fprintf(stderr, "canvas blit outside\n"); exit(1); }
    for (j = 0; j < cvh; j++) for (i = 0; i < cvw; i++) fb[(y + j) * 240 + x + i] = cvb[j * cvw + i];
    blits++; blit_px += (uint32_t)(cvw * cvh);
}
static void h_blit(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *p)
{
    int32_t i, j;
    if (x < 0 || y < 0 || x + w > 240 || y + h > 240) { fprintf(stderr, "blit outside %d %d %d %d\n", x, y, w, h); exit(1); }
    for (j = 0; j < h; j++) for (i = 0; i < w; i++) { uint16_t c = p[j * w + i]; fb[(y + j) * 240 + x + i] = (uint16_t)(c >> 8 | c << 8); }
    blits++; blit_px += (uint32_t)(w * h);
}
static uint8_t ledst[64];
static void h_led(uint32_t id, uint32_t on) { if (id < 64u) ledst[id] = (uint8_t)on; }
static uint32_t hr = 1;
static uint32_t h_rand(void) { hr = hr * 1103515245u + 12345u; return hr; }
static uint8_t store[256]; static uint32_t store_n;
static int h_load(void *p, uint32_t n) { if (store_n != n) return -1; memcpy(p, store, n); return 0; }
static void h_save(const void *p, uint32_t n) { if (n > 240u) { fprintf(stderr, "settings too big: %u\n", n); exit(1); } memcpy(store, p, n); store_n = n; fprintf(stderr, "%6u ms  settings saved (%u B)\n", now_ms, n); }
static uint32_t midi_out;
static void h_midi_send(uint32_t st, uint32_t d1, uint32_t d2) { midi_out++; if (getenv("MIDI_LOG")) fprintf(stderr, "%6u ms  midi out %02x %3u %3u\n", now_ms, st, d1, d2); }
static uint32_t h_master(void) { return 4096; }
static int32_t h_text_w(uint32_t big, const char *s) { return tw(big ? &FONT_L : &FONT_S, s); }
static uint8_t bank[HB_BANK_MAX]; static uint32_t bank_n;
static int h_bank_load(void *p, uint32_t n) { if (bank_n != n) return -1; memcpy(p, bank, n); return 0; }
static int h_bank_save(const void *p, uint32_t n) { if (n > HB_BANK_MAX) return -1; memcpy(bank, p, n); bank_n = n; return 0; }

static hb_host_t HOST;

static void shot(const char *pre, const char *name)
{
    char fn[512];
    FILE *f;
    uint32_t i;
    snprintf(fn, sizeof fn, "%s-%s.ppm", pre, name);
    f = fopen(fn, "wb");
    fprintf(f, "P6\n240 240\n255\n");
    for (i = 0; i < 240u * 240u; i++) {
        uint16_t c = fb[i];
        uint8_t rgbv[3] = {(uint8_t)((c >> 11) << 3 | (c >> 13)), (uint8_t)(((c >> 5) & 63u) << 2 | ((c >> 9) & 3u)), (uint8_t)((c & 31u) << 3 | ((c >> 2) & 7u))};
        fwrite(rgbv, 1, 3, f);
    }
    fclose(f);
    printf("screen %s\n", fn);
}

static void wav_header(FILE *f, uint32_t frames)
{
    uint32_t bytes = frames * 4u, v;
    uint16_t s;
    fwrite("RIFF", 1, 4, f); v = 36u + bytes; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    v = 16; fwrite(&v, 4, 1, f); s = 1; fwrite(&s, 2, 1, f); s = 2; fwrite(&s, 2, 1, f);
    v = 44100; fwrite(&v, 4, 1, f); v = 44100u * 4u; fwrite(&v, 4, 1, f); s = 4; fwrite(&s, 2, 1, f); s = 16; fwrite(&s, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
}

int main(int argc, char **argv)
{
    const char *pre = argc > 1 ? argv[1] : "build/host";
    FILE *sc = argc > 2 ? fopen(argv[2], "r") : 0, *wav;
    char line[256], fn[512];
    uint32_t frames = 0, t_next_event = 0, end_ms = 20000, peak = 0, clips = 0;
    double worst = 0, total = 0;
    uint32_t nblocks = 0;
    struct { uint32_t ms; char op[8]; int a, b, c; char name[64]; } ev[512];
    uint32_t nev = 0, ei = 0, keyup[32], nkeyup = 0;
    if (!sc) { fprintf(stderr, "no script\n"); return 1; }
    while (fgets(line, sizeof line, sc)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        memset(&ev[nev], 0, sizeof ev[nev]);
        if (sscanf(line, "%u %7s", &ev[nev].ms, ev[nev].op) < 2) continue;
        if (!strcmp(ev[nev].op, "SHOT")) sscanf(line, "%*u %*s %63s", ev[nev].name);
        else sscanf(line, "%*u %*s %d %d %d", &ev[nev].a, &ev[nev].b, &ev[nev].c);
        if (!strcmp(ev[nev].op, "END")) end_ms = ev[nev].ms;
        nev++;
    }
    HOST = (hb_host_t){HB_ABI, (uint32_t)__builtin_offsetof(hb_host_t, sense_keys), h_ms, h_ticks, h_log, h_log_u32, h_fill, h_text, h_cv_begin, h_cv_rect,
                       h_cv_line, h_cv_pixel, h_cv_text, h_cv_blit, h_led, h_rand, h_load, h_save, h_midi_send, h_master,
                       h_blit, h_text_w, h_bank_load, h_bank_save};
    snprintf(fn, sizeof fn, "%s.wav", pre);
    wav = fopen(fn, "wb");
    wav_header(wav, 0);
    if (hb_module.init(&HOST)) { fprintf(stderr, "init failed\n"); return 1; }
    hb_module.draw(1);
    (void)t_next_event;
    while (now_ms < end_ms) {
        int32_t out[512];
        int16_t pcm[512];
        uint32_t i;
        struct timespec t0, t1;
        double us;
        while (ei < nev && ev[ei].ms <= now_ms) {
            const char *op = ev[ei].op;
            if (!strcmp(op, "SHOT")) { hb_module.draw(0); shot(pre, ev[ei].name); }
            else if (!strcmp(op, "BTN")) { hb_module.ui(HB_EV_BTN_DOWN | (uint32_t)ev[ei].a, 0); hb_module.ui(HB_EV_BTN_UP | (uint32_t)ev[ei].a, 0); }
            else if (!strcmp(op, "HOLD")) hb_module.ui(HB_EV_BTN_DOWN | (uint32_t)ev[ei].a, 0);
            else if (!strcmp(op, "UP")) hb_module.ui(HB_EV_BTN_UP | (uint32_t)ev[ei].a, 0);
            else if (!strcmp(op, "ENC")) hb_module.ui(HB_EV_ENC | (uint32_t)ev[ei].a, ev[ei].b);
            else if (!strcmp(op, "KEY")) { hb_module.ui(HB_EV_KEY_DOWN | (uint32_t)ev[ei].a, 100); if (nkeyup < 32u) keyup[nkeyup++] = (uint32_t)ev[ei].a; }
            else if (!strcmp(op, "MIDI")) hb_module.midi((uint32_t)ev[ei].a, (uint32_t)ev[ei].b, (uint32_t)ev[ei].c);
            ei++;
        }
        while (nkeyup) hb_module.ui(HB_EV_KEY_UP | keyup[--nkeyup], 0);
        memset(out, 0, sizeof out);
        clock_gettime(CLOCK_MONOTONIC, &t0);
        hb_module.render(out, 256);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        us = (t1.tv_sec - t0.tv_sec) * 1e6 + (t1.tv_nsec - t0.tv_nsec) / 1e3;
        if (us > worst) worst = us;
        total += us; nblocks++;
        for (i = 0; i < 512u; i++) {
            int32_t v = out[i];
            uint32_t a = (uint32_t)(v < 0 ? -v : v);
            if (a > peak) peak = a;
            if (a > 32767u) { clips++; v = v < 0 ? -32767 : 32767; }
            pcm[i] = (int16_t)v;
        }
        fwrite(pcm, 2, 512, wav);
        frames += 256;
        now_ms = (uint32_t)((uint64_t)frames * 1000u / 44100u);
        hb_module.draw(0);
    }
    fseek(wav, 0, SEEK_SET);
    wav_header(wav, frames);
    fclose(wav);
    printf("audio %s.wav  %.1f s  peak %u (%.1f dBFS)  clipped samples %u\n", pre, frames / 44100.0, peak,
           peak ? 20.0 * __builtin_log10(peak / 32767.0) : -99.0, clips);
    printf("render: mean %.1f us, worst %.1f us a 256-frame block (5805 us budget) on this computer\n", total / nblocks, worst);
    printf("screen: %u blits, %u pixels; MIDI out %u messages\n", blits, blit_px, midi_out);
    return 0;
}
