/* SPDX-License-Identifier: GPL-3.0-only */
/* MINO-LAB: a parallel generative synth for the M-VAVE FM-1, an fm1-dock module (also built as its own firmware).
 *
 * The voice: a sine VCO with through-zero FM from a triangle MOD VCO, ring modulation and noise into a saturating
 * mixer, then a wavefolder and a 2-pole state-variable filter (low-pass to band-pass) in series either way or in
 * parallel, blended at the end. Two decay envelopes: EG1 sweeps pitch, fold and cutoff; EG2 is the VCA.
 * Two generative 8-step sequencers: SEQ 1 plays the VCO and the folder, SEQ 2 the MOD VCO and the filter. CORRUPT
 * rewrites their notes as they play (above half way, their rhythm too); BIT FLIP turns one step on or off.
 * CHAIN joins them into one 16-step walk. Quantised to 16 scales. MIDI in plays and transposes, MIDI clock
 * drives it, and both sequencers play out over MIDI (channels 1 and 2).
 *
 * The screen is a maze. SEQ 1's eight steps are rooms on Theseus's way in, SEQ 2's the rooms deeper in, where the
 * Minotaur walks; a lit room is a step that plays. A room that CORRUPT rewrites flashes.
 *
 * Integers in the interface, single-precision floats in the DSP (the r3 FPU, module.cfg's flags); no double. */
#include "hb_module.h"
#include "sprites.h"

static const hb_host_t *H;

#define FS 44100.0f
#define SUB 16u                                 /* frames per control step */

/* ------------------------------------------------------------------------------------------------------------- */
/* parameters                                                                                                    */
/* ------------------------------------------------------------------------------------------------------------- */
enum {
    P_PITCH, P_MODF, P_FM, P_EGPIT,
    P_LV1, P_LVM, P_RING, P_NOISE,
    P_FOLD, P_BIAS, P_EGFOLD, P_S1FOLD,
    P_CUT, P_RES, P_SHAPE, P_EGVCF,
    P_ROUTE, P_BLEND, P_S2VCF, P_TRACK,
    P_DEC1, P_DEC2, P_TRIG, P_VCA,
    P_COR1, P_LEN1, P_RNG1, P_SCL1,
    P_COR2, P_LEN2, P_RNG2, P_SCL2,
    P_TEMPO, P_RATE2, P_CHAIN, P_MIDIO,
    NP
};
enum { K_NUM, K_SIGNED, K_SEMI, K_ENUM, K_MS };
typedef struct {
    const char *name;
    int16_t lo, hi, def;
    uint8_t kind;
    const char *const *names;                   /* K_ENUM */
} par_t;

static const char *const ROUTES[] = {"FLD>VCF", "VCF>FLD", "PARALEL"};
static const char *const OFFON[] = {"OFF", "ON"};
static const char *const VCAS[] = {"EG", "OPEN"};
static const char *const CHAINS[] = {"OFF", "16 STP"};
static const char *const RATES[] = {"/4", "/3", "/2", "X1", "X2", "X3", "X4"};
static const char *const SCALE_NAMES[16] = {"CHROMA", "MAJOR", "MINOR", "DORIAN", "PHRYGN", "LYDIAN", "MIXO", "LOCRIA",
                                            "HARMIN", "MAJPEN", "MINPEN", "BLUES", "WHOLE", "HIRAJO", "ARABIC",
                                            "FIFTHS"};

static const par_t PAR[NP] = {
    {"PITCH", -24, 24, 0, K_SIGNED, 0},  {"MOD", 0, 60, 31, K_SEMI, 0},
    {"FM", 0, 127, 10, K_NUM, 0},        {"EG>PIT", 0, 127, 0, K_NUM, 0},
    {"VCO", 0, 127, 110, K_NUM, 0},      {"MOD", 0, 127, 30, K_NUM, 0},
    {"RING", 0, 127, 0, K_NUM, 0},       {"NOISE", 0, 127, 0, K_NUM, 0},
    {"FOLD", 0, 127, 25, K_NUM, 0},      {"BIAS", -64, 63, 0, K_SIGNED, 0},
    {"EG>FLD", 0, 127, 30, K_NUM, 0},    {"S1>FLD", 0, 127, 20, K_NUM, 0},
    {"CUTOFF", 0, 127, 85, K_NUM, 0},    {"RESO", 0, 127, 35, K_NUM, 0},
    {"LP<>BP", 0, 127, 0, K_NUM, 0},     {"EG>VCF", 0, 127, 45, K_NUM, 0},
    {"ROUTE", 0, 2, 0, K_ENUM, ROUTES},  {"BLEND", 0, 127, 90, K_NUM, 0},
    {"S2>VCF", 0, 127, 30, K_NUM, 0},    {"TRACK", 0, 1, 0, K_ENUM, OFFON},
    {"DECAY1", 0, 127, 45, K_MS, 0},     {"DECAY2", 0, 127, 60, K_MS, 0},
    {"TRIG", 0, 127, 20, K_NUM, 0},      {"VCA", 0, 1, 0, K_ENUM, VCAS},
    {"CORRUPT", 0, 127, 25, K_NUM, 0},   {"LENGTH", 1, 8, 8, K_NUM, 0},
    {"RANGE", 1, 5, 2, K_NUM, 0},        {"SCALE", 0, 15, 10, K_ENUM, SCALE_NAMES},
    {"CORRUPT", 0, 127, 15, K_NUM, 0},   {"LENGTH", 1, 8, 5, K_NUM, 0},
    {"RANGE", 1, 5, 1, K_NUM, 0},        {"SCALE", 0, 15, 10, K_ENUM, SCALE_NAMES},
    {"TEMPO", 20, 300, 110, K_NUM, 0},   {"RATE 2", 0, 6, 3, K_ENUM, RATES},
    {"CHAIN", 0, 1, 0, K_ENUM, CHAINS},  {"MIDI", 0, 1, 1, K_ENUM, OFFON},
};

#define NPAGES 9u
static const char *const PAGE_NAMES[NPAGES] = {"OSC", "MIX", "FOLD", "FILTER", "ROUTE", "ENV", "SEQ 1", "SEQ 2",
                                               "CLOCK"};
/* the button that opens each page (SEQ opens SEQ 1, then SEQ 2) */
static const uint8_t PAGE_BTN[NPAGES] = {HB_BTN_LFO, HB_BTN_GLO, HB_BTN_FX, HB_BTN_EDIT, HB_BTN_SEL, HB_BTN_ENV,
                                         HB_BTN_SEQ, HB_BTN_SEQ, HB_BTN_ARP};

static volatile int16_t P[NP];                 /* the main loop writes, the audio reads */

/* scales: semitones of each degree */
static const uint8_t SCL_N[16] = {12, 7, 7, 7, 7, 7, 7, 7, 7, 5, 5, 6, 6, 5, 7, 2};
static const uint8_t SCL[16][12] = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10},
    {0, 2, 3, 5, 7, 9, 10}, {0, 1, 3, 5, 7, 8, 10}, {0, 2, 4, 6, 7, 9, 11}, {0, 2, 4, 5, 7, 9, 10},
    {0, 1, 3, 5, 6, 8, 10}, {0, 2, 3, 5, 7, 8, 11}, {0, 2, 4, 7, 9}, {0, 3, 5, 7, 10}, {0, 3, 5, 6, 7, 10},
    {0, 2, 4, 6, 8, 10}, {0, 2, 3, 7, 8}, {0, 1, 4, 5, 7, 8, 11}, {0, 7}};

/* ------------------------------------------------------------------------------------------------------------- */
/* patches                                                                                                       */
/* ------------------------------------------------------------------------------------------------------------- */
typedef struct {
    int16_t p[NP];
    uint8_t cv[16];                             /* SEQ 1's steps 0..7, SEQ 2's 8..15 */
    uint16_t gates;                             /* bit k: step k plays */
    uint8_t root, used;
} patch_t;                                      /* 92 bytes */

typedef struct {
    const char *name;
    int16_t p[NP];
} factory_t;
/* order: PITCH MOD FM EG>PIT | VCO MOD RING NOISE | FOLD BIAS EG>FLD S1>FLD | CUT RES SHAPE EG>VCF |
 *        ROUTE BLEND S2>VCF TRACK | DEC1 DEC2 TRIG VCA | COR1 LEN1 RNG1 SCL1 | COR2 LEN2 RNG2 SCL2 |
 *        TEMPO RATE2 CHAIN MIDI   (MOD: 24 is unison) */
static const factory_t FACTORY[] = {
    {"THE MAZE", {0, 31, 10, 0, 110, 30, 0, 0, 25, 0, 30, 20, 85, 35, 0, 45, 0, 90, 30, 0, 45, 60, 20, 0,
                  25, 8, 2, 10, 15, 5, 1, 10, 110, 3, 0, 1}},
    {"BULL KICK", {-12, 24, 0, 90, 127, 0, 0, 0, 10, 0, 20, 0, 110, 10, 0, 20, 0, 110, 0, 0, 25, 55, 0, 0,
                   10, 8, 1, 15, 0, 8, 1, 15, 120, 3, 0, 1}},
    {"BRONZE BELLS", {12, 44, 70, 0, 120, 0, 20, 0, 15, 10, 50, 20, 100, 20, 30, 40, 0, 80, 20, 1, 60, 80, 30, 0,
                      30, 7, 2, 9, 20, 5, 2, 9, 96, 2, 0, 1}},
    {"ELECTRIC BONGO", {0, 36, 25, 40, 127, 20, 0, 10, 30, 0, 40, 30, 70, 90, 110, 60, 0, 120, 40, 1, 20, 30, 64,
                        0, 40, 6, 1, 15, 40, 8, 1, 10, 124, 4, 0, 1}},
    {"ARIADNE", {0, 24, 0, 0, 110, 25, 0, 0, 5, 0, 10, 0, 70, 25, 0, 35, 0, 127, 25, 0, 70, 85, 20, 0,
                 15, 8, 2, 5, 10, 7, 1, 5, 84, 2, 0, 1}},
    {"FOLDED STONE", {-12, 31, 30, 0, 127, 60, 0, 0, 70, 20, 50, 60, 95, 40, 20, 30, 0, 30, 30, 1, 50, 60, 40, 0,
                      35, 8, 2, 3, 30, 6, 1, 3, 100, 3, 0, 1}},
    {"TORCHLIGHT", {-12, 31, 15, 0, 100, 80, 20, 5, 30, 0, 20, 30, 50, 70, 40, 40, 2, 80, 70, 0, 90, 100, 64, 1,
                    25, 5, 1, 2, 30, 7, 1, 2, 60, 1, 0, 0}},
    {"DAEDALUS", {0, 36, 45, 0, 120, 0, 0, 0, 20, 0, 40, 20, 90, 40, 10, 50, 1, 70, 30, 1, 40, 55, 30, 0,
                  20, 8, 2, 8, 20, 8, 2, 8, 116, 3, 1, 1}},
    {"THESEUS RUN", {12, 29, 20, 10, 120, 40, 0, 0, 35, 0, 50, 40, 80, 60, 0, 70, 0, 90, 40, 0, 25, 35, 20, 0,
                     70, 8, 3, 10, 60, 6, 2, 10, 150, 3, 0, 1}},
    {"MAZE DRUMS", {-12, 54, 60, 70, 120, 30, 50, 60, 25, 0, 60, 30, 90, 30, 60, 60, 2, 70, 60, 1, 22, 28, 64, 0,
                    45, 8, 1, 15, 55, 7, 2, 0, 118, 4, 0, 1}},
    {"ALIEN TONES", {0, 41, 40, 20, 60, 40, 110, 0, 40, 30, 40, 40, 100, 50, 50, 40, 1, 60, 50, 0, 45, 55, 64, 0,
                     55, 7, 3, 12, 50, 5, 3, 12, 100, 5, 0, 1}},
    {"DEEP DARK", {-24, 36, 20, 10, 127, 50, 0, 0, 30, 0, 30, 20, 45, 60, 0, 55, 0, 120, 30, 1, 40, 55, 10, 0,
                   20, 8, 1, 4, 15, 6, 1, 4, 104, 2, 0, 1}},
};
#define NFACT (sizeof FACTORY / sizeof FACTORY[0])
#define NUSER 8u
#define NSLOTS (NFACT + NUSER)

/* ------------------------------------------------------------------------------------------------------------- */
/* small maths                                                                                                   */
/* ------------------------------------------------------------------------------------------------------------- */
static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static inline float absf(float x) { return x < 0.0f ? -x : x; }
static inline int32_t floori(float x) { int32_t i = (int32_t)x; return (float)i > x ? i - 1 : i; }

static float fexp2(float x)                     /* 2^x, |x| < 100, ~1e-5 relative */
{
    union { float f; int32_t i; } u;
    int32_t i;
    float f, p;
    x = clampf(x, -100.0f, 100.0f);
    i = floori(x);
    f = x - (float)i;
    p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    u.f = p;
    u.i += i * 8388608;                         /* (2^i: into the exponent) */
    return u.f;
}
static inline float fsin_c(float t)             /* sin(2 pi t), any t */
{
    float x, y;
    t -= (float)floori(t);                      /* 0..1 */
    x = t - 0.5f;                               /* sin(2 pi t) = -sin(2 pi x) */
    y = 8.0f * x - 16.0f * x * absf(x);
    y = 0.225f * (y * absf(y) - y) + y;
    return -y;
}
static inline float tri_c(float t) { return 4.0f * absf(t - 0.5f) - 1.0f; }   /* t in 0..1 */
static inline float sat(float x)                /* tanh-like, Pade */
{
    float x2;
    x = clampf(x, -3.0f, 3.0f);
    x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
static inline float note_inc(float n) { return 440.0f * fexp2((n - 69.0f) * (1.0f / 12.0f)) * (1.0f / FS); }
static inline float decay_tau(int32_t v) { return 0.003f * fexp2((float)v * (10.0f / 127.0f)); }  /* 3 ms .. 3 s */

/* ------------------------------------------------------------------------------------------------------------- */
/* the sequencers (owned by the audio interrupt; the main loop asks through counters)                           */
/* ------------------------------------------------------------------------------------------------------------- */
static uint8_t cvs[16];                          /* SEQ 1 0..7, SEQ 2 8..15 */
static volatile uint16_t gates;
static volatile uint8_t pos[2];                  /* the step playing (chain: pos[0] is 0..15 over both) */
static volatile uint8_t running, ext_clock;
static volatile uint8_t mutn[16];                /* counts each step's rewrites (the screen flashes it) */
static volatile uint8_t root = 48;               /* the note degree 0 plays */
static volatile int8_t cur_note[2];              /* the notes the VCO / MOD VCO play now (for the screen) */
static uint32_t arng = 0x9E3779B9u;

static uint32_t a_rand(void)
{
    arng ^= arng << 13;
    arng ^= arng >> 17;
    arng ^= arng << 5;
    return arng;
}

/* requests from the main loop: it bumps *_req, the audio interrupt does it and copies the count to *_ack */
static volatile uint8_t run_req, run_ack, flip_req[2], flip_ack[2], load_req, load_ack, key_req, key_ack;
static volatile uint8_t key_note, key_vel;
static patch_t pend;                             /* the patch to load (load_req) */

/* MIDI to send: written by the audio interrupt, sent by the main loop */
static volatile uint32_t mq[64];
static volatile uint32_t mq_w, mq_r;
static int8_t out_note[2] = {-1, -1};
static void mq_put(uint32_t st, uint32_t d1, uint32_t d2)
{
    if (mq_w - mq_r < 64u) {
        mq[mq_w & 63u] = st << 16 | d1 << 8 | d2;
        mq_w++;
    }
}

/* the external clock (midi(), in the audio interrupt with HB_F_MIDI_RT) */
static volatile uint32_t ext_ticks, ext_start, ext_stop, ext_cont;
static uint32_t ext_age = 0xFFFFFFFu;            /* samples since the last F8 */

/* ------------------------------------------------------------------------------------------------------------- */
/* the voice                                                                                                     */
/* ------------------------------------------------------------------------------------------------------------- */
typedef struct { float v, tgt; uint32_t atk; } eg_t;
static eg_t eg1, eg2;
static float ph1, phm, ic1, ic2, dcx, dcy, sm_cut = -1.0f;
static uint32_t nseed = 22222u;
static float cv1v, cv2v;                         /* the steps' values 0..1 (fold, filter) */
static int32_t qn[2];                            /* the steps' quantised notes, from the root */
static float clk_acc;
static uint32_t c1, c2;
static const uint8_t RATE_TICKS[7] = {96, 72, 48, 24, 12, 8, 6};

static void eg_trig(eg_t *e, float w)
{
    if (w <= 0.0f)
        return;
    e->tgt = w > e->v ? w : e->v;
    e->atk = 1;
}
static inline float eg_run(eg_t *e, float coef)
{
    if (e->atk) {
        e->v += (e->tgt - e->v) * 0.12f;
        if (e->v >= e->tgt * 0.985f)
            e->atk = 0;
    } else {
        e->v *= coef;
    }
    return e->v;
}

static int32_t quant(uint32_t cv, int32_t rng, int32_t scl)
{
    int32_t n = SCL_N[scl & 15], deg = (int32_t)((cv * (uint32_t)rng * (uint32_t)n) >> 8);
    return deg / n * 12 + SCL[scl & 15][deg % n];
}
static int32_t clamp_note(int32_t n) { return n < 0 ? 0 : n > 127 ? 127 : n; }

static void midi_note(uint32_t ch, int32_t note, int32_t on)
{
    if (out_note[ch] >= 0) {
        mq_put(0x80u | ch, (uint32_t)out_note[ch], 0);
        out_note[ch] = -1;
    }
    if (on && P[P_MIDIO]) {
        note = clamp_note(note);
        mq_put(0x90u | ch, (uint32_t)note, 100);
        out_note[ch] = (int8_t)note;
    }
}

static void mutate(uint32_t k, int32_t corrupt)  /* step k (0..15) as it plays */
{
    uint32_t r = a_rand(), c = (uint32_t)corrupt;   /* 0..127 */
    if ((r & 127u) < c) {                       /* the note: as likely as CORRUPT says */
        cvs[k] = (uint8_t)(a_rand() >> 24);
        mutn[k]++;
    }
    if (c > 64u && ((r >> 8) & 255u) < (c - 64u) * 3u / 2u) {   /* above half way, the rhythm: up to 37 % */
        gates ^= (uint16_t)(1u << k);
        mutn[k]++;
    }
}

static float trig_w(uint32_t s)                  /* how hard SEQ s triggers the envelopes (TRIG mixes them) */
{
    float t = (float)P[P_TRIG] * (1.0f / 127.0f), w = s ? t * 2.0f : (1.0f - t) * 2.0f;
    return w > 1.0f ? 1.0f : w;
}

static void play_step(uint32_t s, uint32_t k)   /* SEQ s plays its step k (0..15 in cvs) */
{
    uint32_t sq = k >> 3;                       /* whose step it is (chain: SEQ 1's or 2's) */
    int32_t on;
    mutate(k, P[sq ? P_COR2 : P_COR1]);
    on = (gates >> k) & 1u;
    if (P[P_CHAIN]) {                           /* one walk: the step drives both */
        cv1v = cv2v = (float)cvs[k] * (1.0f / 255.0f);
        qn[0] = qn[1] = quant(cvs[k], P[sq ? P_RNG2 : P_RNG1], P[sq ? P_SCL2 : P_SCL1]);
        if (on) {
            eg_trig(&eg1, 1.0f);
            eg_trig(&eg2, 1.0f);
        }
        midi_note(0, root + qn[0] + P[P_PITCH], on);
        return;
    }
    if (s == 0) {
        cv1v = (float)cvs[k] * (1.0f / 255.0f);
        qn[0] = quant(cvs[k], P[P_RNG1], P[P_SCL1]);
        midi_note(0, root + qn[0] + P[P_PITCH], on);
    } else {
        cv2v = (float)cvs[k] * (1.0f / 255.0f);
        qn[1] = quant(cvs[k], P[P_RNG2], P[P_SCL2]);
        midi_note(1, root + qn[1] + P[P_MODF] - 24, on);
    }
    if (on) {
        float w = trig_w(s);
        eg_trig(&eg1, w);
        eg_trig(&eg2, w);
    }
}

static void fine_tick(void)                      /* 24 a step of SEQ 1 */
{
    uint32_t len1 = (uint32_t)P[P_LEN1], len2 = (uint32_t)P[P_LEN2];
    if (++c1 >= 24u) {
        c1 = 0;
        if (P[P_CHAIN]) {
            uint32_t p = (uint32_t)pos[0] + 1u;
            if (p >= len1 + len2) p = 0;
            pos[0] = (uint8_t)p;
            play_step(0, p < len1 ? p : 8u + (p - len1));
        } else {
            uint32_t p = (uint32_t)pos[0] + 1u;
            if (p >= len1) p = 0;
            pos[0] = (uint8_t)p;
            play_step(0, p);
        }
    }
    if (!P[P_CHAIN]) {
        uint32_t per = RATE_TICKS[P[P_RATE2] % 7];
        if (++c2 >= per) {
            uint32_t p = (uint32_t)pos[1] + 1u;
            c2 = 0;
            if (p >= len2) p = 0;
            pos[1] = (uint8_t)p;
            play_step(1, 8u + p);
        }
    }
}

static void seq_start(void)
{
    running = 1;
    pos[0] = P[P_CHAIN] ? (uint8_t)(P[P_LEN1] + P[P_LEN2] - 1) : (uint8_t)(P[P_LEN1] - 1);
    pos[1] = (uint8_t)(P[P_LEN2] - 1);
    c1 = 23;
    c2 = RATE_TICKS[P[P_RATE2] % 7] - 1u;
    clk_acc = 0.999f;                           /* the first step at once */
}
static void seq_stop(void)
{
    running = 0;
    midi_note(0, 0, 0);
    midi_note(1, 0, 0);
}

static void control(void)                        /* the main loop's requests, at the top of a block */
{
    if (load_req != load_ack) {
        uint32_t k;
        for (k = 0; k < 16u; k++) cvs[k] = pend.cv[k];
        gates = pend.gates;
        root = pend.root;
        load_ack = load_req;
    }
    if (run_req != run_ack) {
        if (running) seq_stop(); else seq_start();
        run_ack = run_req;
    }
    while (flip_req[0] != flip_ack[0] || flip_req[1] != flip_ack[1]) {
        uint32_t s = flip_req[0] != flip_ack[0] ? 0u : 1u, k;
        if (P[P_CHAIN]) {
            uint32_t p = pos[0];
            k = p < (uint32_t)P[P_LEN1] ? p : 8u + p - (uint32_t)P[P_LEN1];
        } else {
            k = s * 8u + pos[s];
        }
        gates ^= (uint16_t)(1u << (k & 15u));
        mutn[k & 15u]++;
        flip_ack[s]++;
    }
    if (key_req != key_ack) {                    /* a key: the root; stopped, it plays too */
        root = key_note;
        if (!running) {
            float w = (float)key_vel * (1.0f / 127.0f);
            qn[0] = qn[1] = 0;
            eg_trig(&eg1, w);
            eg_trig(&eg2, w);
        }
        key_ack = key_req;
    }
    /* the external clock: Start / Stop / Continue and the ticks (4 fine ticks a MIDI clock) */
    if (ext_start) { ext_start = 0; seq_start(); clk_acc = 0.0f; }
    if (ext_stop) { ext_stop = 0; seq_stop(); }
    if (ext_cont) { ext_cont = 0; running = 1; }
}

static void render(int32_t *out, uint32_t n)
{
    uint32_t b, i, nt;
    float coef1, coef2, inc_m, fmi, lv1, lvm, lring, lnz, fold_b, blend, shape, kres, open;
    uint32_t route;
    control();
    nt = ext_ticks;                              /* MIDI clocks that came since the last block */
    ext_ticks -= nt;
    if (nt) ext_age = 0; else if (ext_age < 0xFFFFFFFu) ext_age += n;
    ext_clock = ext_age < 33075u;                /* a clock in the last 0.75 s */
    if (ext_clock && running)
        for (i = 0; i < nt * 4u; i++)
            fine_tick();

    coef1 = fexp2(-1.442695f / (decay_tau(P[P_DEC1]) * FS));
    coef2 = fexp2(-1.442695f / (decay_tau(P[P_DEC2]) * FS));
    fmi = (float)P[P_FM] * (1.0f / 127.0f);
    fmi = fmi * fmi * 4.0f;                      /* through-zero linear FM, index 0..4 */
    lv1 = (float)P[P_LV1] * (1.0f / 127.0f);
    lvm = (float)P[P_LVM] * (1.0f / 127.0f);
    lring = (float)P[P_RING] * (1.0f / 127.0f);
    lnz = (float)P[P_NOISE] * (1.0f / 127.0f) * 0.7f;
    fold_b = (float)P[P_BIAS] * (1.0f / 64.0f) * 0.8f;
    blend = (float)P[P_BLEND] * (1.0f / 127.0f);
    shape = (float)P[P_SHAPE] * (1.0f / 127.0f);
    kres = 2.0f - 1.94f * (float)P[P_RES] * (1.0f / 127.0f);
    route = (uint32_t)P[P_ROUTE];
    open = P[P_VCA] ? 1.0f : 0.0f;

    for (b = 0; b < n; b += SUB) {
        float n1, n2, inc1, e1, g, fc, gf, a1, a2, a3;
        uint32_t m = n - b < SUB ? n - b : SUB;
        if (running && !ext_clock) {             /* the internal clock: 96 fine ticks a beat */
            clk_acc += (float)P[P_TEMPO] * (96.0f / 60.0f / FS) * (float)m;
            while (clk_acc >= 1.0f) {
                clk_acc -= 1.0f;
                fine_tick();
            }
        }
        e1 = eg1.v;
        n1 = (float)(root + qn[0] + P[P_PITCH]) + e1 * (float)P[P_EGPIT] * (48.0f / 127.0f);
        if (P[P_TRACK])
            n2 = n1 + (float)(P[P_MODF] - 24);
        else
            n2 = (float)(root + qn[1] + P[P_MODF] - 24);
        cur_note[0] = (int8_t)clamp_note((int32_t)root + qn[0] + P[P_PITCH]);
        cur_note[1] = (int8_t)clamp_note((int32_t)n2);
        inc1 = note_inc(clampf(n1, 0.0f, 135.0f));
        inc_m = note_inc(clampf(n2, 0.0f, 135.0f));
        if (inc_m > 0.45f) inc_m = 0.45f;
        g = 1.0f + 6.0f * clampf(((float)P[P_FOLD] + (float)P[P_EGFOLD] * e1 + (float)P[P_S1FOLD] * cv1v) *
                                     (1.0f / 127.0f), 0.0f, 1.6f);
        fc = (float)P[P_CUT] * (10.0f / 127.0f) + e1 * (float)P[P_EGVCF] * (6.0f / 127.0f) +
             cv2v * (float)P[P_S2VCF] * (5.0f / 127.0f);
        if (sm_cut < 0.0f) sm_cut = fc;
        sm_cut += (fc - sm_cut) * 0.3f;          /* no zipper when the knob turns */
        fc = 20.0f * fexp2(clampf(sm_cut, 0.0f, 9.75f));   /* 20 Hz .. ~17 kHz */
        {   /* the SVF's g = tan(pi fc / fs), Pade */
            float x = 3.14159265f * fc * (1.0f / FS), x2 = x * x;
            gf = x * (15.0f - x2) / (15.0f - 6.0f * x2);
        }
        a1 = 1.0f / (1.0f + gf * (gf + kres));
        a2 = gf * a1;
        a3 = gf * a2;
        for (i = 0; i < m; i++) {
            float md, inc, s1, nz, x, fa, fb, v1, v2, v3, y, e2;
            int32_t o;
            md = tri_c(phm);
            phm += inc_m;
            if (phm >= 1.0f) phm -= 1.0f;
            inc = inc1 * (1.0f + fmi * md);
            inc = clampf(inc, -0.45f, 0.45f);
            ph1 += inc;
            if (ph1 >= 1.0f) ph1 -= 1.0f; else if (ph1 < 0.0f) ph1 += 1.0f;
            s1 = fsin_c(ph1);
            nseed = nseed * 1664525u + 1013904223u;
            nz = (float)(int32_t)nseed * (1.0f / 2147483648.0f);
            x = sat((lv1 * s1 + lvm * md + lring * s1 * md + lnz * nz) * 1.1f);
            e1 = eg_run(&eg1, coef1);
            e2 = eg_run(&eg2, coef2);
            if (route == 1u) {                  /* the filter, then the folder */
                v3 = x - ic2;
                v1 = a1 * ic1 + a2 * v3;
                v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                fb = v2 + shape * (v1 * 1.6f - v2);
                fa = fsin_c((g * sat(fb) + fold_b) * 0.25f);
            } else {
                fa = fsin_c((g * x + fold_b) * 0.25f);
                y = route == 0u ? fa : x;        /* parallel: the filter takes the mixer */
                v3 = y - ic2;
                v1 = a1 * ic1 + a2 * v3;
                v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                fb = v2 + shape * (v1 * 1.6f - v2);
            }
            y = fa + (fb - fa) * blend;
            y = y - dcx + 0.995f * dcy;          /* the folder's bias leaves DC */
            dcx = fa + (fb - fa) * blend;
            dcy = y;
            y *= open + (1.0f - open) * e2;
            o = (int32_t)(sat(y * 1.1f) * 21000.0f);
            out[2u * (b + i)] += o;
            out[2u * (b + i) + 1u] += o;
        }
        (void)e1;
    }
    if (ic1 != ic1 || ic2 != ic2) ic1 = ic2 = 0.0f;   /* NaN guard */
    if (ic1 > 50.0f || ic1 < -50.0f || ic2 > 50.0f || ic2 < -50.0f) ic1 = ic2 = 0.0f;
}

/* ------------------------------------------------------------------------------------------------------------- */
/* the main loop's state                                                                                         */
/* ------------------------------------------------------------------------------------------------------------- */
static uint32_t page, selseq, slot, oct = 1, edited;
static patch_t user[NUSER];
static uint32_t user_loaded;
static uint32_t dirty_at, dirty;
static char msg[24];
static uint32_t msg_until;
static uint32_t home_down_at;
static uint32_t splash_until, splash_done;
static uint32_t maze_seed = 1u;

static void show_msg(const char *s)
{
    uint32_t i;
    for (i = 0; s[i] && i < sizeof msg - 1u; i++) msg[i] = s[i];
    msg[i] = 0;
    msg_until = H->ms() + 1500u;
}

static void touch(void) { dirty = 1; dirty_at = H->ms(); }

/* the sequences of a fresh patch, from a seed (a factory patch always starts with the same) */
static void seq_from_seed(patch_t *pt, uint32_t seed)
{
    uint32_t k, r = seed * 2654435761u + 1u;
    pt->gates = 0;
    for (k = 0; k < 16u; k++) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        pt->cv[k] = (uint8_t)(r >> 24);
        if (k == 0u || k == 8u || ((r >> 8) & 255u) < 180u)  /* the first steps always play, ~70 % of the rest */
            pt->gates |= (uint16_t)(1u << k);
    }
}

static void capture(patch_t *pt)                 /* what plays now, as a patch */
{
    uint32_t k;
    for (k = 0; k < NP; k++) pt->p[k] = P[k];
    for (k = 0; k < 16u; k++) pt->cv[k] = cvs[k];
    pt->gates = gates;
    pt->root = root;
    pt->used = 1;
}

static void apply(const patch_t *pt)             /* the parameters at once, the sequences at the next block */
{
    uint32_t k;
    for (k = 0; k < NP; k++) {
        int16_t v = pt->p[k];
        P[k] = v < PAR[k].lo ? PAR[k].lo : v > PAR[k].hi ? PAR[k].hi : v;
    }
    pend = *pt;
    load_req++;
}

static void regen_maze(void);

static void load_slot(uint32_t s)
{
    patch_t pt;
    uint32_t k;
    if (s < NFACT) {
        for (k = 0; k < NP; k++) pt.p[k] = FACTORY[s].p[k];
        seq_from_seed(&pt, s * 7919u + 3u);
        pt.root = 48;
        pt.used = 1;
    } else if (user[s - NFACT].used) {
        pt = user[s - NFACT];
    } else {                                    /* an empty user slot: what plays now, kept */
        capture(&pt);
    }
    apply(&pt);
    edited = 0;
    maze_seed = s * 31u + 7u;
    regen_maze();
    touch();
}

/* the record kept by the host: where we are and what plays */
typedef struct {
    uint32_t magic;
    uint8_t slot, oct, edited, page;
    patch_t now;
} saved_t;
#define SAVED_MAGIC 0x314E494Du                  /* "MIN1" */

/* ------------------------------------------------------------------------------------------------------------- */
/* the maze                                                                                                      */
/* ------------------------------------------------------------------------------------------------------------- */
#define MW 12u
#define MH 7u
#define CELL 18u
#define MX 12
#define MY 26
#define MPW (MW * CELL)                          /* 216 */
#define MPH (MH * CELL)                          /* 126 */
static uint16_t mzfb[MPW * MPH];                 /* the maze, without its rooms (panel byte order) */
static uint8_t wall_r[MW * MH], wall_b[MW * MH]; /* the right / the bottom wall of each cell */
static uint8_t room_cell[16];                    /* each room's cell (SEQ 1: 0..7, SEQ 2: 8..15) */
static uint8_t path[MW * MH];
static uint32_t path_n;
static uint32_t room_sig[16];                    /* what each room shows now (0xFFFFFFFF: draw it) */
static uint8_t mut_seen[16];
static uint32_t mut_until[16];
#define ENTRY_ROW 3u

static inline uint16_t px(uint16_t c) { return (uint16_t)(c >> 8 | c << 8); }
static inline uint16_t rgb(uint32_t r, uint32_t g, uint32_t b) { return HB_RGB(r, g, b); }

static void gen_maze(uint32_t seed)              /* a perfect maze (depth first) and its longest way in */
{
    static uint8_t stack[MW * MH], seen[MW * MH], par[MW * MH], dist[MW * MH], q[MW * MH];
    uint32_t sp = 0, c, k, r = seed * 747796405u + 2891336453u, qh, qt, far, tries;
    for (tries = 0; tries < 8u; tries++) {
        for (c = 0; c < MW * MH; c++) { wall_r[c] = wall_b[c] = 1; seen[c] = 0; }
        c = ENTRY_ROW * MW;
        seen[c] = 1;
        stack[sp++] = (uint8_t)c;
        while (sp) {
            uint32_t x, y, nb[4], nn = 0;
            c = stack[sp - 1u];
            x = c % MW; y = c / MW;
            if (x > 0u && !seen[c - 1u]) nb[nn++] = c - 1u;
            if (x + 1u < MW && !seen[c + 1u]) nb[nn++] = c + 1u;
            if (y > 0u && !seen[c - MW]) nb[nn++] = c - MW;
            if (y + 1u < MH && !seen[c + MW]) nb[nn++] = c + MW;
            if (!nn) { sp--; continue; }
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            k = nb[(r >> 4) % nn];
            if (k == c + 1u) wall_r[c] = 0;
            else if (k + 1u == c) wall_r[k] = 0;
            else if (k == c + MW) wall_b[c] = 0;
            else wall_b[k] = 0;
            seen[k] = 1;
            stack[sp++] = (uint8_t)k;
        }
        /* breadth first from the entry: the farthest cell is the lair */
        for (c = 0; c < MW * MH; c++) dist[c] = 0xFF;
        qh = qt = 0;
        c = ENTRY_ROW * MW;
        dist[c] = 0; par[c] = (uint8_t)c; q[qt++] = (uint8_t)c;
        far = c;
        while (qh < qt) {
            uint32_t x, y, nb[4], nn = 0, i;
            c = q[qh++];
            x = c % MW; y = c / MW;
            if (x + 1u < MW && !wall_r[c]) nb[nn++] = c + 1u;
            if (x > 0u && !wall_r[c - 1u]) nb[nn++] = c - 1u;
            if (y + 1u < MH && !wall_b[c]) nb[nn++] = c + MW;
            if (y > 0u && !wall_b[c - MW]) nb[nn++] = c - MW;
            for (i = 0; i < nn; i++)
                if (dist[nb[i]] == 0xFF) {
                    dist[nb[i]] = (uint8_t)(dist[c] + 1u);
                    par[nb[i]] = (uint8_t)c;
                    q[qt++] = (uint8_t)nb[i];
                    if (dist[nb[i]] > dist[far]) far = nb[i];
                }
        }
        path_n = (uint32_t)dist[far] + 1u;
        if (path_n >= 20u)
            break;
        seed = seed * 3u + 1u;
        r = seed * 747796405u + 2891336453u;
    }
    for (c = far, k = path_n; k-- > 0u; c = par[c])
        path[k] = (uint8_t)c;
    for (k = 0; k < 16u; k++)                    /* the rooms, evenly along the way in; the last is the lair */
        room_cell[k] = path[(k + 1u) * (path_n - 1u) / 16u];
}

static void fb_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            if (i >= 0 && j >= 0 && i < (int32_t)MPW && j < (int32_t)MPH)
                mzfb[j * (int32_t)MPW + i] = px(c);
}

static void paint_maze(void)                     /* the floor, the walls and Ariadne's thread */
{
    uint32_t x, y, c, k;
    uint16_t wall = rgb(104, 96, 124), wall_hi = rgb(156, 146, 176), wall_lo = rgb(58, 52, 72);
    for (y = 0; y < MPH; y++)
        for (x = 0; x < MPW; x++) {
            uint32_t h = (x * 73856093u) ^ (y * 19349663u) ^ (maze_seed * 83492791u);
            uint32_t v = 18u + ((h >> 13) & 7u);
            mzfb[y * MPW + x] = px(rgb(v, v - 2u, v + 8u));
        }
    for (k = 0; k + 1u < path_n; k++) {          /* the thread: through the centres of the way in */
        int32_t ax = (int32_t)(path[k] % MW * CELL + CELL / 2u), ay = (int32_t)(path[k] / MW * CELL + CELL / 2u);
        int32_t bx = (int32_t)(path[k + 1u] % MW * CELL + CELL / 2u), by = (int32_t)(path[k + 1u] / MW * CELL + CELL / 2u);
        uint16_t th = rgb(150, 28, 36);
        fb_rect(ax < bx ? ax : bx, ay < by ? ay : by, (ax > bx ? ax - bx : bx - ax) + 1, (ay > by ? ay - by : by - ay) + 1, th);
    }
    fb_rect(0, (int32_t)(ENTRY_ROW * CELL + CELL / 2u), (int32_t)(CELL / 2u), 1, rgb(150, 28, 36));
    for (c = 0; c < MW * MH; c++) {
        int32_t cx = (int32_t)(c % MW * CELL), cy = (int32_t)(c / MW * CELL);
        if (wall_r[c] && c % MW + 1u < MW) {
            fb_rect(cx + (int32_t)CELL - 2, cy - 1, 3, (int32_t)CELL + 3, wall);
            fb_rect(cx + (int32_t)CELL - 2, cy - 1, 1, (int32_t)CELL + 3, wall_hi);
        }
        if (wall_b[c] && c / MW + 1u < MH) {
            fb_rect(cx - 1, cy + (int32_t)CELL - 2, (int32_t)CELL + 3, 3, wall);
            fb_rect(cx - 1, cy + (int32_t)CELL - 2, (int32_t)CELL + 3, 1, wall_hi);
            fb_rect(cx - 1, cy + (int32_t)CELL, (int32_t)CELL + 3, 1, wall_lo);
        }
    }
    /* the outer wall, open at the entry */
    fb_rect(0, 0, (int32_t)MPW, 2, wall);
    fb_rect(0, (int32_t)MPH - 2, (int32_t)MPW, 2, wall);
    fb_rect((int32_t)MPW - 2, 0, 2, (int32_t)MPH, wall);
    fb_rect(0, 0, 2, (int32_t)(ENTRY_ROW * CELL) + 1, wall);
    fb_rect(0, (int32_t)((ENTRY_ROW + 1u) * CELL) - 1, 2, (int32_t)((MH - ENTRY_ROW - 1u) * CELL) + 1, wall);
    fb_rect(0, 0, (int32_t)MPW, 1, wall_hi);
}

static uint32_t maze_new;                         /* the maze changed: put all of it on the screen */
static void regen_maze(void)
{
    uint32_t k;
    gen_maze(maze_seed);
    paint_maze();
    for (k = 0; k < 16u; k++) room_sig[k] = 0xFFFFFFFFu;
    maze_new = 1;
}

static uint16_t cell_buf[CELL * CELL];

static void sprite(const uint8_t *spr, uint32_t w, uint32_t h, int32_t ox, int32_t oy)
{
    uint32_t i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            uint8_t p = spr[j * w + i];
            int32_t x = ox + (int32_t)i, y = oy + (int32_t)j;
            if (p && x >= 0 && y >= 0 && x < (int32_t)CELL && y < (int32_t)CELL)
                cell_buf[(uint32_t)y * CELL + (uint32_t)x] = px(SPR_PAL[p]);
        }
}
static void cell_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            if (i >= 0 && j >= 0 && i < (int32_t)CELL && j < (int32_t)CELL)
                cell_buf[(uint32_t)j * CELL + (uint32_t)i] = px(c);
}

/* what room k (0..15) shows: bits 0 plays, 1-3 its note, 4 sealed, 5 flash, 6 Theseus, 7 the Minotaur */
static uint32_t room_look(uint32_t k, uint32_t hero, uint32_t mino, uint32_t now)
{
    uint32_t s = k >> 3, len = (uint32_t)(s ? P[P_LEN2] : P[P_LEN1]), sig;
    sig = (gates >> k) & 1u;
    sig |= (uint32_t)(cvs[k] >> 5) << 1;
    if ((k & 7u) >= len) sig |= 16u;
    if (mut_seen[k] != mutn[k]) { mut_seen[k] = mutn[k]; mut_until[k] = now + 220u; }
    if ((int32_t)(mut_until[k] - now) > 0) sig |= 32u;
    if (k == hero) sig |= 64u;
    if (k == mino) sig |= 128u;
    return sig;
}

static void draw_room(uint32_t k, uint32_t sig)
{
    uint32_t c = room_cell[k], cx = c % MW * CELL, cy = c / MW * CELL, j, i;
    for (j = 0; j < CELL; j++)
        for (i = 0; i < CELL; i++)
            cell_buf[j * CELL + i] = mzfb[(cy + j) * MPW + cx + i];
    if (sig & 16u) {                            /* sealed: past the sequence's length */
        cell_rect(6, 6, 6, 2, rgb(70, 52, 40));
        cell_rect(6, 10, 6, 2, rgb(70, 52, 40));
    } else {
        uint32_t lvl = 120u + ((sig >> 1) & 7u) * 19u;   /* the brighter, the higher its note */
        uint16_t lit = k < 8u ? rgb(lvl + 2u > 255u ? 255u : lvl + 2u, lvl * 2u / 3u, 30) : rgb(lvl, 30, 40);
        uint16_t rim = k < 8u ? rgb(120, 76, 20) : rgb(110, 20, 28);
        if (sig & 1u) {
            cell_rect(5, 5, 8, 8, rim);
            cell_rect(6, 6, 6, 6, lit);
        } else {
            cell_rect(6, 6, 6, 1, rgb(80, 74, 92));
            cell_rect(6, 11, 6, 1, rgb(80, 74, 92));
            cell_rect(6, 6, 1, 6, rgb(80, 74, 92));
            cell_rect(11, 6, 1, 6, rgb(80, 74, 92));
        }
    }
    if (sig & 32u) {                            /* CORRUPT rewrote it */
        cell_rect(3, 3, 12, 1, rgb(200, 120, 255));
        cell_rect(3, 14, 12, 1, rgb(200, 120, 255));
        cell_rect(3, 3, 1, 12, rgb(200, 120, 255));
        cell_rect(14, 3, 1, 12, rgb(200, 120, 255));
    }
    if (sig & 64u) sprite(HERO, HERO_W, HERO_H, 2, 2);
    if (sig & 128u) sprite(MINO, MINO_W, MINO_H, 2, 2);
    H->blit(MX + (int32_t)cx, MY + (int32_t)cy, (int32_t)CELL, (int32_t)CELL, cell_buf);
}

static void blit_maze(void)
{
    uint32_t k;
    for (k = 0; k < MPH; k += 14u)
        H->blit(MX, MY + (int32_t)k, (int32_t)MPW, MPH - k < 14u ? (int32_t)(MPH - k) : 14, mzfb + k * MPW);
    for (k = 0; k < 16u; k++) room_sig[k] = 0xFFFFFFFFu;
}

static void draw_rooms(void)
{
    uint32_t now = H->ms(), k, hero, mino, l1 = (uint32_t)P[P_LEN1], l2 = (uint32_t)P[P_LEN2];
    if (P[P_CHAIN]) {
        uint32_t p = pos[0];
        hero = p < l1 ? p : 8u + p - l1;
        mino = 8u + l2 - 1u;                     /* waits in its lair */
    } else {
        hero = pos[0];
        mino = 8u + pos[1];
    }
    for (k = 0; k < 16u; k++) {
        uint32_t sig = room_look(k, hero, mino, now);
        if (sig != room_sig[k]) {
            room_sig[k] = sig;
            draw_room(k, sig);
        }
    }
}

/* ------------------------------------------------------------------------------------------------------------- */
/* text                                                                                                          */
/* ------------------------------------------------------------------------------------------------------------- */
static char *put_s(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *put_u(char *d, uint32_t v)
{
    char t[12];
    uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}
static char *put_i(char *d, int32_t v, uint32_t plus)
{
    if (v < 0) { *d++ = '-'; v = -v; }
    else if (v > 0 && plus) *d++ = '+';
    return put_u(d, (uint32_t)v);
}
static char *put_note(char *d, int32_t n)
{
    static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    d = put_s(d, NN[n % 12]);
    if (n < 12) return put_s(d, "-1");
    return put_u(d, (uint32_t)(n / 12 - 1));
}

static uint32_t fmt(uint32_t k, char *s)         /* the value of parameter k as text; 1: it is short (big font) */
{
    int32_t v = P[k];
    const par_t *p = &PAR[k];
    s[0] = 0;
    switch (p->kind) {
    case K_SIGNED: put_i(s, v, 1); return 1;
    case K_SEMI: put_i(s, v - 24, 1); return 1;
    case K_ENUM: put_s(s, p->names[v - p->lo]); return 0;
    case K_MS: {
        float t = decay_tau(v) * 1000.0f;
        uint32_t ms = (uint32_t)t;
        if (ms < 1000u) { put_s(put_u(s, ms), "MS"); }
        else { char *d = put_u(s, ms / 1000u); *d++ = '.'; d = put_u(d, ms / 100u % 10u); put_s(d, "S"); }
        return 0;
    }
    default:
        if (k == P_TEMPO && ext_clock) { put_s(s, "EXT"); return 1; }
        put_u(s, (uint32_t)v);
        return 1;
    }
}

/* ------------------------------------------------------------------------------------------------------------- */
/* the screen: the header, the maze, the panel                                                                   */
/* ------------------------------------------------------------------------------------------------------------- */
#define C_GOLD rgb(236, 176, 60)
#define C_STONE rgb(150, 140, 168)
#define C_DIM rgb(96, 88, 110)
#define C_BG rgb(14, 10, 16)
static uint32_t hdr_sig, panel_sig, led_sig;

static uint32_t hash_str(uint32_t h, const char *s) { while (*s) h = h * 31u + (uint8_t)*s++; return h; }

static void slot_name(uint32_t s, char *d)
{
    if (s < NFACT) {
        d = put_s(d, "F");
        if (s + 1u < 10u) *d++ = '0';
        d = put_u(d, s + 1u);
        d = put_s(d, " ");
        put_s(d, FACTORY[s].name);
    } else {
        d = put_s(d, "U");
        d = put_u(d, s - NFACT + 1u);
        put_s(d, user[s - NFACT].used ? " USER SOUND" : " EMPTY");
    }
}

static void draw_header(uint32_t full)
{
    char t[32], *d;
    uint32_t sig, x;
    d = put_note(t, root);
    d = put_s(d, "  ");
    if (ext_clock) put_s(d, "EXT"); else put_u(d, (uint32_t)P[P_TEMPO]);
    sig = hash_str(running * 7u + ext_clock, t);
    if (!full && sig == hdr_sig)
        return;
    hdr_sig = sig;
    H->cv_begin(240, 24, C_BG);
    H->cv_rect(0, 23, 240, 1, rgb(60, 44, 30));
    H->cv_text(6, 4, 0, "MINO-LAB", C_GOLD);
    x = (uint32_t)(234 - H->text_w(0, t));
    H->cv_text((int32_t)x, 4, 0, t, C_STONE);
    if (running) {                               /* a play triangle */
        int32_t i;
        for (i = 0; i < 6; i++) H->cv_rect((int32_t)x - 16 + i, 7 + i / 2, 1, 12 - i / 2 * 2, rgb(120, 230, 120));
    } else {
        H->cv_rect((int32_t)x - 16, 8, 9, 9, rgb(200, 70, 60));
    }
    H->cv_blit(0, 0);
}

static void draw_panel(uint32_t full)
{
    char t[32], v[16];
    uint32_t i, sig, now = H->ms(), showmsg = (int32_t)(msg_until - now) > 0;
    sig = page * 977u + slot * 13u + edited + showmsg * 5u + ext_clock * 3u;
    for (i = 0; i < 4u; i++) sig = sig * 131u + (uint32_t)(P[page * 4u + i] + 300);
    if (showmsg) sig = hash_str(sig, msg);
    if (!full && sig == panel_sig)
        return;
    panel_sig = sig;
    H->cv_begin(240, 88, C_BG);
    /* the page's tab and the sound */
    H->cv_rect(0, 0, 240, 18, rgb(36, 26, 22));
    H->cv_rect(0, 0, 4, 18, C_GOLD);
    H->cv_text(8, 1, 0, PAGE_NAMES[page], C_GOLD);
    if (showmsg) {
        H->cv_text(234 - H->text_w(0, msg), 1, 0, msg, rgb(200, 120, 255));
    } else {
        slot_name(slot, t);
        {
            char *d = t;
            while (*d) d++;
            if (edited && d - t < 30) { *d++ = '*'; *d = 0; }
        }
        while (H->text_w(0, t) > 150) {          /* too long: shorten it */
            char *d = t;
            while (*d) d++;
            d[-1] = 0;
        }
        H->cv_text(234 - H->text_w(0, t), 1, 0, t, rgb(200, 190, 214));
    }
    /* the four knobs */
    for (i = 0; i < 4u; i++) {
        uint32_t k = page * 4u + i, big;
        int32_t x0 = (int32_t)(i * 60u), w, span = PAR[k].hi - PAR[k].lo;
        if (i) H->cv_rect(x0, 22, 1, 62, rgb(44, 36, 52));
        H->cv_text(x0 + 4, 22, 0, PAR[k].name, C_DIM);
        big = fmt(k, v);
        if (big && H->text_w(1, v) <= 54) H->cv_text(x0 + 4, 40, 1, v, rgb(240, 232, 250));
        else H->cv_text(x0 + 4, 50, 0, v, rgb(240, 232, 250));
        w = span > 0 ? (P[k] - PAR[k].lo) * 50 / span : 0;
        H->cv_rect(x0 + 4, 78, 50, 5, rgb(40, 32, 48));
        H->cv_rect(x0 + 4, 78, w + 1, 5, k >= P_COR1 && k <= P_SCL2 ? (page == 7u ? rgb(220, 50, 60) : C_GOLD)
                                                                   : rgb(160, 110, 230));
    }
    H->cv_blit(0, 152);
}

static void draw_leds(void)
{
    uint32_t sig = 0, k, l1 = (uint32_t)P[P_LEN1], l2 = (uint32_t)P[P_LEN2], hero, mino;
    static const uint8_t KEYS1[8] = {0, 2, 4, 5, 7, 9, 11, 12}, KEYS2[8] = {14, 16, 17, 19, 21, 23, 24, 26};
    if (P[P_CHAIN]) {
        uint32_t p = pos[0];
        hero = p < l1 ? p : 8u + p - l1;
        mino = 99;
    } else {
        hero = pos[0];
        mino = 8u + pos[1];
    }
    for (k = 0; k < 16u; k++) {
        uint32_t len = k < 8u ? l1 : l2, st = (k & 7u) >= len ? 0u : (k == hero || k == mino) && running ? 1u
                                                                     : ((gates >> k) & 1u) ? 2u : 0u;
        sig = sig * 3u + st;
    }
    sig = sig * 2u + running;
    sig = sig * 16u + page;
    if (sig == led_sig)
        return;
    led_sig = sig;
    for (k = 0; k < 16u; k++) {                 /* the white keys: SEQ 1 on the lower octave, SEQ 2 above */
        uint32_t len = k < 8u ? l1 : l2, st = (k & 7u) >= len ? 0u : (k == hero || k == mino) && running ? 1u
                                                                     : ((gates >> k) & 1u) ? 2u : 0u;
        H->led(HB_LED_KEY(k < 8u ? KEYS1[k] : KEYS2[k - 8u]), st);
    }
    H->led(HB_BTN_PLAY, running);
    for (k = 0; k < NPAGES; k++)
        if (k != 7u)
            H->led(PAGE_BTN[k], 0);
    H->led(PAGE_BTN[page], 1);
}

static void draw_splash(void)
{
    static uint16_t band[128 * 16];             /* the minotaur (assets/mino-lab.png), 4 times its size */
    uint32_t y, x, by;
    H->fill(0, 0, 240, 240, C_BG);
    for (by = 0; by < 128u; by += 16u) {
        for (y = 0; y < 16u; y++)
            for (x = 0; x < 128u; x++) {
                uint16_t p = ART[((by + y) / 4u) * ART_W + x / 4u];
                band[y * 128u + x] = p ? px(p) : px(C_BG);
            }
        H->blit(56, 16 + (int32_t)by, 128, 16, band);
    }
    H->text(0, 152, 240, 1, "MINO-LAB", C_GOLD, 1);
    H->text(0, 192, 240, 0, "A GENERATIVE LABYRINTH", C_STONE, 1);
    H->text(0, 214, 240, 0, "FOR THE FM-1", C_DIM, 1);
}

/* ------------------------------------------------------------------------------------------------------------- */
/* the panel's events                                                                                            */
/* ------------------------------------------------------------------------------------------------------------- */
static void set_param(uint32_t k, int32_t v)
{
    if (v < PAR[k].lo) v = PAR[k].lo;
    if (v > PAR[k].hi) v = PAR[k].hi;
    if (v == P[k]) return;
    if ((k == P_LEN1 || k == P_LEN2 || k == P_CHAIN) && running) {
        P[k] = (int16_t)v;                       /* (the walk picks up its new length at its next step) */
    } else {
        P[k] = (int16_t)v;
    }
    edited = 1;
    touch();
}

static void play_key(uint32_t note, uint32_t vel)
{
    if (note > 127u) return;
    key_note = (uint8_t)note;
    key_vel = (uint8_t)(vel ? vel : 100u);
    key_req++;
    touch();
}

static void save_user(void)
{
    uint32_t u;
    if (slot >= NFACT) u = slot - NFACT;
    else {                                      /* a factory sound: the first empty user slot, else U1 */
        for (u = 0; u < NUSER && user[u].used; u++) {}
        if (u >= NUSER) u = 0;
    }
    capture(&user[u]);
    if (HB_HOST_HAS(H, bank_save) && H->bank_save(user, sizeof user) == 0) {
        char t[16];
        put_u(put_s(t, "SAVED U"), u + 1u);
        show_msg(t);
    } else {
        show_msg("NOT SAVED");
    }
    slot = NFACT + u;
    edited = 0;
    touch();
}

static void ui(uint32_t ev, int32_t arg)
{
    uint32_t id = HB_EV_ID(ev), kind = HB_EV_KIND(ev);
    if (kind == HB_EV_ENC) {
        if (id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4) {
            uint32_t k = page * 4u + (id - HB_ENC_KNOB1);
            int32_t span = PAR[k].hi - PAR[k].lo, step = span > 100 && (arg > 2 || arg < -2) ? 2 : 1;
            set_param(k, P[k] + arg * step);
        } else if (id == HB_ENC_SELECT) {
            int32_t p = (int32_t)page + arg;
            while (p < 0) p += (int32_t)NPAGES;
            page = (uint32_t)p % NPAGES;
            if (page == 6u) selseq = 0; else if (page == 7u) selseq = 1;
        } else if (id == HB_ENC_ALGORITHM) {     /* CORRUPT of the sequencer in hand, from any page */
            uint32_t k = selseq ? P_COR2 : P_COR1;
            set_param(k, P[k] + arg * 2);
            {
                char t[16], *d = put_s(t, selseq ? "CORRUPT 2: " : "CORRUPT 1: ");
                put_u(d, (uint32_t)P[k]);
                show_msg(t);
            }
        } else if (id == HB_ENC_PRESETS) {
            int32_t s = (int32_t)slot + arg;
            while (s < 0) s += (int32_t)NSLOTS;
            slot = (uint32_t)s % NSLOTS;
            load_slot(slot);
        }
        return;
    }
    if (kind == HB_EV_KEY_DOWN) {
        if (id < 27u) play_key(53u + 12u * oct - 12u + id, (uint32_t)arg);
        return;
    }
    if (kind == HB_EV_BTN_UP) {
        if (id == HB_BTN_HOME && H->ms() - home_down_at < 1000u) {   /* a new maze, new sequences */
            patch_t pt;
            capture(&pt);
            seq_from_seed(&pt, H->rand());
            apply(&pt);
            maze_seed = H->rand();
            regen_maze();
            edited = 1;
            show_msg("A NEW MAZE");
            touch();
        }
        return;
    }
    if (kind != HB_EV_BTN_DOWN)
        return;
    switch (id) {
    case HB_BTN_HOME: home_down_at = H->ms(); break;
    case HB_BTN_PLAY: run_req++; break;
    case HB_BTN_REC:                             /* BIT FLIP: the step playing now, of the sequencer in hand */
        flip_req[selseq]++;
        show_msg(selseq ? "BIT FLIP 2" : "BIT FLIP 1");
        edited = 1;
        touch();
        break;
    case HB_BTN_SAVE: save_user(); break;
    case HB_BTN_OCT_DOWN: if (oct > 0u) oct--; show_msg(oct == 0u ? "OCTAVE -1" : oct == 1u ? "OCTAVE 0" : "OCTAVE +1"); break;
    case HB_BTN_OCT_UP: if (oct < 3u) oct++; show_msg(oct == 1u ? "OCTAVE 0" : oct == 2u ? "OCTAVE +1" : "OCTAVE +2"); break;
    case HB_BTN_SEQ:
        if (page == 6u) { page = 7u; selseq = 1; }
        else { page = 6u; selseq = 0; }
        break;
    default: {
        uint32_t k;
        for (k = 0; k < NPAGES; k++)
            if (PAGE_BTN[k] == id && k != 6u && k != 7u) { page = k; break; }
        break;
    }
    }
}

static void midi(uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t kind = st & 0xF0u;
    switch (st) {                                /* real time: in the audio interrupt (HB_F_MIDI_RT) */
    case 0xF8u: ext_ticks++; return;
    case 0xFAu: ext_start = 1; return;
    case 0xFBu: ext_cont = 1; return;
    case 0xFCu: ext_stop = 1; return;
    default: break;
    }
    if (kind == 0x90u && d2) play_key(d1, d2);
    else if (kind == 0xB0u && d1 == 123u && running) run_req++;
}

static void note(uint32_t ch, uint32_t key, uint32_t vel)
{
    (void)ch;
    if (vel) play_key(key, vel);
}
static void cc(uint32_t ch, uint32_t num, uint32_t val) { (void)ch; (void)num; (void)val; }

static void draw(uint32_t full)
{
    uint32_t now = H->ms();
    if (!splash_done) {
        if (!splash_until) {
            draw_splash();
            splash_until = now + 1800u;
            return;
        }
        if ((int32_t)(splash_until - now) > 0)
            return;
        splash_done = 1;
        full = 1;
    }
    while (mq_r != mq_w) {                       /* the sequencers' notes out */
        uint32_t m = mq[mq_r & 63u];
        H->midi_send(m >> 16, (m >> 8) & 0xFFu, m & 0xFFu);
        mq_r++;
    }
    if (full) {
        H->fill(0, 0, 240, 240, C_BG);
        hdr_sig = panel_sig = led_sig = 0xFFFFFFFFu;
        maze_new = 1;
    }
    if (maze_new) {
        maze_new = 0;
        blit_maze();
    }
    draw_header(full);
    draw_rooms();
    draw_panel(full);
    draw_leds();
    if (dirty && now - dirty_at > 2500u) {      /* keep where we are (the host writes when nothing plays) */
        static saved_t sv;
        sv.magic = SAVED_MAGIC;
        sv.slot = (uint8_t)slot; sv.oct = (uint8_t)oct; sv.edited = (uint8_t)edited; sv.page = (uint8_t)page;
        capture(&sv.now);
        H->save(&sv, sizeof sv);
        dirty = 0;
    }
    if (HB_HOST_HAS(H, sound_name)) {
        static uint32_t named = 0xFFFFFFFFu;
        if (named != slot) {
            static char t[40];
            char *d = put_s(t, "MINO-LAB ");
            slot_name(slot, d);
            H->sound_name(t);
            named = slot;
        }
    }
}

static int init(const hb_host_t *h)
{
    static saved_t sv;
    uint32_t k;
    H = h;
    for (k = 0; k < NP; k++) P[k] = PAR[k].def;
    if (HB_HOST_HAS(H, bank_load) && H->bank_load(user, sizeof user) == 0) user_loaded = 1;
    else for (k = 0; k < NUSER; k++) user[k].used = 0;
    if (H->load(&sv, sizeof sv) == 0 && sv.magic == SAVED_MAGIC && sv.slot < NSLOTS) {
        slot = sv.slot; oct = sv.oct > 3u ? 1u : sv.oct; page = sv.page % NPAGES; edited = sv.edited;
        apply(&sv.now);
        maze_seed = slot * 31u + 7u;
        regen_maze();
    } else {
        slot = 0;
        load_slot(0);
        dirty = 0;
    }
    selseq = page == 7u ? 1u : 0u;
    arng ^= H->rand() | 1u;
    splash_until = splash_done = 0;
    H->log("mino-lab: ready");
    return 0;
}

static void release(void)
{
    if (running) seq_stop();
    eg1.v = eg2.v = 0.0f;
    eg1.atk = eg2.atk = 0;
}

HB_DESC = {HB_ABI, "MINO-LAB", init, release, note, cc, render, ui, draw, 0, 0,
           HB_F_SCREEN | HB_F_PANEL | HB_F_MIDI_RT, midi};
