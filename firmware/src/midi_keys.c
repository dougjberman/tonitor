/* SPDX-License-Identifier: GPL-3.0-only
 * TONITOR (dougjberman's fork): the notes that come in over MIDI -- put in the scale (GLOBAL SETUP > MIDI > RECEIVE >
 * SCALE), held by the sustain pedal (CC 64), let go by CC 120 and 123 -- and what the clock starts and stops.
 *
 *   SCALE  OFF     as they come
 *          SNAP    moved down to the scale's nearest note (below 0: an octave up)
 *          DEGREE  the white keys play the scale's steps, as the FM-1's own do: C3 (48) the root, D3 the next ..;
 *                  the black keys its functions, counted from C3 up as the manual counts them: C#3 black key 1
 *                  (AMBIENT) .. A#4 10 (EDIT), C#5 11 (SHIFT); pressed, held and with SHIFT as on the FM-1, on the
 *                  chosen track. The black keys beyond them nothing. (Neither the track's octave nor the loops' transposition moves them: a
 *                  controller has its own octave keys)
 * One key, one note, always: a track's chord mode is the FM-1's keys' alone.
 *
 * Each key down remembers what it became (mi_to), so its note-off lets that go though the scale or the root has moved
 * since. Two keys that became one note sound it once, and the last let go ends it: who else holds a note is looked up
 * (mi_other), not counted, so no count can stick. */
#define MI_PEND 0x20u                            /* (mi_ch: the key is up, the pedal holds its note) */
static uint8_t mi_to[128];                       /* each key down (ui.midi_mask: on which tracks): its note .. */
static uint8_t mi_ch[128];                       /* .. and its channel, 1 .. 16 */
static uint32_t mi_ped;                          /* the channels whose pedal is down (bit ch) */
enum { MSC_OFF, MSC_SNAP, MSC_DEGREE };
static uint32_t mi_fn_up;                        /* the functions let go, not yet seen down by a pass (mi_fn: ui.c) */

static uint32_t mi_func(uint32_t key)            /* DEGREE: the FM-1's black key that this one is (its bit), 0 none */
{
    static const int8_t B[12] = {-1, 0, -1, 1, -1, -1, 2, -1, 3, -1, 4, -1};
    static const uint8_t FN[11] = {KEY_AMB, KEY_PERF, KEY_CHORD, KEY_REV, KEY_PEND, KEY_RAND, KEY_HALF, KEY_DOUBLE,
                                   KEY_ENV, KEY_EDIT, KEY_SHIFT};
    int32_t k = B[key % 12u];
    if (mcfg.scale != MSC_DEGREE || k < 0)
        return 0;
    k += (int32_t)(key / 12u) * 5 - SCALE_BASE / 12 * 5;
    return k >= 0 && k < (int32_t)NELEM(FN) ? 1u << FN[k] : 0u;
}
/* before the MIDI in is read: what was let go last time has been seen down by now (a tap shorter than a pass counts) */
static void mi_pass(void)
{
    mi_fn &= ~mi_fn_up;
    mi_fn_up = 0;
}

static int32_t mi_map(uint32_t key)              /* the note a key plays, -1 none */
{
    static const int8_t W[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
    int32_t n = (int32_t)key, w, q, k = SCALE_N[ui.scale];
    if (mcfg.scale == MSC_SNAP) {
        uint32_t m = scale_mask();
        while (!((m >> (uint32_t)((n + 12) % 12)) & 1u))
            n--;                                 /* (every scale has a note within the octave: n > -12) */
        return n < 0 ? n + 12 : n;
    }
    if (mcfg.scale == MSC_DEGREE) {
        w = W[key % 12u];
        if (w < 0)
            return -1;
        w += (int32_t)(key / 12u) * 7 - SCALE_BASE / 12 * 7;
        q = w >= 0 ? w / k : -((k - 1 - w) / k);
        n = SCALE_BASE + ui.root + 12 * q + SCALE_STEP[ui.scale][w - q * k];
        while (n > 127)                          /* (past the ends: by octaves, so still in the scale) */
            n -= 12;
        while (n < 0)
            n += 12;
    }
    return n;
}
/* note n of track t: does a key other than `key` hold it -- 2 with a finger, 1 by the pedal alone, 0 none */
static uint32_t mi_other(uint32_t t, uint32_t n, uint32_t key)
{
    uint32_t k, r = 0;
    for (k = 0; k < 128u; k++)
        if (k != key && ((ui.midi_mask[k] >> t) & 1u) && mi_to[k] == n) {
            if (!(mi_ch[k] & MI_PEND))
                return 2;
            r = 1;
        }
    return r;
}
static void mi_drop(uint32_t key, uint32_t tracks)   /* a key's note let go on these tracks, where nothing else holds it */
{
    uint32_t t, m = ui.midi_mask[key] & tracks;
    ui.midi_mask[key] = (uint8_t)(ui.midi_mask[key] & ~m);
    for (t = 0; t < NLAYER; t++)
        if (((m >> t) & 1u) && !mi_other(t, mi_to[key], key))
            note_release(t, mi_to[key]);
}
static void mi_on(uint32_t ch, uint32_t m, uint32_t key, uint32_t vel)
{
    uint32_t t, k;
    int32_t n = mi_map(key);
    mi_drop(key, 0xFFu);                         /* (struck again, or still held by the pedal) */
    if (n < 0) {                                 /* (DEGREE's black keys: functions) */
        uint32_t f = mi_func(key);
        mi_fn |= f;
        mi_fn_up &= ~f;
        mi_ch[key] = (uint8_t)ch;
        return;
    }
    for (t = 0; t < NLAYER; t++) {
        uint32_t o;
        if (!((m >> t) & 1u))
            continue;
        o = mi_other(t, (uint32_t)n, key);
        if (o == 1u)                             /* (the pedal's: let go, to be struck anew) */
            for (k = 0; k < 128u; k++)
                if (((ui.midi_mask[k] >> t) & 1u) && mi_to[k] == (uint32_t)n)
                    mi_drop(k, 1u << t);
        if (o < 2u) {
            press_vel = (uint8_t)(vel < 127u ? vel : 0u);
            note_press(t, (uint32_t)n);
            press_vel = 0;
        }
    }
    ui.midi_mask[key] = (uint8_t)m;
    mi_to[key] = (uint8_t)n;
    mi_ch[key] = (uint8_t)ch;
}
static void mi_off(uint32_t ch, uint32_t key)
{
    if (!ui.midi_mask[key] && (mi_ch[key] & 0x1Fu) == ch)
        mi_fn_up |= mi_func(key) & mi_fn;
    if (!ui.midi_mask[key] || (mi_ch[key] & 0x1Fu) != ch)   /* (another channel's key of that number: not this one) */
        return;
    if ((mi_ped >> ch) & 1u)
        mi_ch[key] |= MI_PEND;
    else
        mi_drop(key, 0xFFu);
}
static void mi_pedal(uint32_t ch, int down)
{
    uint32_t k;
    if (down) {
        mi_ped |= 1u << ch;
        return;
    }
    mi_ped &= ~(1u << ch);
    for (k = 0; k < 128u; k++)
        if (ui.midi_mask[k] && mi_ch[k] == (ch | MI_PEND))
            mi_drop(k, 0xFFu);
}
/* CC 120, 123: every note MIDI holds on the tracks of m, or played on channel ch (0: any) -- not the FM-1's keys',
 * latches or loops */
static void mi_quiet(uint32_t ch, uint32_t m)
{
    uint32_t k;
    mi_ped &= ch ? ~(1u << ch) : 0u;
    mi_fn_up = mi_fn;                            /* (a function held: let go) */
    for (k = 0; k < 128u; k++)
        if (ui.midi_mask[k])
            mi_drop(k, !ch || (mi_ch[k] & 0x1Fu) == ch ? 0xFFu : m);
}
static void mi_all_off(void) { mi_quiet(0, 0xFFu); }     /* (a setting of the MIDI in about to change) */
static void mi_forget(void)                      /* (the tracks silenced, a session loaded: nothing is held) */
{
    memset(ui.midi_mask, 0, sizeof ui.midi_mask);
    mi_ped = mi_fn = mi_fn_up = 0;
}

/* ------------------------------------------------------------ clock --- */
/* .. and shown, from the main loop's own pass (clk_poll also runs while a page is on its way to the screen) */
static void clk_show(void)
{
    char m[16];
    uint32_t w = ck.show;
    if (!w)
        return;
    ck.show = 0;
    ui.force = 1;                                /* (the RATEs: divisions, or not) */
    if (w == 2u)
        say("NO CLOCK", 1500);
    else if (w == 3u) {
        fmt_int(m, (int32_t)clk_bpm());
        str_cpy(m + str_len(m), " BPM", 5);
        say(m, 1500);
    }
}
/* .. with GRID on: BRICKLAYER and the ARPEGGIO on the transport (grid.c), which has taken the clock's Starts already */
static void gr_poll(uint32_t there)
{
    uint32_t l;
    if (!ck.live) {
        ck.live = 1;
        ck.use = ck.told = 0;
        ck.show = 1;
    }
    ck.beat = 1;
    ck.org = gr_u(gr.org);
    if (gr.ext && !ck.told && clk.wn >= CLK_W) {
        ck.told = 1;
        ck.show = 3;
    }
    if (!rx.on || rx.mode != RXM_ARP)
        ck.use &= 0x7Fu;
    if (ck.fa != gr.started) {
        ck.fa = gr.started;
        for (l = 0; l < NLAYER && mcfg.start; l++)
            if (bl.on[l] && bl.n[l]) {
                bl_set_run(l, 1);
                bl.due[l] = gr_u(gr.sg);
            }
    }
    if (mcfg.start && there && ck.went_on != clk.went_on)
        for (l = 0; l < NLAYER; l++)
            if (bl.on[l] && bl.n[l] && !bl.run[l]) {
                bl.run[l] = bl.ck[l] = 1;
                bl.due[l] = clk_first(bl_step_u(l), 0);
            }
    if (mcfg.start && ck.fc != clk.fc)
        for (l = 0; l < NLAYER; l++)
            if (bl.run[l])
                bl_set_run(l, 0);
    ck.fc = clk.fc;
    ck.started = clk.started;
    ck.went_on = clk.went_on;
}
/* each pass, before the sequencers' steps: the clock there or lost, said; a Start, a Continue, a Stop. START ON: they
 * are BRICKLAYER's PLAY, on every track it is on. OFF: a Start still says where the beat is, if nothing plays yet */
static void clk_poll(void)
{
    static uint8_t ext;                          /* (GRID on: a clock guides it) */
    uint32_t l, there = clk_there(), live = there && mcfg.clock;
    clk.off = (uint8_t)((mcfg.usb_in ? 0u : CLK_USB) | (mcfg.trs_in ? 0u : CLK_TRS));
    if (gr.on != mcfg.grid) {                    /* GRID on or off: the sequencers' clock another */
        gr.on = mcfg.grid;
        ck.live = (uint8_t)!(gr.on || live);     /* (seen as a change, below) */
        ck.fa = (uint8_t)(gr.on ? gr.started : clk.started);
    }
    if (gr.on) {
        if (ext && !gr.ext && mcfg.clock) {      /* (lost: its tempo is TEMPO's now) */
            mcfg.bpm = (uint8_t)(clampi((int32_t)clk_bpm(), 40, 240) - 40);
            ck.show = 2;
        }
        if (ext != gr.ext)
            ck.told = 0;
        ext = gr.ext;
        gr_poll(live);
        return;
    }
    ext = 0;
    if (live != ck.live) {
        ck.live = (uint8_t)live;
        ck.beat = ck.use = ck.told = 0;
        ck.show = !live && mcfg.clock ? 2 : 1;
    }
    if (live && !ck.told && clk.wn >= CLK_W) {
        ck.told = 1;
        ck.show = 3;
    }
    if (!rx.on || rx.mode != RXM_ARP)
        ck.use &= 0x7Fu;
    if (mcfg.clock ? ck.started != clk.started : ck.fa != clk.fa) {
        if (live && (mcfg.start || !ck.use)) {
            ck.org = clk.org * CLK_U;
            ck.beat = 1;
        }
        if (mcfg.start)
            for (l = 0; l < NLAYER; l++)
                if (bl.on[l] && bl.n[l]) {
                    bl_set_run(l, 1);
                    if (live)
                        bl.due[l] = ck.org;
                }
    }
    if (mcfg.start && ck.went_on != clk.went_on)
        for (l = 0; l < NLAYER; l++)
            if (bl.on[l] && bl.n[l] && !bl.run[l]) {
                bl.run[l] = 1;                   /* (from where it stopped) */
                bl.ck[l] = (uint8_t)live;
                bl.due[l] = live ? clk_first(bl_step_u(l), 0) : fm1_ms;
            }
    if (mcfg.start && ck.fc != clk.fc)
        for (l = 0; l < NLAYER; l++)
            if (bl.run[l])
                bl_set_run(l, 0);
    ck.fa = clk.fa;
    ck.fc = clk.fc;
    ck.started = clk.started;
    ck.went_on = clk.went_on;
}
