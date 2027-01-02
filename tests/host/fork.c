/* SPDX-License-Identifier: GPL-3.0-only
 * dougjberman's fork: MIDI notes in the scale (SNAP, DEGREE), CC 120 / 123, the pedal, WHEEL and BEND, the macros'
 * CCs, an incoming clock (BRICKLAYER, ARPEGGIO), its settings kept. The notes are read from the events posted to the
 * audio, which does not run here. (host.c includes this; tests/run_tests.sh: build/host fork build/screens) */
#include "midi_uart.c"
static uint32_t fk_fail, fk_checks;
#define FK(c, what) do { fk_checks++; if (!(c)) { fk_fail++; printf("FAIL fork line %d: %s\n", __LINE__, what); } } while (0)
static uint8_t fk_on[NLAYER][128];               /* sounding, by the events */
static struct { uint32_t ms; uint8_t l, n; } fk_log[4096];
static uint32_t fk_n;
static void fk_drain(void)
{
    while (ev_r != ev_w) {
        ev_t e = evq[ev_r % EVQ];
        ev_r++;
        if (e.type == EV_ON) {
            fk_on[e.layer][e.note & 127u] = 1;
            if (fk_n < 4096u) {
                fk_log[fk_n].ms = fm1_ms;
                fk_log[fk_n].l = e.layer;
                fk_log[fk_n++].n = e.note;
            }
        } else if (e.type == EV_OFF)
            fk_on[e.layer][e.note & 127u] = 0;
    }
}
static uint32_t fk_sounding(uint32_t l)
{
    uint32_t n, r = 0;
    for (n = 0; n < 128u; n++)
        r += fk_on[l][n];
    return r;
}
static void fk_send(uint32_t st, uint32_t d1, uint32_t d2)     /* over the TRS jack, a byte at a time */
{
    um_byte(st);
    um_byte(d1);
    um_byte(d2);
    ui_input();
    fk_drain();
}
#define ON(n) fk_send(0x91, n, 100)
#define OFF(n) fk_send(0x81, n, 0)
#define CC(c, v) fk_send(0xB1, c, v)
static int fk_only(uint32_t n) { return fk_on[ui.sel][n] && fk_sounding(ui.sel) == 1u; }
static int fk_none(void)
{
    uint32_t l, r = 0;
    for (l = 0; l < NLAYER; l++)
        r += fk_sounding(l);
    return !r;
}
static void fk_key(uint32_t scale, uint32_t root) { ui.scale = (uint8_t)scale; ui.root = (uint8_t)root; }
static int fk_in(uint32_t n) { return (int)((scale_mask() >> (n % 12u)) & 1u); }

/* the room's clock: bpm (0: none), run ms on, the main loop every 3 ms (now and then 75, a page being sent) */
static double fk_tick, fk_bpm;
static void fk_run(uint32_t ms)
{
    uint32_t end = fm1_ms + ms, pass = 0;
    while (fm1_ms != end) {
        fm1_ms++;
        if (fk_bpm > 0)
            while (fk_tick <= fm1_ms) {
                um_byte(0xF8);
                fk_tick += 60000.0 / 24 / fk_bpm;
            }
        if (++pass % 3u == 0u) {
            if (pass % 501u < 75u)
                seq_tick();                          /* (main.c's lcd_idle: the steps go on) */
            else
                ui_input();
            fk_drain();
        }
    }
}
/* the steps heard since from: how far each is from a multiple of `step` ms after `t0`, at most (ms) */
static double fk_off_grid(uint32_t from, double t0, double step)
{
    double w = 0;
    uint32_t i;
    for (i = from; i < fk_n; i++) {
        double x = (fk_log[i].ms - t0) / step, d = fabs(x - floor(x + 0.5)) * step;
        w = d > w ? d : w;
    }
    return w;
}
static void fk_bricks(uint32_t l, uint32_t n)
{
    uint32_t i;
    bl_defaults(l);
    bl.on[l] = 1;
    for (i = 0; i < n; i++)
        bl_add(l, (int32_t)i, 0);
}
static void fk_setting(const char *part, const char *row, int32_t turns)   /* through the page, as by hand */
{
    uint32_t k;
    setup_btn();
    setup_poll();                                    /* (the main loop's pass: the page seen up) */
    press_btn(B_SAVE);                               /* MIDI */
    for (k = 0; k < 9u && strcmp(SET_PART[SET_SECTION[0].p0 + set.pc - 1u].name, part); k++) {
        host_enc[PANEL_ENC[EN_PRESET]] = 1;
        ui_input();
    }
    press_btn(B_SAVE);
    for (k = 0; k < 9u && strcmp(SET_PART[set.part].rows[set.row - 1u].name, row); k++) {
        host_enc[PANEL_ENC[EN_PRESET]] = 1;
        ui_input();
    }
    press_btn(B_SAVE);
    host_enc[PANEL_ENC[EN_PRESET]] = turns;
    ui_input();
}
static void fk_leave(const char *dir, const char *shot)
{
    char path[256];
    ui.force = 1;
    ui_draw();
    snprintf(path, sizeof path, "%s/%s", dir, shot);
    ppm(path);
    press_btn(B_SAVE);
    ui.force = 1;
    ui_draw();
    snprintf(path, sizeof path, "%s/set-%s", dir, shot);
    ppm(path);
    while (ui.set_page) {
        press_phys(KEY_SHIFT, 1);
        press_btn(B_SAVE);
        press_phys(KEY_SHIFT, 0);
    }
    setup_poll();
    fk_drain();
}

static void fk_notes(void)
{
    uint32_t n, s, r, bad;
    mcfg.scale = MSC_OFF;
    fk_key(0, 0);
    ON(61);
    FK(fk_only(61), "SCALE OFF: 61 plays 61 on the AUTO track");
    OFF(61);
    FK(fk_none(), "and stops");
    mcfg.scale = MSC_SNAP;
    ON(61);
    FK(fk_only(60), "SNAP, C MAJOR: 61 plays 60");
    OFF(61);
    FK(fk_none(), "its note-off lets 60 go");
    for (bad = 0, s = 0; s < NSCALE; s++)
        for (r = 0; r < 12u; r++)
            for (n = 0; n < 128u; n++) {
                int32_t to;
                fk_key(s, r);
                mcfg.scale = MSC_SNAP;
                to = mi_map(n);
                bad += to < 0 || to > 127 || !fk_in((uint32_t)to) || (fk_in(n) && to != (int32_t)n);
                mcfg.scale = MSC_DEGREE;
                to = mi_map(n);
                bad += to > 127 || (to >= 0 && !fk_in((uint32_t)to)) || (to < 0) != ((0x54Au >> (n % 12u)) & 1u);
            }
    FK(!bad, "every key, scale and root: SNAP and DEGREE in the scale, 0 .. 127; SNAP leaves the scale's own notes");
    mcfg.scale = MSC_DEGREE;
    fk_key(0, 2);
    ON(48);
    FK(fk_only(50), "DEGREE, D MAJOR: C3 plays D3");
    OFF(48);
    ON(50);
    FK(fk_only(52), "D3 plays E3");
    OFF(50);
    ON(52);
    FK(fk_only(54), "E3 plays F#3");
    OFF(52);
    ON(60);
    FK(fk_only(62), "C4 plays D4");
    OFF(60);
    ON(49);
    FK(fk_none(), "C#3 plays nothing");
    OFF(49);
    ui.chord_on[ui.sel] = 1;
    ON(48);
    FK(fk_only(50), "the track's chord mode on: one key, one note (DEGREE)");
    OFF(48);
    mcfg.scale = MSC_SNAP;
    fk_key(0, 0);
    ON(61);
    FK(fk_only(60), ".. (SNAP)");
    OFF(61);
    ui.chord_on[ui.sel] = 0;
    n = fk_n;
    ON(60);
    ON(61);
    FK(fk_only(60) && fk_n == n + 1u, "60 and 61 held, both 60: struck once");
    OFF(61);
    FK(fk_only(60), "61 let go: 60 sounds on");
    OFF(60);
    FK(fk_none(), "60 let go: it stops");
    ON(61);
    fk_key(0, 2);
    OFF(61);
    FK(fk_none(), "the root moved while held: what sounded is let go");
    ON(48);
    ui.sel = 1;
    OFF(48);
    ui.sel = 0;
    FK(fk_none(), "another track chosen while held: let go where it was struck");
    fk_key(0, 0);
    for (n = 0; n < 128u; n++)                       /* a run up the whole keyboard, legato */
        fk_send(0x91, n, 1u + n % 127u), OFF(n ? n - 1u : 0u);
    OFF(127);
    FK(fk_none(), "a legato chromatic run: nothing hangs");
    ON(61);
    um_byte(0x91), um_byte(61), um_byte(90), um_byte(61), um_byte(0);   /* (again, no off between; an off as velocity 0) */
    ui_input();
    fk_drain();
    FK(fk_none(), "a key struck twice, let go once: nothing hangs");
}
static void fk_pass(void)
{
    uint32_t k;
    for (k = 0; k < 4u; k++) {
        fm1_ms += 3;
        ui_input();
        fk_drain();
    }
}
static void fk_black(void)                       /* DEGREE: the black keys, the FM-1's functions */
{
    static const uint8_t MK[11] = {49, 51, 54, 56, 58, 61, 63, 66, 68, 70, 73}, PK[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
    uint32_t k, bad = 0, n = 0;
    mcfg.scale = MSC_DEGREE;
    for (k = 0; k < 11u; k++)
        bad += mi_func(MK[k]) != 1u << PK[k] || white_ix(PK[k]) >= 0;
    for (k = 0; k < 128u; k++)
        n += mi_func(k) != 0;
    FK(!bad && n == 11u, "C#3 .. C#5: the FM-1's eleven black keys in order, no others");
    mcfg.scale = MSC_SNAP;
    FK(!mi_func(49), "SNAP: a black key is a note");
    mcfg.scale = MSC_DEGREE;
    ui.path[0] = PATH_OPEN;
    um_byte(0x91), um_byte(49), um_byte(100), um_byte(49), um_byte(0);   /* (a tap within one pass) */
    ui_input();
    ui_input();
    ui_input();
    FK(ui.path[0] == PATH_AMBIENT, "C#3 tapped, however fast: AMBIENT");
    ON(49);
    fk_run(700);
    FK(ui.path[0] == PATH_EXP, "held 0.6 s: EXPERIMENTAL");
    OFF(49);
    fk_pass();
    ON(51);
    fk_pass();
    FK(pf.held, "D#3 held: PERF FX");
    OFF(51);
    fk_pass();
    FK(!pf.held, "let go: over");
    ON(51);
    fk_pass();
    CC(123, 0);
    fk_pass();
    FK(!pf.held, "CC 123: a function held is let go");
    OFF(51);
    ON(51);
    fk_send(0x80, 51, 0);
    fk_pass();
    FK(pf.held, "a note-off on channel 1: not ours");
    CC(64, 127);
    OFF(51);
    fk_pass();
    FK(!pf.held, "the pedal does not hold a function");
    CC(64, 0);
    k = ui.chord_on[0];
    ON(54);
    fk_run(700);
    OFF(54);
    fk_pass();
    FK(ui.chord_on[0] != k, "F#3 held: the track's chord mode");
    ui.chord_on[0] = 0;
    ON(70);
    OFF(70);
    fk_pass();
    FK(ui.edit, "A#4: EDIT");
    ON(70);
    OFF(70);
    fk_pass();
    FK(!ui.edit, "again: off");
    ON(73);
    ON(68);
    OFF(68);
    OFF(73);
    fk_pass();
    FK(bl.on[0], "C#5 and G#4, SHIFT + black key 9: BRICKLAYER on");
    ON(73);
    ON(68);
    OFF(68);
    OFF(73);
    fk_pass();
    FK(!bl.on[0] && !mi_fn, "again: off, and no key left down");
    ui.bl_page = 0;
    ui.path[0] = PATH_OPEN;
    n = fk_n;
    for (k = 75; k < 128u; k++)
        if ((0x54Au >> (k % 12u)) & 1u)
            ON(k), OFF(k);
    FK(fk_n == n && fk_none(), "the black keys above them: nothing");
    fk_run(100);
}
static void fk_dial(const char *dir)             /* a controller's knob: its dial on the screen */
{
    uint32_t k, bad = 0;
    char path[256];
    mcfg.mac_cc = 1;
    ui.edit = 0;
    fm1_ms += 2000;
    ui.force = 1;
    ui_draw();
    FK(ui.shown_page != 4, "no dial up");
    for (k = 0; k < 4u; k++) {
        CC(20 + k, 100);
        fm1_ms += 50;
        ui_draw();
        bad += ui.shown_page != 4 || ui.dial != DIAL_MAC + k || dial_value() != ui.mac[0][ui.engine[0]][k] || dial_value() <= 0;
        snprintf(path, sizeof path, "%s/fork-dial%u.ppm", dir, k + 1u);
        ppm(path);
    }
    FK(!bad, "CC 20 .. 23, EDIT off: each macro's dial, its value");
    CC(74, 20);
    fm1_ms += 50;
    ui_draw();
    FK(ui.shown_page == 4 && ui.dial == DIAL_FLT, "CC 74: the filter's");
    fm1_ms += 1100;
    ui_draw();
    FK(ui.shown_page != 4, "gone a second after the last turn");
    mcfg.in_ch[3] = 5;
    fk_send(0xB4, 20, 90);
    ui_draw();
    FK(ui.shown_page != 4 && ui.mac[3][ui.engine[3]][0] > 0, "a track not chosen: moved, not shown");
    mcfg.in_ch[3] = 0;
    for (k = 0; k < 4u; k++)
        CC(20 + k, 64);
    CC(74, 64);
    FK(!ui.mac[0][ui.engine[0]][0], "the middle: the sound as it was drawn");
    mcfg.mac_cc = 0;
    fm1_ms += 2000;
}
static void fk_live(void)
{
    uint32_t k;
    int8_t was;
    mcfg.scale = MSC_SNAP;
    fk_key(0, 0);
    press_key(4, 1);                                 /* (the FM-1's own key: C4) */
    fk_drain();
    ON(64);
    ON(68);
    FK(fk_sounding(ui.sel) == 3u, "a key of the FM-1's and two of MIDI's");
    CC(123, 0);
    FK(fk_sounding(ui.sel) == 1u, "CC 123: MIDI's stop, the FM-1's goes on");
    OFF(64);
    OFF(68);
    press_key(4, 0);
    fk_drain();
    FK(fk_none(), "and it stops when let go");
    ON(61);
    FK(fk_only(60), "after CC 123 a note plays ..");
    OFF(61);
    FK(fk_none(), ".. and stops");
    mcfg.rcv_cc = 0;
    ON(60);
    CC(120, 0);
    FK(fk_none(), "CC 120, RECEIVE > CC OFF: still heard");
    OFF(60);
    mcfg.rcv_cc = 1;
    CC(64, 127);
    ON(60);
    OFF(60);
    FK(fk_only(60), "the pedal down: a note let go sounds on");
    k = fk_n;
    ON(61);
    FK(fk_only(60) && fk_n == k + 1u, "struck again under the pedal (by a key that snaps to it): heard again");
    CC(64, 0);
    FK(fk_only(60), "the pedal up: a key still down sounds on");
    OFF(61);
    FK(fk_none(), "and stops");
    CC(64, 100);
    ON(67);
    OFF(67);
    ui.sel = 1;
    CC(64, 20);
    ui.sel = 0;
    FK(fk_none(), "the pedal up with another track chosen: nothing hangs");
    CC(64, 127);
    ON(67);
    OFF(67);
    CC(123, 0);
    FK(fk_none(), "CC 123 under the pedal: silence");
    ON(67);
    OFF(67);
    FK(fk_none(), "and the pedal is up");
    /* channel 1: nothing of it (AUTO 2, the tracks' own channels off) */
    was = ui.level[0];
    k = fk_n;
    ON(60);
    fk_send(0x90, 60, 100);
    fk_send(0x80, 60, 0);
    fk_send(0xB0, 55, 9);
    fk_send(0xB0, 66, 9);
    fk_send(0xB0, 77, 9);
    fk_send(0xB0, 88, 9);
    fk_send(0xB0, 7, 9);
    fk_send(0xB0, 123, 0);
    FK(fk_only(60) && fk_n == k + 1u && ui.level[0] == was, "channel 1's notes and CCs: nothing (nor its note-off for ours)");
    OFF(60);
    FK(fk_none(), "ours stops with its own");
    /* the macros' CCs, the wheel, the bend */
    CC(16, 127);
    FK(ui.mac[0][ui.engine[0]][0] == MAC_MAX, "MACROS 16-19: CC 16 the first macro");
    mcfg.mac_cc = 1;
    CC(20, 0);
    CC(16, 127);
    FK(ui.mac[0][ui.engine[0]][0] == -MAC_MAX, "MACROS 20-23: CC 20, and CC 16 no longer");
    CC(23, 127);
    FK(ui.mac[0][ui.engine[0]][3] == MAC_MAX, "CC 23 the fourth");
    mcfg.mac_cc = 0;
    memset(&lay_mod[0], 0, sizeof lay_mod[0]);
    lay_mod[0].s[0].src = MSRC_WHEEL;
    lay_mod[0].s[0].dst = MD_FLT;
    lay_mod[0].s[0].amt = 100;
    CC(1, 0);
    mod_block(0);
    FK(!mst[0].off[MD_FLT], "WHEEL at rest: nothing moved");
    CC(1, 127);
    mod_block(0);
    FK(mst[0].off[MD_FLT] >= FLT_MAX - 1, "WHEEL up: the filter its whole swing");
    lay_mod[0].s[0].src = MSRC_BEND;
    fk_send(0xE1, 0, 64);
    mod_block(0);
    FK(!mst[0].off[MD_FLT], "BEND at rest: nothing");
    fk_send(0xE1, 0, 0);
    mod_block(0);
    FK(mst[0].off[MD_FLT] <= -FLT_MAX + 1, "BEND down: the whole swing down");
    fk_send(0xE1, 0, 64);
    memset(&lay_mod[0], 0, sizeof lay_mod[0]);
}
static void fk_clock(const char *dir)
{
    uint32_t n0, k, bad;
    double t0;
    char path[256];
    mcfg.clock = 1;
    mcfg.start = 0;
    fk_bricks(0, 4);
    bl.len[0] = 4;                                   /* (a note a step) */
    fk_bpm = 120;
    fk_tick = fm1_ms + 5.3;
    fk_run(1700);
    FK(ck.live && clk_bpm() >= 119u && clk_bpm() <= 121u, "120 BPM read");
    n0 = fk_n;
    bl_set_run(0, 1);
    fk_run(8000);
    k = fk_n - n0;
    FK(k >= 63u && k <= 66u, "1/16 at 120 BPM: 8 steps a second");
    t0 = fk_log[n0 + 1u].ms;
    FK(fk_off_grid(n0 + 1u, t0, 125.0) <= 7.0, "every step on its tick");
    FK(fk_off_grid(fk_n - 8u, t0, 125.0) <= 7.0, "and no drift after 8 s");
    /* a second track started off the beat: on the first's grid */
    fk_bricks(1, 3);
    fk_run(61);
    n0 = fk_n;
    bl_set_run(1, 1);
    fk_run(2000);
    for (k = n0, bad = 0; k < fk_n; k++)
        if (fk_log[k].l == 1u) {
            double x = (fk_log[k].ms - t0) / 125.0;
            bad += fabs(x - floor(x + 0.5)) * 125.0 > 7.0;
        }
    FK(!bad, "a track started off the beat falls in with the one playing");
    bl_set_run(1, 0);
    /* the RATE by the knob: divisions; its page */
    ui.bl_page = 1;
    bl_knob(0, 1, 1);
    FK(!strcmp(CLK_DNAME[clk_div_ix(bl.rate[0])], "1/16T"), "RATE: a click, a division");
    ui.force = 1;
    ui.msg_until = 0;
    ui_draw();
    snprintf(path, sizeof path, "%s/fork-bricks-rate.ppm", dir);
    ppm(path);
    bl_knob(0, 1, -1);
    ui.bl_page = 0;
    /* a new tempo: followed within a beat */
    fk_bpm = 90;
    fk_run(700);
    n0 = fk_n;
    fk_run(8000);
    k = fk_n - n0;
    FK(k >= 47u && k <= 49u && clk_bpm() >= 89u && clk_bpm() <= 91u, "90 BPM followed: 6 steps a second");
    /* HALF and DOUBLE SPEED, on the grid */
    bl.spd[0] = LS_DOUBLE;
    n0 = fk_n;
    fk_run(4000);
    FK(fk_n - n0 >= 46u && fk_n - n0 <= 50u, "DOUBLE SPEED: 12 a second");
    bl.spd[0] = LS_NORMAL;
    /* VARIATION: the notes vary, the grid holds */
    bl.unst[0] = 60;
    t0 = 0;
    fk_run(3000);
    FK(bl.pace[0] == Q16 && (bl.due[0] - ck.org) % clk_div(bl.rate[0]) == 0u, "VARIATION does not take it off the clock");
    bl.unst[0] = 0;
    /* the clock gone: on at the free rate; back: on it again */
    fk_bpm = 0;
    fk_run(700);
    FK(!ck.live && bl.run[0], "no ticks for half a second: the clock is lost, the sequence plays on");
    bl_release(0);
    n0 = fk_n;
    fk_run(8000);
    k = fk_n - n0;
    FK(k >= 21u && k <= 24u, "at its free rate (50: 2.8 a second)");
    fk_bpm = 120;
    fk_tick = fm1_ms + 9.7;
    fk_run(1000);
    n0 = fk_n;
    fk_run(4000);
    FK(ck.live && fk_n - n0 >= 31u && fk_n - n0 <= 33u, "the clock back: followed again");
    bl_set_run(0, 0);
    /* Start and Stop */
    um_byte(0xFC);
    fk_run(50);
    n0 = fk_n;
    um_byte(0xFA);
    fk_run(500);
    FK(fk_n == n0, "START OFF: a Start does not play");
    bl_set_run(0, 1);
    FK(ck.beat, "but says where the beat is");
    bl_set_run(0, 0);
    mcfg.start = 1;
    n0 = fk_n;
    um_byte(0xFA);
    t0 = fk_tick;                                    /* (the next tick: beat one) */
    fk_run(3000);
    FK(fk_n > n0 && fk_log[n0].ms - t0 <= 7.0, "START ON: a Start plays, on the tick after it");
    FK(fk_log[n0].n == scale_note(0, 0), "from the first step");
    FK(fk_off_grid(n0, t0, 125.0) <= 7.0, "on the beat");
    um_byte(0xFC);
    fk_run(200);
    n0 = fk_n;
    fk_run(1000);
    FK(!bl.run[0] && fk_n == n0, "a Stop stops");
    k = bl.pos[0];
    um_byte(0xFB);
    fk_run(40);
    FK(bl.run[0], "a Continue goes on");
    um_byte(0xFC);
    fk_run(100);
    (void)k;
    /* running status across a tick; TRS IN off: no clock */
    um_byte(0x91), um_byte(72), um_byte(0xF8), um_byte(80), um_byte(0xF8), um_byte(76), um_byte(80);
    ui_input();
    fk_drain();
    FK(fk_on[0][72] && fk_on[0][76], "a tick inside a message, and running status after it");
    um_byte(72), um_byte(0), um_byte(76), um_byte(0);
    ui_input();
    fk_drain();
    FK(fk_none(), "both let go");
    fk_run(100);
    mcfg.trs_in = 0;
    fk_run(1000);
    FK(!ck.live, "TRS IN OFF: its clock is not followed");
    mcfg.trs_in = 1;
    mcfg.start = 0;
    fk_run(1000);
    FK(ck.live, "ON: again");
    /* two clocks: the first is kept */
    for (k = 0; k < 30u; k++) {
        clk_rt(0xF8, CLK_USB);
        fk_run(20);
    }
    FK(clk_bpm() >= 119u && clk_bpm() <= 121u, "a second clock, on USB: not mixed in");
}
static void fk_arp(const char *dir)
{
    uint32_t n0, i, bad = 0, steps = 0;
    double t0, w = 0;
    char path[256];
    bl.on[0] = 0;
    mcfg.scale = MSC_SNAP;
    fk_key(1, 9);                                    /* A MINOR */
    rx_defaults();
    rx.mask = 1u << 2 | 1u << 4;
    rx_mode_set(RXM_ARP);
    rx.ak[1] = rx.ak[3] = rx.ak[5] = 0;              /* (RELATION, MUTATE, CHANCE 0: the plain pulse) */
    rx_set(1);
    ar_form();
    for (i = 0; i < NLAYER; i++)
        rx.a[i].chr = RC_PLUCK;                      /* (no texture: those step four times slower) */
    fk_run(200);
    n0 = fk_n;
    t0 = fm1_ms;
    ON(61);
    ON(66);
    ON(70);
    fk_run(6000);
    for (i = n0; i < fk_n; i++) {
        bad += !fk_in(fk_log[i].n);
        steps += fk_log[i].l == 2u;
    }
    FK(!bad && steps > 40u, "ARPEGGIO over chromatic keys, SNAP: every note in the scale");
    FK(steps >= 47u && steps <= 49u, "and at 1/16 of 120 BPM");
    for (i = n0 + 6u; i < fk_n; i++) {               /* (the first a moment late: the chord gathered) */
        double x = (fk_log[i].ms - t0) / 125.0, d = fabs(x - floor(x + 0.5)) * 125.0;
        w = d > w ? d : w;
    }
    FK(w <= 20.0, "its beat where the chord was struck");
    rx.ak[1] = 100;                                  /* RELATION: the tracks at their own ratios, one grid */
    ar_form();
    fk_run(3000);
    for (i = 0; i < NLAYER; i++)
        if (rx_in_ens(i))
            bad += (rx.av[i].next_at - ck.org) % ar_step_u(i) != 0u;
    FK(!bad, "RELATION: each track's steps still on the grid");
    ui.rx_page = 1;
    rx_focus = 0;
    ui.msg_until = 0;
    ui.force = 1;
    ui_draw();
    snprintf(path, sizeof path, "%s/fork-arp-rate.ppm", dir);
    ppm(path);
    ui.rx_page = 0;
    OFF(61);
    OFF(66);
    OFF(70);
    rx_set(0);
    fk_run(300);
    FK(!(ck.use & 0x80u), "off: the grid is free again");
}
static void fk_settings(const char *dir)
{
    midi_cfg_t c;
    ON(60);
    fk_setting("RECEIVE", "SCALE", 2);
    fk_leave(dir, "fork-scale.ppm");
    FK(mcfg.scale == MSC_DEGREE, "SCALE set to DEGREE from its page");
    FK(fk_none(), "a note held as a setting changes: let go");
    OFF(60);
    fk_setting("RECEIVE", "MACROS", 1);
    fk_leave(dir, "fork-macros.ppm");
    fk_setting("CLOCK", "FOLLOW", 1);
    fk_leave(dir, "fork-clock.ppm");
    FK(mcfg.mac_cc == 1u && mcfg.clock == 1u, "MACROS and FOLLOW set");
    memset(&mcfg, 0, sizeof mcfg);
    ses_scan(1);
    setup_load();
    FK(mcfg.scale == MSC_DEGREE && mcfg.mac_cc == 1u && mcfg.clock == 1u && !mcfg.start && mcfg.auto_ch == 2u, "kept across a restart");
    c = mcfg;
    c.lights = 2;
    lights_record(&c, MIDI_CFG_LIT);                 /* official build 76's record */
    FK(!mcfg.scale && !mcfg.mac_cc && !mcfg.clock && !mcfg.start && mcfg.lights == 2u && mcfg.auto_ch == 2u,
       "official build 76's settings load, the fork's OFF");
    c.scale = 9;
    c.clock = 7;
    lights_record(&c, sizeof c);
    FK(!mcfg.scale && !mcfg.clock && mcfg.auto_ch == 2u, "a value out of range: OFF");
}
static const void *fk_snd(uint32_t l, uint32_t *n)   /* the sound a track plays, as the audio reads it */
{
    switch (ui.engine[l]) {
    case ENG_FM: return *n = sizeof(fm_patch_t), &fm_buf[l][fm_pub[l]];
    case ENG_ANIMA: return *n = sizeof(an_design_t), &an_buf[l][an_pub[l]];
    case ENG_CAL: return *n = sizeof(cal_design_t), &cal_buf[l][cal_pub[l]];
    case ENG_RUS: return *n = sizeof(rus_design_t), &rus_buf[l][rus_pub[l]];
    case ENG_DRUID: return *n = sizeof(dr_design_t), &dr_buf[l][dr_pub[l]];
    case ENG_BAY: return *n = sizeof(ba_design_t), &ba_buf[l][ba_pub[l]];
    case ENG_OB: return *n = sizeof(ob_design_t), &ob_buf[l][ob_pub[l]];
    default: return *n = sizeof(hv_design_t), &hv_buf[l][hv_pub[l]];
    }
}
static void fk_wait(uint32_t ms)
{
    for (; ms >= 10u; ms -= 10u) {
        fm1_ms += 10;
        ui_input();
    }
}
static void fk_home2(void) { press_btn(B_HOME); fk_wait(120); press_btn(B_HOME); fk_wait(400); }
static void fk_back(void)
{
    static uint8_t was[8][4096];
    uint32_t e, k, n, bad = 0, deep = 0;
    mod_t m;
    host_home_wait = 300;
    ui.sel = 0;
    ui.edit = 0;
    fk_wait(500);
    for (e = 0; e < NENG; e++) {
        snd_ready(0, e);
        ui.engine[0] = (uint8_t)e;
        mac_apply(0);
        for (k = 0; k < 7u; k++) {                   /* seven new sounds, each remembered */
            const void *p = fk_snd(0, &n);
            memcpy(was[k], p, n);
            press_btn(B_HOME);
            fk_wait(400);
            bad += !memcmp(was[k], fk_snd(0, &n), n);
        }
        for (k = 7; k-- > 1u;) {                     /* six back */
            fk_home2();
            deep += !memcmp(was[k], fk_snd(0, &n), n);
        }
        memcpy(was[7], fk_snd(0, &n), n);
        fk_home2();
        bad += memcmp(was[7], fk_snd(0, &n), n) != 0 || strcmp(ui.msg, "NO EARLIER");
    }
    FK(!bad, "each engine: HOME a new sound each time; no seventh step back");
    FK(deep == 6u * NENG, "HOME twice, six times: each sound before, byte for byte");
    snd_ready(0, ENG_FM);
    ui.engine[0] = ENG_FM;
    n = fm_buf[0][fm_pub[0]].seed;
    press_btn(B_HOME);
    fk_wait(250);
    FK(fm_buf[0][fm_pub[0]].seed == n, "one press: 0.25 s later still the old sound");
    fk_wait(100);
    FK(fm_buf[0][fm_pub[0]].seed != n, "then the new one");
    /* what was made of a sound comes back with it */
    ui.mac[0][ENG_FM][2] = -33;
    ui.env_on[0][ENG_FM] = 1;
    ui.env[0][ENG_FM][1] = 44;
    lay_mod[0].s[3].src = MSRC_WHEEL;
    lay_mod[0].s[3].dst = MD_PAN;
    lay_mod[0].s[3].amt = 21;
    m = lay_mod[0];
    n = fm_buf[0][fm_pub[0]].seed;
    press_btn(B_HOME);
    fk_wait(400);
    FK(!ui.mac[0][ENG_FM][2] && !ui.env_on[0][ENG_FM], "the new one as drawn");
    fk_home2();
    FK(fm_buf[0][fm_pub[0]].seed == n && ui.mac[0][ENG_FM][2] == -33 && lay_mac[0][2] == -33 && ui.env_on[0][ENG_FM] &&
       ui.env[0][ENG_FM][1] == 44 && !memcmp(&m, &lay_mod[0], sizeof m), "back: its macros, envelope and modulation too");
    /* the track chosen while HOME waits: the new sound is the first track's */
    n = fm_buf[0][fm_pub[0]].seed;
    k = cur_seed(1);
    press_btn(B_HOME);
    press_btn(LAYER_BTN[1]);
    fk_wait(500);
    FK(fm_buf[0][fm_pub[0]].seed != n && cur_seed(1) == k && ui.sel == 1u, "HOME, then at once another track: the first's");
    fk_home2();
    FK(cur_seed(1) == k && !strcmp(ui.msg, "NO EARLIER"), "a track's history is its own");
    ui.sel = 0;
    fk_home2();
    FK(fm_buf[0][fm_pub[0]].seed == n, "and the first track's still there");
    /* a preset loaded */
    n = fm_buf[0][fm_pub[0]].seed;
    ses_scan(1);
    FK(pre_save(0, ENG_FM, 1) == SES_OK, "(a preset)");
    press_btn(B_HOME);
    fk_wait(400);
    k = fm_buf[0][fm_pub[0]].seed;
    FK(pre_load(0, ENG_FM, 1) == SES_OK && fm_buf[0][fm_pub[0]].seed == n, "(loaded)");
    fk_home2();
    FK(fm_buf[0][fm_pub[0]].seed == k, "back from a preset to the sound it replaced");
    host_home_wait = 0;
}
/* stuck notes: the audio's own half run too (events, voices, loops). What holds a note when no key is down */
static uint32_t fk_rng = 1;
static uint32_t fk_rnd(uint32_t n) { fk_rng = fk_rng * 1664525u + 1013904223u; return (fk_rng >> 9) % n; }
static void fk_play(uint32_t blocks)                 /* the audio, the main loop every 4 blocks (3 ms) */
{
    static int32_t out[CTL * 2u];
    uint32_t i;
    for (i = 0; i < blocks; i++) {
        mix_block(out);
        if (i % 4u == 3u) {
            fm1_ms += 3;
            ui_input();
        }
    }
}
static void fk_turn(int32_t d) { host_enc[PANEL_ENC[EN_PRESET]] = d; ui_input(); }
static uint32_t fk_stuck_n(uint32_t src)             /* notes held: 1 by keys, 2 by loops, 3 by either */
{
    uint32_t k, l, j, n = 0;
    for (k = 0; k < NVOICE; k++)
        n += vox[k].gate && (src & (vox[k].src == SRC_LOOP ? 2u : 1u));
    for (l = 0; l < NLAYER; l++) {
        for (j = 0; j < cal_rt[l].nheld; j++)
            n += (cal_rt[l].nsrc[j] & src) != 0u;
        for (j = 0; j < rus_rt[l].nheld; j++)
            n += src == 3u || (src & (rus_rt[l].note[j] & 0x80u ? 2u : 1u));
    }
    return n;
}
static void fk_send1(uint32_t st, uint32_t d1, uint32_t d2) { um_byte(st); um_byte(d1); um_byte(d2); }
static void fk_fresh(void)
{
    uint32_t l;
    memset(loop, 0, sizeof loop);
    layers_init();
    ui_init();
    sounds_init();
    for (l = 0; l < NLAYER; l++)
        mcfg.in_ch[l] = 0;
    mcfg.auto_ch = 2;
    mcfg.scale = MSC_OFF;
    host_home_wait = 0;
    ui.sel = 0;
}
static void fk_stuck(void)
{
    uint32_t e, d, t, bad = 0, r, i, k, held[4], nh;
    /* a loop's note sounding while PRESETS goes through the engines, then the loop stopped */
    for (e = 0; e + 1u < NENG; e++)
        for (d = 0; d < 2u; d++) {
            fk_fresh();
            ui.engine[0] = (uint8_t)(d ? NENG - 1u : 0u);
            ev_post(EV_ENGINE, 0, 0, ui.engine[0]);
            fk_play(40);
            press_btn(B_REC);
            fk_send1(0x91, 60, 100);
            fk_play(400);
            press_btn(B_REC);                        /* (a drone: tied over its end) */
            fk_send1(0x81, 60, 0);
            fk_play(40);
            for (i = 0; i <= e; i++) {
                fk_turn(d ? -1 : 1);
                fk_play(60);
            }
            press_btn(B_PLAY);
            fk_play(400);
            bad += loop[0].play || fk_stuck_n(3) != 0u;
        }
    FK(!bad, "a loop's note, the instrument changed, the loop stopped: nothing left sounding");
    /* a key let go at any moment of the change, with and without the track's own envelope */
    for (bad = 0, e = 0; e < NENG; e++)
        for (d = 0; d < 2u; d++)
            for (t = 0; t < 32u; t++) {
                fk_fresh();
                ui.engine[0] = (uint8_t)e;
                ev_post(EV_ENGINE, 0, 0, e);
                fk_play(20);
                if (t & 1u) {
                    ui.env_on[0][0] = 1;
                    for (i = 0; i < NENG; i++)
                        ui.env_on[0][i] = 1;
                    mac_apply(0);
                }
                fk_send1(0x91, 60, 100);
                fk_play(60);
                if (t & 2u) {                        /* (let go just before, or just after) */
                    fk_send1(0x81, 60, 0);
                    ui_input();
                    fk_play(1u + t / 4u * 3u);
                    fk_turn(d ? -1 : 1);
                } else {
                    fk_turn(d ? -1 : 1);
                    fk_play(1u + t / 4u * 3u);
                    fk_send1(0x81, 60, 0);
                    ui_input();
                }
                fk_play(200);
                bad += fk_stuck_n(3) != 0u;
            }
    FK(!bad, "a key let go around a change of instrument: nothing left sounding");
    if (bad)
        printf("  (%u of %u)\n", bad, NENG * 64u);
    /* all of it at random: notes, tracks, instruments, HOME, loops */
    for (bad = 0, r = 0; r < 60u; r++) {
        fk_fresh();
        fk_rng = r * 7919u + 5u;
        nh = 0;
        for (i = 0; i < 120u; i++) {
            k = fk_rnd(12);
            if (k < 4u && nh < 4u) {
                held[nh] = 48u + fk_rnd(24);
                for (t = 0; t < nh && held[t] != held[nh]; t++)
                    ;
                if (t == nh)
                    fk_send1(0x91, held[nh++], 100);
            } else if (k < 7u && nh) {
                t = fk_rnd(nh);
                fk_send1(0x81, held[t], 0);
                held[t] = held[--nh];
            } else if (k == 7u)
                press_btn(LAYER_BTN[fk_rnd(NLAYER)]);
            else if (k == 8u || k == 9u)
                fk_turn(fk_rnd(2) ? 1 : -1);
            else if (k == 10u)
                press_btn(fk_rnd(2) ? B_HOME : B_REC);
            else if (fk_rnd(2))
                press_btn(B_PLAY);
            else {
                ui.env_on[ui.sel][ui.engine[ui.sel]] ^= 1u;
                mac_apply(ui.sel);
            }
            fk_play(fk_rnd(40));
        }
        while (nh)
            fk_send1(0x81, held[--nh], 0);
        fk_play(300);
        k = fk_stuck_n(1) != 0u;
        ev_post(EV_LOOPS, 0, 0, 0);
        fk_play(300);
        bad += k || fk_stuck_n(3) != 0u;
    }
    FK(!bad, "sixty rounds of playing at random: every key up, every loop stopped, silence");
    if (bad)
        printf("  (%u of 60)\n", bad);
}
/* more keys than the chip has time for (a cost model: a block's time 1000, a HIVE voice 210): the audio never late */
static uint32_t fk_load(uint32_t keys, uint32_t gap, uint32_t cost, uint32_t *left)
{
    static int32_t out[CTL * 2u];
    uint32_t b, j, k, late = 0;
    fk_fresh();
    for (k = 0; k < 8u; k++)
        host_cost_model[k] = cost;
    ui.engine[0] = ENG_HIVE;
    ev_post(EV_ENGINE, 0, 0, ENG_HIVE);
    for (b = 0, k = 0; b < 300u; b++) {
        uint32_t all = 0;
        if (b >= 5u)
            for (; k < keys && (b - 5u) >= k * gap; k++)
                note_press(0, 48u + k * 3u);
        for (j = 0; j < 8u; j++) {
            mix_block(out);
            all += blk_last;
        }
        late += all > 8u * BLK_TICKS;
    }
    for (*left = 0, k = 0; k < NVOICE; k++)
        *left += vox[k].sounding && vox[k].gate && !vox[k].fade;
    memset(host_cost_model, 0, sizeof host_cost_model);
    return late;
}
static void fk_many(void)
{
    uint32_t left, late;
    late = fk_load(4, 10, 210, &left);
    FK(!late && left == 4u, "four heavy notes: all kept");
    late = fk_load(8, 10, 210, &left);
    FK(!late && left == 4u, "eight, one after the other: never late, the newest four held");
    if (late || left != 4u) printf("  late %u left %u\n", late, left);
    late = fk_load(10, 0, 210, &left);
    FK(late <= 1u && left == 4u, "ten at once, their cost not known yet: late once at most, four kept");
    if (late > 1u || left != 4u) printf("  late %u left %u\n", late, left);
    late = fk_load(12, 3, 70, &left);
    FK(!late && left == 12u, "twelve light ones: all kept");
    if (late || left != 12u) printf("  late %u left %u\n", late, left);
}
/* GRID: the whole machine as it runs -- a half buffer every 5.8 ms, its eight blocks at once; a clock's ticks as they
 * come -- and when each loop's notes are struck */
static double fg_ms, fg_tick, fg_bpm;                /* now; the next tick; the clock's tempo, 0 none */
static uint32_t fg_n, fg_start;                      /* blocks gone; (a Start before the next tick) */
static double fg_beat1;                              /* when that Start's first tick came */
static struct { uint32_t b; uint8_t l, n; } fg_log[8192];
static uint32_t fg_ln, fg_prev[NLAYER][LOOP_TRK][4];
static int32_t fg_peak;
static void fg_half(void)
{
    static int32_t out[CTL * 2u];
    uint32_t i, l, k, w, j;
    double to = (fg_n + 8u) * 32000.0 / 44100.0;
    for (; fm1_ms < (uint32_t)to; ) {
        fm1_ms++;
        while (fg_bpm > 0 && fg_tick <= fm1_ms) {
            if (fg_start) {
                um_byte(0xFA);
                fg_beat1 = fg_tick;
                fg_start = 0;
            }
            um_byte(0xF8);
            fg_tick += 60000.0 / 24 / fg_bpm;
        }
        if (fm1_ms % 3u == 0u)
            ui_input();
    }
    fg_ms = to;
    for (i = 0; i < 8u; i++, fg_n++) {
        mix_block(out);
        for (j = 0; j < CTL * 2u; j++)
            fg_peak = maxi(fg_peak, absi(out[j]));
        for (l = 0; l < NLAYER; l++)
            for (k = 0; k < LOOP_TRK; k++)
                for (w = 0; w < 4u; w++) {
                    uint32_t up = loop[l].trk[k].snd[w] & ~fg_prev[l][k][w];
                    fg_prev[l][k][w] = loop[l].trk[k].snd[w];
                    for (j = 0; j < 32u; j++)
                        if ((up >> j & 1u) && fg_ln < 8192u) {
                            fg_log[fg_ln].b = fg_n;
                            fg_log[fg_ln].l = (uint8_t)l;
                            fg_log[fg_ln++].n = (uint8_t)(w * 32u + j);
                        }
                }
    }
}
static void fg_to(double ms) { while (fg_ms < ms) fg_half(); }
static void fg_run(double ms) { fg_to(fg_ms + ms); }
static void fg_new(uint32_t bpm, uint32_t snap, uint32_t click)
{
    fk_fresh();
    fm1_ms = (uint32_t)(fg_n * 32000.0 / 44100.0);
    fg_ms = fg_n * 32000.0 / 44100.0;
    memset(fg_prev, 0, sizeof fg_prev);
    memset(&bl, 0, sizeof bl);
    blk_clock = 0;
    fg_ln = 0;
    fg_bpm = 0;
    mcfg.grid = 1;
    mcfg.bpm = (uint8_t)(bpm - 40u);
    mcfg.bar = 2;
    mcfg.snap = (uint8_t)snap;
    mcfg.click = (uint8_t)click;
    mcfg.clock = mcfg.start = 0;
    clk.port = 0;
    clk.ms = fm1_ms - 9999u;
    clk.wn = 0;
    gr.ext = gr.beat = 0;
    ck.use = 0;
    gr.cl = 0;
    fg_run(700);
}
static void fg_note(uint32_t n, double at, double len)
{
    fg_to(at);
    fk_send1(0x91, n, 100);
    fg_to(at + len);
    fk_send1(0x81, n, 0);
}
/* how far the strikes of note n on track l, from the log's entry `from`, are from a grid of `step` blocks: at most, in ms,
 * their own mean taken away; how many */
static double fg_even(uint32_t l, uint32_t n, uint32_t from, double step, uint32_t *cnt)
{
    uint32_t i, c = 0;
    double f = -1, m = 0, w = 0;
    for (i = from; i < fg_ln; i++)
        if (fg_log[i].l == l && fg_log[i].n == n) {
            f = f < 0 ? fg_log[i].b : f;
            m += remainder(fg_log[i].b - f, step);
            c++;
        }
    m /= c ? c : 1;
    for (i = from; i < fg_ln; i++)
        if (fg_log[i].l == l && fg_log[i].n == n)
            w = fmax(w, fabs(remainder(fg_log[i].b - f, step) - m));
    *cnt = c;
    return w * 32000.0 / 44100.0;
}
static uint32_t fg_last(uint32_t l, uint32_t n)
{
    uint32_t i;
    for (i = fg_ln; i--;)
        if (fg_log[i].l == l && fg_log[i].n == n)
            return fg_log[i].b;
    return 0;
}
static void fk_grid(const char *dir)
{
    double t, w, beat = 689.0625;                    /* (120 BPM, in blocks) */
    uint32_t c, i, k, mark;
    looper_t *p = &loop[0];
    /* to the click, four notes a bar, a little off; REC a little late */
    fg_new(120, 3, 1);
    fg_peak = 0;
    press_btn(B_REC);
    t = fg_ms;
    fg_run(30);
    FK(gr_clicks() && fg_peak > Q15 / 20, "armed: the click, from now");
    for (i = 0; i < 8u; i++)
        fg_note(60u + i % 4u, t + 2000 + 500.0 * i + (i % 3u) * 14.0 - 10.0, 120);
    fg_to(t + 6060);
    press_btn(B_REC);
    fg_run(40);
    FK(p->ntrk == 1u && p->grid && p->trk[0].len == 8u * GR_Q && p->trk[0].n == 16u, "two bars, eight notes");
    if (p->trk[0].len != 8u * GR_Q || p->trk[0].n != 16u) printf("  len %u n %u\n", p->trk[0].len, p->trk[0].n);
    for (k = c = 0; k < p->trk[0].n; k++)
        c += LE_ON(p->ev[k]) && LE_T(p->ev[k]) % GR_Q;
    FK(!c, "SNAP: each on its beat");
    FK(!gr_clicks(), "recorded: no click");
    /* another track over it, syncopated, its REC early; then a minute */
    press_btn(LAYER_BTN[1]);
    press_btn(B_REC);
    t += 10000;
    fg_note(72, t + 250, 100);
    fg_note(74, t + 1250, 100);
    fg_to(t + 1800);
    press_btn(B_REC);
    fg_run(3000);
    FK(loop[1].trk[0].len == 4u * GR_Q, "a bar on track 2, REC early");
    mark = fg_ln;
    fg_run(60000);
    w = fg_even(0, 60, mark, 4.0 * beat, &c);
    FK(w < 1.6 && c >= 29u && c <= 31u, "a minute: track 1 even");
    w = fabs(remainder((double)fg_last(1, 72) - fg_last(0, 60) - beat / 2, beat)) * 0.7256;
    FK(w < 1.6, "and track 2 with it, its off-beat half a beat on");
    if (w >= 1.6) printf("  %f ms\n", w);
    /* the tempo turned while they play */
    mcfg.bpm = 90 - 40;
    fg_run(3000);
    mark = fg_ln;
    fg_run(30000);
    w = fg_even(0, 60, mark, 4.0 * beat * 120 / 90, &c);
    FK(w < 1.6 && c >= 10u && c <= 12u, "90 BPM: slower, as even");
    w = fabs(remainder((double)fg_last(1, 72) - fg_last(0, 60) - beat * 2 / 3, beat * 4 / 3)) * 0.7256;
    FK(w < 1.6, "and still together");
    /* half, double, a loop out and in, PLAY off and on: on the beat all the same */
    ev_post(EV_LOOP_MODE, 0, 1, LS_DOUBLE);
    fg_run(4321);
    ev_post(EV_LOOP_MODE, 0, 1, LS_HALF);
    fg_run(4321);
    ev_post(EV_LOOP_MODE, 0, 1, LS_NORMAL);
    ev_post(EV_LOOP_TRK, 1, 0, 0);
    fg_run(777);
    ev_post(EV_LOOP_TRK, 1, 0, 1);
    press_btn(LAYER_BTN[0]);
    press_btn(B_PLAY);
    fg_run(1234);
    FK(!p->play && loop[1].play, "track 1 stopped, 2 not");
    press_btn(B_PLAY);
    fg_run(9000);
    w = fabs(remainder((double)fg_last(1, 72) - fg_last(0, 60) - beat * 2 / 3, beat * 4 / 3)) * 0.7256;
    FK(w < 1.6, "speeds, a loop out and in, PLAY off and on: still together");
    /* all stopped and started: from the top, at once */
    ev_post(EV_LOOPS, 0, 0, 0);
    fg_run(1111);
    mark = fg_ln;
    k = fg_n;
    ev_post(EV_LOOPS, 0, 0, 1);
    fg_run(50);
    FK(fg_ln > mark && fg_log[mark].n == 60u && fg_log[mark].b - k < 10u, "all started: beat one at once");
    /* a session: kept with its tempo */
    FK(ses_save(3) == SES_OK, "(saved)");
    ev_post(EV_LOOPS, 0, 0, 0);
    fg_run(50);
    mcfg.bpm = 7;
    FK(ses_load((uint32_t)ses_find(3)) == SES_OK && mcfg.bpm == 50u && loop[0].grid && loop[1].grid && !loop[2].grid, "a session: its loops on the grid, its tempo");
    fg_run(4000);
    mark = fg_ln;
    fg_run(20000);
    w = fabs(remainder((double)fg_last(1, 72) - fg_last(0, 60) - beat * 2 / 3, beat * 4 / 3)) * 0.7256;
    FK(w < 1.6 && fg_ln > mark, "and together");
    /* nothing to play to: the first note is beat one; a last note just before the end is the first beat's */
    fg_new(100, 3, 0);
    press_btn(B_REC);
    fg_run(1717);
    t = fg_ms;
    fg_note(60, t, 200);
    fg_note(62, t + 600, 200);
    fg_note(64, t + 2390, 300);
    fg_to(t + 2720);
    press_btn(B_REC);
    fg_run(20);
    FK(p->trk[0].off == 0u && p->trk[0].len == 4u * GR_Q && LE_T(p->ev[0]) == 0u && LE_T(p->ev[1]) == 0u && p->trk[0].n == 6u, "no click: the first note is beat one; the next bar's first, its first");
    if (p->trk[0].n != 6u) printf("  len %u n %u\n", p->trk[0].len, p->trk[0].n);
    /* a drone held through: tied */
    fg_new(120, 3, 0);
    press_btn(B_REC);
    fg_run(1313);
    t = fg_ms;
    fk_send1(0x91, 50, 100);
    fg_to(t + 2030);
    press_btn(B_REC);
    fk_send1(0x81, 50, 0);
    mark = fg_ln;
    fg_run(9000);
    if (fg_ln - mark > 1u) printf("  %u strikes, first %u last at %u of %u, n %u\n", fg_ln - mark, LE_T(p->ev[0]), LE_T(p->ev[p->nev - 1u]), p->trk[0].len, p->trk[0].n);
    FK(fg_ln - mark <= 1u && p->trk[0].len == 4u * GR_Q, "a drone over the bar: one note, never struck again");
    /* SNAP off: as played */
    fg_new(120, 0, 2);
    press_btn(B_REC);
    t = fg_ms + 2000 - remainder((gr.g - gr.org) / 768.0 * 500, 2000);
    fg_note(60, t + 540, 100);
    fg_to(t + 2000);
    press_btn(B_REC);
    fg_run(20);
    k = LE_T(p->ev[0]);
    FK(k > GR_Q + 40u && k < GR_Q + 90u, "SNAP off: 40 ms late stays late");
    if (!(k > GR_Q + 40u && k < GR_Q + 90u)) printf("  at %u of %u\n", k, GR_Q);
    /* a clock followed: a Start, its tempo wandering; the strikes against its ticks */
    fg_new(120, 3, 0);
    mcfg.clock = mcfg.start = 1;
    fg_bpm = 97.3;
    fg_tick = fg_ms + 5;
    fg_run(2500);
    fg_start = 1;
    fg_run(100);
    t = fg_beat1;
    FK(gr.ext && gr.beat, "a clock, its Start");
    press_btn(B_REC);
    w = 60000 / 97.3;
    for (i = 0; i < 4u; i++)
        fg_note(60u + i, t + w * (8 + i) + 6, 100);
    fg_to(t + w * 12 + 40);
    press_btn(B_REC);
    fg_run(20);
    FK(p->trk[0].len == 4u * GR_Q && p->trk[0].n == 8u && !(LE_T(p->ev[0]) | LE_T(p->ev[0]) % GR_Q), "a bar to it");
    if (p->trk[0].len != 4u * GR_Q || LE_T(p->ev[0])) printf("  len %u n %u first at %u\n", p->trk[0].len, p->trk[0].n, LE_T(p->ev[0]));
    fg_to(t + w * 100);
    mark = fg_ln;
    fg_to(t + w * 200);
    {
        double worst = 0, off, mean = 0;
        for (i = mark, c = 0; i < fg_ln; i++)
            if (fg_log[i].l == 0u && fg_log[i].n == 60u) {
                off = remainder(fg_log[i].b * 32000.0 / 44100.0 + 11.6 - t, 4 * w);   /* (when it is heard) */
                worst = fmax(worst, fabs(off));
                mean += off;
                c++;
            }
        FK(worst < 5.0 && c >= 24u, "two minutes on: each bar heard with the clock's own");
        printf("  a clock of 97.3 BPM: loops heard within %.1f ms of it (%.1f on average), over %u bars\n", worst, mean / c, c);
    }
    fg_bpm = 110;                                    /* the tempo changes, twenty bars on: in step again */
    fg_run(20000);
    k = fg_last(0, 60);
    w = (fg_tick - (k * 32000.0 / 44100.0 + 5.8)) / (60000.0 / 24 / 110);   /* ticks since */
    FK(fabs(remainder(w - 0, 1)) * 22.7 < 5.0, "the tempo changed: on its ticks again");
    k = fg_ln;
    um_byte(0xFC);
    fg_run(3000);
    FK(!p->play && fg_ln - k <= 1u, "a Stop: the loops stop");
    k = fg_ln;
    fg_start = 1;
    fg_run(100);
    FK(p->play && fg_ln > k && fg_log[k].n == 60u && fabs(fg_log[k].b * 32000.0 / 44100.0 - fg_beat1) < 14.0, "a Start: from beat one, with it");
    fg_bpm = 0;                                      /* the clock lost: on, at its tempo */
    fg_run(3000);
    mark = fg_ln;
    fg_run(20000);
    w = fg_even(0, 60, mark, 4.0 * beat * 120 / 110, &c);
    FK(w < 1.6 && c >= 8u && p->play && mcfg.bpm == 70u, "the clock lost: on at its tempo, 110");
    if (!(w < 1.6 && c >= 8u && p->play && mcfg.bpm == 70u)) printf("  %f ms, %u, play %u, bpm %u\n", w, c, p->play, mcfg.bpm + 40u);
    /* BRICKLAYER first, a loop to it */
    fg_new(120, 3, 0);
    fk_bricks(5, 4);
    bl.len[5] = 4;
    bl.rate[5] = 8;                                  /* (1/4) */
    bl_set_run(5, 1);
    fg_run(3000);
    press_btn(B_REC);
    {
        uint32_t b0, was = 0, on, hits = 0;
        double worst = 0;
        t = fg_ms + 2000 - fmod((gr.g - gr.org) / 768.0 * 500, 2000);
        fg_note(60, t + 8, 100);
        fg_to(t + 2000);
        press_btn(B_REC);
        fg_run(4000);
        b0 = fg_last(0, 60);
        for (i = 0; i < 2000u; i++) {
            fg_half();
            for (k = on = 0; k < NVOICE; k++)
                on += vox[k].gate && vox[k].layer == 5u && vox[k].age > was;
            if (on) {
                for (k = 0; k < NVOICE; k++)
                    if (vox[k].layer == 5u && vox[k].age > was)
                        was = vox[k].age;
                w = remainder((double)(fg_n - 8u) - b0, beat) * 0.7256;
                if (hits++)                          /* (the first: what sounded before) */
                    worst = fmax(worst, fabs(w));
            }
        }
        FK(p->trk[0].len == 4u * GR_Q && hits > 20u && worst < 7.0, "BRICKLAYER and a loop: on one beat");
        printf("  BRICKLAYER within %.1f ms of the loops, %u steps\n", worst, hits);
    }
    /* at random, the clock coming and going: every loop whole bars, in order, no end missing; nothing stuck */
    for (c = 0, k = 0; k < 60u; k++) {
        uint32_t held[3], nh = 0, l, j, q, bar = 2u + k % 5u;
        fg_new(60 + k * 7u, k % 4u, k % 3u);
        fk_rng = k * 977u + 3u;
        mcfg.bar = (uint8_t)(bar - 2u);
        mcfg.clock = mcfg.start = 1;
        for (i = 0; i < 160u; i++) {
            q = fk_rnd(20);
            if (q < 6u && nh < 3u) {
                held[nh] = 48u + fk_rnd(20);
                for (j = 0; j < nh && held[j] != held[nh]; j++)
                    ;
                if (j == nh)
                    fk_send1(0x91, held[nh++], 100);
            } else if (q < 11u && nh) {
                j = fk_rnd(nh);
                fk_send1(0x81, held[j], 0);
                held[j] = held[--nh];
            } else if (q < 14u)
                press_btn(B_REC);
            else if (q == 14u)
                press_btn(LAYER_BTN[fk_rnd(3)]);
            else if (q == 15u)
                ev_post(EV_LOOP_MODE, ui.sel, 1, fk_rnd(3));
            else if (q == 16u)
                ev_post(EV_LOOP_MODE, ui.sel, 0, fk_rnd(4));
            else if (q == 17u) {
                fg_bpm = fk_rnd(2) ? 80 + fk_rnd(80) : 0;
                fg_tick = fg_ms + 1;
                fg_start = fk_rnd(2);
            } else if (q == 18u)
                press_btn(B_PLAY);
            else if (fk_rnd(2))
                fk_turn(fk_rnd(2) ? 1 : -1);
            else
                um_byte(0xFC);
            fg_run(10 + fk_rnd(300));
        }
        while (nh)
            fk_send1(0x81, held[--nh], 0);
        fg_run(300);
        ev_post(EV_LOOPS, 0, 0, 0);
        fg_run(300);
        c += fk_stuck_n(3) != 0u;
        for (l = 0; l < NLAYER; l++)
            for (j = 0; j < loop[l].ntrk; j++) {
                const loop_trk_t *tr = &loop[l].trk[j];
                const uint32_t *ev = loop[l].ev + tr->first;
                uint32_t on = 0, x;
                c += tr->len % (bar * GR_Q) != 0u || !tr->len || tr->off % (bar * GR_Q);
                for (x = 0; x < tr->n; x++) {
                    on += LE_ON(ev[x]) ? 1u : 0xFFFFFFFFu;
                    c += LE_T(ev[x]) >= tr->len || (x && LE_T(ev[x]) < LE_T(ev[x - 1u])) || (loop[l].dmode != LD_REV && on > 99u);
                }
                c += on != 0u;
            }
    }
    FK(!c, "at random: whole bars, every note ended, nothing stuck");
    if (c) printf("  %u\n", c);
    fg_new(120, 3, 0);
    press_btn(B_REC);
    fg_note(60, fg_ms + 200, 100);
    fg_run(1700);
    press_btn(B_REC);
    fg_run(50);
    /* GRID off: a new loop is free; one on the grid stays so */
    mcfg.grid = 0;
    fg_run(50);
    press_btn(LAYER_BTN[3]);
    press_btn(B_REC);
    fg_run(50);
    t = fg_ms;
    fg_note(65, t, 100);
    fg_to(t + 1234);
    press_btn(B_REC);
    fg_run(50);
    FK(!loop[3].grid && loop[3].trk[0].len > 1680u && loop[3].trk[0].len < 1720u && p->grid && p->play, "GRID off: a free loop, as long as played");
    /* its page */
    fk_setting("GRID", "TEMPO", 5);
    fk_leave(dir, "fork-grid.png");
    mcfg.grid = 1;
    ui.sel = 0;
    fg_run(50);
    i = mcfg.bpm;
    k = ui.engine[0];
    fm1_in.buttons |= 1u << PANEL_BTN[B_PLAY];
    host_press |= 1u << PANEL_BTN[B_PLAY];
    ui_input();
    fk_turn(3);
    FK(mcfg.bpm == i + 3u && ui.engine[0] == k, "PLAY held + PRESETS: the tempo, not the instrument");
    k = p->play;
    fm1_in.buttons &= ~(1u << PANEL_BTN[B_PLAY]);
    ui_input();
    fg_run(30);
    FK(p->play == k, "and PLAY let go: the loops as they were");
    mcfg.grid = 0;
    fg_run(50);
}
static void fk_auto_run(uint32_t ms, int quiet)      /* the main loop's pass, every 16 ms */
{
    for (; ms >= 16u; ms -= 16u) {
        fm1_ms += 16;
        auto_tick(quiet);
        ses_idle(quiet);
    }
}
static void fk_restart(int ok)
{
    layers_init();
    ui_init();
    ui.seed += 77777u;
    sounds_init();
    scale_draw();
    ses_scan(1);
    auto_load(ok);
}
static uint32_t fk_autos(void) { int i = ses_find(AUTO_NUM); return i < 0 ? 0xFFFFu : ses.sect[i]; }
static void fk_autosave(void)
{
    uint32_t s0, k, sum, n, seed;
    ses_head_t h;
    memset(host_flash, 0xFF, sizeof host_flash);
    fk_restart(1);
    fk_auto_run(20000, 1);
    FK(fk_autos() == 0xFFFFu, "a new machine, untouched: not saved");
    ui.flt[3] = 37;
    ui.level[2] = 11;
    fk_key(3, 7);
    new_fm(1, 12345u, PATH_AMBIENT);
    seed = fm_buf[1][fm_pub[1]].seed;
    fk_auto_run(20000, 0);
    FK(fk_autos() == 0xFFFFu, "changed, but sounding: not yet");
    fk_auto_run(2000, 1);
    FK(fk_autos() == 0xFFFFu, "2 s of silence: not yet");
    fk_auto_run(3500, 1);
    s0 = fk_autos();
    FK(s0 != 0xFFFFu, "then saved");
    sum = ses_sum();
    k = ses.seq;
    fk_auto_run(60000, 1);
    FK(ses.seq == k, "nothing changed for a minute: not written again");
    fk_restart(1);
    FK(ui.flt[3] == 37 && ui.level[2] == 11 && ui.scale == 3u && ui.root == 7u && fm_buf[1][fm_pub[1]].seed == seed,
       "switched off and on: as it was left");
    FK(ses_sum() == sum, "to the last bit");
    fk_restart(0);
    FK(ui.flt[3] != 37, "HOME held, or after a failed start: a new machine");
    fk_auto_run(20000, 1);
    FK(fk_autos() == s0, "which does not write over what was left by itself");
    fk_restart(1);
    /* a knob being turned: not until it rests */
    k = ses.seq;
    for (n = 0; n < 12u; n++) {
        ui.pan[0] = (int8_t)n;
        fk_auto_run(1008, 1);
    }
    FK(ses.seq == k, "a value on the move: not written at each step");
    fk_auto_run(3000, 1);
    FK(ses.seq == k + 1u, "at rest: once");
    /* the session loaded is remembered; the slots are the player's */
    FK(ses_save(5) == SES_OK && ses.current == 5u, "session 5 saved by hand");
    ses_flash_read(SES_LO + ses.sect[ses_find(5)] * SES_SECT, &h, sizeof h);
    ui.flt[3] = -12;
    fk_auto_run(6000, 1);
    fk_restart(1);
    FK(ui.flt[3] == -12 && ses.current == 5u, "at the next start: the change there, session 5 still the one");
    {
        ses_head_t g;
        ses_flash_read(SES_LO + ses.sect[ses_find(5)] * SES_SECT, &g, sizeof g);
        FK(!memcmp(&g, &h, sizeof g), "session 5 itself untouched");
    }
    FK(ses_load_slot(5) == SES_OK && ui.flt[3] == 37, "and loads as it was saved");
    /* the store full (its free sectors taken away): what the player saves goes first */
    fk_auto_run(6000, 1);
    FK(ses_find(AUTO_NUM) >= 0, "(saved)");
    for (n = 0; n < SES_NSECT; n++)
        ses.used[n] = 1;
    k = ses.n;
    ui.flt[3] = 5;
    fk_auto_run(6000, 1);
    FK(ses.n == k && ses_find(AUTO_NUM) >= 0 && ses_find(5) >= 0, "the store full: the last copy kept, no session touched");
    FK(ses_save(6) == SES_OK && ses_find(6) >= 0 && ses_find(5) >= 0 && ses_find(AUTO_NUM) < 0,
       "a session saved by hand into a full store: into the autosave's place");
    fk_restart(1);
    FK(ses_find(5) >= 0 && ses_find(6) >= 0, "both sessions there at the next start");
}
static int cmd_fork(const char *dir)
{
    uint32_t i;
    memset(host_flash, 0xFF, sizeof host_flash);
    layers_init();
    ui_init();
    sounds_init();
    ses_scan(1);
    setup_load();
    FK(!mcfg.scale && !mcfg.clock && !mcfg.start && !mcfg.mac_cc, "as the official build, until set otherwise");
    for (i = 0; i < NLAYER; i++)
        mcfg.in_ch[i] = 0;
    mcfg.auto_ch = 2;                                /* (Doug's: the keys on channel 2, to the chosen track) */
    fk_drain();
    memset(fk_on, 0, sizeof fk_on);
    fk_notes();
    fk_black();
    fk_live();
    fk_dial(dir);
    fk_clock(dir);
    fk_arp(dir);
    fk_run(3000);
    mcfg.scale = mcfg.clock = 0;
    fk_settings(dir);
    fk_autosave();
    fk_back();
    fk_stuck();
    fk_many();
    fk_grid(dir);
    printf("fork: %u checks, %u failed\n", fk_checks, fk_fail);
    return fk_fail != 0u;
}
