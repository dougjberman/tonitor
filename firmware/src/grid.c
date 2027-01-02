/* SPDX-License-Identifier: GPL-3.0-only
 * TONITOR (dougjberman's fork): a tempo for the loopers (GLOBAL SETUP > MIDI > GRID; off until set, and with it off a
 * looper is as it always was). Included by layers.c.
 *
 * A looper begun with GRID on counts its loop time in the beat's units, GR_Q a beat, not in blocks: whatever the tempo
 * does, its loops do, together. Each is a whole number of bars long and begins on a bar, so no two drift. A looper
 * keeps the kind it began with until it is emptied (looper_t.grid; bit 6 of its state byte in a session, a snapshot).
 *
 * The transport (gr, clock.c): g, units since the start, only ever goes on; org is where a bar begins. The time line of
 * every such looper is g - org (half or twice it at half or double speed), so where each loop is follows from g alone.
 * Each block adds inc to g: TEMPO's, or what follows an incoming clock (CLOCK > FOLLOW). The clock's ticks say where g
 * should be, and inc leans that way, a 64th of what is missing a block: no jump, no note lost or struck twice. The
 * clock lost, the last tempo goes on.
 *
 * Where beat one is: the tick after a Start; else, nothing playing on the grid yet, the first thing that does.
 *
 * What is rendered now is heard GR_LAG blocks later, and a key is played to what is heard: recorded so much earlier. */
#define GR_LAG 8u                                /* a half buffer, in blocks (5.8 ms) */
#define GR_EARLY (GR_Q / 4u)                     /* (a first note this much before a bar is that bar's: a sixteenth) */
static int16_t gr_snap_d[NLAYER][16];            /* looper_t.held's notes: how far SNAP moved each */
static uint32_t gr_bar(void) { return (mcfg.bar + 2u) * GR_Q; }
static uint32_t gr_bpm_inc(uint32_t bpm) { return (bpm * 608697u + 500u) / 1000u; }   /* 768 x bpm / 60 x 32 / 44100, Q16 */

static uint32_t gr_tl(const looper_t *p)         /* a looper's time line now */
{
    uint32_t x = gr.g - gr.org;
    return p->rate == LS_HALF ? x / 2u : p->rate == LS_DOUBLE ? x * 2u : x;
}
static uint32_t gr_heard(const looper_t *p)      /* .. as it is heard now */
{
    uint32_t t = gr_tl(p), d = (gr.inc * GR_LAG) >> 16;
    d = p->rate == LS_HALF ? d / 2u : p->rate == LS_DOUBLE ? d * 2u : d;
    return t > d ? t - d : 0u;
}
static int gr_loops(void)                        /* a loop plays, or records, on the grid */
{
    uint32_t l;
    for (l = 0; l < NLAYER; l++)
        if (loop[l].grid && (loop[l].rec == LR_REC || (loop[l].play && loop[l].ntrk)))
            return 1;
    return 0;
}
static int gr_clicks(void)                       /* the click is heard: always, or while a loop is armed or records */
{
    uint32_t l;
    if (!gr.on || !mcfg.click)
        return 0;
    for (l = 0; l < NLAYER && mcfg.click == 1u; l++)
        if (loop[l].grid && loop[l].rec != LR_IDLE)
            return 1;
    return mcfg.click == 2u;
}
/* something says where the beat is already */
static int gr_busy(void) { return gr_loops() || ck.use || gr.beat; }
/* a bar begins here (at g: units from now back), the looper's first loop with it */
static void gr_begin(const looper_t *p, uint32_t back)
{
    uint32_t o = p && p->ntrk ? p->trk[0].off : 0u;
    if (p)
        o = p->rate == LS_HALF ? o * 2u : p->rate == LS_DOUBLE ? o / 2u : o;
    gr.org = gr.g - back - o;
}
static void gr_place(uint32_t l)                 /* looper l where the transport is, what it sounds let go */
{
    looper_t *p = &loop[l];
    uint32_t k;
    if (!p->grid)
        return;
    if (p->play)
        loop_notes_off(l);
    p->tl = gr_tl(p);
    for (k = 0; k < p->ntrk; k++)
        trk_place(p, &p->trk[k]);
}
static void gr_play(uint32_t l)                  /* .. playing */
{
    if (!gr_busy())
        gr_begin(&loop[l], 0);
    gr_place(l);
    loop[l].play = 1;
}

/* ------------------------------------------------------- recording --- */
static void gr_first(uint32_t l)                 /* armed, its first note */
{
    looper_t *p = &loop[l];
    uint32_t b = gr_bar(), h;
    p->rec = LR_ARMED;                            /* (not itself something to play to) */
    if (!gr_busy() && !gr_clicks())
        gr_begin(p, (gr.inc * GR_LAG) >> 16);    /* (nothing to play to: this note is beat one) */
    p->rec = LR_REC;
    p->tl = gr_tl(p);
    h = gr_heard(p);
    p->start = (h + GR_EARLY) / b * b;
    p->trk[p->ntrk].off = p->start < 0xFFFFFFu ? p->start : p->start % (1680u * b);   /* (two hours and more on) */
}
static void gr_insert(looper_t *p, uint32_t e)   /* an event in its place: after those of its time and before */
{
    uint32_t i = p->nev++, f = p->trk[p->ntrk].first;
    for (; i > f && LE_T(p->ev[i - 1u]) > LE_T(e); i--)
        p->ev[i] = p->ev[i - 1u];
    p->ev[i] = e;
}
static void gr_put(uint32_t l, uint32_t on, uint32_t note)
{
    static const uint16_t S[4] = {0, GR_Q / 2u, GR_Q / 3u, GR_Q / 4u};
    looper_t *p = &loop[l];
    uint32_t h = gr_heard(p), t = h > p->start ? h - p->start : 0u, k, s = S[mcfg.snap & 3u], i;
    if (t > 0xFFFFF0u)
        return;
    if (on) {
        uint32_t q = s ? (t + s / 2u) / s * s : t;
        if (p->nev >= LOOP_N - 16u || p->nheld >= 16u)
            return;
        for (i = p->nev; i-- > p->trk[p->ntrk].first && LE_T(p->ev[i]) >= q;)   /* (the same note, its end moved past this
                                                                                  * start: it ends just before) */
            if (!LE_ON(p->ev[i]) && LE_NOTE(p->ev[i]) == note) {
                uint32_t j = i;
                for (; j + 1u < p->nev; j++)
                    p->ev[j] = p->ev[j + 1u];
                p->nev--;
                gr_insert(p, LE(q ? q - 1u : 0u, note, 0));
                break;
            }
        gr_snap_d[l][p->nheld] = (int16_t)((int32_t)q - (int32_t)t);
        p->held[p->nheld++] = (uint8_t)note;
        gr_insert(p, LE(q, note, 1));
        return;
    }
    for (k = 0; k < p->nheld && p->held[k] != note; k++)
        ;
    if (k == p->nheld)
        return;
    t = (uint32_t)maxi((int32_t)t + gr_snap_d[l][k], 0);
    p->nheld--;
    p->held[k] = p->held[p->nheld];
    gr_snap_d[l][k] = gr_snap_d[l][p->nheld];
    for (i = p->nev; i-- > p->trk[p->ntrk].first;)   /* (never before its start) */
        if (LE_ON(p->ev[i]) && LE_NOTE(p->ev[i]) == note) {
            if (t < LE_T(p->ev[i]) + GR_Q / 16u)
                t = LE_T(p->ev[i]) + GR_Q / 16u;
            break;
        }
    gr_insert(p, LE(t, note, 0));
}
/* REC again: the loop as many whole bars as come nearest (REC a little early: silent to the bar's end, then round; a
 * little late: round already). A note just before its end, or struck past it, is the next round's first beat, unless
 * that has the note; any other past the end is not kept. Returns its length */
static uint32_t gr_close(uint32_t l)
{
    looper_t *p = &loop[l];
    loop_trk_t *t = &p->trk[p->ntrk];
    uint32_t b = gr_bar(), h = gr_heard(p), had = h > p->start ? h - p->start : 0u, n = (had + b / 2u) / b, len, i, j, w;
    n = n ? n : 1u;
    len = n * b;
    if (len > 0xFFFFF0u / b * b)
        len = 0xFFFFF0u / b * b;
    while (p->nheld)                              /* (held still: to the end) */
        p->ev[p->nev++] = LE(0xFFFFFEu, p->held[--p->nheld], 0);
    for (i = t->first; i < p->nev; i++) {
        uint32_t e = p->ev[i], at = LE_T(e), keep, end = 0xFFFFFFFFu;
        if (e == 0xFFFFFFFFu || !LE_ON(e) || at < len)
            continue;
        keep = at - len < GR_EARLY;
        for (j = i + 1u; j < p->nev; j++)         /* (its end) */
            if (p->ev[j] != 0xFFFFFFFFu && !LE_ON(p->ev[j]) && LE_NOTE(p->ev[j]) == LE_NOTE(e)) {
                end = j;
                break;
            }
        for (j = t->first; j < i && keep; j++)
            if (LE_ON(p->ev[j]) && LE_NOTE(p->ev[j]) == LE_NOTE(e) && LE_T(p->ev[j]) < GR_EARLY)
                keep = 0;
        p->ev[i] = 0xFFFFFFFFu;
        if (end < p->nev) {
            uint32_t z = LE_T(p->ev[end]) == 0xFFFFFEu ? (had > at ? had - at : 0u) : LE_T(p->ev[end]) - at;
            p->ev[end] = 0xFFFFFFFFu;
            if (keep) {                           /* (the two places, its start and its end round the corner) */
                z = z < GR_EARLY ? GR_EARLY : z;
                p->ev[i] = LE(0, LE_NOTE(e), 1);
                p->ev[end] = LE(z < len - 2u ? z : len - 2u, LE_NOTE(e), 0);
            }
        }
    }
    for (i = w = t->first; i < p->nev; i++) {     /* in order again, those gone left out */
        uint32_t e = p->ev[i];
        if (e == 0xFFFFFFFFu)
            continue;
        if (LE_ON(e) && LE_T(e) > len - 3u)       /* (room for its end) */
            e = LE(len - 3u, LE_NOTE(e), 1);
        if (LE_T(e) >= len)                       /* (held at REC: the last block, tied over the end) */
            e = LE(LE_T(e) == 0xFFFFFEu ? len - 1u : len - 2u, LE_NOTE(e), LE_ON(e));
        for (j = w; j > t->first && LE_T(p->ev[j - 1u]) > LE_T(e); j--)
            p->ev[j] = p->ev[j - 1u];
        p->ev[j] = e;
        w++;
    }
    p->nev = w;
    return len;
}

/* --------------------------------------------------- the transport --- */
static uint32_t gr_ticks(uint32_t *n_, uint32_t *per_)   /* an incoming clock: its last tick's number, and the units since */
{
    uint32_t n, t, per, e;
    do {
        n = clk.n;
        RING_PUBLISH();
        t = clk.t;
        per = clk.per;
        RING_PUBLISH();
    } while (n != clk.n);
    *n_ = n;
    *per_ = per;
    e = per >= GR_T ? (CLK_NOW() - t) / (per / GR_T) : 0u;
    return e < GR_T + GR_T / 2u ? e : GR_T + GR_T / 2u;
}
/* once a half buffer: the tempo, and where the clock says g should be */
static void gr_follow(void)
{
    uint32_t n, per, e, l, k;
    int32_t err, lean;
    int st = gr.fa != clk.started, sp = gr.fc != clk.fc;
    if (!mcfg.clock || !clk_there() || clk.wn < 4u) {
        if (gr.ext) {                            /* (lost: on at its tempo, until TEMPO is turned) */
            gr.ext = gr.beat = 0;
            gr.bpm = mcfg.bpm;
        }
        if (gr.bpm != mcfg.bpm)
            gr.nom = gr_bpm_inc(mcfg.bpm + 40u);
        gr.bpm = mcfg.bpm;
        gr.inc = gr.nom;
        gr.fa = clk.started;
        gr.fc = clk.fc;
        return;
    }
    e = gr_ticks(&n, &per);
    per = per >= 1000u ? per : 1000u;
    gr.nom = udiv64_32((GR_T * GR_BLK) >> 16, (GR_T * GR_BLK) << 16, per);   /* units a block, Q16 */
    e += (gr.nom * GR_LAG) >> 16;                /* (what is rendered now is heard then) */
    if (!gr.ext) {                               /* (a clock come: from where g is) */
        gr.ext = 1;
        gr.xn = n;
        gr.xg = gr.g - e;
    }
    err = (int32_t)(gr.xg + (n - gr.xn) * GR_T + e - gr.g);
    if (err > (int32_t)(4u * GR_Q) || err < -(int32_t)(4u * GR_Q)) {
        gr.xg -= (uint32_t)err;                  /* (far off, a clock that stood still: on from here) */
        err = 0;
    }
    lean = clampi(err * 1024, -(int32_t)(gr.nom / 4u), (int32_t)(gr.nom / 4u));
    gr.inc = (uint32_t)((int32_t)gr.nom + lean);
    if (st) {
        uint32_t at = gr.xg + (clk.org - gr.xn) * GR_T;   /* (g at the Start's first tick) */
        if (mcfg.start || !gr_busy()) {
            for (l = 0; l < NLAYER && !(loop[l].grid && loop[l].ntrk); l++)
                ;
            for (k = 0; k < NLAYER; k++)          /* (a recording under way: its bars are gone; armed again) */
                if (loop[k].grid && loop[k].rec == LR_REC) {
                    loop[k].nev = loop[k].trk[loop[k].ntrk].first;
                    loop[k].nheld = 0;
                    loop[k].rec = LR_ARMED;
                }
            gr_begin(l < NLAYER ? &loop[l] : 0, gr.g - at);
            gr.sg = at;
            gr.beat = 1;
            for (l = 0; l < NLAYER; l++)
                if (loop[l].grid && loop[l].ntrk && mcfg.start) {
                    gr_place(l);
                    loop[l].play = 1;
                }
            RING_PUBLISH();
            gr.started++;
        }
    }
    if (sp) {
        gr.beat = 0;
        for (l = 0; l < NLAYER && mcfg.start; l++)
            if (loop[l].grid && loop[l].play) {
                loop_notes_off(l);
                loop[l].play = 0;
            }
    }
    gr.fa = clk.started;
    gr.fc = clk.fc;
}
static void gr_block(void)                       /* each block, before the loops: g on, the click at each beat */
{
    uint32_t was = gr.g - gr.org, now;
    if (blk_clock % GR_LAG == 0u)
        gr_follow();
    was = gr.g - gr.org;
    gr.fr += gr.inc;
    gr.g += gr.fr >> 16;
    gr.fr &= 0xFFFFu;
    now = gr.g - gr.org;
    if (now / GR_Q != was / GR_Q || was == 0u) {
        gr.beat_ms = fm1_ms;
        if (gr_clicks()) {
            gr.cl = GR_CLICK;
            gr.cl_ph = 0;
            gr.cl_inc = (was ? now : 0u) / GR_Q % (mcfg.bar + 2u) ? 97391549u : 146087323u;   /* 1000 Hz; beat one 1500 */
        }
    }
}
static void gr_click(int32_t *out, uint32_t n, int32_t master)   /* (into the speaker and the headphones, not USB's audio) */
{
    uint32_t i;
    for (i = 0; i < n && gr.cl; i++, gr.cl--) {
        int32_t y = mulq12(mulq15(sin_ph(gr.cl_ph), (int32_t)(gr.cl * gr.cl * 9u >> 10)), master);   /* (from 0.28, as MASTER has it) */
        gr.cl_ph += gr.cl_inc;
        out[2u * i] = clampi(out[2u * i] + y, -Q15, Q15 - 1);
        out[2u * i + 1u] = clampi(out[2u * i + 1u] + y, -Q15, Q15 - 1);
    }
}
