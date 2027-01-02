/* SPDX-License-Identifier: GPL-3.0-only
 * TONITOR (dougjberman's fork): an incoming MIDI clock, followed (GLOBAL SETUP > MIDI > CLOCK). BRICKLAYER and the
 * ARPEGGIO play-along then step on divisions of its beat; nothing else in Tonitor has a tempo (the loopers, BALLSY,
 * REACT and SHADOW stay free).
 *
 * The ISR's half: clk_rt is given each realtime byte as it comes in (USB: usb.c; the TRS jack: midi_uart.c, polled at
 * 2 kHz), so a page being sent to the screen cannot lose or delay one. It counts the ticks (24 a beat) and measures
 * them over the last 24. Of two clocks at once the first is kept, until it has been silent CLK_LOST ms.
 *
 * The main loop's half: the time is a position, CLK_U units a tick (clk_pos; between ticks as the tempo has it, but
 * never into the next). A step falls on a grid from ck.org -- where the beat is: the clock after a Start, if one has
 * come; else where the first sequencer was started, for a clock alone does not say which tick is the beat. */
#ifndef CLK_NOW
#define CLK_NOW() fm1_ticks()
#endif
#define CLK_U 12u                                /* (a tick's units: a step x 1/2, 1/3, 2/3, 3/4 .. is whole) */
#define CLK_LOST 500u
#define CLK_W 24u
enum { CLK_USB = 1, CLK_TRS = 2 };
static struct {                                  /* the ISR's */
    volatile uint32_t n;                         /* the ticks so far; the last one's time: */
    volatile uint32_t t, ms;
    volatile uint32_t per;                       /* the chip's ticks (FM1_TICKS_PER_US) in one of the clock's, 0 unknown */
    volatile uint32_t org;                       /* the tick a Start or Continue began on */
    volatile uint8_t port;                       /* the clock's, 0 none yet */
    volatile uint8_t off;                        /* (the ports not listened to: the main loop's) */
    volatile uint8_t fa, fc;                     /* Starts, Stops, counted as they come */
    volatile uint8_t started, went_on;           /* .. a Start's, a Continue's first tick */
    uint8_t armed, wn;
    uint32_t w[CLK_W];
} clk;
static struct {                                  /* the main loop's */
    uint8_t live;                                /* followed now: a clock is there, and FOLLOW is ON */
    uint8_t beat;                                /* ck.org is a Start's */
    uint8_t use;                                 /* who steps on it: bit l BRICKLAYER's track l, bit 7 the ARPEGGIO */
    uint8_t fa, fc, started, went_on;            /* (seen) */
    uint8_t told, show;                          /* (the tempo said; what to show: clk_show) */
    uint32_t org;                                /* the grid's start, in units */
} ck;

/* the GRID's transport (grid.c, which says how it goes): with GRID on the sequencers' clock is this one, an incoming
 * clock only its guide */
#define GR_Q 768u                                /* units a beat */
#define GR_T (GR_Q / 24u)                        /* .. a tick */
#define GR_BLK (320000u * FM1_TICKS_PER_US / 441u)   /* (the chip's ticks in a block: 725 us) */
#define GR_CLICK 1024u                           /* samples of a click */
static struct {
    volatile uint32_t g, org, inc;               /* where it is, where a bar begins, units a block (Q16) */
    uint32_t fr, nom;                            /* (g's fraction; inc without the lean after a clock) */
    uint32_t xn, xg;                             /* a clock followed: its tick xn is at xg */
    volatile uint32_t sg, beat_ms;               /* where the last Start was; when the last beat was */
    uint32_t cl, cl_ph, cl_inc;                  /* the click */
    volatile uint8_t on;                         /* GRID (the main loop's) */
    volatile uint8_t ext, beat;                  /* a clock followed; a Start has said where beat one is */
    volatile uint8_t started;                    /* Starts taken */
    uint8_t fa, fc, bpm;                         /* (seen) */
} gr = {.g = 0x2000000u, .org = 0x2000000u, .bpm = 0xFF};
static uint32_t gr_u(uint32_t g) { return g / 8u * 3u + (g % 8u) * 3u / 8u; }   /* g in CLK_U's units */

static void clk_rt(uint32_t st, uint32_t port)   /* (the ISR) */
{
    uint32_t t, i;
    if (clk.off & port)
        return;
    if (st == 0xFAu || st == 0xFBu) {
        clk.armed = st == 0xFAu ? 1 : 2;
        clk.fa = (uint8_t)(clk.fa + (st == 0xFAu));
        return;
    }
    if (st == 0xFCu) {
        clk.armed = 0;
        clk.fc++;
        return;
    }
    if (st != 0xF8u)
        return;
    t = CLK_NOW();
    if (fm1_ms - clk.ms >= CLK_LOST || !clk.port) {
        clk.port = (uint8_t)port;
        clk.wn = 0;
        clk.per = 0;
    } else if (clk.port != port)
        return;
    i = clk.n;
    if (clk.wn)
        clk.per = (t - clk.w[(i - clk.wn) % CLK_W]) / clk.wn;
    clk.w[i % CLK_W] = t;
    if (clk.wn < CLK_W)
        clk.wn++;
    clk.t = t;
    clk.ms = fm1_ms;
    RING_PUBLISH();
    clk.n = i + 1u;
    if (clk.armed) {
        clk.org = i + 1u;
        RING_PUBLISH();
        if (clk.armed == 1u)
            clk.started++;
        else
            clk.went_on++;
        clk.armed = 0;
    }
}

static int gr_busy(void);                        /* (grid.c) */
static void gr_post(void);
static int clk_there(void)
{
    uint32_t ms = clk.ms;                        /* (read before fm1_ms: a tick between the two is not a lost clock) */
    RING_PUBLISH();
    return clk.port && fm1_ms - ms < CLK_LOST;
}
static uint32_t clk_pos(void)
{
    uint32_t n, t, per, e;
    if (gr.on)                                   /* (g is a half buffer's: the middle of it) */
        return gr_u(gr.g + ((gr.inc * 4u) >> 16));
    do {                                         /* (a tick coming in between: read again) */
        n = clk.n;
        RING_PUBLISH();
        t = clk.t;
        per = clk.per;
        RING_PUBLISH();
    } while (n != clk.n);
    e = per >= CLK_U ? (CLK_NOW() - t) / (per / CLK_U) : 0u;
    return n * CLK_U + (e < CLK_U ? e : CLK_U - 1u);
}
static uint32_t clk_us(void)                     /* a tick's time (before two have come: 120 BPM's) */
{
    uint32_t per = clk.per;
    if (gr.on)
        return 1521736000u / (gr.nom ? gr.nom : 1u);   /* (32 units at nom / 65536 a block of 725.624 us) */
    return per ? per / FM1_TICKS_PER_US : 20833u;
}
static uint32_t clk_ms(uint32_t u) { return u * clk_us() / (1000u * CLK_U); }   /* u units, ms (32 bits: u <= 8000) */
static uint32_t clk_bpm(void) { return (2500000u + clk_us() / 2u) / clk_us(); }
/* the step after one at `due`: the grid's next, whatever the step was before */
static uint32_t clk_next(uint32_t due, uint32_t step)
{
    return (int32_t)(due - ck.org) < 0 ? ck.org : ck.org + ((due - ck.org) / step + 1u) * step;
}
/* the first step of what starts now (its notes a moment to gather: wait units): at once if a step has only just
 * begun, else with the next. If nothing else is on the clock and no Start has said where the beat is, it is here */
static uint32_t clk_first(uint32_t step, uint32_t wait)
{
    uint32_t p = clk_pos(), r;
    if (gr.on && !gr_busy()) {                   /* (the grid: a bar begins here) */
        gr_post();
        ck.org = p;
    } else if (!gr.on && !ck.use && !ck.beat)
        ck.org = (p + CLK_U / 2u) / CLK_U * CLK_U;
    if ((int32_t)(p - ck.org) < 0)
        return ck.org + wait;
    r = (p - ck.org) % step;
    return r * 4u <= step && r + wait < step ? p + wait : clk_next(p, step);
}

/* a RATE knob (0 .. 100) as a division of the beat, while a clock is followed: in ticks, slow to fast */
#define CLK_ND 6u
static const uint8_t CLK_DIV[CLK_ND] = {24, 12, 8, 6, 4, 3};
static const char *const CLK_DNAME[CLK_ND] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static uint32_t clk_div_ix(int32_t rate)         /* (50, where the knobs start: 1/16) */
{
    return rate < 17 ? 0u : rate < 34 ? 1u : rate < 45 ? 2u : rate < 65 ? 3u : rate < 84 ? 4u : 5u;
}
static uint32_t clk_div(int32_t rate) { return CLK_DIV[clk_div_ix(rate)] * CLK_U; }
static int8_t clk_rate_turn(int32_t rate, int32_t s)   /* (a click, a division) */
{
    static const int8_t AT[CLK_ND] = {8, 25, 40, 50, 75, 92};
    return AT[clampi((int32_t)clk_div_ix(rate) + s, 0, (int32_t)CLK_ND - 1)];
}
